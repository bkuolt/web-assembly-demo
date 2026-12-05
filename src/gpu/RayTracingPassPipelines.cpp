/**
 * @file RayTracingPassPipelines.cpp
 * @brief Pipeline compilation, bind group layouts, lifecycle, and shader hot-reload for RayTracingPass.
 */
#include "core/Log.hpp"
#include "core/MemoryTracker.hpp"
#include "gpu/DrawHelpers.hpp"
#include "gpu/RayTracingPass.hpp"
#include "gpu/ShaderManager.hpp"
#include <array>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace bgl::gpu {

namespace {

[[nodiscard]] BindGroupLayoutHandle MakeBgl(rhi::Device* device, std::span<const rhi::BindGroupLayoutEntry> entries,
                                            std::string_view label) {
    if (auto res{device->CreateBindGroupLayout({.label = label, .entries = entries})}; res) {
        return std::move(*res);
    }
    return {};
}

[[nodiscard]] PipelineLayoutHandle MakePl(rhi::Device* device, std::span<const rhi::BindGroupLayoutHandle> bgls,
                                          std::string_view label) {
    if (auto res{device->CreatePipelineLayout({.label = label, .bindGroupLayouts = bgls})}; res) {
        return std::move(*res);
    }
    return {};
}

[[nodiscard]] core::Result<ComputePipelineHandle> MakeComputePipe(rhi::Device* device, rhi::PipelineLayoutHandle layout,
                                                                  rhi::ShaderHandle mod, std::string_view entry,
                                                                  std::string_view label) {
    return device->CreateComputePipeline({
        .label = label,
        .layout = layout,
        .shader = mod,
        .entryPoint = entry,
    });
}

} // namespace

core::Result<void> RayTracingPass::CreateLayoutsAndBuffers(rhi::PipelineLayoutHandle mainPipelineLayout,
                                                           const RayTracingScene& rtScene) {
    mainPipelineLayout_ = mainPipelineLayout;
    sceneBgl_ = rtScene.GetSceneBindGroupLayout();
    bindlessActive_ = rtScene.HasBindlessTextures() && static_cast<bool>(rtScene.GetBindlessTexturesBgl());

    auto makeBuffer = [&](uint64_t size, rhi::BufferUsage usage, std::string_view lbl,
                          bool trackAlloc) -> BufferHandle {
        auto res = device_->CreateBuffer({
            .label = lbl,
            .size = size,
            .usage = usage,
        });
        if (!res) {
            return {};
        }
        if (trackAlloc) {
            core::MemoryTracker::Instance().TrackBufferAlloc(size);
        }
        return std::move(*res);
    };

    constexpr auto kUboUsage{rhi::BufferUsage::Uniform | rhi::BufferUsage::CopyDst | rhi::BufferUsage::CpuRing};
    passUniformBuffer_ =
        makeBuffer(static_cast<uint64_t>(kMaxUniformSlots) * kUniformSlotStride, kUboUsage, "RT_PassUniformRing", true);
    compositeUniformBuffer_ = makeBuffer(sizeof(RtCompositeUniforms), kUboUsage, "RT_CompositeUniforms", true);
    if (!passUniformBuffer_ || !compositeUniformBuffer_) {
        return std::unexpected("Failed to create RayTracingPass uniform buffers");
    }

    if (auto sampRes = device_->CreateSampler({
            .label = "RT_LinearSampler",
            .addressModeU = rhi::AddressMode::ClampToEdge,
            .addressModeV = rhi::AddressMode::ClampToEdge,
            .addressModeW = rhi::AddressMode::ClampToEdge,
            .magFilter = rhi::FilterMode::Linear,
            .minFilter = rhi::FilterMode::Linear,
            .mipmapFilter = rhi::FilterMode::Nearest,
            .maxAnisotropy = 1,
        });
        sampRes) {
        linearSampler_ = std::move(*sampRes);
    }

    auto makeSecondaryPl = [&](rhi::BindGroupLayoutHandle passBgl, std::string_view stdLbl,
                               std::string_view bindlessLbl) {
        if (bindlessActive_) {
            const std::array<rhi::BindGroupLayoutHandle, 3> pls{passBgl, sceneBgl_, rtScene.GetBindlessTexturesBgl()};
            return MakePl(device_, pls, bindlessLbl);
        }
        const std::array<rhi::BindGroupLayoutHandle, 2> pls{passBgl, sceneBgl_};
        return MakePl(device_, pls, stdLbl);
    };

    // 1. trace8Bgl (Shadows & AO): UBO(dyn) + Depth + NormalRoughness + StorageRGBA8
    {
        const std::array<rhi::BindGroupLayoutEntry, 4> e{{
            rhi::BindGroupLayoutEntry::UniformBuffer(0, rhi::ShaderStage::Compute, true, sizeof(RtPassUniforms)),
            rhi::BindGroupLayoutEntry::Texture(1, rhi::ShaderStage::Compute, rhi::TextureSampleType::Depth),
            rhi::BindGroupLayoutEntry::Texture(2, rhi::ShaderStage::Compute, rhi::TextureSampleType::Float),
            rhi::BindGroupLayoutEntry::StorageTexture(3, rhi::ShaderStage::Compute, rhi::Format::RGBA8Unorm),
        }};
        trace8Bgl_ = MakeBgl(device_, e, "RT_Trace8_BGL");
        const std::array<rhi::BindGroupLayoutHandle, 2> pls{trace8Bgl_.Get(), sceneBgl_};
        trace8Pl_ = MakePl(device_, pls, "RT_Trace8_PL");
    }

    // 2. reflBgl: UBO(dyn) + Depth + NormalRoughness + AlbedoMetallic + Sampler + EnvCube + StorageRGBA16F
    {
        const std::array<rhi::BindGroupLayoutEntry, 7> e{{
            rhi::BindGroupLayoutEntry::UniformBuffer(0, rhi::ShaderStage::Compute, true, sizeof(RtPassUniforms)),
            rhi::BindGroupLayoutEntry::Texture(1, rhi::ShaderStage::Compute, rhi::TextureSampleType::Depth),
            rhi::BindGroupLayoutEntry::Texture(2, rhi::ShaderStage::Compute, rhi::TextureSampleType::Float),
            rhi::BindGroupLayoutEntry::Texture(3, rhi::ShaderStage::Compute, rhi::TextureSampleType::Float),
            rhi::BindGroupLayoutEntry::Sampler(4, rhi::ShaderStage::Compute, rhi::SamplerBindingType::Filtering),
            rhi::BindGroupLayoutEntry::Texture(5, rhi::ShaderStage::Compute, rhi::TextureSampleType::Float,
                                               rhi::TextureViewDimension::ViewCube),
            rhi::BindGroupLayoutEntry::StorageTexture(6, rhi::ShaderStage::Compute, rhi::Format::RGBA16Float),
        }};
        reflBgl_ = MakeBgl(device_, e, "RT_Refl_BGL");
        reflPl_ = makeSecondaryPl(reflBgl_.Get(), "RT_Refl_PL", "RT_ReflBindless_PL");
    }

    // 3. denoise8Bgl & denoise16Bgl: UBO(dyn) + Depth + NormalRoughness + srcTex + historyTex + dstStorage
    auto makeDenoiseLayout = [&](rhi::Format storageFmt, std::string_view bglLbl, std::string_view plLbl,
                                 BindGroupLayoutHandle& outBgl, PipelineLayoutHandle& outPl) {
        const std::array<rhi::BindGroupLayoutEntry, 6> e{{
            rhi::BindGroupLayoutEntry::UniformBuffer(0, rhi::ShaderStage::Compute, true, sizeof(RtPassUniforms)),
            rhi::BindGroupLayoutEntry::Texture(1, rhi::ShaderStage::Compute, rhi::TextureSampleType::Depth),
            rhi::BindGroupLayoutEntry::Texture(2, rhi::ShaderStage::Compute, rhi::TextureSampleType::Float),
            rhi::BindGroupLayoutEntry::Texture(3, rhi::ShaderStage::Compute, rhi::TextureSampleType::Float),
            rhi::BindGroupLayoutEntry::Texture(4, rhi::ShaderStage::Compute, rhi::TextureSampleType::Float),
            rhi::BindGroupLayoutEntry::StorageTexture(5, rhi::ShaderStage::Compute, storageFmt),
        }};
        outBgl = MakeBgl(device_, e, bglLbl);
        const std::array<rhi::BindGroupLayoutHandle, 1> pls{outBgl.Get()};
        outPl = MakePl(device_, pls, plLbl);
    };
    makeDenoiseLayout(rhi::Format::RGBA8Unorm, "RT_Denoise8_BGL", "RT_Denoise8_PL", denoise8Bgl_, denoise8Pl_);
    makeDenoiseLayout(rhi::Format::RGBA16Float, "RT_Denoise16_BGL", "RT_Denoise16_PL", denoise16Bgl_, denoise16Pl_);

    // 4. compositeBgl: UBO + Sampler + reflTex + Depth + pathAccum SSBO
    {
        const std::array<rhi::BindGroupLayoutEntry, 5> e{{
            rhi::BindGroupLayoutEntry::UniformBuffer(0, rhi::ShaderStage::Fragment, false, sizeof(RtCompositeUniforms)),
            rhi::BindGroupLayoutEntry::Sampler(1, rhi::ShaderStage::Fragment, rhi::SamplerBindingType::Filtering),
            rhi::BindGroupLayoutEntry::Texture(2, rhi::ShaderStage::Fragment, rhi::TextureSampleType::Float),
            rhi::BindGroupLayoutEntry::Texture(3, rhi::ShaderStage::Fragment, rhi::TextureSampleType::Depth),
            rhi::BindGroupLayoutEntry::StorageBuffer(4, rhi::ShaderStage::Fragment, true, false, sizeof(glm::vec4)),
        }};
        compositeBgl_ = MakeBgl(device_, e, "RT_Composite_BGL");
        const std::array<rhi::BindGroupLayoutHandle, 1> plc{compositeBgl_.Get()};
        compositePl_ = MakePl(device_, plc, "RT_Composite_PL");
    }

    // 5. pathTraceBgl: UBO(dyn) + Sampler + EnvCube + pathAccum(rw)
    {
        const std::array<rhi::BindGroupLayoutEntry, 4> e{{
            rhi::BindGroupLayoutEntry::UniformBuffer(0, rhi::ShaderStage::Compute, true, sizeof(RtPassUniforms)),
            rhi::BindGroupLayoutEntry::Sampler(1, rhi::ShaderStage::Compute, rhi::SamplerBindingType::Filtering),
            rhi::BindGroupLayoutEntry::Texture(2, rhi::ShaderStage::Compute, rhi::TextureSampleType::Float,
                                               rhi::TextureViewDimension::ViewCube),
            rhi::BindGroupLayoutEntry::StorageBuffer(3, rhi::ShaderStage::Compute, false, false, sizeof(glm::vec4)),
        }};
        pathTraceBgl_ = MakeBgl(device_, e, "RT_PathTrace_BGL");
        pathTracePl_ = makeSecondaryPl(pathTraceBgl_.Get(), "RT_PathTrace_PL", "RT_PathTraceBindless_PL");
    }

    if (supportsTimestampQueries_) {
        if (auto qRes = device_->CreateQuerySet({
                .label = "RT_TimestampQuerySet",
                .type = rhi::QueryType::Timestamp,
                .count = 4u,
            });
            qRes) {
            timestampQuerySet_ = std::move(*qRes);
        }

        timestampResolveBuf_ =
            makeBuffer(4u * sizeof(uint64_t), rhi::BufferUsage::QueryResolve | rhi::BufferUsage::CopySrc,
                       "RT_TimestampResolve", false);
        timestampReadbackBuf_ = makeBuffer(4u * sizeof(uint64_t), rhi::BufferUsage::CopyDst | rhi::BufferUsage::MapRead,
                                           "RT_TimestampReadback", false);

        timestampPeriodNs_ = device_->Capabilities().timestampPeriodNs;
        if (timestampPeriodNs_ <= 0.0f) {
            timestampPeriodNs_ = 1.0f;
        }
    }

    if (!trace8Bgl_ || !trace8Pl_ || !reflBgl_ || !reflPl_ || !denoise8Bgl_ || !denoise8Pl_ || !denoise16Bgl_ ||
        !denoise16Pl_ || !compositeBgl_ || !compositePl_ || !pathTraceBgl_ || !pathTracePl_) {
        return std::unexpected("Failed to create one or more RayTracingPass layouts");
    }
    return {};
}

core::Result<void> RayTracingPass::CreatePipelines(bool validateScope, bool allowBindlessFallback) {
    auto compile = [&](std::string_view file, std::string_view lbl) {
        return ShaderManager::Instance().LoadAndCompile(device_, file, lbl, validateScope);
    };

    auto gbufMod{compile("rt_gbuffer.wgsl", "RT_GBuffer_WGSL")};
    auto shdMod{compile("rt_shadows.wgsl", "RT_Shadows_WGSL")};
    auto aoMod{compile("rt_ao.wgsl", "RT_AO_WGSL")};
    auto den8Mod{compile("rt_denoise.wgsl", "RT_Denoise8_WGSL")};
    auto den16Mod{compile("rt_denoise_hdr.wgsl", "RT_Denoise16_WGSL")};
    auto compMod{compile("rt_composite.wgsl", "RT_Composite_WGSL")};

    if (!gbufMod || !shdMod || !aoMod || !den8Mod || !den16Mod || !compMod) {
        return std::unexpected("Failed to compile core desktop RayTracing shaders");
    }

    auto reflMod{compile(bindlessActive_ ? "rt_reflections_bindless.wgsl" : "rt_reflections.wgsl", "RT_Refl_WGSL")};
    auto ptMod{compile(bindlessActive_ ? "rt_pathtrace_bindless.wgsl" : "rt_pathtrace.wgsl", "RT_PathTrace_WGSL")};

    // Graceful fallback to non-bindless shaders if driver/naga rejects binding_array at compile time
    if ((!reflMod || !ptMod) && bindlessActive_ && allowBindlessFallback) {
        BGL_LOG_WARN("Bindless RT shader compilation failed; falling back to non-bindless secondary hit shading");
        bindlessActive_ = false;
        const std::array<rhi::BindGroupLayoutHandle, 2> rPls{reflBgl_.Get(), sceneBgl_};
        reflPl_ = MakePl(device_, rPls, "RT_Refl_PL");
        const std::array<rhi::BindGroupLayoutHandle, 2> pPls{pathTraceBgl_.Get(), sceneBgl_};
        pathTracePl_ = MakePl(device_, pPls, "RT_PathTrace_PL");
        reflMod = compile("rt_reflections.wgsl", "RT_Refl_WGSL");
        ptMod = compile("rt_pathtrace.wgsl", "RT_PathTrace_WGSL");
    }
    if (!reflMod || !ptMod) {
        return std::unexpected("Failed to compile RT reflection/pathtrace shaders");
    }

    // 1. G-Buffer pipelines (2 color attachments: RGBA16Float + RGBA8Unorm, Depth32Float)
    VertexAndInstanceLayoutStorage layoutStorage;
    FillVertexAndInstanceLayouts(layoutStorage);

    const std::array<rhi::ColorTargetState, 2> gbufTargets{{
        {.format = rhi::Format::RGBA16Float, .writeMask = rhi::ColorWriteMask::All},
        {.format = rhi::Format::RGBA8Unorm, .writeMask = rhi::ColorWriteMask::All},
    }};
    const rhi::DepthStencilState gbufDepth{
        .format = rhi::Format::Depth32Float,
        .depthWriteEnabled = true,
        .depthCompare = rhi::CompareOp::LessEqual,
    };

    auto nextGbuf = device_->CreateRenderPipeline({
        .label = "RT_GBufferPipeline",
        .layout = mainPipelineLayout_,
        .vertexShader = gbufMod->Get(),
        .vertexEntry = "vs_gbuffer",
        .vertexBuffers = layoutStorage.layouts,
        .fragmentShader = gbufMod->Get(),
        .fragmentEntry = "fs_gbuffer",
        .colorTargets = gbufTargets,
        .depthStencil = gbufDepth,
        .topology = rhi::Topology::TriangleList,
        .frontFace = rhi::FrontFace::CCW,
        .cullMode = rhi::CullMode::None,
        .sampleCount = 1,
    });
    auto nextGbufBack = device_->CreateRenderPipeline({
        .label = "RT_GBufferBackCulledPipeline",
        .layout = mainPipelineLayout_,
        .vertexShader = gbufMod->Get(),
        .vertexEntry = "vs_gbuffer",
        .vertexBuffers = layoutStorage.layouts,
        .fragmentShader = gbufMod->Get(),
        .fragmentEntry = "fs_gbuffer",
        .colorTargets = gbufTargets,
        .depthStencil = gbufDepth,
        .topology = rhi::Topology::TriangleList,
        .frontFace = rhi::FrontFace::CCW,
        .cullMode = rhi::CullMode::Back,
        .sampleCount = 1,
    });
    if (!nextGbuf || !nextGbufBack) {
        return std::unexpected("Failed to create RT G-Buffer render pipelines");
    }

    // 2. Compute pipelines
    auto shdPipe{MakeComputePipe(device_, trace8Pl_.Get(), shdMod->Get(), "cs_rt_shadows", "RT_ShadowsPipeline")};
    auto aoPipe{MakeComputePipe(device_, trace8Pl_.Get(), aoMod->Get(), "cs_rt_ao", "RT_AOPipeline")};
    auto reflPipe{MakeComputePipe(device_, reflPl_.Get(), reflMod->Get(), "cs_rt_reflections", "RT_ReflPipeline")};
    auto tmp8Pipe =
        MakeComputePipe(device_, denoise8Pl_.Get(), den8Mod->Get(), "cs_temporal_8", "RT_Temporal8Pipeline");
    auto atr8Pipe{MakeComputePipe(device_, denoise8Pl_.Get(), den8Mod->Get(), "cs_atrous_8", "RT_Atrous8Pipeline")};
    auto up8Pipe{MakeComputePipe(device_, denoise8Pl_.Get(), den8Mod->Get(), "cs_upsample_8", "RT_Upsample8Pipeline")};
    auto tmp16Pipe =
        MakeComputePipe(device_, denoise16Pl_.Get(), den16Mod->Get(), "cs_temporal_16", "RT_Temporal16Pipeline");
    auto atr16Pipe =
        MakeComputePipe(device_, denoise16Pl_.Get(), den16Mod->Get(), "cs_atrous_16", "RT_Atrous16Pipeline");
    auto ptPipe{MakeComputePipe(device_, pathTracePl_.Get(), ptMod->Get(), "cs_pathtrace", "RT_PathTracePipeline")};

    if (!shdPipe || !aoPipe || !reflPipe || !tmp8Pipe || !atr8Pipe || !up8Pipe || !tmp16Pipe || !atr16Pipe || !ptPipe) {
        return std::unexpected("Failed to create one or more RT compute pipelines");
    }

    // 3. Fullscreen composite / path-trace present pipelines targeting HDR RGBA16Float
    const rhi::BlendState reflBlend{
        .color = {.operation = rhi::BlendOp::Add,
                  .srcFactor = rhi::BlendFactor::One,
                  .dstFactor = rhi::BlendFactor::One},
        .alpha = {.operation = rhi::BlendOp::Add,
                  .srcFactor = rhi::BlendFactor::Zero,
                  .dstFactor = rhi::BlendFactor::One},
    };
    const std::array<rhi::ColorTargetState, 1> compTargets{{
        {.format = rhi::Format::RGBA16Float, .blend = reflBlend, .writeMask = rhi::ColorWriteMask::All},
    }};
    auto nextCompRefl = device_->CreateRenderPipeline({
        .label = "RT_CompositeReflPipeline",
        .layout = compositePl_.Get(),
        .vertexShader = compMod->Get(),
        .vertexEntry = "vs_rt_fullscreen",
        .fragmentShader = compMod->Get(),
        .fragmentEntry = "fs_rt_composite_refl",
        .colorTargets = compTargets,
        .topology = rhi::Topology::TriangleList,
        .cullMode = rhi::CullMode::None,
        .sampleCount = 1,
    });

    const std::array<rhi::ColorTargetState, 1> ptTargets{{
        {.format = rhi::Format::RGBA16Float, .writeMask = rhi::ColorWriteMask::All},
    }};
    auto nextPtPresent = device_->CreateRenderPipeline({
        .label = "RT_PathTracePresentPipeline",
        .layout = compositePl_.Get(),
        .vertexShader = compMod->Get(),
        .vertexEntry = "vs_rt_fullscreen",
        .fragmentShader = compMod->Get(),
        .fragmentEntry = "fs_rt_pathtrace_present",
        .colorTargets = ptTargets,
        .topology = rhi::Topology::TriangleList,
        .cullMode = rhi::CullMode::None,
        .sampleCount = 1,
    });

    if (!nextCompRefl || !nextPtPresent) {
        return std::unexpected("Failed to create RT composite/present render pipelines");
    }

    gbufferPipeline_ = std::move(*nextGbuf);
    gbufferBackCulledPipeline_ = std::move(*nextGbufBack);
    shadowPipeline_ = std::move(*shdPipe);
    aoPipeline_ = std::move(*aoPipe);
    reflPipeline_ = std::move(*reflPipe);
    temporal8Pipeline_ = std::move(*tmp8Pipe);
    atrous8Pipeline_ = std::move(*atr8Pipe);
    upsample8Pipeline_ = std::move(*up8Pipe);
    temporal16Pipeline_ = std::move(*tmp16Pipe);
    atrous16Pipeline_ = std::move(*atr16Pipe);
    pathTracePipeline_ = std::move(*ptPipe);
    compositeReflPipeline_ = std::move(*nextCompRefl);
    pathTracePresentPipeline_ = std::move(*nextPtPresent);
    return {};
}

core::Result<void> RayTracingPass::Initialize(rhi::Device* device, rhi::PipelineLayoutHandle mainPipelineLayout,
                                              rhi::BindGroupLayoutHandle perDrawBgl,
                                              rhi::BindGroupHandle dummySkinBindGroup, const RayTracingScene& rtScene,
                                              rhi::TextureViewHandle envCubemapView, rhi::SamplerHandle defaultSampler,
                                              rhi::TextureViewHandle fallbackWhiteView, bool supportsTimestampQueries) {
    Shutdown();
    device_ = device;
    mainPipelineLayout_ = mainPipelineLayout;
    dummySkinBindGroup_ = dummySkinBindGroup;
    envCubemapView_ = envCubemapView;
    defaultSampler_ = defaultSampler;
    fallbackWhiteView_ = fallbackWhiteView;
    supportsTimestampQueries_ = supportsTimestampQueries;

    if (!device_ || !device_->IsValid() || !mainPipelineLayout || !perDrawBgl || !dummySkinBindGroup ||
        !rtScene.IsInitialized()) {
        return std::unexpected("Cannot initialize RayTracingPass with invalid device or RT scene");
    }

    gbufferPerDrawRing_.Initialize(device_, perDrawBgl, "RT_GbufferPerDrawRing");
    if (auto res{gbufferInstanceBuffer_.Initialize(device_, 256, "RT_GbufferInstanceBuf")}; !res) {
        Shutdown();
        return res;
    }

    if (auto res{CreateLayoutsAndBuffers(mainPipelineLayout, rtScene)}; !res) {
        Shutdown();
        return res;
    }
    if (auto res{CreatePipelines(false, true)}; !res) {
        Shutdown();
        return res;
    }
    initialized_ = true;
    BGL_LOG_INFO("Desktop RayTracingPass initialized (G-Buffer + RT Shadows + RTAO + RT Reflections + "
                 "Temporal/A-Trous Denoiser + Progressive Path Tracer, Bindless={})",
                 bindlessActive_ ? "YES" : "NO");
    return {};
}

core::Result<void> RayTracingPass::ReloadShaders(std::span<const std::string> modifiedVirtualPaths) {
    if (!initialized_ || !device_ || !device_->IsValid()) {
        return {};
    }
    bool needReload{false};
    for (const auto& p : modifiedVirtualPaths) {
        if (p.starts_with("rt_") || p.starts_with("common/rt_")) {
            needReload = true;
            break;
        }
    }
    if (!needReload) {
        return {};
    }
    if (auto res{CreatePipelines(true, false)}; !res) {
        return res;
    }
    pathSampleIndex_ = 0;
    return {};
}

void RayTracingPass::Shutdown() noexcept {
    if (timestampMapState_) {
        timestampMapState_->alive.store(false, std::memory_order_release);
        timestampMapState_->owner = nullptr;
    }
    if (device_ && device_->IsValid() && timestampMapState_ &&
        timestampMapState_->inFlight.load(std::memory_order_acquire)) {
        device_->WaitIdle();
    }
    ReleaseResolutionTargets();
    gbufferPerDrawRing_.Shutdown();
    gbufferInstanceBuffer_.Shutdown();
    gbufferDrawsScratch_.clear();
    gbufferPerDrawScratch_.clear();
    gbufferInstanceTransformsScratch_.clear();

    if (passUniformBuffer_) {
        core::MemoryTracker::Instance().TrackBufferFree(static_cast<size_t>(kMaxUniformSlots) * kUniformSlotStride);
        passUniformBuffer_.Reset();
    }
    if (compositeUniformBuffer_) {
        core::MemoryTracker::Instance().TrackBufferFree(sizeof(RtCompositeUniforms));
        compositeUniformBuffer_.Reset();
    }

    timestampReadbackBuf_.Reset();
    timestampResolveBuf_.Reset();
    timestampQuerySet_.Reset();
    timestampMapState_.reset();
    timestampDataWritten_ = false;
    timestampCopyQueued_ = false;
    timestampHasPrePass_ = false;
    timestampHasPostPass_ = false;
    lastGpuMs_ = 0.0f;

    linearSampler_.Reset();
    pathTracePresentPipeline_.Reset();
    compositeReflPipeline_.Reset();
    pathTracePipeline_.Reset();
    atrous16Pipeline_.Reset();
    temporal16Pipeline_.Reset();
    upsample8Pipeline_.Reset();
    atrous8Pipeline_.Reset();
    temporal8Pipeline_.Reset();
    reflPipeline_.Reset();
    aoPipeline_.Reset();
    shadowPipeline_.Reset();
    gbufferBackCulledPipeline_.Reset();
    gbufferPipeline_.Reset();

    pathTracePl_.Reset();
    pathTraceBgl_.Reset();
    compositePl_.Reset();
    compositeBgl_.Reset();
    denoise16Pl_.Reset();
    denoise16Bgl_.Reset();
    denoise8Pl_.Reset();
    denoise8Bgl_.Reset();
    reflPl_.Reset();
    reflBgl_.Reset();
    trace8Pl_.Reset();
    trace8Bgl_.Reset();

    device_ = nullptr;
    mainPipelineLayout_ = nullptr;
    sceneBgl_ = nullptr;
    dummySkinBindGroup_ = nullptr;
    envCubemapView_ = nullptr;
    defaultSampler_ = nullptr;
    fallbackWhiteView_ = nullptr;
    initialized_ = false;
}

} // namespace bgl::gpu
