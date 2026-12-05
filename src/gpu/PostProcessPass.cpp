/**
 * @file PostProcessPass.cpp
 * @brief Implementation of Depth Linearization, Half-Res GTAO, 5-Mip Bloom Pyramid,
 *        GPU Auto-Exposure, SSR, Volumetric God Rays, Bokeh DoF, Filmic Tonemapping, and FXAA.
 */
#include "gpu/PostProcessPass.hpp"
#include "core/Log.hpp"
#include "core/MemoryTracker.hpp"
#include "gpu/PostProcessHelpers.hpp"
#include "gpu/ShaderManager.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <glm/gtc/matrix_transform.hpp>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace bgl::gpu {
using namespace detail;

namespace {

[[nodiscard]] BufferHandle CreateTrackedBuffer(rhi::Device* device, uint64_t size, rhi::BufferUsage usage,
                                               std::string_view label, std::span<const std::byte> initialData = {}) {
    if (!device || !device->IsValid()) {
        return {};
    }
    auto res = device->CreateBuffer({
        .label = label,
        .size = size,
        .usage = usage,
        .initialData = initialData,
    });
    if (!res) {
        return {};
    }
    core::MemoryTracker::Instance().TrackBufferAlloc(size);
    return std::move(*res);
}

void ReleaseTrackedBuffer(BufferHandle& buf, uint64_t size) noexcept {
    if (buf) {
        core::MemoryTracker::Instance().TrackBufferFree(size);
        buf.Reset();
    }
}

void MakeBglAndPl(rhi::Device* device, std::span<const rhi::BindGroupLayoutEntry> entries, std::string_view label,
                  BindGroupLayoutHandle& outBgl, PipelineLayoutHandle& outPl) {
    if (auto bRes{device->CreateBindGroupLayout({.label = label, .entries = entries})}; bRes) {
        outBgl = std::move(*bRes);
        const std::array<rhi::BindGroupLayoutHandle, 1> bgls{outBgl.Get()};
        if (auto pRes{device->CreatePipelineLayout({.label = label, .bindGroupLayouts = bgls})}; pRes) {
            outPl = std::move(*pRes);
        }
    }
}

} // namespace

PostProcessPass::~PostProcessPass() {
    Shutdown();
}

PostProcessPass::PostProcessPass(PostProcessPass&& other) noexcept {
    MoveFrom(other);
}

PostProcessPass& PostProcessPass::operator=(PostProcessPass&& other) noexcept {
    if (this != &other) {
        Shutdown();
        MoveFrom(other);
    }
    return *this;
}

void PostProcessPass::MoveFrom(PostProcessPass& other) noexcept {
    device_ = std::exchange(other.device_, nullptr);
    surfaceFormat_ = other.surfaceFormat_;

    tonemapBindGroupLayout_ = std::move(other.tonemapBindGroupLayout_);
    tonemapPipelineLayout_ = std::move(other.tonemapPipelineLayout_);
    tonemapPipeline_ = std::move(other.tonemapPipeline_);
    tonemapLdrPipeline_ = std::move(other.tonemapLdrPipeline_);
    tonemapUniformBuffer_ = std::move(other.tonemapUniformBuffer_);
    extraUniformBuffer_ = std::move(other.extraUniformBuffer_);
    linearSampler_ = std::move(other.linearSampler_);
    tonemapBindGroup_ = std::move(other.tonemapBindGroup_);
    cachedHdrResolveView_ = std::exchange(other.cachedHdrResolveView_, nullptr);
    cachedLinearDepthView_ = std::exchange(other.cachedLinearDepthView_, nullptr);
    cachedBloomView_ = std::exchange(other.cachedBloomView_, nullptr);
    cachedGtaoView_ = std::exchange(other.cachedGtaoView_, nullptr);
    cachedBloomHdrView_ = std::exchange(other.cachedBloomHdrView_, nullptr);

    fallbackBlackTex_ = std::move(other.fallbackBlackTex_);
    fallbackBlackView_ = std::move(other.fallbackBlackView_);
    fallbackWhiteTex_ = std::move(other.fallbackWhiteTex_);
    fallbackWhiteView_ = std::move(other.fallbackWhiteView_);
    fallbackDepthTex_ = std::move(other.fallbackDepthTex_);
    fallbackDepthView_ = std::move(other.fallbackDepthView_);
    exposureStateBuffer_ = std::move(other.exposureStateBuffer_);

    depthLinMsaaBgl_ = std::move(other.depthLinMsaaBgl_);
    depthLinMsaaPl_ = std::move(other.depthLinMsaaPl_);
    depthLinMsaaPipeline_ = std::move(other.depthLinMsaaPipeline_);
    depthLin1xBgl_ = std::move(other.depthLin1xBgl_);
    depthLin1xPl_ = std::move(other.depthLin1xPl_);
    depthLin1xPipeline_ = std::move(other.depthLin1xPipeline_);
    depthLinUniformBuffer_ = std::move(other.depthLinUniformBuffer_);
    depthLinBindGroup_ = std::move(other.depthLinBindGroup_);
    cachedDepthReadView_ = std::exchange(other.cachedDepthReadView_, nullptr);
    cachedDepthSampleCount_ = std::exchange(other.cachedDepthSampleCount_, 0u);

    gtaoBgl_ = std::move(other.gtaoBgl_);
    gtaoPl_ = std::move(other.gtaoPl_);
    gtaoPipeline_ = std::move(other.gtaoPipeline_);
    gtaoBlurBgl_ = std::move(other.gtaoBlurBgl_);
    gtaoBlurPl_ = std::move(other.gtaoBlurPl_);
    gtaoBlurPipeline_ = std::move(other.gtaoBlurPipeline_);
    gtaoUniformBuffer_ = std::move(other.gtaoUniformBuffer_);
    gtaoBindGroup_ = std::move(other.gtaoBindGroup_);
    gtaoBlurBindGroup_ = std::move(other.gtaoBlurBindGroup_);

    bloomBgl_ = std::move(other.bloomBgl_);
    bloomPl_ = std::move(other.bloomPl_);
    bloomDownPipeline_ = std::move(other.bloomDownPipeline_);
    bloomUpPipeline_ = std::move(other.bloomUpPipeline_);
    bloomUniformBuffer_ = std::move(other.bloomUniformBuffer_);
    bloomBindGroups_ = std::move(other.bloomBindGroups_);

    autoExpBgl_ = std::move(other.autoExpBgl_);
    autoExpPl_ = std::move(other.autoExpPl_);
    autoExpPipeline_ = std::move(other.autoExpPipeline_);
    autoExpUniformBuffer_ = std::move(other.autoExpUniformBuffer_);
    autoExpBindGroup_ = std::move(other.autoExpBindGroup_);
    cachedAutoExpHdrView_ = std::exchange(other.cachedAutoExpHdrView_, nullptr);

    fxaaBgl_ = std::move(other.fxaaBgl_);
    fxaaPl_ = std::move(other.fxaaPl_);
    fxaaPipeline_ = std::move(other.fxaaPipeline_);
    fxaaUniformBuffer_ = std::move(other.fxaaUniformBuffer_);
    fxaaBindGroup_ = std::move(other.fxaaBindGroup_);

    targetWidth_ = std::exchange(other.targetWidth_, 0u);
    targetHeight_ = std::exchange(other.targetHeight_, 0u);
    bloomMipCount_ = std::exchange(other.bloomMipCount_, 0u);
    linearDepthTex_ = std::move(other.linearDepthTex_);
    linearDepthView_ = std::move(other.linearDepthView_);
    gtaoRawTex_ = std::move(other.gtaoRawTex_);
    gtaoRawView_ = std::move(other.gtaoRawView_);
    gtaoBlurTex_ = std::move(other.gtaoBlurTex_);
    gtaoBlurView_ = std::move(other.gtaoBlurView_);
    bloomTex_ = std::move(other.bloomTex_);
    bloomMipViews_ = std::move(other.bloomMipViews_);
    ldrSceneTex_ = std::move(other.ldrSceneTex_);
    ldrSceneView_ = std::move(other.ldrSceneView_);

    projMatrix_ = other.projMatrix_;
    invProjMatrix_ = other.invProjMatrix_;
    elapsedTime_ = other.elapsedTime_;
    preparedLdrThisFrame_ = other.preparedLdrThisFrame_;
    preparedDepthThisFrame_ = other.preparedDepthThisFrame_;
    preparedGtaoThisFrame_ = other.preparedGtaoThisFrame_;
    externalAoView_ = std::exchange(other.externalAoView_, nullptr);
    suppressSsr_ = other.suppressSsr_;

    exposure_ = other.exposure_;
    enableAutoExposure_ = other.enableAutoExposure_;
    toneMapOp_ = other.toneMapOp_;
    colorGradingPreset_ = other.colorGradingPreset_;
    enableLensFlare_ = other.enableLensFlare_;
    lensFlareIntensity_ = other.lensFlareIntensity_;
    enableGodRays_ = other.enableGodRays_;
    godRaysIntensity_ = other.godRaysIntensity_;
    enableSsao_ = other.enableSsao_;
    ssaoIntensity_ = other.ssaoIntensity_;
    ssaoRadius_ = other.ssaoRadius_;
    enableBloom_ = other.enableBloom_;
    bloomIntensity_ = other.bloomIntensity_;
    bloomThreshold_ = other.bloomThreshold_;
    enableDof_ = other.enableDof_;
    dofFocusDistance_ = other.dofFocusDistance_;
    dofFocusRange_ = other.dofFocusRange_;
    dofMaxBlurPx_ = other.dofMaxBlurPx_;
    enableSsr_ = other.enableSsr_;
    ssrIntensity_ = other.ssrIntensity_;
    enableFxaa_ = other.enableFxaa_;
    vignetteIntensity_ = other.vignetteIntensity_;
    chromaAberration_ = other.chromaAberration_;
    filmGrainIntensity_ = other.filmGrainIntensity_;
}

void PostProcessPass::InvalidateBindGroup() noexcept {
    tonemapBindGroup_.Reset();
    depthLinBindGroup_.Reset();
    autoExpBindGroup_.Reset();
    bloomBindGroups_[0].Reset();
    cachedHdrResolveView_ = nullptr;
    cachedLinearDepthView_ = nullptr;
    cachedBloomView_ = nullptr;
    cachedGtaoView_ = nullptr;
    cachedBloomHdrView_ = nullptr;
    cachedDepthReadView_ = nullptr;
    cachedAutoExpHdrView_ = nullptr;
}

void PostProcessPass::ReleaseResolutionTargets() noexcept {
    fxaaBindGroup_.Reset();
    gtaoBlurBindGroup_.Reset();
    gtaoBindGroup_.Reset();
    depthLinBindGroup_.Reset();
    autoExpBindGroup_.Reset();
    tonemapBindGroup_.Reset();
    for (auto& bg : bloomBindGroups_) {
        bg.Reset();
    }
    ldrSceneView_.Reset();
    ldrSceneTex_.Reset();
    for (auto& v : bloomMipViews_) {
        v.Reset();
    }
    bloomTex_.Reset();
    gtaoBlurView_.Reset();
    gtaoBlurTex_.Reset();
    gtaoRawView_.Reset();
    gtaoRawTex_.Reset();
    linearDepthView_.Reset();
    linearDepthTex_.Reset();
    cachedHdrResolveView_ = nullptr;
    cachedLinearDepthView_ = nullptr;
    cachedBloomView_ = nullptr;
    cachedGtaoView_ = nullptr;
    cachedBloomHdrView_ = nullptr;
    cachedDepthReadView_ = nullptr;
    cachedAutoExpHdrView_ = nullptr;
    targetWidth_ = 0;
    targetHeight_ = 0;
    bloomMipCount_ = 0;
}

void PostProcessPass::Shutdown() noexcept {
    ReleaseResolutionTargets();

    fxaaBindGroup_.Reset();
    ReleaseTrackedBuffer(fxaaUniformBuffer_, sizeof(FxaaUniformData));
    fxaaPipeline_.Reset();
    fxaaPl_.Reset();
    fxaaBgl_.Reset();

    autoExpBindGroup_.Reset();
    ReleaseTrackedBuffer(autoExpUniformBuffer_, sizeof(AutoExposureUniformData));
    autoExpPipeline_.Reset();
    autoExpPl_.Reset();
    autoExpBgl_.Reset();

    ReleaseTrackedBuffer(bloomUniformBuffer_, static_cast<uint64_t>(kMaxBloomUniformSlots) * kPostUniformSlotStride);
    bloomUpPipeline_.Reset();
    bloomDownPipeline_.Reset();
    bloomPl_.Reset();
    bloomBgl_.Reset();

    gtaoBlurBindGroup_.Reset();
    gtaoBindGroup_.Reset();
    ReleaseTrackedBuffer(gtaoUniformBuffer_, sizeof(GtaoUniformData));
    gtaoBlurPipeline_.Reset();
    gtaoBlurPl_.Reset();
    gtaoBlurBgl_.Reset();
    gtaoPipeline_.Reset();
    gtaoPl_.Reset();
    gtaoBgl_.Reset();

    depthLinBindGroup_.Reset();
    ReleaseTrackedBuffer(depthLinUniformBuffer_, sizeof(DepthLinearizeUniformData));
    depthLin1xPipeline_.Reset();
    depthLin1xPl_.Reset();
    depthLin1xBgl_.Reset();
    depthLinMsaaPipeline_.Reset();
    depthLinMsaaPl_.Reset();
    depthLinMsaaBgl_.Reset();

    ReleaseTrackedBuffer(exposureStateBuffer_, sizeof(glm::vec4));
    fallbackDepthView_.Reset();
    fallbackDepthTex_.Reset();
    fallbackWhiteView_.Reset();
    fallbackWhiteTex_.Reset();
    fallbackBlackView_.Reset();
    fallbackBlackTex_.Reset();

    tonemapBindGroup_.Reset();
    linearSampler_.Reset();
    ReleaseTrackedBuffer(extraUniformBuffer_, sizeof(PostProcessExtraUniforms));
    ReleaseTrackedBuffer(tonemapUniformBuffer_, sizeof(TonemapUniforms));
    tonemapLdrPipeline_.Reset();
    tonemapPipeline_.Reset();
    tonemapPipelineLayout_.Reset();
    tonemapBindGroupLayout_.Reset();

    cachedDepthReadView_ = nullptr;
    cachedDepthSampleCount_ = 0;
    cachedAutoExpHdrView_ = nullptr;
    externalAoView_ = nullptr;
    device_ = nullptr;
}

core::Result<void> PostProcessPass::CreateFallbackResources() {
    auto makeRgba1x1 = [&](const std::array<uint8_t, 4>& rgba, TextureHandle& tex, TextureViewHandle& view,
                           std::string_view label) {
        auto texRes = device_->CreateTexture({
            .label = label,
            .size = {1, 1, 1},
            .mipLevelCount = 1,
            .sampleCount = 1,
            .dimension = rhi::TextureDimension::Tex2D,
            .format = rhi::Format::RGBA8Unorm,
            .usage = rhi::TextureUsage::TextureBinding | rhi::TextureUsage::CopyDst,
        });
        if (!texRes) {
            return;
        }
        tex = std::move(*texRes);
        device_->WriteTexture({.texture = tex.Get()}, std::as_bytes(std::span{rgba}),
                              {.offset = 0, .bytesPerRow = 4, .rowsPerImage = 1}, {1, 1, 1});
        if (auto viewRes{device_->CreateTextureView(tex.Get(), {.label = label})}; viewRes) {
            view = std::move(*viewRes);
        }
    };

    makeRgba1x1({0, 0, 0, 255}, fallbackBlackTex_, fallbackBlackView_, "PostProcess_FallbackBlack");
    makeRgba1x1({255, 255, 255, 255}, fallbackWhiteTex_, fallbackWhiteView_, "PostProcess_FallbackWhite");

    if (auto depthRes = device_->CreateTexture({
            .label = "PostProcess_FallbackDepth",
            .size = {1, 1, 1},
            .mipLevelCount = 1,
            .sampleCount = 1,
            .dimension = rhi::TextureDimension::Tex2D,
            .format = rhi::Format::R32Float,
            .usage = rhi::TextureUsage::TextureBinding | rhi::TextureUsage::CopyDst,
        });
        depthRes) {
        fallbackDepthTex_ = std::move(*depthRes);
        const float skyZ{1000000.0f};
        device_->WriteTexture({.texture = fallbackDepthTex_.Get()}, std::as_bytes(std::span<const float, 1>{&skyZ, 1}),
                              {.offset = 0, .bytesPerRow = 4, .rowsPerImage = 1}, {1, 1, 1});
        if (auto viewRes{device_->CreateTextureView(fallbackDepthTex_.Get(), {.label = "PostProcess_FallbackDepth"})};
            viewRes) {
            fallbackDepthView_ = std::move(*viewRes);
        }
    }

    const glm::vec4 initExposure{1.0f, 0.25f, 0.0f, 0.0f};
    exposureStateBuffer_ = CreateTrackedBuffer(
        device_, sizeof(glm::vec4), rhi::BufferUsage::Storage | rhi::BufferUsage::CopyDst, "PostProcess_ExposureState",
        std::as_bytes(std::span<const glm::vec4, 1>{&initExposure, 1}));

    if (!fallbackBlackView_ || !fallbackWhiteView_ || !fallbackDepthView_ || !exposureStateBuffer_) {
        return std::unexpected("Failed to allocate PostProcessPass fallback GPU resources");
    }
    return {};
}

core::Result<void> PostProcessPass::Initialize(rhi::Device* device, rhi::Format surfaceFormat) {
    if (!device || !device->IsValid()) {
        return std::unexpected("Cannot initialize PostProcessPass with null or invalid RHI device");
    }
    Shutdown();
    device_ = device;
    surfaceFormat_ = surfaceFormat;

    if (auto sampRes = device_->CreateSampler({
            .label = "PostProcess_LinearSampler",
            .addressModeU = rhi::AddressMode::ClampToEdge,
            .addressModeV = rhi::AddressMode::ClampToEdge,
            .addressModeW = rhi::AddressMode::ClampToEdge,
            .magFilter = rhi::FilterMode::Linear,
            .minFilter = rhi::FilterMode::Linear,
            .mipmapFilter = rhi::FilterMode::Linear,
            .maxAnisotropy = 1,
        });
        sampRes) {
        linearSampler_ = std::move(*sampRes);
    }
    if (!linearSampler_) {
        Shutdown();
        return std::unexpected("Failed to create PostProcessPass sampler");
    }

    if (auto res{CreateFallbackResources()}; !res) {
        Shutdown();
        return res;
    }

    constexpr auto kUboUsage{rhi::BufferUsage::Uniform | rhi::BufferUsage::CopyDst | rhi::BufferUsage::CpuRing};

    tonemapUniformBuffer_ = CreateTrackedBuffer(device_, sizeof(TonemapUniforms), kUboUsage, "Tonemap_Uniforms");
    extraUniformBuffer_ =
        CreateTrackedBuffer(device_, sizeof(PostProcessExtraUniforms), kUboUsage, "Tonemap_ExtraUniforms");

    {
        const std::array<rhi::BindGroupLayoutEntry, 8> tEntries{{
            rhi::BindGroupLayoutEntry::UniformBuffer(0, rhi::ShaderStage::Fragment, false, sizeof(TonemapUniforms)),
            rhi::BindGroupLayoutEntry::Sampler(1, rhi::ShaderStage::Fragment, rhi::SamplerBindingType::Filtering),
            rhi::BindGroupLayoutEntry::Texture(2, rhi::ShaderStage::Fragment, rhi::TextureSampleType::Float),
            rhi::BindGroupLayoutEntry::Texture(3, rhi::ShaderStage::Fragment, rhi::TextureSampleType::Float),
            rhi::BindGroupLayoutEntry::Texture(4, rhi::ShaderStage::Fragment,
                                               rhi::TextureSampleType::UnfilterableFloat),
            rhi::BindGroupLayoutEntry::Texture(5, rhi::ShaderStage::Fragment, rhi::TextureSampleType::Float),
            rhi::BindGroupLayoutEntry::UniformBuffer(6, rhi::ShaderStage::Fragment, false,
                                                     sizeof(PostProcessExtraUniforms)),
            rhi::BindGroupLayoutEntry::StorageBuffer(7, rhi::ShaderStage::Fragment, true, false, sizeof(glm::vec4)),
        }};
        MakeBglAndPl(device_, tEntries, "Tonemap_BindGroupLayout", tonemapBindGroupLayout_, tonemapPipelineLayout_);
    }

    depthLinUniformBuffer_ =
        CreateTrackedBuffer(device_, sizeof(DepthLinearizeUniformData), kUboUsage, "DepthLinearize_Uniforms");
    auto makeDepthBgl = [&](bool multisampled, BindGroupLayoutHandle& bgl, PipelineLayoutHandle& pl,
                            std::string_view lbl) {
        const std::array<rhi::BindGroupLayoutEntry, 2> e{{
            rhi::BindGroupLayoutEntry::UniformBuffer(0, rhi::ShaderStage::Fragment, false,
                                                     sizeof(DepthLinearizeUniformData)),
            rhi::BindGroupLayoutEntry::Texture(1, rhi::ShaderStage::Fragment, rhi::TextureSampleType::Depth,
                                               rhi::TextureViewDimension::View2D, multisampled),
        }};
        MakeBglAndPl(device_, e, lbl, bgl, pl);
    };
    makeDepthBgl(true, depthLinMsaaBgl_, depthLinMsaaPl_, "DepthLinearizeMsaa_BGL");
    makeDepthBgl(false, depthLin1xBgl_, depthLin1xPl_, "DepthLinearize1x_BGL");

    gtaoUniformBuffer_ = CreateTrackedBuffer(device_, sizeof(GtaoUniformData), kUboUsage, "GTAO_Uniforms");
    {
        const std::array<rhi::BindGroupLayoutEntry, 2> e{{
            rhi::BindGroupLayoutEntry::UniformBuffer(0, rhi::ShaderStage::Fragment, false, sizeof(GtaoUniformData)),
            rhi::BindGroupLayoutEntry::Texture(1, rhi::ShaderStage::Fragment,
                                               rhi::TextureSampleType::UnfilterableFloat),
        }};
        MakeBglAndPl(device_, e, "GTAO_BGL", gtaoBgl_, gtaoPl_);

        const std::array<rhi::BindGroupLayoutEntry, 3> be{{
            e[0],
            e[1],
            rhi::BindGroupLayoutEntry::Texture(2, rhi::ShaderStage::Fragment,
                                               rhi::TextureSampleType::UnfilterableFloat),
        }};
        MakeBglAndPl(device_, be, "GTAOBlur_BGL", gtaoBlurBgl_, gtaoBlurPl_);
    }

    bloomUniformBuffer_ =
        CreateTrackedBuffer(device_, static_cast<uint64_t>(kMaxBloomUniformSlots) * kPostUniformSlotStride, kUboUsage,
                            "Bloom_DynamicUniforms");
    {
        const std::array<rhi::BindGroupLayoutEntry, 3> e{{
            rhi::BindGroupLayoutEntry::UniformBuffer(0, rhi::ShaderStage::Fragment, true, sizeof(BloomUniformData)),
            rhi::BindGroupLayoutEntry::Sampler(1, rhi::ShaderStage::Fragment, rhi::SamplerBindingType::Filtering),
            rhi::BindGroupLayoutEntry::Texture(2, rhi::ShaderStage::Fragment, rhi::TextureSampleType::Float),
        }};
        MakeBglAndPl(device_, e, "Bloom_BGL", bloomBgl_, bloomPl_);
    }

    autoExpUniformBuffer_ =
        CreateTrackedBuffer(device_, sizeof(AutoExposureUniformData), kUboUsage, "AutoExposure_Uniforms");
    {
        const std::array<rhi::BindGroupLayoutEntry, 3> e{{
            rhi::BindGroupLayoutEntry::UniformBuffer(0, rhi::ShaderStage::Compute, false,
                                                     sizeof(AutoExposureUniformData)),
            rhi::BindGroupLayoutEntry::Texture(1, rhi::ShaderStage::Compute, rhi::TextureSampleType::UnfilterableFloat),
            rhi::BindGroupLayoutEntry::StorageBuffer(2, rhi::ShaderStage::Compute, false, false, sizeof(glm::vec4)),
        }};
        MakeBglAndPl(device_, e, "AutoExposure_BGL", autoExpBgl_, autoExpPl_);
    }

    fxaaUniformBuffer_ = CreateTrackedBuffer(device_, sizeof(FxaaUniformData), kUboUsage, "FXAA_Uniforms");
    {
        const std::array<rhi::BindGroupLayoutEntry, 3> e{{
            rhi::BindGroupLayoutEntry::UniformBuffer(0, rhi::ShaderStage::Fragment, false, sizeof(FxaaUniformData)),
            rhi::BindGroupLayoutEntry::Sampler(1, rhi::ShaderStage::Fragment, rhi::SamplerBindingType::Filtering),
            rhi::BindGroupLayoutEntry::Texture(2, rhi::ShaderStage::Fragment, rhi::TextureSampleType::Float),
        }};
        MakeBglAndPl(device_, e, "FXAA_BGL", fxaaBgl_, fxaaPl_);
    }

    if (!tonemapUniformBuffer_ || !extraUniformBuffer_ || !tonemapPipelineLayout_ || !depthLinUniformBuffer_ ||
        !depthLinMsaaPl_ || !depthLin1xPl_ || !gtaoUniformBuffer_ || !gtaoPl_ || !gtaoBlurPl_ || !bloomUniformBuffer_ ||
        !bloomPl_ || !autoExpUniformBuffer_ || !autoExpPl_ || !fxaaUniformBuffer_ || !fxaaPl_) {
        Shutdown();
        return std::unexpected("Failed to allocate PostProcessPass layouts or uniform buffers");
    }

    if (auto res{CreatePipelines(false)}; !res) {
        Shutdown();
        return res;
    }

    BGL_LOG_INFO("PostProcessPass initialized (LinearDepth + GTAO + 5-Mip Bloom + AutoExposure + SSR + DoF + GodRays + "
                 "FXAA)");
    return {};
}

} // namespace bgl::gpu
