/**
 * @file GpuCuller.cpp
 * @brief Implementation of Compute-shader-driven Frustum & Spatial Bounding Culling via `bgl::rhi`.
 */
#include "gpu/GpuCuller.hpp"
#include "core/Log.hpp"
#include "core/MemoryTracker.hpp"
#include "gpu/Handle.hpp"
#include "gpu/ShaderManager.hpp"
#include <algorithm>
#include <array>
#include <cstring>
#include <span>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace bgl::gpu {

namespace {

void FreeTrackedBuffer(BufferHandle& buffer, size_t& trackedBytes) noexcept {
    if (buffer) {
        core::MemoryTracker::Instance().TrackBufferFree(trackedBytes);
        buffer.Reset();
    }
    trackedBytes = 0;
}

bool RecreateTrackedBuffer(rhi::Device* device, BufferHandle& buffer, size_t& trackedBytes, size_t newBytes,
                           rhi::BufferUsage usage, std::string_view label) {
    FreeTrackedBuffer(buffer, trackedBytes);
    auto bufRes = device->CreateBuffer({
        .label = label,
        .size = newBytes,
        .usage = usage,
    });
    if (!bufRes) {
        return false;
    }
    buffer = std::move(*bufRes);
    trackedBytes = newBytes;
    core::MemoryTracker::Instance().TrackBufferAlloc(trackedBytes);
    return true;
}

} // namespace

GpuCuller::~GpuCuller() {
    Shutdown();
}

GpuCuller::GpuCuller(GpuCuller&& other) noexcept {
    MoveFrom(other);
}

GpuCuller& GpuCuller::operator=(GpuCuller&& other) noexcept {
    if (this != &other) {
        Shutdown();
        MoveFrom(other);
    }
    return *this;
}

void GpuCuller::MoveFrom(GpuCuller& other) noexcept {
    device_ = std::exchange(other.device_, nullptr);
    computePipeline_ = std::move(other.computePipeline_);
    pipelineLayout_ = std::move(other.pipelineLayout_);
    bindGroupLayout_ = std::move(other.bindGroupLayout_);
    bindGroup_ = std::move(other.bindGroup_);
    uniformBuffer_ = std::move(other.uniformBuffer_);
    boundsStorageBuffer_ = std::move(other.boundsStorageBuffer_);
    visibilityStorageBuffer_ = std::move(other.visibilityStorageBuffer_);
    atomicCounterBuffer_ = std::move(other.atomicCounterBuffer_);
    indirectArgsBuffer_ = std::move(other.indirectArgsBuffer_);
    primitiveCount_ = std::exchange(other.primitiveCount_, 0);
    boundsGeneration_ = std::exchange(other.boundsGeneration_, 0);
    boundsBufferSize_ = std::exchange(other.boundsBufferSize_, 0);
    visibilityBufferSize_ = std::exchange(other.visibilityBufferSize_, 0);
    indirectArgsBufferSize_ = std::exchange(other.indirectArgsBufferSize_, 0);
    cpuBounds_ = std::move(other.cpuBounds_);
    cpuIndirectArgs_ = std::move(other.cpuIndirectArgs_);
}

void GpuCuller::Shutdown() noexcept {
    bindGroup_.Reset();
    FreeTrackedBuffer(indirectArgsBuffer_, indirectArgsBufferSize_);
    if (atomicCounterBuffer_) {
        core::MemoryTracker::Instance().TrackBufferFree(sizeof(uint32_t));
        atomicCounterBuffer_.Reset();
    }
    FreeTrackedBuffer(visibilityStorageBuffer_, visibilityBufferSize_);
    FreeTrackedBuffer(boundsStorageBuffer_, boundsBufferSize_);
    if (uniformBuffer_) {
        core::MemoryTracker::Instance().TrackBufferFree(sizeof(GpuCullUniforms));
        uniformBuffer_.Reset();
    }
    computePipeline_.Reset();
    pipelineLayout_.Reset();
    bindGroupLayout_.Reset();
    cpuBounds_.clear();
    cpuIndirectArgs_.clear();
    primitiveCount_ = 0;
    device_ = nullptr;
}

core::Result<void> GpuCuller::CreateComputePipeline(rhi::ShaderHandle shaderModule) {
    if (!device_ || !device_->IsValid() || !shaderModule || !pipelineLayout_) {
        return std::unexpected("Cannot create GPU culler compute pipeline with invalid state");
    }

    auto pipeRes = device_->CreateComputePipeline({
        .label = "GpuCull_ComputePipeline",
        .layout = pipelineLayout_.Get(),
        .shader = shaderModule,
        .entryPoint = "cs_cull",
    });
    if (!pipeRes) {
        return std::unexpected(pipeRes.error());
    }
    computePipeline_ = std::move(*pipeRes);
    return {};
}

core::Result<void> GpuCuller::ReloadShader() {
    if (!device_ || !device_->IsValid() || !pipelineLayout_) {
        return std::unexpected("GpuCuller not initialized");
    }
    auto modRes{ShaderManager::Instance().LoadAndCompile(device_, "gpu_cull.wgsl", "GpuCull_ComputeModule", true)};
    if (!modRes) {
        return std::unexpected(modRes.error());
    }
    return CreateComputePipeline(modRes->Get());
}

core::Result<void> GpuCuller::Initialize(rhi::Device* device) {
    if (!device || !device->IsValid()) {
        return std::unexpected("Cannot initialize GpuCuller with null or invalid RHI device");
    }
    Shutdown();
    device_ = device;

    auto modRes{ShaderManager::Instance().LoadAndCompile(device_, "gpu_cull.wgsl", "GpuCull_ComputeModule")};
    if (!modRes) {
        Shutdown();
        return std::unexpected(modRes.error());
    }
    ShaderModuleHandle shaderModule{std::move(*modRes)};

    const std::array<rhi::BindGroupLayoutEntry, 5> entries{{
        rhi::BindGroupLayoutEntry::UniformBuffer(0, rhi::ShaderStage::Compute, false, sizeof(GpuCullUniforms)),
        rhi::BindGroupLayoutEntry::StorageBuffer(1, rhi::ShaderStage::Compute, true, false, sizeof(GpuBoundingBox)),
        rhi::BindGroupLayoutEntry::StorageBuffer(2, rhi::ShaderStage::Compute, false, false, sizeof(uint32_t)),
        rhi::BindGroupLayoutEntry::StorageBuffer(3, rhi::ShaderStage::Compute, false, false, sizeof(uint32_t)),
        rhi::BindGroupLayoutEntry::StorageBuffer(4, rhi::ShaderStage::Compute, false, false,
                                                 sizeof(DrawIndexedIndirectArgs)),
    }};
    auto bglRes = device_->CreateBindGroupLayout({
        .label = "GpuCull_BindGroupLayout",
        .entries = entries,
    });
    if (!bglRes) {
        Shutdown();
        return std::unexpected(bglRes.error());
    }
    bindGroupLayout_ = std::move(*bglRes);

    const std::array<rhi::BindGroupLayoutHandle, 1> bgls{bindGroupLayout_.Get()};
    auto plRes = device_->CreatePipelineLayout({
        .label = "GpuCull_PipelineLayout",
        .bindGroupLayouts = bgls,
    });
    if (!plRes) {
        Shutdown();
        return std::unexpected(plRes.error());
    }
    pipelineLayout_ = std::move(*plRes);

    if (auto pipeRes{CreateComputePipeline(shaderModule.Get())}; !pipeRes) {
        Shutdown();
        return std::unexpected(pipeRes.error());
    }

    auto ubRes = device_->CreateBuffer({
        .label = "GpuCull_Uniforms",
        .size = sizeof(GpuCullUniforms),
        .usage = rhi::BufferUsage::Uniform | rhi::BufferUsage::CopyDst | rhi::BufferUsage::CpuRing,
    });
    if (!ubRes) {
        Shutdown();
        return std::unexpected(ubRes.error());
    }
    uniformBuffer_ = std::move(*ubRes);
    core::MemoryTracker::Instance().TrackBufferAlloc(sizeof(GpuCullUniforms));

    auto countRes = device_->CreateBuffer({
        .label = "GpuCull_AtomicCounter",
        .size = sizeof(uint32_t),
        .usage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopyDst | rhi::BufferUsage::CopySrc,
    });
    if (!countRes) {
        Shutdown();
        return std::unexpected(countRes.error());
    }
    atomicCounterBuffer_ = std::move(*countRes);
    core::MemoryTracker::Instance().TrackBufferAlloc(sizeof(uint32_t));

    BGL_LOG_INFO("GpuCuller initialized successfully (RHI Compute Shader Frustum Culling)");
    return {};
}

void GpuCuller::UploadSceneBounds(const scene::Scene& scene) {
    cpuBounds_.clear();
    cpuIndirectArgs_.clear();
    std::unordered_set<const scene::SceneNode*> visitedBounds{};
    auto collectBounds = [&](auto& self, const scene::SceneNode& node, const glm::mat4& parentMat,
                             size_t depth) -> void {
        if (depth > 256u || !visitedBounds.insert(&node).second) {
            return;
        }
        const glm::mat4 worldMat{parentMat * node.localTransform};
        auto prims{node.GetPrimitives()};
        for (size_t pIdx{0}; pIdx < prims.size(); ++pIdx) {
            const auto& prim{prims[pIdx]};
            if (prim.boundingBox.IsValid()) {
                core::AABB worldBox{};
                if (node.instanceTransforms.empty()) {
                    worldBox = prim.boundingBox.Transformed(worldMat);
                } else {
                    for (const glm::mat4& instMat : node.instanceTransforms) {
                        worldBox.Expand(prim.boundingBox.Transformed(worldMat * instMat));
                    }
                }
                const uint32_t instCount =
                    node.instanceTransforms.empty() ? 1u : static_cast<uint32_t>(node.instanceTransforms.size());
                GpuBoundingBox box{};
                box.minBound = glm::vec4{worldBox.minBound, 1.0f};
                box.maxBound = glm::vec4{worldBox.maxBound, 1.0f};
                box.nodeIndex = static_cast<uint32_t>(node.nodeIndex >= 0 ? node.nodeIndex : 0);
                box.primitiveIndex = static_cast<uint32_t>(pIdx);
                box.instanceCount = instCount;
                cpuBounds_.push_back(box);

                DrawIndexedIndirectArgs args{};
                if (prim.lodLevels[0].indexCount > 0) {
                    args.indexCount = prim.lodLevels[0].indexCount;
                    args.firstIndex = prim.lodLevels[0].firstIndex;
                } else if (!prim.indices.empty()) {
                    args.indexCount = static_cast<uint32_t>(prim.indices.size());
                } else {
                    args.indexCount = static_cast<uint32_t>(prim.vertices.size());
                }
                args.instanceCount = instCount;
                cpuIndirectArgs_.push_back(args);
            }
        }
        for (const auto& child : node.children) {
            if (child) {
                self(self, *child, worldMat, depth + 1u);
            }
        }
    };

    for (const auto& root : scene.rootNodes) {
        if (root) {
            collectBounds(collectBounds, *root, glm::mat4{1.0f}, 0u);
        }
    }

    primitiveCount_ = cpuBounds_.size();
    if (primitiveCount_ == 0 || !device_ || !device_->IsValid()) {
        return;
    }

    const size_t neededBytes{primitiveCount_ * sizeof(GpuBoundingBox)};
    const size_t visNeededBytes{primitiveCount_ * sizeof(uint32_t)};
    const size_t indirectNeededBytes{primitiveCount_ * sizeof(DrawIndexedIndirectArgs)};

    if (neededBytes > boundsBufferSize_ || visNeededBytes > visibilityBufferSize_ ||
        indirectNeededBytes > indirectArgsBufferSize_ || !boundsStorageBuffer_ || !visibilityStorageBuffer_ ||
        !indirectArgsBuffer_ || !bindGroup_) {
        const size_t newBoundsSize{std::max(neededBytes * 2, size_t{64 * 1024})};
        const size_t newVisSize{std::max(visNeededBytes * 2, size_t{16 * 1024})};
        const size_t newIndirectSize{std::max(indirectNeededBytes * 2, size_t{32 * 1024})};

        if (!RecreateTrackedBuffer(device_, boundsStorageBuffer_, boundsBufferSize_, newBoundsSize,
                                   rhi::BufferUsage::Storage | rhi::BufferUsage::CopyDst, "GpuCull_BoundsStorage") ||
            !RecreateTrackedBuffer(device_, visibilityStorageBuffer_, visibilityBufferSize_, newVisSize,
                                   rhi::BufferUsage::Storage | rhi::BufferUsage::CopyDst | rhi::BufferUsage::CopySrc,
                                   "GpuCull_VisibilityStorage") ||
            !RecreateTrackedBuffer(device_, indirectArgsBuffer_, indirectArgsBufferSize_, newIndirectSize,
                                   rhi::BufferUsage::Storage | rhi::BufferUsage::Indirect | rhi::BufferUsage::CopyDst |
                                       rhi::BufferUsage::CopySrc,
                                   "GpuCull_IndirectArgs")) {
            ++boundsGeneration_;
            primitiveCount_ = 0;
            return;
        }
        ++boundsGeneration_;

        bindGroup_.Reset();

        const std::array<rhi::BindGroupEntry, 5> bgEntries{{
            rhi::BindGroupEntry::Buffer(0, uniformBuffer_.Get(), 0, sizeof(GpuCullUniforms)),
            rhi::BindGroupEntry::Buffer(1, boundsStorageBuffer_.Get(), 0, boundsBufferSize_),
            rhi::BindGroupEntry::Buffer(2, visibilityStorageBuffer_.Get(), 0, visibilityBufferSize_),
            rhi::BindGroupEntry::Buffer(3, atomicCounterBuffer_.Get(), 0, sizeof(uint32_t)),
            rhi::BindGroupEntry::Buffer(4, indirectArgsBuffer_.Get(), 0, indirectArgsBufferSize_),
        }};
        auto bgRes = device_->CreateBindGroup({
            .label = "GpuCull_BindGroup",
            .layout = bindGroupLayout_.Get(),
            .entries = bgEntries,
        });
        if (!bgRes) {
            primitiveCount_ = 0;
            return;
        }
        bindGroup_ = std::move(*bgRes);
    }

    device_->WriteBuffer(boundsStorageBuffer_.Get(),
                         std::span<const GpuBoundingBox>{cpuBounds_.data(), cpuBounds_.size()}, 0);
    device_->WriteBuffer(indirectArgsBuffer_.Get(),
                         std::span<const DrawIndexedIndirectArgs>{cpuIndirectArgs_.data(), cpuIndirectArgs_.size()}, 0);
}

void GpuCuller::Dispatch(rhi::CommandEncoder& encoder, const core::Frustum& frustum) {
    if (!device_ || !device_->IsValid() || !computePipeline_ || !bindGroup_ || primitiveCount_ == 0) {
        return;
    }

    GpuCullUniforms uniforms{};
    for (size_t i{0}; i < 6; ++i) {
        uniforms.frustumPlanes[i] = glm::vec4{frustum.planes[i].normal, frustum.planes[i].distance};
    }
    uniforms.primitiveCount = static_cast<uint32_t>(primitiveCount_);

    device_->WriteBufferValue(uniformBuffer_.Get(), uniforms, 0);
    const uint32_t zeroCount{0};
    device_->WriteBufferValue(atomicCounterBuffer_.Get(), zeroCount, 0);

    auto pass{encoder.BeginComputePass({.label = "GpuCull_Pass"})};
    if (!pass) {
        return;
    }

    pass.SetPipeline(computePipeline_.Get());
    pass.SetBindGroup(0, bindGroup_.Get());

    const uint32_t workgroups{static_cast<uint32_t>((primitiveCount_ + 63) / 64)};
    pass.Dispatch(workgroups, 1, 1);
    pass.End();
}

} // namespace bgl::gpu
