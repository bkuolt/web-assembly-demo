/**
 * @file PostProcessPassRender.cpp
 * @brief Per-frame pass execution and uniform upload for PostProcessPass (Depth, GTAO, Bloom, Auto-Exposure, FXAA).
 */
#include "gpu/PostProcessHelpers.hpp"
#include "gpu/PostProcessPass.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <glm/gtc/matrix_transform.hpp>
#include <span>
#include <utility>

namespace bgl::gpu {
using namespace detail;

void PostProcessPass::UploadTonemapUniforms(const glm::mat4& viewProj, const glm::vec3& cameraPos,
                                            const glm::vec3& lightDir, float envRotation, uint32_t viewportW,
                                            uint32_t viewportH) {
    if (!device_ || !device_->IsValid()) {
        return;
    }

    const float lightLen{glm::length(lightDir)};
    const glm::vec3 safeLightDir{(lightLen > 1e-4f) ? (lightDir / lightLen) : glm::vec3{0.0f, 1.0f, 0.0f}};
    const glm::vec3 rotatedSun =
        glm::rotate(glm::mat4{1.0f}, -envRotation, glm::vec3{0.0f, 1.0f, 0.0f}) * glm::vec4{safeLightDir, 0.0f};
    const glm::vec4 sunWorldPos{glm::vec4{cameraPos + rotatedSun * 1000.0f, 1.0f}};
    const glm::vec4 sunClip{viewProj * sunWorldPos};

    float sunVisibility{0.0f};
    glm::vec2 sunUV{0.5f, 0.5f};
    const float aspect =
        (viewportH > 0) ? (static_cast<float>(viewportW) / static_cast<float>(viewportH)) : (16.0f / 9.0f);

    if (sunClip.w > 0.001f) {
        const glm::vec3 sunNdc{glm::vec3{sunClip} / sunClip.w};
        if (sunNdc.z > 0.0f && sunNdc.z < 1.0f) {
            sunUV = glm::vec2{sunNdc.x * 0.5f + 0.5f, 0.5f - sunNdc.y * 0.5f};
            if (sunUV.x >= -0.2f && sunUV.x <= 1.2f && sunUV.y >= -0.2f && sunUV.y <= 1.2f) {
                const float distCenter{glm::length(sunUV - glm::vec2{0.5f})};
                sunVisibility = std::clamp(1.2f - distCenter, 0.0f, 1.0f);
            }
        }
    }

    const TonemapUniforms uniforms{
        .exposure = exposure_,
        .operatorId = std::to_underlying(toneMapOp_),
        .isSrgbSurface = (!enableFxaa_ && IsSrgbSwapchainFormat(surfaceFormat_)) ? 1u : 0u,
        .lensFlareEnabled = enableLensFlare_ ? 1u : 0u,
        .sunScreenPos = glm::vec4{sunUV.x, sunUV.y, sunVisibility, aspect},
        .flareParams = glm::vec4{lensFlareIntensity_, 0.38f, 1.0f, 0.0f},
        .bloomParams = glm::vec4{bloomIntensity_, bloomThreshold_, 0.85f, enableBloom_ ? 1.0f : 0.0f},
        .ssaoParams = glm::vec4{externalAoView_ ? 1.0f : ssaoIntensity_, ssaoRadius_, 0.005f,
                                (enableSsao_ || static_cast<bool>(externalAoView_)) ? 1.0f : 0.0f},
    };
    device_->WriteBufferValue(tonemapUniformBuffer_.Get(), uniforms, 0);

    const PostProcessExtraUniforms fxUniforms{
        .proj = projMatrix_,
        .invProj = invProjMatrix_,
        .dofParams = glm::vec4{enableDof_ ? 1.0f : 0.0f, dofFocusDistance_, dofFocusRange_, dofMaxBlurPx_},
        .ssrParams = glm::vec4{(enableSsr_ && !suppressSsr_) ? 1.0f : 0.0f, ssrIntensity_, 14.0f, 0.35f},
        .godRayParams = glm::vec4{enableGodRays_ ? 1.0f : 0.0f, godRaysIntensity_, 0.94f, 0.85f},
        .gradingParams = glm::vec4{static_cast<float>(std::to_underlying(colorGradingPreset_)), vignetteIntensity_,
                                   chromaAberration_, filmGrainIntensity_},
        .screenParams =
            glm::vec4{static_cast<float>(std::max(1u, viewportW)), static_cast<float>(std::max(1u, viewportH)),
                      elapsedTime_, enableAutoExposure_ ? 1.0f : 0.0f},
    };
    device_->WriteBufferValue(extraUniformBuffer_.Get(), fxUniforms, 0);
}

void PostProcessPass::EnsureTonemapBindGroup(rhi::TextureViewHandle hdrResolveView, rhi::TextureViewHandle depthView,
                                             rhi::TextureViewHandle bloomView, rhi::TextureViewHandle gtaoView) {
    if (!device_ || !device_->IsValid() || !hdrResolveView || !depthView || !bloomView || !gtaoView ||
        !tonemapBindGroupLayout_ || !tonemapUniformBuffer_ || !extraUniformBuffer_ || !exposureStateBuffer_ ||
        !linearSampler_) {
        tonemapBindGroup_.Reset();
        cachedHdrResolveView_ = nullptr;
        cachedLinearDepthView_ = nullptr;
        cachedBloomView_ = nullptr;
        cachedGtaoView_ = nullptr;
        return;
    }
    if (hdrResolveView == cachedHdrResolveView_ && depthView == cachedLinearDepthView_ &&
        bloomView == cachedBloomView_ && gtaoView == cachedGtaoView_ && tonemapBindGroup_) {
        return;
    }
    cachedHdrResolveView_ = hdrResolveView;
    cachedLinearDepthView_ = depthView;
    cachedBloomView_ = bloomView;
    cachedGtaoView_ = gtaoView;
    tonemapBindGroup_.Reset();

    const std::array<rhi::BindGroupEntry, 8> bgEntries{{
        rhi::BindGroupEntry::Buffer(0, tonemapUniformBuffer_.Get(), 0, sizeof(TonemapUniforms)),
        rhi::BindGroupEntry::Sampler(1, linearSampler_.Get()),
        rhi::BindGroupEntry::TextureView(2, hdrResolveView),
        rhi::BindGroupEntry::TextureView(3, bloomView),
        rhi::BindGroupEntry::TextureView(4, depthView),
        rhi::BindGroupEntry::TextureView(5, gtaoView),
        rhi::BindGroupEntry::Buffer(6, extraUniformBuffer_.Get(), 0, sizeof(PostProcessExtraUniforms)),
        rhi::BindGroupEntry::Buffer(7, exposureStateBuffer_.Get(), 0, sizeof(glm::vec4)),
    }};
    if (auto res = device_->CreateBindGroup({
            .label = "Tonemap_BindGroup",
            .layout = tonemapBindGroupLayout_.Get(),
            .entries = bgEntries,
        });
        res) {
        tonemapBindGroup_ = std::move(*res);
    }
}

void PostProcessPass::PrepareDepthAndGtaoPasses(rhi::CommandEncoder& encoder, rhi::TextureViewHandle depthReadView,
                                                uint32_t sampleCount) {
    if (!device_ || !device_->IsValid() || !depthReadView || !linearDepthView_ || !depthLinUniformBuffer_) {
        return;
    }

    const rhi::BindGroupLayoutHandle dlBgl{(sampleCount > 1u) ? depthLinMsaaBgl_.Get() : depthLin1xBgl_.Get()};
    if (!dlBgl) {
        return;
    }
    if (depthReadView != cachedDepthReadView_ || sampleCount != cachedDepthSampleCount_ || !depthLinBindGroup_) {
        cachedDepthReadView_ = depthReadView;
        cachedDepthSampleCount_ = sampleCount;
        depthLinBindGroup_.Reset();
        const std::array<rhi::BindGroupEntry, 2> e{{
            rhi::BindGroupEntry::Buffer(0, depthLinUniformBuffer_.Get(), 0, sizeof(DepthLinearizeUniformData)),
            rhi::BindGroupEntry::TextureView(1, depthReadView),
        }};
        if (auto res{device_->CreateBindGroup({.label = "DepthLinearize_BG", .layout = dlBgl, .entries = e})}; res) {
            depthLinBindGroup_ = std::move(*res);
        }
    }
    if (!depthLinBindGroup_) {
        return;
    }

    const DepthLinearizeUniformData dlData{
        .invProj = invProjMatrix_,
        .params = glm::vec4{0.02f, 2000.0f, static_cast<float>(targetWidth_), static_cast<float>(targetHeight_)},
    };
    device_->WriteBufferValue(depthLinUniformBuffer_.Get(), dlData, 0);
    const rhi::RenderPipelineHandle dlPipe =
        (sampleCount > 1u) ? depthLinMsaaPipeline_.Get() : depthLin1xPipeline_.Get();
    DrawFullscreenPass(encoder, linearDepthView_.Get(), dlPipe, depthLinBindGroup_.Get(), "Pass_DepthLinearize");
    preparedDepthThisFrame_ = true;

    if (enableSsao_ && !externalAoView_ && gtaoRawView_ && gtaoBlurView_ && gtaoBindGroup_ && gtaoBlurBindGroup_) {
        const GtaoUniformData gtaoUbo{
            .invProj = invProjMatrix_,
            .params = glm::vec4{ssaoRadius_, ssaoIntensity_, 0.005f, 2.0f},
            .texelInfo = glm::vec4{static_cast<float>(targetWidth_), static_cast<float>(targetHeight_),
                                   static_cast<float>(std::max(1u, targetWidth_ / 2u)),
                                   static_cast<float>(std::max(1u, targetHeight_ / 2u))},
        };
        device_->WriteBufferValue(gtaoUniformBuffer_.Get(), gtaoUbo, 0);
        DrawFullscreenPass(encoder, gtaoRawView_.Get(), gtaoPipeline_.Get(), gtaoBindGroup_.Get(), "Pass_GTAO");
        DrawFullscreenPass(encoder, gtaoBlurView_.Get(), gtaoBlurPipeline_.Get(), gtaoBlurBindGroup_.Get(),
                           "Pass_GTAOBlur");
        preparedGtaoThisFrame_ = true;
    }
}

void PostProcessPass::PrepareBloomAndBackdropPasses(rhi::CommandEncoder& encoder,
                                                    rhi::TextureViewHandle hdrResolveView) {
    if (!device_ || !device_->IsValid() || bloomMipCount_ == 0 || !bloomMipViews_[0] || !hdrResolveView || !bloomBgl_ ||
        !bloomUniformBuffer_ || !linearSampler_) {
        return;
    }

    if (hdrResolveView != cachedBloomHdrView_ || !bloomBindGroups_[0]) {
        cachedBloomHdrView_ = hdrResolveView;
        bloomBindGroups_[0] = CreateBloomPassBindGroup(device_, bloomBgl_.Get(), bloomUniformBuffer_.Get(),
                                                       linearSampler_.Get(), hdrResolveView);
    }
    if (!bloomBindGroups_[0]) {
        return;
    }

    // Always run at least 3 downsamples so Mip 2 gives ImmediateUI its blurred frosted glass backdrop
    const uint32_t downMips{enableBloom_ ? bloomMipCount_ : std::min(bloomMipCount_, 3u)};
    const bool runUpsample{enableBloom_ && bloomMipCount_ > 1};
    if (!bloomDownPipeline_ || (runUpsample && !bloomUpPipeline_)) {
        return;
    }
    for (uint32_t m{0}; m < downMips; ++m) {
        if (!bloomMipViews_[m] || !bloomBindGroups_[m]) {
            return;
        }
    }
    if (runUpsample) {
        for (int m{static_cast<int>(bloomMipCount_) - 2}; m >= 0; --m) {
            const uint32_t idx{static_cast<uint32_t>(m)};
            if (!bloomMipViews_[idx] || !bloomBindGroups_[kMaxBloomMips + idx]) {
                return;
            }
        }
    }

    std::array<std::byte, kMaxBloomUniformSlots * kPostUniformSlotStride> slotBytes{};
    uint32_t slotIdx{0};
    const float activeThresh{enableBloom_ ? bloomThreshold_ : 0.0f};

    uint32_t srcW{targetWidth_};
    uint32_t srcH{targetHeight_};
    for (uint32_t m{0}; m < downMips; ++m) {
        const BloomUniformData data{
            .params0 =
                glm::vec4{1.0f / static_cast<float>(std::max(1u, srcW)), 1.0f / static_cast<float>(std::max(1u, srcH)),
                          activeThresh, std::max(0.1f, activeThresh * 0.5f)},
            .params1 = glm::vec4{(m == 0 && enableBloom_) ? 1.0f : 0.0f, 1.0f, 1.0f, 0.0f},
        };
        std::memcpy(slotBytes.data() + slotIdx * kPostUniformSlotStride, &data, sizeof(data));
        srcW = std::max(1u, srcW / 2u);
        srcH = std::max(1u, srcH / 2u);
        ++slotIdx;
    }

    if (runUpsample) {
        for (int m{static_cast<int>(bloomMipCount_) - 2}; m >= 0; --m) {
            const uint32_t upW{std::max(1u, targetWidth_ >> (static_cast<uint32_t>(m) + 2u))};
            const uint32_t upH{std::max(1u, targetHeight_ >> (static_cast<uint32_t>(m) + 2u))};
            const BloomUniformData data{
                .params0 = glm::vec4{1.0f / static_cast<float>(upW), 1.0f / static_cast<float>(upH), 0.0f, 0.0f},
                .params1 = glm::vec4{0.0f, 1.0f, 1.0f, 0.0f},
            };
            std::memcpy(slotBytes.data() + slotIdx * kPostUniformSlotStride, &data, sizeof(data));
            ++slotIdx;
        }
    }
    device_->WriteBufferBytes(
        bloomUniformBuffer_.Get(), 0,
        std::span<const std::byte>{slotBytes.data(), static_cast<size_t>(slotIdx) * kPostUniformSlotStride});

    uint32_t dispatchSlot{0};
    for (uint32_t m{0}; m < downMips; ++m) {
        const uint32_t dynOffset{dispatchSlot * kPostUniformSlotStride};
        DrawFullscreenPass(encoder, bloomMipViews_[m].Get(), bloomDownPipeline_.Get(), bloomBindGroups_[m].Get(),
                           "Pass_BloomDownsample", false, &dynOffset);
        ++dispatchSlot;
    }
    if (runUpsample) {
        for (int m{static_cast<int>(bloomMipCount_) - 2}; m >= 0; --m) {
            const uint32_t dynOffset{dispatchSlot * kPostUniformSlotStride};
            DrawFullscreenPass(encoder, bloomMipViews_[static_cast<uint32_t>(m)].Get(), bloomUpPipeline_.Get(),
                               bloomBindGroups_[kMaxBloomMips + static_cast<uint32_t>(m)].Get(), "Pass_BloomUpsample",
                               true, &dynOffset);
            ++dispatchSlot;
        }
    }
}

void PostProcessPass::PrepareAutoExposurePass(rhi::CommandEncoder& encoder, rhi::TextureViewHandle hdrResolveView,
                                              float deltaTime) {
    if (!device_ || !device_->IsValid() || !autoExpPipeline_ || !hdrResolveView) {
        return;
    }

    if (hdrResolveView != cachedAutoExpHdrView_ || !autoExpBindGroup_) {
        cachedAutoExpHdrView_ = hdrResolveView;
        autoExpBindGroup_.Reset();
        const std::array<rhi::BindGroupEntry, 3> ae{{
            rhi::BindGroupEntry::Buffer(0, autoExpUniformBuffer_.Get(), 0, sizeof(AutoExposureUniformData)),
            rhi::BindGroupEntry::TextureView(1, hdrResolveView),
            rhi::BindGroupEntry::Buffer(2, exposureStateBuffer_.Get(), 0, sizeof(glm::vec4)),
        }};
        if (auto res{
                device_->CreateBindGroup({.label = "AutoExposure_BG", .layout = autoExpBgl_.Get(), .entries = ae})};
            res) {
            autoExpBindGroup_ = std::move(*res);
        }
    }

    const AutoExposureUniformData aeData{
        .params = glm::vec4{std::clamp(deltaTime, 0.001f, 0.25f), 2.5f, 0.25f, 4.0f},
        .keyParams = glm::vec4{0.24f, enableAutoExposure_ ? 1.0f : 0.0f, exposure_, 0.0f},
    };
    device_->WriteBufferValue(autoExpUniformBuffer_.Get(), aeData, 0);

    if (!autoExpBindGroup_) {
        return;
    }
    auto cpass{encoder.BeginComputePass({.label = "Pass_AutoExposure"})};
    if (cpass) {
        cpass.SetPipeline(autoExpPipeline_.Get());
        cpass.SetBindGroup(0, autoExpBindGroup_.Get());
        cpass.Dispatch(1, 1, 1);
        cpass.End();
    }
}

void PostProcessPass::PrepareFxaaTonemapPass(rhi::CommandEncoder& encoder, rhi::TextureViewHandle hdrResolveView,
                                             rhi::TextureViewHandle depthReadView, const glm::mat4& viewProj,
                                             const glm::vec3& cameraPos, const glm::vec3& lightDir, float envRotation,
                                             uint32_t viewportW, uint32_t viewportH) {
    if (!enableFxaa_ || !ldrSceneView_ || !tonemapLdrPipeline_) {
        return;
    }

    const rhi::TextureViewHandle activeDepthView =
        (depthReadView && linearDepthView_) ? linearDepthView_.Get() : fallbackDepthView_.Get();
    const rhi::TextureViewHandle activeBloomView =
        (enableBloom_ && bloomMipViews_[0]) ? bloomMipViews_[0].Get() : fallbackBlackView_.Get();
    const rhi::TextureViewHandle activeGtaoView =
        externalAoView_ ? externalAoView_
                        : ((enableSsao_ && preparedGtaoThisFrame_ && gtaoBlurView_) ? gtaoBlurView_.Get()
                                                                                    : fallbackWhiteView_.Get());

    EnsureTonemapBindGroup(hdrResolveView, activeDepthView, activeBloomView, activeGtaoView);
    UploadTonemapUniforms(viewProj, cameraPos, lightDir, envRotation, viewportW, viewportH);
    if (tonemapBindGroup_) {
        DrawFullscreenPass(encoder, ldrSceneView_.Get(), tonemapLdrPipeline_.Get(), tonemapBindGroup_.Get(),
                           "Pass_TonemapToLdr");
        preparedLdrThisFrame_ = true;
    }
}

void PostProcessPass::Prepare(rhi::CommandEncoder& encoder, rhi::TextureViewHandle hdrResolveView,
                              rhi::TextureViewHandle depthReadView, uint32_t sampleCount, const glm::mat4& viewProj,
                              const glm::mat4& projMatrix, const glm::vec3& cameraPos, const glm::vec3& lightDir,
                              float envRotation, uint32_t viewportW, uint32_t viewportH, float deltaTime,
                              float elapsedTime, rhi::TextureViewHandle aoOverrideView, bool suppressSsr) {
    preparedLdrThisFrame_ = false;
    preparedDepthThisFrame_ = false;
    preparedGtaoThisFrame_ = false;
    externalAoView_ = aoOverrideView;
    suppressSsr_ = suppressSsr;
    if (!device_ || !device_->IsValid() || !hdrResolveView || !tonemapPipeline_ || viewportW == 0 || viewportH == 0) {
        return;
    }

    projMatrix_ = projMatrix;
    invProjMatrix_ = (std::abs(glm::determinant(projMatrix)) > 1e-8f) ? glm::inverse(projMatrix) : glm::mat4{1.0f};
    elapsedTime_ = elapsedTime;
    EnsureResolutionTargets(viewportW, viewportH);

    PrepareDepthAndGtaoPasses(encoder, depthReadView, sampleCount);
    PrepareBloomAndBackdropPasses(encoder, hdrResolveView);
    PrepareAutoExposurePass(encoder, hdrResolveView, deltaTime);
    PrepareFxaaTonemapPass(encoder, hdrResolveView, depthReadView, viewProj, cameraPos, lightDir, envRotation,
                           viewportW, viewportH);
}

void PostProcessPass::Render(rhi::RenderPassEncoder& swapchainPass, rhi::TextureViewHandle hdrResolveView,
                             const glm::mat4& viewProj, const glm::vec3& cameraPos, const glm::vec3& lightDir,
                             float envRotation, uint32_t viewportW, uint32_t viewportH) {
    if (!swapchainPass || !device_ || !device_->IsValid() || !hdrResolveView || !tonemapPipeline_ ||
        !tonemapUniformBuffer_ || !linearSampler_) {
        return;
    }

    if (preparedLdrThisFrame_ && enableFxaa_ && fxaaPipeline_ && fxaaBindGroup_) {
        const FxaaUniformData fxData{
            .invScreenSize = glm::vec4{1.0f / static_cast<float>(std::max(1u, targetWidth_)),
                                       1.0f / static_cast<float>(std::max(1u, targetHeight_)), 0.75f, 0.125f},
            .flags = glm::vec4{IsSrgbSwapchainFormat(surfaceFormat_) ? 1.0f : 0.0f, 0.0312f, 1.0f, 0.0f},
        };
        device_->WriteBufferValue(fxaaUniformBuffer_.Get(), fxData, 0);
        swapchainPass.SetPipeline(fxaaPipeline_.Get());
        swapchainPass.SetBindGroup(0, fxaaBindGroup_.Get());
        swapchainPass.Draw(3, 1, 0, 0);
        return;
    }

    const rhi::TextureViewHandle activeDepthView =
        (preparedDepthThisFrame_ && linearDepthView_) ? linearDepthView_.Get() : fallbackDepthView_.Get();
    const rhi::TextureViewHandle activeBloomView =
        (enableBloom_ && bloomMipViews_[0]) ? bloomMipViews_[0].Get() : fallbackBlackView_.Get();
    const rhi::TextureViewHandle activeGtaoView =
        externalAoView_ ? externalAoView_
                        : ((enableSsao_ && preparedGtaoThisFrame_ && gtaoBlurView_) ? gtaoBlurView_.Get()
                                                                                    : fallbackWhiteView_.Get());

    EnsureTonemapBindGroup(hdrResolveView, activeDepthView, activeBloomView, activeGtaoView);
    if (!tonemapBindGroup_) {
        return;
    }

    UploadTonemapUniforms(viewProj, cameraPos, lightDir, envRotation, viewportW, viewportH);

    swapchainPass.SetPipeline(tonemapPipeline_.Get());
    swapchainPass.SetBindGroup(0, tonemapBindGroup_.Get());
    swapchainPass.Draw(3, 1, 0, 0);
}

} // namespace bgl::gpu
