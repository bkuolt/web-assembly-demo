/**
 * @file PostProcessPassTargets.cpp
 * @brief PostProcessPass shader pipeline compilation, resolution target resizing, and tonemap/DoF helpers.
 */
#include "core/Log.hpp"
#include "gpu/PostProcessHelpers.hpp"
#include "gpu/PostProcessPass.hpp"
#include "gpu/ShaderManager.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <string>
#include <string_view>
#include <utility>

namespace bgl::gpu {
using namespace detail;

namespace {

[[nodiscard]] core::Result<RenderPipelineHandle>
CreateFullscreenPipeline(rhi::Device* device, rhi::PipelineLayoutHandle layout, rhi::ShaderHandle mod,
                         std::string_view vsEntry, std::string_view fsEntry, rhi::Format colorFormat,
                         std::string_view label, bool additiveBlend = false) {
    std::optional<rhi::BlendState> blend{};
    if (additiveBlend) {
        blend = rhi::BlendState::Additive();
    }
    const std::array<rhi::ColorTargetState, 1> colorTargets{{
        {
            .format = colorFormat,
            .blend = blend,
            .writeMask = rhi::ColorWriteMask::All,
        },
    }};
    return device->CreateRenderPipeline({
        .label = label,
        .layout = layout,
        .vertexShader = mod,
        .vertexEntry = vsEntry,
        .fragmentShader = mod,
        .fragmentEntry = fsEntry,
        .colorTargets = colorTargets,
        .topology = rhi::Topology::TriangleList,
        .cullMode = rhi::CullMode::None,
        .sampleCount = 1,
    });
}

} // namespace

core::Result<void> PostProcessPass::CreatePipelines(bool validateScope) {
    auto compile = [&](std::string_view file, std::string_view lbl) {
        return ShaderManager::Instance().LoadAndCompile(device_, file, lbl, validateScope);
    };

    auto tonemapMod{compile("tonemap.wgsl", "Tonemap_ShaderModule")};
    auto depthMsaaMod{compile("depth_linearize.wgsl", "DepthLinearize_ShaderModule")};
    auto depth1xMod{compile("depth_linearize_1x.wgsl", "DepthLinearize1x_ShaderModule")};
    auto gtaoMod{compile("gtao.wgsl", "GTAO_ShaderModule")};
    auto gtaoBlurMod{compile("gtao_blur.wgsl", "GTAOBlur_ShaderModule")};
    auto bloomMod{compile("bloom.wgsl", "Bloom_ShaderModule")};
    auto autoExpMod{compile("auto_exposure.wgsl", "AutoExposure_ShaderModule")};
    auto fxaaMod{compile("fxaa.wgsl", "FXAA_ShaderModule")};

    if (!tonemapMod || !depthMsaaMod || !depth1xMod || !gtaoMod || !gtaoBlurMod || !bloomMod || !autoExpMod ||
        !fxaaMod) {
        return std::unexpected("Failed to compile one or more PostProcessPass shaders");
    }

    auto tmSwap = CreateFullscreenPipeline(device_, tonemapPipelineLayout_.Get(), tonemapMod->Get(), "vs_tonemap",
                                           "fs_tonemap", surfaceFormat_, "Tonemap_SwapchainPipeline");
    auto tmLdr = CreateFullscreenPipeline(device_, tonemapPipelineLayout_.Get(), tonemapMod->Get(), "vs_tonemap",
                                          "fs_tonemap", rhi::Format::RGBA8Unorm, "Tonemap_LdrPipeline");
    auto dMsaa = CreateFullscreenPipeline(device_, depthLinMsaaPl_.Get(), depthMsaaMod->Get(), "vs_linearize",
                                          "fs_linearize", rhi::Format::R32Float, "DepthLinearizeMsaa_Pipeline");
    auto d1x = CreateFullscreenPipeline(device_, depthLin1xPl_.Get(), depth1xMod->Get(), "vs_linearize", "fs_linearize",
                                        rhi::Format::R32Float, "DepthLinearize1x_Pipeline");
    auto gtaoP = CreateFullscreenPipeline(device_, gtaoPl_.Get(), gtaoMod->Get(), "vs_gtao", "fs_gtao",
                                          rhi::Format::RGBA8Unorm, "GTAO_Pipeline");
    auto gtaoBlurP = CreateFullscreenPipeline(device_, gtaoBlurPl_.Get(), gtaoBlurMod->Get(), "vs_gtao_blur",
                                              "fs_gtao_blur", rhi::Format::RGBA8Unorm, "GTAOBlur_Pipeline");
    auto bloomDownP =
        CreateFullscreenPipeline(device_, bloomPl_.Get(), bloomMod->Get(), "vs_bloom", "fs_bloom_downsample",
                                 rhi::Format::RGBA16Float, "Bloom_DownsamplePipeline", false);
    auto bloomUpP = CreateFullscreenPipeline(device_, bloomPl_.Get(), bloomMod->Get(), "vs_bloom", "fs_bloom_upsample",
                                             rhi::Format::RGBA16Float, "Bloom_UpsamplePipeline", true);
    auto fxaaP = CreateFullscreenPipeline(device_, fxaaPl_.Get(), fxaaMod->Get(), "vs_fxaa", "fs_fxaa", surfaceFormat_,
                                          "FXAA_Pipeline");

    if (!tmSwap || !tmLdr || !dMsaa || !d1x || !gtaoP || !gtaoBlurP || !bloomDownP || !bloomUpP || !fxaaP) {
        return std::unexpected("Failed to build post-processing render pipelines");
    }

    auto autoExpP = device_->CreateComputePipeline({
        .label = "AutoExposure_ComputePipeline",
        .layout = autoExpPl_.Get(),
        .shader = autoExpMod->Get(),
        .entryPoint = "cs_auto_exposure",
    });
    if (!autoExpP) {
        return std::unexpected("Failed to build AutoExposure compute pipeline");
    }

    tonemapPipeline_ = std::move(*tmSwap);
    tonemapLdrPipeline_ = std::move(*tmLdr);
    depthLinMsaaPipeline_ = std::move(*dMsaa);
    depthLin1xPipeline_ = std::move(*d1x);
    gtaoPipeline_ = std::move(*gtaoP);
    gtaoBlurPipeline_ = std::move(*gtaoBlurP);
    bloomDownPipeline_ = std::move(*bloomDownP);
    bloomUpPipeline_ = std::move(*bloomUpP);
    fxaaPipeline_ = std::move(*fxaaP);
    autoExpPipeline_ = std::move(*autoExpP);
    return {};
}

core::Result<void> PostProcessPass::ReloadShader() {
    if (!device_ || !device_->IsValid() || !tonemapPipelineLayout_) {
        return std::unexpected("Cannot reload PostProcessPass shaders before initialization");
    }
    return CreatePipelines(true);
}

void PostProcessPass::EnsureResolutionTargets(uint32_t width, uint32_t height) {
    if (!device_ || !device_->IsValid()) {
        return;
    }
    const uint32_t safeW{std::max(4u, width)};
    const uint32_t safeH{std::max(4u, height)};
    if (safeW == targetWidth_ && safeH == targetHeight_ && linearDepthTex_) {
        return;
    }
    ReleaseResolutionTargets();

    targetWidth_ = safeW;
    targetHeight_ = safeH;
    const uint32_t halfW{std::max(1u, safeW / 2u)};
    const uint32_t halfH{std::max(1u, safeH / 2u)};
    const uint32_t maxDim{std::max(halfW, halfH)};
    const uint32_t possibleMips{static_cast<uint32_t>(std::bit_width(maxDim))};
    bloomMipCount_ = std::clamp(possibleMips, 1u, kMaxBloomMips);

    auto make2d = [&](uint32_t w, uint32_t h, rhi::Format fmt, rhi::TextureUsage usage, uint32_t mips,
                      std::string_view lbl, TextureHandle& tex, TextureViewHandle& view) {
        if (auto texRes = device_->CreateTexture({
                .label = lbl,
                .size = {w, h, 1},
                .mipLevelCount = mips,
                .sampleCount = 1,
                .dimension = rhi::TextureDimension::Tex2D,
                .format = fmt,
                .usage = usage,
            });
            texRes) {
            tex = std::move(*texRes);
            if (mips == 1) {
                if (auto viewRes{device_->CreateTextureView(tex.Get(), {.label = lbl})}; viewRes) {
                    view = std::move(*viewRes);
                }
            }
        }
    };

    constexpr auto kTargetUsage{rhi::TextureUsage::RenderAttachment | rhi::TextureUsage::TextureBinding};
    make2d(safeW, safeH, rhi::Format::R32Float, kTargetUsage, 1, "Post_LinearDepth", linearDepthTex_, linearDepthView_);
    make2d(halfW, halfH, rhi::Format::RGBA8Unorm, kTargetUsage, 1, "Post_GtaoRaw", gtaoRawTex_, gtaoRawView_);
    make2d(halfW, halfH, rhi::Format::RGBA8Unorm, kTargetUsage, 1, "Post_GtaoBlur", gtaoBlurTex_, gtaoBlurView_);
    make2d(safeW, safeH, rhi::Format::RGBA8Unorm, kTargetUsage, 1, "Post_LdrScene", ldrSceneTex_, ldrSceneView_);

    TextureViewHandle unusedBloomView{};
    make2d(halfW, halfH, rhi::Format::RGBA16Float, kTargetUsage, bloomMipCount_, "Post_BloomPyramid", bloomTex_,
           unusedBloomView);

    if (bloomTex_) {
        for (uint32_t m{0}; m < bloomMipCount_; ++m) {
            if (auto vRes = device_->CreateTextureView(bloomTex_.Get(),
                                                       {
                                                           .label = "Post_BloomMipView",
                                                           .format = rhi::Format::RGBA16Float,
                                                           .dimension = rhi::TextureViewDimension::View2D,
                                                           .baseMipLevel = m,
                                                           .mipLevelCount = 1,
                                                           .baseArrayLayer = 0,
                                                           .arrayLayerCount = 1,
                                                       });
                vRes) {
                bloomMipViews_[m] = std::move(*vRes);
            }
        }
    }

    // Build static resolution-dependent bind groups (GTAO, GTAO Blur, Bloom mip->mip, FXAA)
    if (linearDepthView_) {
        const std::array<rhi::BindGroupEntry, 2> ge{{
            rhi::BindGroupEntry::Buffer(0, gtaoUniformBuffer_.Get(), 0, sizeof(GtaoUniformData)),
            rhi::BindGroupEntry::TextureView(1, linearDepthView_.Get()),
        }};
        if (auto res{device_->CreateBindGroup({.label = "GTAO_BG", .layout = gtaoBgl_.Get(), .entries = ge})}; res) {
            gtaoBindGroup_ = std::move(*res);
        }

        if (gtaoRawView_) {
            const std::array<rhi::BindGroupEntry, 3> be{{
                ge[0],
                ge[1],
                rhi::BindGroupEntry::TextureView(2, gtaoRawView_.Get()),
            }};
            if (auto res{
                    device_->CreateBindGroup({.label = "GTAOBlur_BG", .layout = gtaoBlurBgl_.Get(), .entries = be})};
                res) {
                gtaoBlurBindGroup_ = std::move(*res);
            }
        }
    }

    for (uint32_t m{1}; m < bloomMipCount_; ++m) {
        if (bloomMipViews_[m - 1]) {
            bloomBindGroups_[m] = CreateBloomPassBindGroup(device_, bloomBgl_.Get(), bloomUniformBuffer_.Get(),
                                                           linearSampler_.Get(), bloomMipViews_[m - 1].Get());
        }
    }

    // Bloom upsample bind groups at index kMaxBloomMips + dstMip read bloomMipViews_[dstMip + 1]
    for (uint32_t m{0}; m + 1 < bloomMipCount_; ++m) {
        if (bloomMipViews_[m + 1]) {
            bloomBindGroups_[kMaxBloomMips + m] = CreateBloomPassBindGroup(
                device_, bloomBgl_.Get(), bloomUniformBuffer_.Get(), linearSampler_.Get(), bloomMipViews_[m + 1].Get());
        }
    }

    if (ldrSceneView_) {
        const std::array<rhi::BindGroupEntry, 3> fe{{
            rhi::BindGroupEntry::Buffer(0, fxaaUniformBuffer_.Get(), 0, sizeof(FxaaUniformData)),
            rhi::BindGroupEntry::Sampler(1, linearSampler_.Get()),
            rhi::BindGroupEntry::TextureView(2, ldrSceneView_.Get()),
        }};
        if (auto res{device_->CreateBindGroup({.label = "FXAA_BG", .layout = fxaaBgl_.Get(), .entries = fe})}; res) {
            fxaaBindGroup_ = std::move(*res);
        }
    }
}

rhi::TextureViewHandle PostProcessPass::GetUiBackdropView() const noexcept {
    if (bloomMipCount_ == 0) {
        return nullptr;
    }
    const uint32_t mipIdx{std::min(bloomMipCount_ - 1u, 2u)};
    return bloomMipViews_[mipIdx].Get();
}

void PostProcessPass::CycleToneMapOperator() noexcept {
    switch (toneMapOp_) {
    case ToneMapOperator::KhronosPbrNeutral:
        toneMapOp_ = ToneMapOperator::AgX;
        break;
    case ToneMapOperator::AgX:
        toneMapOp_ = ToneMapOperator::ACES;
        break;
    case ToneMapOperator::ACES:
        toneMapOp_ = ToneMapOperator::KhronosPbrNeutral;
        break;
    }
}

void PostProcessPass::CycleColorGradingPreset() noexcept {
    const uint32_t next{(std::to_underlying(colorGradingPreset_) + 1u) % 5u};
    colorGradingPreset_ = static_cast<ColorGradingPreset>(next);
}

std::string_view PostProcessPass::GetColorGradingPresetName(ColorGradingPreset preset) noexcept {
    switch (preset) {
    case ColorGradingPreset::Neutral:
        return "Neutral";
    case ColorGradingPreset::WarmCinema:
        return "Warm Cinema";
    case ColorGradingPreset::CoolSciFi:
        return "Cool Sci-Fi";
    case ColorGradingPreset::BleachBypass:
        return "Bleach Bypass";
    case ColorGradingPreset::Noir:
        return "Noir";
    }
    return "Neutral";
}

float PostProcessPass::ComputeDoFCoc(float linearDepth, float focusDist, float focusRange) noexcept {
    const float safeDist{std::max(focusDist, 0.2f)};
    const float safeRange{std::max(focusRange, 0.25f)};
    return std::clamp((std::abs(linearDepth - safeDist) - 0.35f) / safeRange, 0.0f, 1.0f);
}

} // namespace bgl::gpu
