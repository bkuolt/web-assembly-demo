/**
 * @file AabbRenderer.cpp
 * @brief Implementation of batched 3D wireframe bounding box renderer for Scene and Quadtree spatial partitions.
 */
#include "gpu/AabbRenderer.hpp"
#include "core/Log.hpp"
#include "core/MemoryTracker.hpp"
#include "gpu/Handle.hpp"
#include "gpu/ShaderManager.hpp"
#include <algorithm>
#include <cstring>
#include <span>
#include <unordered_set>
#include <utility>

namespace bgl::gpu {

AabbRenderer::~AabbRenderer() {
    Shutdown();
}

AabbRenderer::AabbRenderer(AabbRenderer&& other) noexcept
    : device_{std::exchange(other.device_, nullptr)}, colorFormat_{other.colorFormat_},
      sampleCount_{other.sampleCount_}, depthFormat_{other.depthFormat_},
      aabbPipelineLayout_{std::move(other.aabbPipelineLayout_)}, aabbPipeline_{std::move(other.aabbPipeline_)},
      aabbBindGroupLayout_{std::move(other.aabbBindGroupLayout_)},
      aabbVertexBuffer_{std::move(other.aabbVertexBuffer_)}, aabbUniformBuffer_{std::move(other.aabbUniformBuffer_)},
      aabbBindGroup_{std::move(other.aabbBindGroup_)},
      aabbVertexBufferSize_{std::exchange(other.aabbVertexBufferSize_, 0)},
      aabbFrameByteOffset_{std::exchange(other.aabbFrameByteOffset_, 0)},
      batchedAabbVertices_{std::move(other.batchedAabbVertices_)} {}

AabbRenderer& AabbRenderer::operator=(AabbRenderer&& other) noexcept {
    if (this != &other) {
        Shutdown();
        device_ = std::exchange(other.device_, nullptr);
        colorFormat_ = other.colorFormat_;
        sampleCount_ = other.sampleCount_;
        depthFormat_ = other.depthFormat_;
        aabbPipelineLayout_ = std::move(other.aabbPipelineLayout_);
        aabbPipeline_ = std::move(other.aabbPipeline_);
        aabbBindGroupLayout_ = std::move(other.aabbBindGroupLayout_);
        aabbVertexBuffer_ = std::move(other.aabbVertexBuffer_);
        aabbUniformBuffer_ = std::move(other.aabbUniformBuffer_);
        aabbBindGroup_ = std::move(other.aabbBindGroup_);
        aabbVertexBufferSize_ = std::exchange(other.aabbVertexBufferSize_, 0);
        aabbFrameByteOffset_ = std::exchange(other.aabbFrameByteOffset_, 0);
        batchedAabbVertices_ = std::move(other.batchedAabbVertices_);
    }
    return *this;
}

void AabbRenderer::Shutdown() noexcept {
    if (aabbUniformBuffer_) {
        core::MemoryTracker::Instance().TrackBufferFree(sizeof(AabbUniforms));
    }
    if (aabbVertexBuffer_) {
        core::MemoryTracker::Instance().TrackBufferFree(aabbVertexBufferSize_);
    }
    aabbBindGroup_.Reset();
    aabbUniformBuffer_.Reset();
    aabbVertexBuffer_.Reset();
    aabbPipeline_.Reset();
    aabbPipelineLayout_.Reset();
    aabbBindGroupLayout_.Reset();
    batchedAabbVertices_.clear();
    aabbVertexBufferSize_ = 0;
    aabbFrameByteOffset_ = 0;
    device_ = nullptr;
}

core::Result<void> AabbRenderer::CreateRenderPipeline(rhi::ShaderHandle shaderModule) {
    if (!device_ || !device_->IsValid() || !shaderModule || !aabbPipelineLayout_) {
        return std::unexpected("Cannot create AABB wireframe render pipeline with invalid state");
    }

    const std::array<rhi::VertexAttribute, 2> aabbAttrs{{
        {rhi::VertexFormat::Float32x3, offsetof(AabbVertex, pos), 0},
        {rhi::VertexFormat::Float32x4, offsetof(AabbVertex, color), 1},
    }};

    const std::array<rhi::VertexBufferLayout, 1> vbLayouts{{
        {
            .arrayStride = sizeof(AabbVertex),
            .stepMode = rhi::VertexStepMode::Vertex,
            .attributes = aabbAttrs,
        },
    }};

    const std::array<rhi::ColorTargetState, 1> colorTargets{{
        {
            .format = colorFormat_,
            .blend = rhi::BlendState::AlphaBlend(),
            .writeMask = rhi::ColorWriteMask::All,
        },
    }};

    const rhi::DepthStencilState depthStencil{
        .format = depthFormat_,
        .depthWriteEnabled = false,
        .depthCompare = rhi::CompareOp::LessEqual,
    };

    auto pipeRes = device_->CreateRenderPipeline({
        .label = "AABB_WireframeRenderPipeline",
        .layout = aabbPipelineLayout_.Get(),
        .vertexShader = shaderModule,
        .vertexEntry = "vs_aabb",
        .vertexBuffers = vbLayouts,
        .fragmentShader = shaderModule,
        .fragmentEntry = "fs_aabb",
        .colorTargets = colorTargets,
        .depthStencil = depthStencil,
        .topology = rhi::Topology::LineList,
        .cullMode = rhi::CullMode::None,
        .sampleCount = sampleCount_,
    });
    if (!pipeRes) {
        return std::unexpected(pipeRes.error());
    }
    aabbPipeline_ = std::move(*pipeRes);
    return {};
}

core::Result<void> AabbRenderer::ReloadShader() {
    if (!device_ || !device_->IsValid() || !aabbPipelineLayout_) {
        return std::unexpected("AabbRenderer not initialized");
    }
    auto modRes{ShaderManager::Instance().LoadAndCompile(device_, "aabb.wgsl", "AABB_WireframeShader", true)};
    if (!modRes) {
        return std::unexpected(modRes.error());
    }
    return CreateRenderPipeline(modRes->Get());
}

core::Result<void> AabbRenderer::Initialize(rhi::Device* device, rhi::Format colorFormat, uint32_t sampleCount,
                                            rhi::Format depthFormat) {
    if (!device || !device->IsValid()) {
        return std::unexpected("Cannot initialize AabbRenderer with null or invalid RHI device");
    }
    Shutdown();
    device_ = device;
    colorFormat_ = colorFormat;
    sampleCount_ = sampleCount;
    depthFormat_ = depthFormat;

    auto modRes{ShaderManager::Instance().LoadAndCompile(device_, "aabb.wgsl", "AABB_WireframeShader")};
    if (!modRes) {
        Shutdown();
        return std::unexpected(modRes.error());
    }
    ShaderModuleHandle shaderModule{std::move(*modRes)};

    const std::array<rhi::BindGroupLayoutEntry, 1> bglEntries{{
        rhi::BindGroupLayoutEntry::UniformBuffer(0, rhi::ShaderStage::Vertex, false, sizeof(AabbUniforms)),
    }};
    auto bglRes = device_->CreateBindGroupLayout({
        .label = "AABB_BindGroupLayout",
        .entries = bglEntries,
    });
    if (!bglRes) {
        Shutdown();
        return std::unexpected(bglRes.error());
    }
    aabbBindGroupLayout_ = std::move(*bglRes);

    const std::array<rhi::BindGroupLayoutHandle, 1> bgls{aabbBindGroupLayout_.Get()};
    auto plRes = device_->CreatePipelineLayout({
        .label = "AABB_PipelineLayout",
        .bindGroupLayouts = bgls,
    });
    if (!plRes) {
        Shutdown();
        return std::unexpected(plRes.error());
    }
    aabbPipelineLayout_ = std::move(*plRes);

    if (auto pipeRes{CreateRenderPipeline(shaderModule.Get())}; !pipeRes) {
        Shutdown();
        return std::unexpected(pipeRes.error());
    }

    constexpr size_t kInitialVertexBytes{512 * 1024};
    auto vbRes = device_->CreateBuffer({
        .label = "AABB_DynamicVertexBuffer",
        .size = kInitialVertexBytes,
        .usage = rhi::BufferUsage::Vertex | rhi::BufferUsage::CopyDst | rhi::BufferUsage::CpuRing,
    });
    if (!vbRes) {
        Shutdown();
        return std::unexpected(vbRes.error());
    }
    aabbVertexBuffer_ = std::move(*vbRes);
    aabbVertexBufferSize_ = kInitialVertexBytes;
    core::MemoryTracker::Instance().TrackBufferAlloc(aabbVertexBufferSize_);

    auto ubRes = device_->CreateBuffer({
        .label = "AABB_Uniforms",
        .size = sizeof(AabbUniforms),
        .usage = rhi::BufferUsage::Uniform | rhi::BufferUsage::CopyDst | rhi::BufferUsage::CpuRing,
    });
    if (!ubRes) {
        Shutdown();
        return std::unexpected(ubRes.error());
    }
    aabbUniformBuffer_ = std::move(*ubRes);
    core::MemoryTracker::Instance().TrackBufferAlloc(sizeof(AabbUniforms));

    const std::array<rhi::BindGroupEntry, 1> bgEntries{{
        rhi::BindGroupEntry::Buffer(0, aabbUniformBuffer_.Get(), 0, sizeof(AabbUniforms)),
    }};
    auto bgRes = device_->CreateBindGroup({
        .label = "AABB_BindGroup",
        .layout = aabbBindGroupLayout_.Get(),
        .entries = bgEntries,
    });
    if (!bgRes) {
        Shutdown();
        return std::unexpected(bgRes.error());
    }
    aabbBindGroup_ = std::move(*bgRes);

    BGL_LOG_INFO("AabbRenderer initialized successfully (Dynamic VBO: {} KB, LineList topology)",
                 aabbVertexBufferSize_ / 1024);
    return {};
}

void AabbRenderer::AppendAABBLines(const core::AABB& aabb, const glm::vec4& color) {
    if (!aabb.IsValid()) {
        return;
    }
    const glm::vec3 minB{aabb.minBound};
    const glm::vec3 maxB{aabb.maxBound};

    const std::array<glm::vec3, 8> c{{glm::vec3{minB.x, minB.y, minB.z}, glm::vec3{maxB.x, minB.y, minB.z},
                                      glm::vec3{maxB.x, maxB.y, minB.z}, glm::vec3{minB.x, maxB.y, minB.z},
                                      glm::vec3{minB.x, minB.y, maxB.z}, glm::vec3{maxB.x, minB.y, maxB.z},
                                      glm::vec3{maxB.x, maxB.y, maxB.z}, glm::vec3{minB.x, maxB.y, maxB.z}}};

    static constexpr std::array<size_t, 24> kIndices{
        {0, 1, 1, 2, 2, 3, 3, 0, 4, 5, 5, 6, 6, 7, 7, 4, 0, 4, 1, 5, 2, 6, 3, 7}};

    for (size_t idx : kIndices) {
        batchedAabbVertices_.push_back(AabbVertex{.pos = c[idx], ._pad = 0.0f, .color = color});
    }
}

void AabbRenderer::FlushAABBLines(rhi::RenderPassEncoder& pass, const glm::mat4& viewProj) {
    if (!pass || !device_ || !device_->IsValid() || !aabbPipeline_ || !aabbUniformBuffer_ || !aabbBindGroup_ ||
        batchedAabbVertices_.empty()) {
        batchedAabbVertices_.clear();
        return;
    }

    const size_t requiredBytes{batchedAabbVertices_.size() * sizeof(AabbVertex)};
    size_t writeOffset{aabbFrameByteOffset_};
    const size_t totalNeeded{writeOffset + requiredBytes};

    if (totalNeeded > aabbVertexBufferSize_ || !aabbVertexBuffer_) {
        if (aabbVertexBuffer_) {
            core::MemoryTracker::Instance().TrackBufferFree(aabbVertexBufferSize_);
            aabbVertexBuffer_.Reset();
            aabbVertexBufferSize_ = 0;
        }
        const size_t newSize{std::max(totalNeeded * 2, size_t{512 * 1024})};
        auto vbRes = device_->CreateBuffer({
            .label = "AABB_DynamicVertexBuffer",
            .size = newSize,
            .usage = rhi::BufferUsage::Vertex | rhi::BufferUsage::CopyDst | rhi::BufferUsage::CpuRing,
        });
        if (!vbRes) {
            batchedAabbVertices_.clear();
            return;
        }
        aabbVertexBuffer_ = std::move(*vbRes);
        aabbVertexBufferSize_ = newSize;
        core::MemoryTracker::Instance().TrackBufferAlloc(aabbVertexBufferSize_);
        writeOffset = 0;
    }

    device_->WriteBuffer(aabbVertexBuffer_.Get(),
                         std::span<const AabbVertex>{batchedAabbVertices_.data(), batchedAabbVertices_.size()},
                         writeOffset);

    AabbUniforms uniforms{};
    uniforms.viewProj = viewProj;
    device_->WriteBufferValue(aabbUniformBuffer_.Get(), uniforms, 0);

    pass.SetPipeline(aabbPipeline_.Get());
    pass.SetBindGroup(0, aabbBindGroup_.Get());
    pass.SetVertexBuffer(0, aabbVertexBuffer_.Get(), writeOffset, requiredBytes);
    pass.Draw(static_cast<uint32_t>(batchedAabbVertices_.size()), 1, 0, 0);

    aabbFrameByteOffset_ = (writeOffset + requiredBytes + 255u) & ~size_t{255u};
    batchedAabbVertices_.clear();
}

void AabbRenderer::RenderAABB(rhi::RenderPassEncoder& pass, const core::AABB& aabb, const glm::mat4& viewProj,
                              const glm::vec4& color) {
    AppendAABBLines(aabb, color);
    FlushAABBLines(pass, viewProj);
}

void AabbRenderer::BatchSceneAABBs(const scene::Scene& scene, bool showSceneAABB, bool showPrimitiveAABBs) {
    if (showSceneAABB && scene.sceneAABB.IsValid()) {
        AppendAABBLines(scene.sceneAABB, glm::vec4{1.0f, 0.84f, 0.0f, 1.0f});
    }

    if (showPrimitiveAABBs) {
        std::unordered_set<const scene::SceneNode*> visitedNodes;
        constexpr uint32_t kMaxTraversalDepth{256u};
        auto renderNodeAABBs = [&](auto& self, const scene::SceneNode& node, const glm::mat4& parentTransform,
                                   uint32_t depth) -> void {
            if (depth >= kMaxTraversalDepth || !visitedNodes.insert(&node).second) {
                return;
            }
            const glm::mat4 worldMat{parentTransform * node.localTransform};
            for (const auto& prim : node.GetPrimitives()) {
                if (prim.boundingBox.IsValid()) {
                    AppendAABBLines(prim.boundingBox.Transformed(worldMat), glm::vec4{0.2f, 0.85f, 1.0f, 0.8f});
                }
            }
            for (const auto& child : node.children) {
                if (child) {
                    self(self, *child, worldMat, depth + 1u);
                }
            }
        };

        for (const auto& rootNode : scene.rootNodes) {
            if (rootNode) {
                renderNodeAABBs(renderNodeAABBs, *rootNode, glm::mat4{1.0f}, 0u);
            }
        }
    }
}

void AabbRenderer::BatchQuadtreeBounds(const scene::Quadtree& quadtree) {
    std::vector<core::AABB> bounds{};
    quadtree.GetNodeBounds(bounds);
    for (const auto& b : bounds) {
        AppendAABBLines(b, glm::vec4{0.25f, 0.95f, 0.45f, 0.7f});
    }
}

} // namespace bgl::gpu
