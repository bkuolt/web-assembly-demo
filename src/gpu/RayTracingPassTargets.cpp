/**
 * @file RayTracingPassTargets.cpp
 * @brief Offscreen G-Buffer, RT denoiser target allocation, release, and bind group management.
 */
#include "core/Log.hpp"
#include "core/MemoryTracker.hpp"
#include "gpu/RayTracingPass.hpp"
#include <algorithm>
#include <array>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace bgl::gpu {

namespace {

[[nodiscard]] size_t CalcRtTargetTrackedBytes(uint32_t fullW, uint32_t fullH, uint32_t traceW,
                                              uint32_t traceH) noexcept {
    const size_t fullPixels{static_cast<size_t>(fullW) * fullH};
    const size_t tracePixels{static_cast<size_t>(traceW) * traceH};
    // Full-res: GBuffer NormalRough(8) + AlbedoMetal(4) + Depth(4) + ShadowFinal(4) + AoFinal(4)
    // Trace-res: Shadow(4*4) + AO(4*4) + Reflections(8*4)
    return fullPixels * (8u + 4u + 4u + 4u + 4u) + tracePixels * (4u * 4u + 4u * 4u + 8u * 4u);
}

void CreateTex2D(rhi::Device* device, uint32_t w, uint32_t h, rhi::Format fmt, rhi::TextureUsage usage,
                 std::string_view label, TextureHandle& outTex, TextureViewHandle& outView) {
    outView.Reset();
    outTex.Reset();
    auto texRes = device->CreateTexture({
        .label = label,
        .size = {w, h, 1},
        .mipLevelCount = 1,
        .sampleCount = 1,
        .dimension = rhi::TextureDimension::Tex2D,
        .format = fmt,
        .usage = usage,
    });
    if (!texRes) {
        return;
    }
    outTex = std::move(*texRes);
    if (auto viewRes{device->CreateTextureView(outTex.Get(), {.label = label})}; viewRes) {
        outView = std::move(*viewRes);
    }
}

[[nodiscard]] BindGroupHandle MakeBindGroup(rhi::Device* device, rhi::BindGroupLayoutHandle layout,
                                            std::span<const rhi::BindGroupEntry> entries, std::string_view label) {
    if (auto res{device->CreateBindGroup({.label = label, .layout = layout, .entries = entries})}; res) {
        return std::move(*res);
    }
    return {};
}

} // namespace

void RayTracingPass::EnsureResolutionTargets(uint32_t fullW, uint32_t fullH) {
    if (!device_ || !device_->IsValid() || fullW == 0 || fullH == 0) {
        return;
    }
    const uint32_t nextTraceW{config_.halfRes ? std::max(1u, (fullW + 1u) / 2u) : fullW};
    const uint32_t nextTraceH{config_.halfRes ? std::max(1u, (fullH + 1u) / 2u) : fullH};
    if (fullW == fullWidth_ && fullH == fullHeight_ && nextTraceW == traceWidth_ && nextTraceH == traceHeight_ &&
        config_.halfRes == lastHalfRes_ && gbufferDepthView_) {
        return;
    }

    ReleaseResolutionTargets();
    fullWidth_ = fullW;
    fullHeight_ = fullH;
    traceWidth_ = nextTraceW;
    traceHeight_ = nextTraceH;
    lastHalfRes_ = config_.halfRes;
    ++targetGeneration_;
    frameIndex_ = 0;
    pathSampleIndex_ = 0;

    constexpr auto rtStorageUsage{rhi::TextureUsage::TextureBinding | rhi::TextureUsage::StorageBinding};
    constexpr auto gbufUsage{rhi::TextureUsage::RenderAttachment | rhi::TextureUsage::TextureBinding};

    // 1. G-Buffer (Full resolution 1x)
    CreateTex2D(device_, fullWidth_, fullHeight_, rhi::Format::RGBA16Float, gbufUsage, "RT_GbufferNormalRough",
                gbufferNormalRoughnessTex_, gbufferNormalRoughnessView_);
    CreateTex2D(device_, fullWidth_, fullHeight_, rhi::Format::RGBA8Unorm, gbufUsage, "RT_GbufferAlbedoMetal",
                gbufferAlbedoMetallicTex_, gbufferAlbedoMetallicView_);
    CreateTex2D(device_, fullWidth_, fullHeight_, rhi::Format::Depth32Float, gbufUsage, "RT_GbufferDepth",
                gbufferDepthTex_, gbufferDepthView_);

    // 2. RT Shadows (Trace resolution + full-res output)
    CreateTex2D(device_, traceWidth_, traceHeight_, rhi::Format::RGBA8Unorm, rtStorageUsage, "RT_ShadowRaw",
                shadowRawTex_, shadowRawView_);
    CreateTex2D(device_, traceWidth_, traceHeight_, rhi::Format::RGBA8Unorm, rtStorageUsage, "RT_ShadowScratch",
                shadowScratchTex_, shadowScratchView_);
    CreateTex2D(device_, traceWidth_, traceHeight_, rhi::Format::RGBA8Unorm, rtStorageUsage, "RT_ShadowHist0",
                shadowHistoryTex_[0], shadowHistoryView_[0]);
    CreateTex2D(device_, traceWidth_, traceHeight_, rhi::Format::RGBA8Unorm, rtStorageUsage, "RT_ShadowHist1",
                shadowHistoryTex_[1], shadowHistoryView_[1]);
    CreateTex2D(device_, fullWidth_, fullHeight_, rhi::Format::RGBA8Unorm, rtStorageUsage, "RT_ShadowFinal",
                shadowFinalTex_, shadowFinalView_);

    // 3. RTAO (Trace resolution + full-res output)
    CreateTex2D(device_, traceWidth_, traceHeight_, rhi::Format::RGBA8Unorm, rtStorageUsage, "RT_AoRaw", aoRawTex_,
                aoRawView_);
    CreateTex2D(device_, traceWidth_, traceHeight_, rhi::Format::RGBA8Unorm, rtStorageUsage, "RT_AoScratch",
                aoScratchTex_, aoScratchView_);
    CreateTex2D(device_, traceWidth_, traceHeight_, rhi::Format::RGBA8Unorm, rtStorageUsage, "RT_AoHist0",
                aoHistoryTex_[0], aoHistoryView_[0]);
    CreateTex2D(device_, traceWidth_, traceHeight_, rhi::Format::RGBA8Unorm, rtStorageUsage, "RT_AoHist1",
                aoHistoryTex_[1], aoHistoryView_[1]);
    CreateTex2D(device_, fullWidth_, fullHeight_, rhi::Format::RGBA8Unorm, rtStorageUsage, "RT_AoFinal", aoFinalTex_,
                aoFinalView_);

    // 4. RT Reflections (Trace resolution HDR)
    CreateTex2D(device_, traceWidth_, traceHeight_, rhi::Format::RGBA16Float, rtStorageUsage, "RT_ReflRaw", reflRawTex_,
                reflRawView_);
    CreateTex2D(device_, traceWidth_, traceHeight_, rhi::Format::RGBA16Float, rtStorageUsage, "RT_ReflScratch",
                reflScratchTex_, reflScratchView_);
    CreateTex2D(device_, traceWidth_, traceHeight_, rhi::Format::RGBA16Float, rtStorageUsage, "RT_ReflHist0",
                reflHistoryTex_[0], reflHistoryView_[0]);
    CreateTex2D(device_, traceWidth_, traceHeight_, rhi::Format::RGBA16Float, rtStorageUsage, "RT_ReflHist1",
                reflHistoryTex_[1], reflHistoryView_[1]);

    // 5. Progressive Path Tracer FP32 Accumulation Buffer
    uint64_t accumBytes{static_cast<uint64_t>(fullWidth_) * fullHeight_ * sizeof(glm::vec4)};
    const uint64_t maxStorageBytes = device_->Capabilities().maxStorageBufferBindingSize > 0
                                         ? device_->Capabilities().maxStorageBufferBindingSize
                                         : (128ULL * 1024ULL * 1024ULL);
    if (accumBytes > maxStorageBytes) {
        BGL_LOG_WARN("[RayTracingPass] Requested pathAccumBuffer ({} bytes) exceeds device limit ({} bytes); clamping",
                     accumBytes, maxStorageBytes);
        accumBytes = std::max<uint64_t>(sizeof(glm::vec4), maxStorageBytes & ~uint64_t{15});
    }
    if (auto accRes = device_->CreateBuffer({
            .label = "RT_PathAccum_SSBO",
            .size = accumBytes,
            .usage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopyDst,
        });
        accRes) {
        pathAccumBuffer_ = std::move(*accRes);
        pathAccumBytes_ = accumBytes;
        core::MemoryTracker::Instance().TrackBufferAlloc(pathAccumBytes_);
    }

    core::MemoryTracker::Instance().TrackTextureAlloc(
        CalcRtTargetTrackedBytes(fullWidth_, fullHeight_, traceWidth_, traceHeight_));

    RebuildPassBindGroups();
}

void RayTracingPass::RebuildPassBindGroups() {
    shadowTraceBg_.Reset();
    aoTraceBg_.Reset();
    reflTraceBg_.Reset();
    pathTraceBg_.Reset();
    compositeReflBg_.Reset();
    pathPresentBg_.Reset();
    shadowBgs_.Reset();
    aoBgs_.Reset();
    reflBgs_.Reset();

    if (!device_ || !device_->IsValid() || !passUniformBuffer_ || !compositeUniformBuffer_ || !envCubemapView_ ||
        !defaultSampler_ || !linearSampler_ || !pathAccumBuffer_) {
        return;
    }

    const rhi::BindGroupEntry dynUbo{
        rhi::BindGroupEntry::Buffer(0, passUniformBuffer_.Get(), 0, sizeof(RtPassUniforms))};

    if (gbufferDepthView_ && gbufferNormalRoughnessView_) {
        const rhi::BindGroupEntry depthEntry{rhi::BindGroupEntry::TextureView(1, gbufferDepthView_.Get())};
        const rhi::BindGroupEntry normRoughEntry =
            rhi::BindGroupEntry::TextureView(2, gbufferNormalRoughnessView_.Get());

        if (trace8Bgl_) {
            if (shadowRawView_) {
                shadowTraceBg_ = MakeBindGroup(
                    device_, trace8Bgl_.Get(),
                    std::array<rhi::BindGroupEntry, 4>{dynUbo, depthEntry, normRoughEntry,
                                                       rhi::BindGroupEntry::TextureView(3, shadowRawView_.Get())},
                    "RT_ShadowTrace_BG");
            }
            if (aoRawView_) {
                aoTraceBg_ = MakeBindGroup(
                    device_, trace8Bgl_.Get(),
                    std::array<rhi::BindGroupEntry, 4>{dynUbo, depthEntry, normRoughEntry,
                                                       rhi::BindGroupEntry::TextureView(3, aoRawView_.Get())},
                    "RT_AoTrace_BG");
            }
        }

        if (reflBgl_ && gbufferAlbedoMetallicView_ && reflRawView_) {
            reflTraceBg_ = MakeBindGroup(device_, reflBgl_.Get(),
                                         std::array<rhi::BindGroupEntry, 7>{
                                             dynUbo, depthEntry, normRoughEntry,
                                             rhi::BindGroupEntry::TextureView(3, gbufferAlbedoMetallicView_.Get()),
                                             rhi::BindGroupEntry::Sampler(4, defaultSampler_),
                                             rhi::BindGroupEntry::TextureView(5, envCubemapView_),
                                             rhi::BindGroupEntry::TextureView(6, reflRawView_.Get())},
                                         "RT_ReflTrace_BG");
        }

        // Unified Denoise bind group builder for 8-bit (Shadow/AO) and 16-bit HDR (Reflections)
        auto buildDenoiseSet = [&](rhi::BindGroupLayoutHandle bgl, rhi::TextureViewHandle rawV,
                                   rhi::TextureViewHandle scratchV, const std::array<TextureViewHandle, 2>& histV,
                                   rhi::TextureViewHandle finalV, const char* tag, DenoiseBindGroupSet& outSet) {
            if (!bgl || !rawV || !scratchV || !histV[0] || !histV[1]) {
                return;
            }
            auto makeStep = [&](rhi::TextureViewHandle srcV, rhi::TextureViewHandle histPrevV,
                                rhi::TextureViewHandle dstV, const char* step) {
                const std::string lbl{std::string{"RT_"} + tag + step};
                return MakeBindGroup(device_, bgl,
                                     std::array<rhi::BindGroupEntry, 6>{dynUbo, depthEntry, normRoughEntry,
                                                                        rhi::BindGroupEntry::TextureView(3, srcV),
                                                                        rhi::BindGroupEntry::TextureView(4, histPrevV),
                                                                        rhi::BindGroupEntry::TextureView(5, dstV)},
                                     lbl);
            };
            for (uint32_t h{0}; h < 2u; ++h) {
                const uint32_t prevH{1u - h};
                outSet.temporal[h] = makeStep(rawV, histV[prevH].Get(), histV[h].Get(), "_Temporal");
                outSet.atrousStep1[h] = makeStep(histV[h].Get(), histV[h].Get(), rawV, "_Atrous1");
            }
            outSet.atrousStep2 = makeStep(rawV, rawV, scratchV, "_Atrous2");
            outSet.atrousStep3 = makeStep(scratchV, scratchV, rawV, "_Atrous3");
            if (finalV) {
                outSet.upsample = makeStep(rawV, rawV, finalV, "_Upsample");
            }
        };

        buildDenoiseSet(denoise8Bgl_.Get(), shadowRawView_.Get(), shadowScratchView_.Get(), shadowHistoryView_,
                        shadowFinalView_.Get(), "Shadow8", shadowBgs_);
        buildDenoiseSet(denoise8Bgl_.Get(), aoRawView_.Get(), aoScratchView_.Get(), aoHistoryView_, aoFinalView_.Get(),
                        "Ao8", aoBgs_);
        buildDenoiseSet(denoise16Bgl_.Get(), reflRawView_.Get(), reflScratchView_.Get(), reflHistoryView_, nullptr,
                        "Refl16", reflBgs_);

        if (compositeBgl_ && reflRawView_) {
            const std::array<rhi::BindGroupEntry, 5> compEntries{{
                rhi::BindGroupEntry::Buffer(0, compositeUniformBuffer_.Get(), 0, sizeof(RtCompositeUniforms)),
                rhi::BindGroupEntry::Sampler(1, linearSampler_.Get()),
                rhi::BindGroupEntry::TextureView(2, reflRawView_.Get()),
                rhi::BindGroupEntry::TextureView(3, gbufferDepthView_.Get()),
                rhi::BindGroupEntry::Buffer(4, pathAccumBuffer_.Get(), 0, pathAccumBytes_),
            }};
            compositeReflBg_ = MakeBindGroup(device_, compositeBgl_.Get(), compEntries, "RT_CompositeRefl_BG");
            pathPresentBg_ = MakeBindGroup(device_, compositeBgl_.Get(), compEntries, "RT_PathPresent_BG");
        }
    }

    if (pathTraceBgl_) {
        pathTraceBg_ = MakeBindGroup(device_, pathTraceBgl_.Get(),
                                     std::array<rhi::BindGroupEntry, 4>{
                                         dynUbo, rhi::BindGroupEntry::Sampler(1, defaultSampler_),
                                         rhi::BindGroupEntry::TextureView(2, envCubemapView_),
                                         rhi::BindGroupEntry::Buffer(3, pathAccumBuffer_.Get(), 0, pathAccumBytes_)},
                                     "RT_PathTrace_BG");
    }
}

void RayTracingPass::ReleaseResolutionTargets() noexcept {
    ++targetGeneration_;
    shadowTraceBg_.Reset();
    aoTraceBg_.Reset();
    reflTraceBg_.Reset();
    pathTraceBg_.Reset();
    compositeReflBg_.Reset();
    pathPresentBg_.Reset();
    shadowBgs_.Reset();
    aoBgs_.Reset();
    reflBgs_.Reset();

    if (fullWidth_ > 0 && fullHeight_ > 0) {
        core::MemoryTracker::Instance().TrackTextureFree(
            CalcRtTargetTrackedBytes(fullWidth_, fullHeight_, traceWidth_, traceHeight_));
    }

    gbufferNormalRoughnessView_.Reset();
    gbufferNormalRoughnessTex_.Reset();
    gbufferAlbedoMetallicView_.Reset();
    gbufferAlbedoMetallicTex_.Reset();
    gbufferDepthView_.Reset();
    gbufferDepthTex_.Reset();

    shadowRawView_.Reset();
    shadowRawTex_.Reset();
    shadowScratchView_.Reset();
    shadowScratchTex_.Reset();
    for (size_t i{0}; i < 2; ++i) {
        shadowHistoryView_[i].Reset();
        shadowHistoryTex_[i].Reset();
        aoHistoryView_[i].Reset();
        aoHistoryTex_[i].Reset();
        reflHistoryView_[i].Reset();
        reflHistoryTex_[i].Reset();
    }
    shadowFinalView_.Reset();
    shadowFinalTex_.Reset();
    aoRawView_.Reset();
    aoRawTex_.Reset();
    aoScratchView_.Reset();
    aoScratchTex_.Reset();
    aoFinalView_.Reset();
    aoFinalTex_.Reset();
    reflRawView_.Reset();
    reflRawTex_.Reset();
    reflScratchView_.Reset();
    reflScratchTex_.Reset();

    if (pathAccumBuffer_) {
        core::MemoryTracker::Instance().TrackBufferFree(pathAccumBytes_);
        pathAccumBuffer_.Reset();
    }
    pathAccumBytes_ = 0;
    fullWidth_ = 0;
    fullHeight_ = 0;
    traceWidth_ = 0;
    traceHeight_ = 0;
}

} // namespace bgl::gpu
