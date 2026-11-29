/**
 * @file Pipeline.cpp
 * @brief Core PipelineManager lifecycle, main/tonemap/mipgen pipelines, and frame render encoding via `bgl::rhi`.
 */
#include "gpu/Pipeline.hpp"
#include "core/Log.hpp"
#include "core/MemoryTracker.hpp"
#include "gpu/DrawHelpers.hpp"
#include "gpu/PipelineHelpers.hpp"
#include "gpu/ShaderManager.hpp"
#include "scene/Scene.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <span>
#include <utility>

namespace bgl::gpu {
using namespace detail;

PipelineManager::~PipelineManager() {
    Shutdown();
}

void PipelineManager::Shutdown() noexcept {
    rtPass_.Shutdown();
    rtScene_.Shutdown();
    desktopRtSupported_ = false;
    cachedRtShadowView_ = nullptr;
    cachedRtShadowTargetGen_ = 0;
    cachedPostRtTargetGen_ = 0;
    framePreparedByRtPrePass_ = false;
    rtOpaqueItemsScratch_.clear();

    postProcessPass_.Shutdown();
    shadowPass_.Shutdown();
    aabbRenderer_.Shutdown();
    gpuCuller_.Shutdown();
    gpuRayPicker_.Shutdown();
    outlinePerDrawRing_.Shutdown();
    outlineInstanceBuffer_.Shutdown();
    perDrawRing_.Shutdown();
    transparentPerDrawRing_.Shutdown();
    instanceBuffer_.Shutdown();

    outlineCompBindGroup_.Reset();
    selectionMaskView_.Reset();
    selectionMaskTexture_.Reset();
    selectionMaskWidth_ = 0;
    selectionMaskHeight_ = 0;
    if (outlineCompUniformBuffer_) {
        core::MemoryTracker::Instance().TrackBufferFree(sizeof(glm::vec4) * 3u);
        outlineCompUniformBuffer_.Reset();
    }
    outlineCompPipeline_.Reset();
    outlineCompPl_.Reset();
    outlineCompBgl_.Reset();
    outlineMaskPipeline_.Reset();

    mipGenHdrPipeline_.Reset();
    mipGenNormalPipeline_.Reset();
    mipGenSrgbPipeline_.Reset();
    mipGenUnormPipeline_.Reset();
    mipGenPipelineLayout_.Reset();
    mipGenBgl_.Reset();

    dummySkinBindGroup_.Reset();
    dummySkinBuffer_.Reset();
    dummyMorphDeltaBuffer_.Reset();
    sceneGlobalsBindGroup_.Reset();

    sceneLightingBuffer_.Reset();
    ggxPrefilterUniformBuffer_.Reset();
    ggxPrefilterComputePipeline_.Reset();
    ggxPrefilterComputeBgl_.Reset();
    brdfLutComputePipeline_.Reset();
    brdfLutComputeBgl_.Reset();
    brdfLutView_.Reset();
    brdfLutTexture_.Reset();

    noMipSampler_.Reset();
    defaultSampler_.Reset();
    envCubemapView_.Reset();
    envCubemapTexture_.Reset();
    defaultBlackTextureView_.Reset();
    defaultBlackTexture_.Reset();
    defaultNormalTextureView_.Reset();
    defaultNormalTexture_.Reset();
    defaultWhiteTextureView_.Reset();
    defaultWhiteTexture_.Reset();
    wireframePipeline_.Reset();
    blendBackCulledPipeline_.Reset();
    blendPipeline_.Reset();
    opaqueBackCulledPipeline_.Reset();
    opaquePipeline_.Reset();
    mainPipelineLayout_.Reset();
    skinBgl_.Reset();
    materialBgl_.Reset();
    perDrawBgl_.Reset();
    sceneGlobalsBgl_.Reset();

    for (auto& bg : opaqueCopyMipBindGroups_) {
        bg.Reset();
    }
    for (auto& mv : opaqueCopyMipViews_) {
        mv.Reset();
    }
    opaqueColorCopyView_.Reset();
    opaqueColorCopyTexture_.Reset();
    opaqueCopyWidth_ = 0;
    opaqueCopyHeight_ = 0;
    opaqueCopyMipCount_ = 1;

    visibleItemsScratch_.clear();
    renderItemsScratch_.clear();
    drawCallsScratch_.clear();
    mainPerDrawScratch_.clear();
    frameInstanceTransformsScratch_.clear();
    nodeInstanceStartScratch_.clear();
    transparentStartIndex_ = 0;
    skinFrameId_ = 1;
    skinFrameAdvanced_ = false;

    device_ = nullptr;
    initialized_ = false;
}

GpuCuller& PipelineManager::GetGpuCuller() noexcept {
    if (!gpuCuller_.IsInitialized() && device_ && device_->IsValid()) {
        if (auto res{gpuCuller_.Initialize(device_)}; !res) {
            BGL_LOG_WARN("Failed to initialize GpuCuller lazily: {}", res.error());
        }
    }
    return gpuCuller_;
}

GpuRayPicker& PipelineManager::GetGpuRayPicker() noexcept {
    if (!gpuRayPicker_.IsInitialized() && device_ && device_->IsValid()) {
        if (auto res{gpuRayPicker_.Initialize(device_)}; !res) {
            BGL_LOG_WARN("Failed to initialize GpuRayPicker lazily: {}", res.error());
        }
    }
    return gpuRayPicker_;
}

core::Result<void> PipelineManager::CreateSharedBindGroupLayouts() {
    // Shared 4-BindGroup Architecture:
    // @group(0) SceneGlobals: Lighting + IBL + ShadowMap + BRDF LUT + Opaque Copy
    // @group(1) PerDrawDynamic: 256-byte dynamic-offset PerDrawUniforms ring
    // @group(2) MaterialStatic: 256-byte MaterialUniforms + Sampler + 8 Textures + MorphDeltas SSBO
    // @group(3) SkinStorage: JointMatrices SSBO (reused across Shadow & Main passes)
    const std::array<rhi::BindGroupLayoutEntry, 7> sgEntries{{
        rhi::BindGroupLayoutEntry::UniformBuffer(0, rhi::ShaderStage::Fragment, false, sizeof(SceneLightingUniforms)),
        rhi::BindGroupLayoutEntry::Texture(1, rhi::ShaderStage::Fragment, rhi::TextureSampleType::Float,
                                           rhi::TextureViewDimension::ViewCube),
        rhi::BindGroupLayoutEntry::Texture(2, rhi::ShaderStage::Fragment, rhi::TextureSampleType::Depth,
                                           rhi::TextureViewDimension::View2D),
        rhi::BindGroupLayoutEntry::Sampler(3, rhi::ShaderStage::Fragment, rhi::SamplerBindingType::Comparison),
        rhi::BindGroupLayoutEntry::Texture(4, rhi::ShaderStage::Fragment, rhi::TextureSampleType::Float,
                                           rhi::TextureViewDimension::View2D),
        rhi::BindGroupLayoutEntry::Texture(5, rhi::ShaderStage::Fragment, rhi::TextureSampleType::Float,
                                           rhi::TextureViewDimension::View2D),
        rhi::BindGroupLayoutEntry::Texture(6, rhi::ShaderStage::Fragment, rhi::TextureSampleType::Float,
                                           rhi::TextureViewDimension::View2D),
    }};
    if (auto res{device_->CreateBindGroupLayout({.label = "SceneGlobals_BGL", .entries = sgEntries})}; res) {
        sceneGlobalsBgl_ = std::move(*res);
    }

    const std::array<rhi::BindGroupLayoutEntry, 1> pdEntries{{
        rhi::BindGroupLayoutEntry::UniformBuffer(0, rhi::ShaderStage::VertexFragment, true, sizeof(PerDrawUniforms)),
    }};
    if (auto res{device_->CreateBindGroupLayout({.label = "PerDrawDynamic_BGL", .entries = pdEntries})}; res) {
        perDrawBgl_ = std::move(*res);
    }

    std::array<rhi::BindGroupLayoutEntry, 11> matEntries{};
    matEntries[0] =
        rhi::BindGroupLayoutEntry::UniformBuffer(0, rhi::ShaderStage::VertexFragment, false, sizeof(MaterialUniforms));
    matEntries[1] =
        rhi::BindGroupLayoutEntry::Sampler(1, rhi::ShaderStage::Fragment, rhi::SamplerBindingType::Filtering);
    for (uint32_t b{2}; b < 10; ++b) {
        matEntries[b] = rhi::BindGroupLayoutEntry::Texture(b, rhi::ShaderStage::Fragment, rhi::TextureSampleType::Float,
                                                           rhi::TextureViewDimension::View2D);
    }
    matEntries[10] =
        rhi::BindGroupLayoutEntry::StorageBuffer(10, rhi::ShaderStage::Vertex, true, false, 3u * sizeof(glm::vec4));

    if (auto res{device_->CreateBindGroupLayout({.label = "MaterialStatic_BGL", .entries = matEntries})}; res) {
        materialBgl_ = std::move(*res);
    }

    const std::array<rhi::BindGroupLayoutEntry, 1> skinEntries{{
        rhi::BindGroupLayoutEntry::StorageBuffer(0, rhi::ShaderStage::Vertex, true, false, sizeof(glm::mat4)),
    }};
    if (auto res{device_->CreateBindGroupLayout({.label = "SkinStorage_BGL", .entries = skinEntries})}; res) {
        skinBgl_ = std::move(*res);
    }

    if (!sceneGlobalsBgl_ || !perDrawBgl_ || !materialBgl_ || !skinBgl_) {
        return std::unexpected("Failed to create shared RHI BindGroupLayouts");
    }
    return {};
}

core::Result<void> PipelineManager::CreateDummyStorageBuffers() {
    constexpr std::array<glm::vec4, 3> kZeroMorphDeltas{};
    if (auto res = device_->CreateBuffer({
            .label = "DummyMorphDeltas",
            .size = sizeof(kZeroMorphDeltas),
            .usage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopyDst,
            .initialData = std::as_bytes(std::span{kZeroMorphDeltas}),
        });
        res) {
        dummyMorphDeltaBuffer_ = std::move(*res);
    }

    const glm::mat4 kIdentityMat{1.0f};
    if (auto res = device_->CreateBuffer({
            .label = "DummySkinMatrices",
            .size = sizeof(glm::mat4),
            .usage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopyDst,
            .initialData = std::as_bytes(std::span<const glm::mat4, 1>{&kIdentityMat, 1}),
        });
        res) {
        dummySkinBuffer_ = std::move(*res);
        const std::array<rhi::BindGroupEntry, 1> dsEntries{{
            rhi::BindGroupEntry::Buffer(0, dummySkinBuffer_.Get(), 0, sizeof(glm::mat4)),
        }};
        if (auto bgRes = device_->CreateBindGroup({
                .label = "DummySkin_BindGroup",
                .layout = skinBgl_.Get(),
                .entries = dsEntries,
            });
            bgRes) {
            dummySkinBindGroup_ = std::move(*bgRes);
        }
    }

    if (!dummyMorphDeltaBuffer_ || !dummySkinBuffer_ || !dummySkinBindGroup_) {
        return std::unexpected("Failed to create dummy storage buffers for skinning/morphing");
    }
    return {};
}

void PipelineManager::CreateSamplersAndLightingBuffer() {
    if (auto res = device_->CreateSampler({
            .label = "DefaultTrilinearAnisoSampler",
            .addressModeU = rhi::AddressMode::Repeat,
            .addressModeV = rhi::AddressMode::Repeat,
            .addressModeW = rhi::AddressMode::Repeat,
            .magFilter = rhi::FilterMode::Linear,
            .minFilter = rhi::FilterMode::Linear,
            .mipmapFilter = rhi::FilterMode::Linear,
            .lodMinClamp = 0.0f,
            .lodMaxClamp = 32.0f,
            .maxAnisotropy = 16,
        });
        res) {
        defaultSampler_ = std::move(*res);
    }

    if (auto res = device_->CreateSampler({
            .label = "NoMipSampler",
            .addressModeU = rhi::AddressMode::Repeat,
            .addressModeV = rhi::AddressMode::Repeat,
            .addressModeW = rhi::AddressMode::Repeat,
            .magFilter = rhi::FilterMode::Linear,
            .minFilter = rhi::FilterMode::Linear,
            .mipmapFilter = rhi::FilterMode::Nearest,
            .lodMinClamp = 0.0f,
            .lodMaxClamp = 0.0f,
            .maxAnisotropy = 1,
        });
        res) {
        noMipSampler_ = std::move(*res);
    }

    if (auto res = device_->CreateBuffer({
            .label = "SceneLightingUniforms",
            .size = sizeof(SceneLightingUniforms),
            .usage = rhi::BufferUsage::Uniform | rhi::BufferUsage::CopyDst | rhi::BufferUsage::CpuRing,
        });
        res) {
        sceneLightingBuffer_ = std::move(*res);
    }
}

void PipelineManager::CreateFallbackTextures() {
    auto create1x1Texture = [&](std::span<const uint8_t, 4> rgba,
                                std::string_view label) -> std::pair<TextureHandle, TextureViewHandle> {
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
            return {};
        }

        device_->WriteTexture({.texture = texRes->Get()}, std::as_bytes(rgba),
                              {.offset = 0, .bytesPerRow = 4, .rowsPerImage = 1}, {1, 1, 1});

        auto viewRes = device_->CreateTextureView(texRes->Get(), {.label = label});
        if (!viewRes) {
            return {};
        }
        return {std::move(*texRes), std::move(*viewRes)};
    };

    constexpr std::array<uint8_t, 4> whitePixels{255, 255, 255, 255};
    auto [whiteTex, whiteView] = create1x1Texture(whitePixels, "DefaultWhiteTexture");
    defaultWhiteTexture_ = std::move(whiteTex);
    defaultWhiteTextureView_ = std::move(whiteView);

    constexpr std::array<uint8_t, 4> normalPixels{128, 128, 255, 255};
    auto [normTex, normView] = create1x1Texture(normalPixels, "DefaultNormalTexture");
    defaultNormalTexture_ = std::move(normTex);
    defaultNormalTextureView_ = std::move(normView);

    constexpr std::array<uint8_t, 4> blackPixels{0, 0, 0, 255};
    auto [blackTex, blackView] = create1x1Texture(blackPixels, "DefaultBlackTexture");
    defaultBlackTexture_ = std::move(blackTex);
    defaultBlackTextureView_ = std::move(blackView);
}

core::Result<void> PipelineManager::Initialize(rhi::Device* device, rhi::Format surfaceFormat, uint32_t sampleCount) {
    Shutdown();
    device_ = device;
    surfaceFormat_ = surfaceFormat;
    hdrFormat_ = rhi::Format::RGBA16Float;
    sampleCount_ = sampleCount;
    if (!device_ || !device_->IsValid()) {
        return std::unexpected("Cannot initialize PipelineManager without valid RHI device");
    }

    if (auto res{CreateSharedBindGroupLayouts()}; !res) {
        Shutdown();
        return res;
    }

    if (auto res{CreateDummyStorageBuffers()}; !res) {
        Shutdown();
        return res;
    }

    const std::array<rhi::BindGroupLayoutHandle, 4> plLayouts{sceneGlobalsBgl_.Get(), perDrawBgl_.Get(),
                                                              materialBgl_.Get(), skinBgl_.Get()};
    if (auto plRes{device_->CreatePipelineLayout({.label = "MainPbrPipelineLayout", .bindGroupLayouts = plLayouts})};
        plRes) {
        mainPipelineLayout_ = std::move(*plRes);
    }
    if (!mainPipelineLayout_) {
        Shutdown();
        return std::unexpected("Failed to create main PBR pipeline layout");
    }

    if (auto res{instanceBuffer_.Initialize(device_, 256, "Main_InstanceBuffer")}; !res) {
        Shutdown();
        return res;
    }

    if (auto res{CreateMainRenderPipelines(false)}; !res) {
        Shutdown();
        return res;
    }

    CreateSamplersAndLightingBuffer();

    InitializeComputeIBLPipelines();
    SetEnvironmentPreset(EnvironmentPreset::MediterraneanCourtyard, nullptr);

    CreateFallbackTextures();
    if (!defaultWhiteTextureView_ || !defaultNormalTextureView_ || !defaultBlackTextureView_) {
        Shutdown();
        return std::unexpected("Failed to create default fallback RHI textures");
    }

    if (auto res{postProcessPass_.Initialize(device_, surfaceFormat_)}; !res) {
        Shutdown();
        return std::unexpected("Failed to initialize PostProcessPass: " + res.error());
    }
    if (auto res = shadowPass_.Initialize(device_, perDrawBgl_.Get(), materialBgl_.Get(), skinBgl_.Get(),
                                          dummySkinBindGroup_.Get());
        !res) {
        Shutdown();
        return std::unexpected("Failed to initialize ShadowPass: " + res.error());
    }

    perDrawRing_.Initialize(device_, perDrawBgl_.Get(), "Main_PerDrawRing");
    transparentPerDrawRing_.Initialize(device_, perDrawBgl_.Get(), "Transparent_PerDrawRing");
    outlinePerDrawRing_.Initialize(device_, perDrawBgl_.Get(), "Outline_PerDrawRing");
    if (auto ibRes{outlineInstanceBuffer_.Initialize(device_, 64, "Outline_InstanceBuffer")}; !ibRes) {
        BGL_LOG_WARN("Selection outline instance buffer initialization note: {}", ibRes.error());
    }
    if (auto outRes{CreateSelectionOutlinePipelines(false)}; !outRes) {
        BGL_LOG_WARN("Selection outline initialization note: {}", outRes.error());
    }
    InitMipGenPipelines();
    RebuildSceneGlobalsBindGroup();

    initialized_ =
        (opaquePipeline_ != nullptr && blendPipeline_ != nullptr && postProcessPass_.IsInitialized() &&
         shadowPass_.IsInitialized() && sceneGlobalsBindGroup_ != nullptr && instanceBuffer_.GetBuffer() != nullptr);

    if (auto res{aabbRenderer_.Initialize(device_, hdrFormat_, sampleCount_, rhi::Format::Depth24Plus)}; !res) {
        BGL_LOG_WARN("Failed to initialize AabbRenderer: {}", res.error());
    }

    BGL_LOG_INFO("Hardware RHI RenderPipeline initialized (RGBA16F HDR + Tonemapping + Compute IBL + Forward+ "
                 "Lights + Dynamic PerDraw UBO Ring + GPU Mipmaps)!");
    return {};
}

core::Result<void> PipelineManager::InitializeDesktopRayTracing(bool supportsDesktopRt, bool supportsBindlessTextures,
                                                                bool supportsTimestampQueries) {
    desktopRtSupported_ = false;
    if (!supportsDesktopRt || !initialized_ || !device_ || !device_->IsValid()) {
        return {};
    }
    if (auto res = rtScene_.Initialize(device_, supportsBindlessTextures, defaultWhiteTextureView_.Get(),
                                       defaultSampler_.Get());
        !res) {
        return res;
    }
    if (auto res = rtPass_.Initialize(device_, mainPipelineLayout_.Get(), perDrawBgl_.Get(), dummySkinBindGroup_.Get(),
                                      rtScene_, envCubemapView_.Get(), defaultSampler_.Get(),
                                      defaultWhiteTextureView_.Get(), supportsTimestampQueries);
        !res) {
        rtScene_.Shutdown();
        return res;
    }
    rtPass_.SetEnvironmentCubemap(envCubemapView_.Get(), envMipLevels_);
    desktopRtSupported_ = true;
    return {};
}

void PipelineManager::RebuildSceneGlobalsBindGroup() {
    if (!device_ || !device_->IsValid() || !sceneGlobalsBgl_ || !sceneLightingBuffer_ || !envCubemapView_ ||
        !shadowPass_.IsInitialized() || !defaultWhiteTextureView_) {
        return;
    }

    if (rtPass_.IsInitialized()) {
        rtPass_.SetEnvironmentCubemap(envCubemapView_.Get(), envMipLevels_);
    }

    const rhi::TextureViewHandle activeRtShadowView =
        rtPass_.IsShadowActive(rtScene_) ? rtPass_.GetShadowView() : defaultWhiteTextureView_.Get();
    cachedRtShadowView_ = activeRtShadowView;
    cachedRtShadowTargetGen_ = rtPass_.GetTargetGeneration();

    const std::array<rhi::BindGroupEntry, 7> sgEntries{{
        rhi::BindGroupEntry::Buffer(0, sceneLightingBuffer_.Get(), 0, sizeof(SceneLightingUniforms)),
        rhi::BindGroupEntry::TextureView(1, envCubemapView_.Get()),
        rhi::BindGroupEntry::TextureView(2, shadowPass_.GetShadowMapView()),
        rhi::BindGroupEntry::Sampler(3, shadowPass_.GetShadowSampler()),
        rhi::BindGroupEntry::TextureView(4, brdfLutView_ ? brdfLutView_.Get() : defaultWhiteTextureView_.Get()),
        rhi::BindGroupEntry::TextureView(5, opaqueColorCopyView_ ? opaqueColorCopyView_.Get()
                                                                 : defaultWhiteTextureView_.Get()),
        rhi::BindGroupEntry::TextureView(6, activeRtShadowView),
    }};
    if (auto res = device_->CreateBindGroup({
            .label = "SceneGlobals_BindGroup",
            .layout = sceneGlobalsBgl_.Get(),
            .entries = sgEntries,
        });
        res) {
        sceneGlobalsBindGroup_ = std::move(*res);
    }
}

core::Result<void> PipelineManager::CreateMainRenderPipelines(bool validateScope) {
    if (!device_ || !device_->IsValid() || !mainPipelineLayout_) {
        return std::unexpected("Cannot create main PBR render pipelines without device or pipeline layout");
    }

    auto pbrModuleRes{ShaderManager::Instance().LoadAndCompile(device_, "pbr.wgsl", "PBR_WGSL", validateScope)};
    if (!pbrModuleRes) {
        return std::unexpected(pbrModuleRes.error());
    }

    auto wfModuleRes =
        ShaderManager::Instance().LoadAndCompile(device_, "wireframe.wgsl", "Wireframe_WGSL", validateScope);
    if (!wfModuleRes) {
        if (validateScope) {
            return std::unexpected(wfModuleRes.error());
        }
        BGL_LOG_WARN("Wireframe shader compilation failed: {}", wfModuleRes.error());
    }

    VertexAndInstanceLayoutStorage layoutStorage;
    FillVertexAndInstanceLayouts(layoutStorage);

    const std::array<rhi::ColorTargetState, 1> opaqueTargets{{
        {
            .format = hdrFormat_,
            .blend = std::nullopt,
            .writeMask = rhi::ColorWriteMask::All,
        },
    }};
    const rhi::DepthStencilState opaqueDepth{
        .format = rhi::Format::Depth24Plus,
        .depthWriteEnabled = true,
        .depthCompare = rhi::CompareOp::LessEqual,
    };

    rhi::RenderPipelineDesc rpDesc{
        .label = "PBR_Opaque_DoubleSided",
        .layout = mainPipelineLayout_.Get(),
        .vertexShader = pbrModuleRes->Get(),
        .vertexEntry = "vs_main",
        .vertexBuffers = layoutStorage.layouts,
        .fragmentShader = pbrModuleRes->Get(),
        .fragmentEntry = "fs_main",
        .colorTargets = opaqueTargets,
        .depthStencil = opaqueDepth,
        .topology = rhi::Topology::TriangleList,
        .frontFace = rhi::FrontFace::CCW,
        .cullMode = rhi::CullMode::None,
        .sampleCount = sampleCount_,
    };

    auto nextOpaqueRes{device_->CreateRenderPipeline(rpDesc)};
    rpDesc.label = "PBR_Opaque_BackCulled";
    rpDesc.cullMode = rhi::CullMode::Back;
    auto nextOpaqueBackCulledRes{device_->CreateRenderPipeline(rpDesc)};

    const std::array<rhi::ColorTargetState, 1> blendTargets{{
        {
            .format = hdrFormat_,
            .blend = GetTransparentBlendState(),
            .writeMask = rhi::ColorWriteMask::All,
        },
    }};
    const rhi::DepthStencilState blendDepth{
        .format = rhi::Format::Depth24Plus,
        .depthWriteEnabled = false,
        .depthCompare = rhi::CompareOp::LessEqual,
    };

    rhi::RenderPipelineDesc blendRpDesc{rpDesc};
    blendRpDesc.label = "PBR_Blend_DoubleSided";
    blendRpDesc.colorTargets = blendTargets;
    blendRpDesc.depthStencil = blendDepth;
    blendRpDesc.cullMode = rhi::CullMode::None;
    auto nextBlendRes{device_->CreateRenderPipeline(blendRpDesc)};
    blendRpDesc.label = "PBR_Blend_BackCulled";
    blendRpDesc.cullMode = rhi::CullMode::Back;
    auto nextBlendBackCulledRes{device_->CreateRenderPipeline(blendRpDesc)};

    if (!nextOpaqueRes || !nextOpaqueBackCulledRes || !nextBlendRes || !nextBlendBackCulledRes) {
        return std::unexpected("Failed to create PBR opaque/blend render pipelines");
    }

    RenderPipelineHandle nextWireframe{};
    if (wfModuleRes) {
        auto wfRes = device_->CreateRenderPipeline({
            .label = "Wireframe_Pipeline",
            .layout = mainPipelineLayout_.Get(),
            .vertexShader = wfModuleRes->Get(),
            .vertexEntry = "vs_main",
            .vertexBuffers = layoutStorage.layouts,
            .fragmentShader = wfModuleRes->Get(),
            .fragmentEntry = "fs_main",
            .colorTargets = opaqueTargets,
            .depthStencil = blendDepth,
            .topology = rhi::Topology::LineList,
            .frontFace = rhi::FrontFace::CCW,
            .cullMode = rhi::CullMode::None,
            .sampleCount = sampleCount_,
        });
        if (!wfRes) {
            if (validateScope) {
                return std::unexpected("Failed to create wireframe render pipeline: " + wfRes.error());
            }
        } else {
            nextWireframe = std::move(*wfRes);
        }
    }

    opaquePipeline_ = std::move(*nextOpaqueRes);
    opaqueBackCulledPipeline_ = std::move(*nextOpaqueBackCulledRes);
    blendPipeline_ = std::move(*nextBlendRes);
    blendBackCulledPipeline_ = std::move(*nextBlendBackCulledRes);
    if (nextWireframe) {
        wireframePipeline_ = std::move(nextWireframe);
    }
    return {};
}

core::Result<void> PipelineManager::ReloadShaders(std::span<const std::string> modifiedVirtualPaths) {
    if (!initialized_ || !device_ || !device_->IsValid()) {
        return std::unexpected("Cannot reload shaders before PipelineManager initialization");
    }

    bool needMain{false};
    bool needMipGen{false};
    bool needShadow{false};
    bool needTonemap{false};
    bool needAabb{false};
    bool needGpuCull{false};
    bool needGpuRayPick{false};
    bool needOutline{false};

    for (const auto& path : modifiedVirtualPaths) {
        if (path == "pbr.wgsl" || path == "wireframe.wgsl") {
            needMain = true;
        } else if (path == "outline.wgsl" || path == "outline_comp.wgsl") {
            needOutline = true;
        } else if (path == "mipgen.wgsl") {
            needMipGen = true;
        } else if (path == "shadow.wgsl") {
            needShadow = true;
        } else if (path == "tonemap.wgsl" || path == "depth_linearize.wgsl" || path == "depth_linearize_1x.wgsl" ||
                   path == "gtao.wgsl" || path == "gtao_blur.wgsl" || path == "bloom.wgsl" ||
                   path == "auto_exposure.wgsl" || path == "fxaa.wgsl") {
            needTonemap = true;
        } else if (path == "aabb.wgsl") {
            needAabb = true;
        } else if (path == "gpu_cull.wgsl") {
            needGpuCull = true;
        } else if (path == "gpu_ray_pick.wgsl") {
            needGpuRayPick = true;
        }
    }

    std::string firstError{};
    auto checkRes = [&](const core::Result<void>& res, std::string_view tag) {
        if (!res) {
            BGL_LOG_ERROR("WGSL hot-reload failed for {}: {}", tag, res.error());
            if (firstError.empty()) {
                firstError = res.error();
            }
        } else {
            BGL_LOG_INFO("WGSL hot-reloaded: {}", tag);
        }
    };

    if (needMain) {
        checkRes(CreateMainRenderPipelines(true), "pbr/wireframe");
    }
    if (needOutline) {
        checkRes(CreateSelectionOutlinePipelines(true), "outline");
    }
    if (needMipGen) {
        checkRes(CreateMipGenPipelines(true), "mipgen.wgsl");
    }
    if (needShadow) {
        checkRes(shadowPass_.ReloadShader(), "shadow.wgsl");
    }
    if (needTonemap) {
        checkRes(postProcessPass_.ReloadShader(), "tonemap.wgsl");
    }
    if (needAabb) {
        checkRes(aabbRenderer_.ReloadShader(), "aabb.wgsl");
    }
    if (needGpuCull) {
        checkRes(gpuCuller_.ReloadShader(), "gpu_cull.wgsl");
    }
    if (needGpuRayPick) {
        checkRes(gpuRayPicker_.ReloadShader(), "gpu_ray_pick.wgsl");
    }
    if (rtPass_.IsInitialized()) {
        checkRes(rtPass_.ReloadShaders(modifiedVirtualPaths), "raytracing");
    }

    if (!firstError.empty()) {
        return std::unexpected(std::move(firstError));
    }
    return {};
}

} // namespace bgl::gpu
