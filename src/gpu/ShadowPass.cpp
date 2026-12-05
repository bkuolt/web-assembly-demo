/**
 * @file ShadowPass.cpp
 * @brief Implementation of directional 2048x2048 PCF shadow map depth pre-pass with alpha testing.
 */
#include "gpu/ShadowPass.hpp"
#include "core/Log.hpp"
#include "core/MemoryTracker.hpp"
#include "gpu/DrawHelpers.hpp"
#include "gpu/Handle.hpp"
#include "gpu/ShaderManager.hpp"
#include <algorithm>
#include <array>
#include <span>
#include <unordered_set>
#include <utility>

namespace bgl::gpu {

ShadowPass::~ShadowPass() {
    Shutdown();
}

ShadowPass::ShadowPass(ShadowPass&& other) noexcept {
    MoveFrom(other);
}

ShadowPass& ShadowPass::operator=(ShadowPass&& other) noexcept {
    if (this != &other) {
        Shutdown();
        MoveFrom(other);
    }
    return *this;
}

void ShadowPass::MoveFrom(ShadowPass& other) noexcept {
    device_ = std::exchange(other.device_, nullptr);
    shadowPipeline_ = std::move(other.shadowPipeline_);
    pipelineLayout_ = std::move(other.pipelineLayout_);
    shadowTexture_ = std::move(other.shadowTexture_);
    shadowTextureView_ = std::move(other.shadowTextureView_);
    shadowSampler_ = std::move(other.shadowSampler_);
    dummySkinBindGroup_ = std::exchange(other.dummySkinBindGroup_, nullptr);
    perDrawRing_ = std::move(other.perDrawRing_);
    instanceBuffer_ = std::move(other.instanceBuffer_);
    visibleItemsScratch_ = std::move(other.visibleItemsScratch_);
    drawItemsScratch_ = std::move(other.drawItemsScratch_);
    perDrawScratch_ = std::move(other.perDrawScratch_);
    instanceTransformsScratch_ = std::move(other.instanceTransformsScratch_);
    nodeInstanceStartScratch_ = std::move(other.nodeInstanceStartScratch_);
    lightViewProj_ = other.lightViewProj_;
    dirty_ = std::exchange(other.dirty_, true);
    cleared_ = std::exchange(other.cleared_, false);
    lastScene_ = std::exchange(other.lastScene_, nullptr);
    lastTransformVersion_ = std::exchange(other.lastTransformVersion_, std::numeric_limits<uint64_t>::max());
    lastLightDir_ = std::exchange(other.lastLightDir_, glm::vec3{0.0f});
}

void ShadowPass::Shutdown() noexcept {
    perDrawRing_.Shutdown();
    instanceBuffer_.Shutdown();
    drawItemsScratch_.clear();
    perDrawScratch_.clear();
    visibleItemsScratch_.clear();
    instanceTransformsScratch_.clear();
    nodeInstanceStartScratch_.clear();

    shadowSampler_.Reset();
    shadowTextureView_.Reset();
    if (shadowTexture_) {
        core::MemoryTracker::Instance().TrackTextureFree(static_cast<size_t>(kShadowMapSize) * kShadowMapSize * 4);
        shadowTexture_.Reset();
    }
    shadowPipeline_.Reset();
    pipelineLayout_.Reset();
    dummySkinBindGroup_ = nullptr;
    device_ = nullptr;
    dirty_ = true;
    cleared_ = false;
    lastScene_ = nullptr;
    lastTransformVersion_ = std::numeric_limits<uint64_t>::max();
    lastLightDir_ = glm::vec3{0.0f};
}

core::Result<void> ShadowPass::Initialize(rhi::Device* device, rhi::BindGroupLayoutHandle perDrawBgl,
                                          rhi::BindGroupLayoutHandle materialBgl, rhi::BindGroupLayoutHandle skinBgl,
                                          rhi::BindGroupHandle dummySkinBindGroup) {
    if (!device || !device->IsValid() || !perDrawBgl || !materialBgl || !skinBgl || !dummySkinBindGroup) {
        return std::unexpected(
            "Cannot initialize ShadowPass with null RHI device or invalid shared bind group layouts");
    }
    Shutdown();
    device_ = device;
    dummySkinBindGroup_ = dummySkinBindGroup;

    auto shadowTexRes = device_->CreateTexture({
        .label = "DirectionalShadowMap",
        .size = {kShadowMapSize, kShadowMapSize, 1},
        .mipLevelCount = 1,
        .sampleCount = 1,
        .dimension = rhi::TextureDimension::Tex2D,
        .format = rhi::Format::Depth32Float,
        .usage = rhi::TextureUsage::RenderAttachment | rhi::TextureUsage::TextureBinding,
    });
    if (!shadowTexRes) {
        Shutdown();
        return std::unexpected(shadowTexRes.error());
    }
    shadowTexture_ = std::move(*shadowTexRes);
    core::MemoryTracker::Instance().TrackTextureAlloc(static_cast<size_t>(kShadowMapSize) * kShadowMapSize * 4);

    auto shadowViewRes =
        device_->CreateTextureView(shadowTexture_.Get(), {
                                                             .label = "DirectionalShadowMapView",
                                                             .format = rhi::Format::Depth32Float,
                                                             .dimension = rhi::TextureViewDimension::View2D,
                                                             .baseMipLevel = 0,
                                                             .mipLevelCount = 1,
                                                             .baseArrayLayer = 0,
                                                             .arrayLayerCount = 1,
                                                             .aspect = rhi::TextureAspect::DepthOnly,
                                                         });
    if (!shadowViewRes) {
        Shutdown();
        return std::unexpected(shadowViewRes.error());
    }
    shadowTextureView_ = std::move(*shadowViewRes);

    auto sampRes = device_->CreateSampler({
        .label = "ShadowPcfComparisonSampler",
        .addressModeU = rhi::AddressMode::ClampToEdge,
        .addressModeV = rhi::AddressMode::ClampToEdge,
        .addressModeW = rhi::AddressMode::ClampToEdge,
        .magFilter = rhi::FilterMode::Linear,
        .minFilter = rhi::FilterMode::Linear,
        .mipmapFilter = rhi::FilterMode::Nearest,
        .compare = rhi::CompareOp::LessEqual,
    });
    if (!sampRes) {
        Shutdown();
        return std::unexpected(sampRes.error());
    }
    shadowSampler_ = std::move(*sampRes);

    const std::array<rhi::BindGroupLayoutHandle, 3> layouts{perDrawBgl, materialBgl, skinBgl};
    auto plRes = device_->CreatePipelineLayout({
        .label = "Shadow_PipelineLayout",
        .bindGroupLayouts = layouts,
    });
    if (!plRes) {
        Shutdown();
        return std::unexpected(plRes.error());
    }
    pipelineLayout_ = std::move(*plRes);

    if (auto res{instanceBuffer_.Initialize(device_, 256, "Shadow_InstanceBuffer")}; !res) {
        Shutdown();
        return res;
    }

    if (auto res{CreatePipeline(false)}; !res) {
        Shutdown();
        return res;
    }

    perDrawRing_.Initialize(device_, perDrawBgl, "Shadow_PerDrawRing");

    // Initialize depth texture to 1.0 (unshadowed) so sampling is well-defined before first render.
    rhi::CommandEncoder initEnc{"ShadowInitClear"};
    Clear(initEnc);
    device_->Submit(initEnc);

    BGL_LOG_INFO("ShadowPass initialized successfully (2048x2048 Depth32F PCF Pre-Pass, Dynamic PerDraw Ring)");
    return {};
}

glm::mat4 ShadowPass::ComputeDirectionalLightMatrix(const core::AABB& sceneBounds, const glm::vec3& lightDir) noexcept {
    const float dirLen{glm::length(lightDir)};
    const glm::vec3 d{(dirLen > 1e-4f) ? (lightDir / dirLen) : glm::normalize(glm::vec3{0.35f, 1.0f, 0.25f})};
    glm::vec3 up{0.0f, 1.0f, 0.0f};
    if (std::abs(glm::dot(d, up)) > 0.99f) {
        up = glm::vec3{0.0f, 0.0f, 1.0f};
    }

    const bool validBounds{sceneBounds.IsValid()};
    if (!validBounds) {
        const glm::vec3 center{0.0f};
        constexpr float kDefaultRadius{20.0f};
        const glm::vec3 eye{center + d * (kDefaultRadius * 1.5f)};
        const glm::mat4 lightView{glm::lookAtRH(eye, center, up)};
        const glm::mat4 lightProj{glm::orthoRH_ZO(-kDefaultRadius, kDefaultRadius, -kDefaultRadius, kDefaultRadius,
                                                  0.1f, kDefaultRadius * 3.5f)};
        return lightProj * lightView;
    }

    const glm::vec3 center{sceneBounds.Center()};
    const float radius{std::max(glm::length(sceneBounds.Extents()), 5.0f)};
    const glm::vec3 eye{center + d * radius * 1.5f};
    const glm::mat4 lightView{glm::lookAtRH(eye, center, up)};

    glm::vec3 minLight{1e30f};
    glm::vec3 maxLight{-1e30f};
    const std::array<glm::vec3, 8> corners{{sceneBounds.minBound,
                                            {sceneBounds.maxBound.x, sceneBounds.minBound.y, sceneBounds.minBound.z},
                                            {sceneBounds.minBound.x, sceneBounds.maxBound.y, sceneBounds.minBound.z},
                                            {sceneBounds.maxBound.x, sceneBounds.maxBound.y, sceneBounds.minBound.z},
                                            {sceneBounds.minBound.x, sceneBounds.minBound.y, sceneBounds.maxBound.z},
                                            {sceneBounds.maxBound.x, sceneBounds.minBound.y, sceneBounds.maxBound.z},
                                            {sceneBounds.minBound.x, sceneBounds.maxBound.y, sceneBounds.maxBound.z},
                                            sceneBounds.maxBound}};

    for (const auto& corner : corners) {
        const glm::vec4 lightSpace{lightView * glm::vec4{corner, 1.0f}};
        minLight = glm::min(minLight, glm::vec3{lightSpace});
        maxLight = glm::max(maxLight, glm::vec3{lightSpace});
    }

    const float margin{radius * 0.15f};
    const glm::mat4 lightProj{glm::orthoRH_ZO(minLight.x - margin, maxLight.x + margin, minLight.y - margin,
                                              maxLight.y + margin, std::max(-maxLight.z - margin, 0.1f),
                                              -minLight.z + margin * 2.0f)};

    return lightProj * lightView;
}

void ShadowPass::Clear(rhi::CommandEncoder& encoder) {
    if (!shadowTextureView_ || cleared_) {
        return;
    }

    auto clearPass{encoder.BeginRenderPass({
        .label = "DirectionalShadowClearPass",
        .depthAttachment =
            rhi::RenderPassDepthAttachment{
                .view = shadowTextureView_.Get(),
                .depthLoadOp = rhi::LoadOp::Clear,
                .depthStoreOp = rhi::StoreOp::Store,
                .depthClearValue = 1.0f,
            },
    })};
    clearPass.End();

    cleared_ = true;
    dirty_ = true;
}

void ShadowPass::Render(rhi::CommandEncoder& encoder, scene::Scene& scene, const glm::vec3& lightDir,
                        const scene::Quadtree* spatialIndex, uint64_t skinFrameId) {
    if (!device_ || !device_->IsValid() || !shadowPipeline_ || !shadowTextureView_) {
        return;
    }

    const float dirLen{glm::length(lightDir)};
    const glm::vec3 safeDir{(dirLen > 1e-4f) ? (lightDir / dirLen) : glm::normalize(glm::vec3{0.35f, 1.0f, 0.25f})};
    lightViewProj_ = ComputeDirectionalLightMatrix(scene.sceneAABB, safeDir);

    if (!dirty_ && (!scene.animationPlaying || scene.activeAnimationIndex < 0) && lastScene_ == &scene &&
        lastTransformVersion_ == scene.transformVersion_ && glm::distance(lastLightDir_, safeDir) < 1e-4f) {
        return;
    }

    drawItemsScratch_.clear();
    perDrawScratch_.clear();
    instanceTransformsScratch_.clear();
    bool hasInstanced{false};

    const core::Frustum lightFrustum{core::Frustum::FromViewProjection(lightViewProj_)};
    const bool isAnimating{scene.animationPlaying && scene.activeAnimationIndex >= 0};

    auto pushPrimitiveDraw = [&](scene::SceneNode& node, scene::MeshPrimitive& prim, const glm::mat4& worldMat) {
        if (!prim.gpuVertexBuffer || !prim.gpuBindGroup) {
            return;
        }
        uint32_t instStart{0};
        uint32_t instCount{1};
        if (!node.instanceTransforms.empty()) {
            if (!hasInstanced) {
                nodeInstanceStartScratch_.clear();
                hasInstanced = true;
            }
            const auto [it, inserted] = nodeInstanceStartScratch_.try_emplace(
                &node, static_cast<uint32_t>(1u + instanceTransformsScratch_.size()));
            if (inserted) {
                instanceTransformsScratch_.insert(instanceTransformsScratch_.end(), node.instanceTransforms.begin(),
                                                  node.instanceTransforms.end());
            }
            instStart = it->second;
            instCount = static_cast<uint32_t>(node.instanceTransforms.size());
        }

        PreparedDrawBindings prepared{};
        PopulatePerDrawMorphAndSkin(device_, prim, &node, worldMat, lightViewProj_, lightViewProj_, 0u, 0.0f,
                                    scene.skins, scene.allNodes, skinFrameId, dummySkinBindGroup_, prepared);
        const uint32_t dynOffset{static_cast<uint32_t>(perDrawScratch_.size() * sizeof(PerDrawUniforms))};
        perDrawScratch_.push_back(prepared.uniforms);
        drawItemsScratch_.push_back(ShadowDrawItem{
            .prim = &prim,
            .skinBindGroup = prepared.skinBindGroup,
            .dynamicOffset = dynOffset,
            .instanceStart = instStart,
            .instanceCount = instCount,
        });
    };

    if (spatialIndex && spatialIndex->GetNodeCount() > 0 && !isAnimating) {
        const glm::vec3 lightEye{scene.sceneAABB.Center() +
                                 safeDir * std::max(glm::length(scene.sceneAABB.Extents()), 5.0f) * 1.5f};
        spatialIndex->QueryVisible(lightFrustum, lightEye, visibleItemsScratch_, 1.0f);
        drawItemsScratch_.reserve(visibleItemsScratch_.size());
        perDrawScratch_.reserve(visibleItemsScratch_.size());

        for (const auto& vis : visibleItemsScratch_) {
            if (!vis.node) {
                continue;
            }
            auto prims{vis.node->GetPrimitives()};
            if (vis.primitiveIndex >= prims.size()) {
                continue;
            }
            pushPrimitiveDraw(*vis.node, prims[vis.primitiveIndex], vis.node->worldTransform);
        }
    } else {
        std::unordered_set<const scene::SceneNode*> visitedNodes{};
        constexpr size_t kMaxTraversalDepth{256u};
        auto collectNodeShadow = [&](auto& self, scene::SceneNode& node, const glm::mat4& parentMat,
                                     size_t depth) -> void {
            if (depth >= kMaxTraversalDepth || !visitedNodes.insert(&node).second) {
                return;
            }
            const glm::mat4 worldMat{parentMat * node.localTransform};
            for (auto& prim : node.GetPrimitives()) {
                const core::AABB worldBox =
                    !node.instanceTransforms.empty() ? node.worldAABB : prim.boundingBox.Transformed(worldMat);
                if (worldBox.IsValid() && !lightFrustum.IntersectsAABB(worldBox)) {
                    continue;
                }
                pushPrimitiveDraw(node, prim, worldMat);
            }
            for (const auto& child : node.children) {
                if (child) {
                    self(self, *child, worldMat, depth + 1u);
                }
            }
        };

        for (const auto& root : scene.rootNodes) {
            if (root) {
                collectNodeShadow(collectNodeShadow, *root, glm::mat4{1.0f}, 0u);
            }
        }
    }

    rhi::BindGroupHandle perDrawBg{};
    if (!perDrawScratch_.empty()) {
        perDrawBg = perDrawRing_.Upload(perDrawScratch_);
        instanceBuffer_.Upload(instanceTransformsScratch_);
        if (!perDrawBg || !instanceBuffer_.GetBuffer()) {
            drawItemsScratch_.clear();
        }
    }

    auto pass{encoder.BeginRenderPass({
        .label = "DirectionalShadowDepthPass",
        .depthAttachment =
            rhi::RenderPassDepthAttachment{
                .view = shadowTextureView_.Get(),
                .depthLoadOp = rhi::LoadOp::Clear,
                .depthStoreOp = rhi::StoreOp::Store,
                .depthClearValue = 1.0f,
            },
    })};
    if (!pass) {
        return;
    }

    const rhi::BufferHandle instBuf{instanceBuffer_.GetBuffer()};
    if (!drawItemsScratch_.empty() && perDrawBg && instBuf) {
        pass.SetPipeline(shadowPipeline_.Get());

        rhi::BindGroupHandle boundMatBg{};
        rhi::BindGroupHandle boundSkinBg{};
        rhi::BufferHandle boundVb{};
        rhi::BufferHandle boundIb{};
        uint32_t boundInstStart{std::numeric_limits<uint32_t>::max()};
        uint32_t boundInstCount{0};

        for (const auto& draw : drawItemsScratch_) {
            const scene::MeshPrimitive* prim{draw.prim};
            pass.SetBindGroup(0, perDrawBg, std::span<const uint32_t, 1>{&draw.dynamicOffset, 1});
            if (prim->gpuBindGroup.Get() != boundMatBg) {
                pass.SetBindGroup(1, prim->gpuBindGroup.Get());
                boundMatBg = prim->gpuBindGroup.Get();
            }
            if (draw.skinBindGroup != boundSkinBg) {
                pass.SetBindGroup(2, draw.skinBindGroup);
                boundSkinBg = draw.skinBindGroup;
            }
            if (prim->gpuVertexBuffer.Get() != boundVb) {
                pass.SetVertexBuffer(0, prim->gpuVertexBuffer.Get(), 0, prim->gpuVertexBufferSize);
                boundVb = prim->gpuVertexBuffer.Get();
            }
            if (draw.instanceStart != boundInstStart || draw.instanceCount != boundInstCount) {
                pass.SetVertexBuffer(1, instBuf, DynamicInstanceBuffer::GetByteOffset(draw.instanceStart),
                                     DynamicInstanceBuffer::GetSliceSize(draw.instanceCount));
                boundInstStart = draw.instanceStart;
                boundInstCount = draw.instanceCount;
            }

            if (prim->gpuIndexBuffer && !prim->indices.empty()) {
                const auto slice{prim->GetLodSlice(1u)};
                if (prim->gpuIndexBuffer.Get() != boundIb) {
                    pass.SetIndexBuffer(prim->gpuIndexBuffer.Get(), prim->indexFormat, 0, prim->gpuIndexBufferSize);
                    boundIb = prim->gpuIndexBuffer.Get();
                }
                pass.DrawIndexed(slice.indexCount, draw.instanceCount, slice.firstIndex, 0, 0);
            } else if (!prim->vertices.empty()) {
                pass.Draw(static_cast<uint32_t>(prim->vertices.size()), draw.instanceCount, 0, 0);
            }
        }
    }

    pass.End();

    dirty_ = false;
    cleared_ = false;
    lastScene_ = &scene;
    lastTransformVersion_ = scene.transformVersion_;
    lastLightDir_ = safeDir;
}

core::Result<void> ShadowPass::CreatePipeline(bool validateScope) {
    auto shaderModuleRes =
        ShaderManager::Instance().LoadAndCompile(device_, "shadow.wgsl", "Shadow_ShaderModule", validateScope);
    if (!shaderModuleRes) {
        return std::unexpected(shaderModuleRes.error());
    }

    VertexAndInstanceLayoutStorage layoutStorage;
    FillVertexAndInstanceLayouts(layoutStorage);

    const rhi::DepthStencilState depthStencil{
        .format = rhi::Format::Depth32Float,
        .depthWriteEnabled = true,
        .depthCompare = rhi::CompareOp::LessEqual,
        .depthBias = 2,
        .depthBiasSlopeScale = 2.0f,
        .depthBiasClamp = 0.0f,
    };

    auto nextPipeline = device_->CreateRenderPipeline({
        .label = "Shadow_RenderPipeline",
        .layout = pipelineLayout_.Get(),
        .vertexShader = shaderModuleRes->Get(),
        .vertexEntry = "vs_shadow",
        .vertexBuffers = layoutStorage.layouts,
        .fragmentShader = shaderModuleRes->Get(),
        .fragmentEntry = "fs_shadow",
        .colorTargets = {},
        .depthStencil = depthStencil,
        .topology = rhi::Topology::TriangleList,
        .cullMode = rhi::CullMode::None,
        .sampleCount = 1,
    });
    if (!nextPipeline) {
        return std::unexpected(nextPipeline.error());
    }

    shadowPipeline_ = std::move(*nextPipeline);
    return {};
}

core::Result<void> ShadowPass::ReloadShader() {
    if (!device_ || !device_->IsValid() || !pipelineLayout_) {
        return std::unexpected("Cannot reload ShadowPass shader before initialization");
    }
    return CreatePipeline(true);
}

} // namespace bgl::gpu
