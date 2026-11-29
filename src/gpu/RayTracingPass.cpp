/**
 * @file RayTracingPass.cpp
 * @brief Execution of Desktop G-Buffer, RT Shadows, RTAO, RT Reflections, Denoisers, and Path Tracer via `bgl::rhi`.
 */
#include "gpu/RayTracingPass.hpp"
#include "core/Log.hpp"
#include "gpu/PipelineHelpers.hpp"
#include "scene/Scene.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_set>

namespace bgl::gpu {

namespace {

[[nodiscard]] bool MatricesClose(const glm::mat4& a, const glm::mat4& b, float eps = 1e-5f) noexcept {
    for (int c{0}; c < 4; ++c) {
        for (int r{0}; r < 4; ++r) {
            if (std::abs(a[c][r] - b[c][r]) > eps) {
                return false;
            }
        }
    }
    return true;
}

} // namespace

RayTracingPass::~RayTracingPass() {
    Shutdown();
}

void RayTracingPass::SetConfig(const RtConfig& cfg) noexcept {
    if (cfg.halfRes != config_.halfRes || cfg.enabled != config_.enabled || cfg.shadows != config_.shadows ||
        cfg.ambientOcclusion != config_.ambientOcclusion || cfg.reflections != config_.reflections) {
        frameIndex_ = 0;
    }
    if (cfg.pathTracing != config_.pathTracing || cfg.pathBounces != config_.pathBounces) {
        pathSampleIndex_ = 0;
    }
    config_ = cfg;
}

void RayTracingPass::SetEnvironmentCubemap(rhi::TextureViewHandle envCubemapView, uint32_t envMipCount) noexcept {
    const bool changed = (envCubemapView != envCubemapView_);
    envCubemapView_ = envCubemapView;
    envMipCount_ = std::max(1u, envMipCount);
    if (changed && initialized_) {
        RebuildPassBindGroups();
    }
}

void RayTracingPass::PopulateUniformTemplate(RtPassUniforms& out, const scene::Scene* scene, const glm::mat4& viewProj,
                                             const glm::vec3& cameraPos, const glm::vec3& sunDir, float solarElev,
                                             float envRotation, uint32_t fullW, uint32_t fullH) const noexcept {
    out = RtPassUniforms{};
    out.viewProj = viewProj;
    const float detVp{glm::determinant(viewProj)};
    out.invViewProj = (std::isfinite(detVp) && std::abs(detVp) > 1e-12f) ? glm::inverse(viewProj) : glm::mat4{1.0f};
    out.prevViewProj = (frameIndex_ > 1u) ? prevViewProj_ : viewProj;
    out.cameraPos = glm::vec4{cameraPos, static_cast<float>(frameIndex_)};
    const glm::vec3 safeSun =
        (glm::length(sunDir) > 1e-5f) ? glm::normalize(sunDir) : glm::normalize(glm::vec3{0.35f, 1.0f, 0.25f});
    out.sunDir = glm::vec4{safeSun, std::clamp(config_.shadowSoftness, 0.0f, 0.15f)};
    out.params0 = glm::vec4{static_cast<float>(fullW), static_cast<float>(fullH), static_cast<float>(traceWidth_),
                            static_cast<float>(traceHeight_)};
    out.params1 = glm::vec4{std::clamp(config_.aoRadius, 0.05f, 5.0f), 1.0f,
                            std::clamp(config_.reflectionIntensity, 0.0f, 2.0f), envRotation};
    out.params2 = glm::vec4{static_cast<float>(std::clamp(config_.pathBounces, 1u, 6u)),
                            static_cast<float>(pathSampleIndex_), config_.halfRes ? 1.0f : 0.0f, 1.0f};
    out.params3 = glm::vec4{0.0f, solarElev, static_cast<float>(envMipCount_), 1.0f};

    if (scene) {
        uint32_t pCount{0u};
        bool hasExplicitDir{false};
        std::unordered_set<const scene::SceneNode*> visitedNodes;
        constexpr uint32_t kMaxTraversalDepth{256u};
        auto collect = [&](auto& self, const std::shared_ptr<scene::SceneNode>& node, const glm::mat4& parentMat,
                           uint32_t depth) -> void {
            if (!node || pCount >= 4u || depth >= kMaxTraversalDepth || !visitedNodes.insert(node.get()).second) {
                return;
            }
            const glm::mat4 worldMat{parentMat * node->localTransform};
            if (node->lightIndex >= 0 && static_cast<size_t>(node->lightIndex) < scene->lights.size()) {
                const auto& l{scene->lights[static_cast<size_t>(node->lightIndex)]};
                const glm::vec3 worldPos{glm::vec3{worldMat[3]}};
                const glm::vec3 rawDir{glm::vec3{worldMat * glm::vec4{0.0f, 0.0f, -1.0f, 0.0f}}};
                const glm::vec3 dirToTarget =
                    (glm::length(rawDir) > 1e-5f) ? glm::normalize(rawDir) : glm::vec3{0.0f, -1.0f, 0.0f};
                if (l.type == scene::LightType::Directional) {
                    out.lightsPos[pCount] = glm::vec4{-dirToTarget, 0.0f};
                    hasExplicitDir = true;
                } else {
                    out.lightsPos[pCount] = glm::vec4{worldPos, (l.type == scene::LightType::Point) ? 1.0f : 2.0f};
                }
                out.lightsCol[pCount] = glm::vec4{l.color * l.intensity, l.range};
                ++pCount;
            }
            for (const auto& c : node->children) {
                self(self, c, worldMat, depth + 1u);
            }
        };
        for (const auto& r : scene->rootNodes) {
            collect(collect, r, glm::mat4{1.0f}, 0u);
        }
        if (pCount == 0u && !scene->lights.empty()) {
            for (const auto& l : scene->lights) {
                if (pCount >= 4u) {
                    break;
                }
                if (l.type == scene::LightType::Directional) {
                    out.lightsPos[pCount] = glm::vec4{safeSun, 0.0f};
                    hasExplicitDir = true;
                } else {
                    out.lightsPos[pCount] =
                        glm::vec4{0.0f, 2.0f, 0.0f, (l.type == scene::LightType::Point) ? 1.0f : 2.0f};
                }
                out.lightsCol[pCount] = glm::vec4{l.color * l.intensity, l.range};
                ++pCount;
            }
        }
        out.params3.x = static_cast<float>(pCount);
        out.params2.w = hasExplicitDir ? 0.0f : 1.0f;
    }
}

void RayTracingPass::WriteUniformSlot(uint32_t slotIdx, const RtPassUniforms& u) noexcept {
    if (slotIdx < kMaxUniformSlots) {
        std::memcpy(uniformStaging_.data() + static_cast<size_t>(slotIdx) * kUniformSlotStride, &u, sizeof(u));
    }
}

void RayTracingPass::WriteAtrousUniformBlock(uint32_t baseSlot, RtPassUniforms& u) noexcept {
    constexpr std::array<float, 4> kAtrousStrides{1.0f, 1.0f, 2.0f, 4.0f};
    for (uint32_t i{0}; i < kAtrousStrides.size(); ++i) {
        u.params3.w = kAtrousStrides[i];
        WriteUniformSlot(baseSlot + i, u);
    }
}

void RayTracingPass::DispatchComputePass(rhi::CommandEncoder& encoder, rhi::ComputePipelineHandle pipe,
                                         rhi::BindGroupHandle bg0, rhi::BindGroupHandle bg1, rhi::BindGroupHandle bg2,
                                         uint32_t slotIdx, uint32_t wgX, uint32_t wgY, std::string_view label,
                                         uint32_t startTsIdx, uint32_t endTsIdx) noexcept {
    if (!pipe || !bg0) {
        return;
    }
    rhi::ComputePassDesc cpDesc{.label = label};
    const bool writeStart = (startTsIdx != kNoTimestampIndex);
    const bool writeEnd = (endTsIdx != kNoTimestampIndex);
    if (supportsTimestampQueries_ && timestampQuerySet_ && (writeStart || writeEnd)) {
        cpDesc.timestampWrites = rhi::PassTimestampWrites{
            .querySet = timestampQuerySet_.Get(),
            .beginningOfPassWriteIndex = writeStart ? startTsIdx : rhi::kQueryIndexUndefined,
            .endOfPassWriteIndex = writeEnd ? endTsIdx : rhi::kQueryIndexUndefined,
        };
        timestampDataWritten_ = true;
    }
    auto cpass{encoder.BeginComputePass(cpDesc)};
    if (cpass) {
        const uint32_t dynOff{slotIdx * kUniformSlotStride};
        cpass.SetPipeline(pipe);
        cpass.SetBindGroup(0, bg0, std::span<const uint32_t, 1>{&dynOff, 1});
        if (bg1) {
            cpass.SetBindGroup(1, bg1);
            if (bg2) {
                cpass.SetBindGroup(2, bg2);
            }
        }
        cpass.Dispatch(wgX, wgY, 1u);
        cpass.End();
    }
}

void RayTracingPass::ExecuteDenoise8Chain(rhi::CommandEncoder& encoder, rhi::ComputePipelineHandle tracePipe,
                                          rhi::BindGroupHandle traceBg, rhi::BindGroupHandle rtSceneBg,
                                          const DenoiseBindGroupSet& denoiseSet, uint32_t baseSlot, uint32_t traceWgX,
                                          uint32_t traceWgY, uint32_t fullWgX, uint32_t fullWgY,
                                          const DenoisePassLabels& labels, bool writeStartTs,
                                          bool writeEndTs) noexcept {
    DispatchComputePass(encoder, tracePipe, traceBg, rtSceneBg, nullptr, baseSlot + 0u, traceWgX, traceWgY,
                        labels.trace, writeStartTs ? 0u : kNoTimestampIndex);
    DispatchComputePass(encoder, temporal8Pipeline_.Get(), denoiseSet.temporal[currHistIdx_].Get(), nullptr, nullptr,
                        baseSlot + 0u, traceWgX, traceWgY, labels.temporal);
    DispatchComputePass(encoder, atrous8Pipeline_.Get(), denoiseSet.atrousStep1[currHistIdx_].Get(), nullptr, nullptr,
                        baseSlot + 1u, traceWgX, traceWgY, labels.atrous1);
    DispatchComputePass(encoder, atrous8Pipeline_.Get(), denoiseSet.atrousStep2.Get(), nullptr, nullptr, baseSlot + 2u,
                        traceWgX, traceWgY, labels.atrous2);
    DispatchComputePass(encoder, atrous8Pipeline_.Get(), denoiseSet.atrousStep3.Get(), nullptr, nullptr, baseSlot + 3u,
                        traceWgX, traceWgY, labels.atrous3);
    DispatchComputePass(encoder, upsample8Pipeline_.Get(), denoiseSet.upsample.Get(), nullptr, nullptr, baseSlot + 3u,
                        fullWgX, fullWgY, labels.upsample, kNoTimestampIndex, writeEndTs ? 1u : kNoTimestampIndex);
}

void RayTracingPass::ResolveTimestampQueries(rhi::CommandEncoder& encoder) noexcept {
    const bool inFlight{timestampMapState_ && timestampMapState_->inFlight.load(std::memory_order_acquire)};
    if (supportsTimestampQueries_ && timestampQuerySet_ && timestampResolveBuf_ && timestampReadbackBuf_ &&
        timestampDataWritten_ && !inFlight) {
        encoder.ResolveQuerySet(timestampQuerySet_.Get(), 0u, 4u, timestampResolveBuf_.Get(), 0u);
        encoder.CopyBufferToBuffer(timestampResolveBuf_.Get(), 0u, timestampReadbackBuf_.Get(), 0u,
                                   4u * sizeof(uint64_t));
        timestampDataWritten_ = false;
        timestampCopyQueued_ = true;
    }
}

void RayTracingPass::RenderGBufferPass(rhi::CommandEncoder& encoder, scene::Scene& scene,
                                       rhi::BindGroupHandle sceneGlobalsBindGroup,
                                       std::span<const std::pair<const scene::SceneNode*, size_t>> opaqueItems,
                                       const glm::mat4& viewProj, const glm::mat4& lightViewProj,
                                       uint32_t baseDrawFlags, uint64_t skinFrameId) {
    if (!device_ || !device_->IsValid() || !gbufferNormalRoughnessView_ || !gbufferAlbedoMetallicView_ ||
        !gbufferDepthView_ || !gbufferPipeline_ || !gbufferBackCulledPipeline_) {
        return;
    }
    gbufferDrawsScratch_.clear();
    gbufferPerDrawScratch_.clear();
    gbufferInstanceTransformsScratch_.clear();
    gbufferDrawsScratch_.reserve(opaqueItems.size());
    gbufferPerDrawScratch_.reserve(opaqueItems.size());

    for (const auto& [node, primIdx] : opaqueItems) {
        if (!node) {
            continue;
        }
        auto prims{const_cast<scene::SceneNode*>(node)->GetPrimitives()};
        if (primIdx >= prims.size()) {
            continue;
        }
        scene::MeshPrimitive& prim{prims[primIdx]};
        if (!prim.gpuVertexBuffer || !prim.gpuBindGroup) {
            continue;
        }

        PreparedDrawBindings prepared{};
        PopulatePerDrawMorphAndSkin(device_, prim, node, node->worldTransform, viewProj, lightViewProj, baseDrawFlags,
                                    0.0f, scene.skins, scene.allNodes, skinFrameId, dummySkinBindGroup_, prepared);

        uint32_t instStart{0u};
        uint32_t instCount{1u};
        if (!node->instanceTransforms.empty()) {
            instStart = static_cast<uint32_t>(1u + gbufferInstanceTransformsScratch_.size());
            instCount = static_cast<uint32_t>(node->instanceTransforms.size());
            gbufferInstanceTransformsScratch_.insert(gbufferInstanceTransformsScratch_.end(),
                                                     node->instanceTransforms.begin(), node->instanceTransforms.end());
        }

        const bool doubleSided =
            (prim.materialIndex >= 0 && static_cast<size_t>(prim.materialIndex) < scene.materials.size())
                ? scene.materials[static_cast<size_t>(prim.materialIndex)].doubleSided
                : false;

        const uint32_t dynOff{static_cast<uint32_t>(gbufferPerDrawScratch_.size() * sizeof(PerDrawUniforms))};
        gbufferPerDrawScratch_.push_back(prepared.uniforms);
        gbufferDrawsScratch_.push_back(GbufDraw{
            .prim = &prim,
            .skinBg = prepared.skinBindGroup,
            .pipe = doubleSided ? gbufferPipeline_.Get() : gbufferBackCulledPipeline_.Get(),
            .dynOffset = dynOff,
            .instanceStart = instStart,
            .instanceCount = instCount,
        });
    }

    gbufferInstanceBuffer_.Upload(gbufferInstanceTransformsScratch_);
    const rhi::BindGroupHandle perDrawBg{gbufferPerDrawRing_.Upload(gbufferPerDrawScratch_)};

    const std::array<rhi::RenderPassColorAttachment, 2> colorAtts{{
        {
            .view = gbufferNormalRoughnessView_.Get(),
            .loadOp = rhi::LoadOp::Clear,
            .storeOp = rhi::StoreOp::Store,
            .clearValue = {0.0, 1.0, 0.0, 1.0},
        },
        {
            .view = gbufferAlbedoMetallicView_.Get(),
            .loadOp = rhi::LoadOp::Clear,
            .storeOp = rhi::StoreOp::Store,
            .clearValue = {0.0, 0.0, 0.0, 0.0},
        },
    }};

    auto pass{encoder.BeginRenderPass({
        .label = "RT_GBufferPass",
        .colorAttachments = colorAtts,
        .depthAttachment =
            rhi::RenderPassDepthAttachment{
                .view = gbufferDepthView_.Get(),
                .depthLoadOp = rhi::LoadOp::Clear,
                .depthStoreOp = rhi::StoreOp::Store,
                .depthClearValue = 1.0f,
                .depthReadOnly = false,
            },
    })};
    if (pass) {
        if (perDrawBg && sceneGlobalsBindGroup && gbufferInstanceBuffer_.GetBuffer()) {
            for (const auto& dc : gbufferDrawsScratch_) {
                if (!dc.pipe) {
                    continue;
                }
                const auto lod0{dc.prim->GetLodSlice(0)};
                pass.SetPipeline(dc.pipe);
                pass.SetBindGroup(0, sceneGlobalsBindGroup);
                pass.SetBindGroup(1, perDrawBg, std::span<const uint32_t, 1>{&dc.dynOffset, 1});
                pass.SetBindGroup(2, dc.prim->gpuBindGroup.Get());
                pass.SetBindGroup(3, dc.skinBg);
                pass.SetVertexBuffer(0, dc.prim->gpuVertexBuffer.Get(), 0, dc.prim->gpuVertexBufferSize);
                pass.SetVertexBuffer(1, gbufferInstanceBuffer_.GetBuffer(),
                                     DynamicInstanceBuffer::GetByteOffset(dc.instanceStart),
                                     DynamicInstanceBuffer::GetSliceSize(dc.instanceCount));
                if (dc.prim->gpuIndexBuffer && lod0.indexCount > 0) {
                    pass.SetIndexBuffer(dc.prim->gpuIndexBuffer.Get(), dc.prim->indexFormat, 0,
                                        dc.prim->gpuIndexBufferSize);
                    pass.DrawIndexed(lod0.indexCount, dc.instanceCount, lod0.firstIndex, 0, 0);
                } else if (!dc.prim->vertices.empty()) {
                    pass.Draw(static_cast<uint32_t>(dc.prim->vertices.size()), dc.instanceCount, 0, 0);
                }
            }
        }
        pass.End();
    }
}

void RayTracingPass::RenderFullscreenComposite(rhi::CommandEncoder& encoder, rhi::RenderPipelineHandle pipeline,
                                               rhi::BindGroupHandle bindGroup, rhi::TextureViewHandle targetView,
                                               uint32_t srcW, uint32_t srcH, bool clearTarget,
                                               std::string_view label) noexcept {
    if (!device_ || !device_->IsValid() || !pipeline || !bindGroup || !targetView) {
        return;
    }
    const RtCompositeUniforms compU{
        .params = glm::vec4{static_cast<float>(fullWidth_), static_cast<float>(fullHeight_), static_cast<float>(srcW),
                            static_cast<float>(srcH)},
    };
    device_->WriteBufferValue(compositeUniformBuffer_.Get(), compU, 0);

    const std::array<rhi::RenderPassColorAttachment, 1> colorAtts{{
        {
            .view = targetView,
            .loadOp = clearTarget ? rhi::LoadOp::Clear : rhi::LoadOp::Load,
            .storeOp = rhi::StoreOp::Store,
            .clearValue = {0.0, 0.0, 0.0, 1.0},
        },
    }};
    auto pass{encoder.BeginRenderPass({
        .label = label,
        .colorAttachments = colorAtts,
    })};
    if (pass) {
        pass.SetPipeline(pipeline);
        pass.SetBindGroup(0, bindGroup);
        pass.Draw(3u, 1u, 0u, 0u);
        pass.End();
    }
}

void RayTracingPass::ExecutePrePass(rhi::CommandEncoder& encoder, const RayTracingScene& rtScene, scene::Scene& scene,
                                    rhi::BindGroupHandle sceneGlobalsBindGroup,
                                    std::span<const std::pair<const scene::SceneNode*, size_t>> opaqueItems,
                                    const glm::mat4& viewProj, const glm::mat4& lightViewProj,
                                    const glm::vec3& cameraPos, const glm::vec3& sunDir, float solarElev,
                                    float envRotation, uint32_t baseDrawFlags, uint64_t skinFrameId, float aoIntensity,
                                    uint32_t viewportW, uint32_t viewportH) {
    if (!initialized_ || !device_ || !device_->IsValid() || !config_.enabled || config_.pathTracing ||
        !rtScene.IsReady() || (!config_.shadows && !config_.ambientOcclusion && !config_.reflections)) {
        return;
    }

    EnsureResolutionTargets(viewportW, viewportH);
    if (!gbufferDepthView_ || !gbufferNormalRoughnessView_ || !gbufferAlbedoMetallicView_ ||
        !rtScene.GetSceneBindGroup()) {
        return;
    }

    currHistIdx_ = 1u - currHistIdx_;
    ++frameIndex_;

    RenderGBufferPass(encoder, scene, sceneGlobalsBindGroup, opaqueItems, viewProj, lightViewProj, baseDrawFlags,
                      skinFrameId);

    // Stage dynamic uniform slots 0..7 for Shadows & RTAO
    RtPassUniforms baseUbo{};
    PopulateUniformTemplate(baseUbo, &scene, viewProj, cameraPos, sunDir, solarElev, envRotation, fullWidth_,
                            fullHeight_);
    baseUbo.params1.y = aoIntensity;
    WriteAtrousUniformBlock(0u, baseUbo);
    WriteAtrousUniformBlock(4u, baseUbo);
    device_->WriteBufferBytes(passUniformBuffer_.Get(), 0,
                              std::span<const std::byte>{uniformStaging_.data(), 8u * kUniformSlotStride});

    const uint32_t traceWgX{(traceWidth_ + 7u) / 8u};
    const uint32_t traceWgY{(traceHeight_ + 7u) / 8u};
    const uint32_t fullWgX{(fullWidth_ + 7u) / 8u};
    const uint32_t fullWgY{(fullHeight_ + 7u) / 8u};
    const rhi::BindGroupHandle rtSceneBg{rtScene.GetSceneBindGroup()};

    constexpr DenoisePassLabels kShadowLabels{"Pass_RT_Shadow_Trace",   "Pass_RT_Shadow_Temporal",
                                              "Pass_RT_Shadow_Atrous1", "Pass_RT_Shadow_Atrous2",
                                              "Pass_RT_Shadow_Atrous3", "Pass_RT_Shadow_Upsample"};
    constexpr DenoisePassLabels kAoLabels{"Pass_RT_Ao_Trace",   "Pass_RT_Ao_Temporal", "Pass_RT_Ao_Atrous1",
                                          "Pass_RT_Ao_Atrous2", "Pass_RT_Ao_Atrous3",  "Pass_RT_Ao_Upsample"};

    if (config_.shadows) {
        ExecuteDenoise8Chain(encoder, shadowPipeline_.Get(), shadowTraceBg_.Get(), rtSceneBg, shadowBgs_, 0u, traceWgX,
                             traceWgY, fullWgX, fullWgY, kShadowLabels, true, !config_.ambientOcclusion);
    }
    if (config_.ambientOcclusion) {
        ExecuteDenoise8Chain(encoder, aoPipeline_.Get(), aoTraceBg_.Get(), rtSceneBg, aoBgs_, 4u, traceWgX, traceWgY,
                             fullWgX, fullWgY, kAoLabels, !config_.shadows, true);
    }

    timestampHasPrePass_ = (config_.shadows || config_.ambientOcclusion);
    if (!config_.reflections) {
        timestampHasPostPass_ = false;
        ResolveTimestampQueries(encoder);
        prevViewProj_ = viewProj;
    }
}

void RayTracingPass::ExecutePostOpaque(rhi::CommandEncoder& encoder, const RayTracingScene& rtScene,
                                       rhi::TextureViewHandle hdrResolveView, const glm::mat4& viewProj,
                                       const glm::vec3& cameraPos, const glm::vec3& sunDir, float solarElev,
                                       float envRotation, uint32_t viewportW, uint32_t viewportH) {
    if (!initialized_ || !device_ || !device_->IsValid() || !config_.enabled || config_.pathTracing ||
        !hdrResolveView || !rtScene.IsReady()) {
        return;
    }

    if (config_.reflections && gbufferDepthView_ && reflTraceBg_) {
        EnsureResolutionTargets(viewportW, viewportH);

        const rhi::BindGroupHandle rtSceneBg{rtScene.GetSceneBindGroup()};
        const rhi::BindGroupHandle bindlessBg{bindlessActive_ ? rtScene.GetBindlessTexturesBindGroup() : nullptr};
        if (!rtSceneBg || (bindlessActive_ && !bindlessBg)) {
            ResolveTimestampQueries(encoder);
            prevViewProj_ = viewProj;
            return;
        }

        RtPassUniforms reflUbo{};
        PopulateUniformTemplate(reflUbo, nullptr, viewProj, cameraPos, sunDir, solarElev, envRotation, fullWidth_,
                                fullHeight_);
        WriteAtrousUniformBlock(8u, reflUbo);
        device_->WriteBufferBytes(
            passUniformBuffer_.Get(), 8u * kUniformSlotStride,
            std::span<const std::byte>{uniformStaging_.data() + 8u * kUniformSlotStride, 4u * kUniformSlotStride});

        const uint32_t traceWgX{(traceWidth_ + 7u) / 8u};
        const uint32_t traceWgY{(traceHeight_ + 7u) / 8u};

        DispatchComputePass(encoder, reflPipeline_.Get(), reflTraceBg_.Get(), rtSceneBg, bindlessBg, 8u, traceWgX,
                            traceWgY, "Pass_RT_Reflections", 2u);
        DispatchComputePass(encoder, temporal16Pipeline_.Get(), reflBgs_.temporal[currHistIdx_].Get(), nullptr, nullptr,
                            8u, traceWgX, traceWgY, "Pass_RT_ReflTemporal");
        DispatchComputePass(encoder, atrous16Pipeline_.Get(), reflBgs_.atrousStep1[currHistIdx_].Get(), nullptr,
                            nullptr, 9u, traceWgX, traceWgY, "Pass_RT_ReflAtrous1");
        DispatchComputePass(encoder, atrous16Pipeline_.Get(), reflBgs_.atrousStep2.Get(), nullptr, nullptr, 10u,
                            traceWgX, traceWgY, "Pass_RT_ReflAtrous2");
        DispatchComputePass(encoder, atrous16Pipeline_.Get(), reflBgs_.atrousStep3.Get(), nullptr, nullptr, 11u,
                            traceWgX, traceWgY, "Pass_RT_ReflAtrous3", kNoTimestampIndex, 3u);
        timestampHasPostPass_ = true;

        RenderFullscreenComposite(encoder, compositeReflPipeline_.Get(), compositeReflBg_.Get(), hdrResolveView,
                                  traceWidth_, traceHeight_, false, "Pass_RT_CompositeReflections");
    }

    ResolveTimestampQueries(encoder);
    prevViewProj_ = viewProj;
}

void RayTracingPass::ExecutePathTrace(rhi::CommandEncoder& encoder, const RayTracingScene& rtScene,
                                      const scene::Scene& scene, rhi::TextureViewHandle hdrResolveView,
                                      const glm::mat4& viewProj, const glm::vec3& cameraPos, const glm::vec3& sunDir,
                                      float solarElev, float envRotation, uint32_t viewportW, uint32_t viewportH) {
    if (!initialized_ || !device_ || !device_->IsValid() || !config_.enabled || !config_.pathTracing ||
        !hdrResolveView || !rtScene.IsReady() || !pathTracePipeline_ || !pathTraceBg_) {
        return;
    }

    EnsureResolutionTargets(viewportW, viewportH);

    const rhi::BindGroupHandle rtSceneBg{rtScene.GetSceneBindGroup()};
    const rhi::BindGroupHandle bindlessBg{bindlessActive_ ? rtScene.GetBindlessTexturesBindGroup() : nullptr};
    if (!rtSceneBg || (bindlessActive_ && !bindlessBg)) {
        return;
    }

    const bool dirty = (&scene != lastPathScene_) || (scene.transformVersion_ != lastPathTransformVer_) ||
                       !MatricesClose(viewProj, lastPathViewProj_) || (glm::length(sunDir - lastPathSunDir_) > 1e-4f) ||
                       (std::abs(envRotation - lastPathEnvRot_) > 1e-4f) || (config_.pathBounces != lastPathBounces_);
    if (dirty) {
        pathSampleIndex_ = 0;
        lastPathScene_ = &scene;
        lastPathTransformVer_ = scene.transformVersion_;
        lastPathViewProj_ = viewProj;
        lastPathSunDir_ = sunDir;
        lastPathEnvRot_ = envRotation;
        lastPathBounces_ = config_.pathBounces;
    }

    RtPassUniforms ptUbo{};
    PopulateUniformTemplate(ptUbo, &scene, viewProj, cameraPos, sunDir, solarElev, envRotation, fullWidth_,
                            fullHeight_);
    WriteUniformSlot(12u, ptUbo);
    device_->WriteBufferBytes(
        passUniformBuffer_.Get(), 12u * kUniformSlotStride,
        std::span<const std::byte>{uniformStaging_.data() + 12u * kUniformSlotStride, kUniformSlotStride});

    const uint32_t fullWgX{(fullWidth_ + 7u) / 8u};
    const uint32_t fullWgY{(fullHeight_ + 7u) / 8u};

    timestampHasPrePass_ = false;
    timestampHasPostPass_ = true;
    DispatchComputePass(encoder, pathTracePipeline_.Get(), pathTraceBg_.Get(), rtSceneBg, bindlessBg, 12u, fullWgX,
                        fullWgY, "Pass_RT_PathTrace", 2u, 3u);

    if (pathSampleIndex_ < 4096u) {
        ++pathSampleIndex_;
    }

    RenderFullscreenComposite(encoder, pathTracePresentPipeline_.Get(), pathPresentBg_.Get(), hdrResolveView,
                              fullWidth_, fullHeight_, true, "Pass_RT_PathTracePresent");

    ResolveTimestampQueries(encoder);
    prevViewProj_ = viewProj;
}

void RayTracingPass::PollGpuTimestamps() noexcept {
    if (!supportsTimestampQueries_ || !timestampReadbackBuf_ || !device_ || !device_->IsValid()) {
        return;
    }
    if (!timestampMapState_) {
        timestampMapState_ = std::make_shared<TimestampMapState>();
    }
    if (timestampMapState_->inFlight.load(std::memory_order_acquire)) {
        device_->Poll(false);
        return;
    }
    if (!timestampCopyQueued_) {
        return;
    }
    timestampCopyQueued_ = false;
    timestampMapState_->owner = this;
    timestampMapState_->alive.store(true, std::memory_order_release);
    if (timestampMapState_->inFlight.exchange(true, std::memory_order_acq_rel)) {
        return;
    }

    auto stateRef{timestampMapState_};
    device_->MapReadAsync(
        timestampReadbackBuf_.Get(), 0u, 4u * sizeof(uint64_t),
        [st = std::move(stateRef)](bool ok, std::span<const std::byte> bytes) {
            if (st && st->alive.load(std::memory_order_acquire) && st->owner) {
                auto* self{st->owner};
                if (ok && bytes.size() >= 4u * sizeof(uint64_t)) {
                    std::array<uint64_t, 4> ts{};
                    std::memcpy(ts.data(), bytes.data(), sizeof(ts));
                    double totalNs{0.0};
                    if (self->timestampHasPrePass_ && ts[1] > ts[0]) {
                        totalNs += static_cast<double>(ts[1] - ts[0]) * static_cast<double>(self->timestampPeriodNs_);
                    }
                    if (self->timestampHasPostPass_ && ts[3] > ts[2]) {
                        totalNs += static_cast<double>(ts[3] - ts[2]) * static_cast<double>(self->timestampPeriodNs_);
                    }
                    const float ms{static_cast<float>(totalNs * 1e-6)};
                    if (std::isfinite(ms) && ms >= 0.0f && ms < 250.0f) {
                        self->lastGpuMs_ = self->lastGpuMs_ * 0.85f + ms * 0.15f;
                    }
                }
            }
            if (st) {
                st->inFlight.store(false, std::memory_order_release);
            }
        });
}

RtPassStats RayTracingPass::GetStats(const RayTracingScene& rtScene) const noexcept {
    RtPassStats s{};
    s.active = initialized_ && config_.enabled && rtScene.IsReady();
    s.bindlessActive = bindlessActive_;
    s.pathTracingActive = IsPathTracingActive(rtScene);
    s.pathSamples = pathSampleIndex_;
    s.lastGpuMs = lastGpuMs_;
    s.sceneStats = rtScene.GetStats();
    return s;
}

} // namespace bgl::gpu
