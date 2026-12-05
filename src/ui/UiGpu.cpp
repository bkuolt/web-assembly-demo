/**
 * @file UiGpu.cpp
 * @brief RHI shader/pipeline/buffer setup, multi-font management, theme helpers, and dirty-aware GPU upload.
 */
#include "core/Log.hpp"
#include "core/MemoryTracker.hpp"
#include "rhi/Device.hpp"
#include "ui/UiContext.hpp"
#include "ui/font/UiEmbeddedFont.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <glm/gtc/matrix_transform.hpp>

namespace bgl::ui {

namespace {

#if defined(__has_embed)
#if __has_embed("shaders/ui.wgsl")
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wc++26-extensions"
#endif
static constexpr char kEmbeddedUiWgslBytes[] = {
#embed "shaders/ui.wgsl"
};
#if __has_embed("shaders/ui.spv")
alignas(4) static constexpr unsigned char kEmbeddedUiSpvBytes[] = {
#embed "shaders/ui.spv"
};
#define BGL_UI_SPIRV_EMBEDDED 1
#endif
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
static constexpr std::string_view kUiShaderWGSL{kEmbeddedUiWgslBytes, sizeof(kEmbeddedUiWgslBytes)};
#endif
#endif

[[nodiscard]] std::span<const uint32_t> GetEmbeddedUiSpirv() noexcept {
#if defined(BGL_UI_SPIRV_EMBEDDED)
    return std::span<const uint32_t>{reinterpret_cast<const uint32_t*>(kEmbeddedUiSpvBytes),
                                     sizeof(kEmbeddedUiSpvBytes) / sizeof(uint32_t)};
#else
    return {};
#endif
}

struct alignas(16) UiUniformData {
    glm::mat4 proj{1.0f};
    glm::vec4 sdfParams{1.25f, 0.5f, 0.0f, 0.0f};
};

} // namespace

std::string_view UiContext::GetEmbeddedShaderSource() noexcept {
#if defined(__has_embed) && __has_embed("shaders/ui.wgsl")
    return kUiShaderWGSL;
#else
    return {};
#endif
}

void UiContext::EnsureDefaultFontSlot() {
    if (fontSlots_.empty()) {
        FontSlot slot{};
        slot.name = "default";
        slot.atlas = std::make_unique<font::FontAtlas>();
        slot.basePixelSize = 24.0f;
        fontSlots_.push_back(std::move(slot));
    }
}

UiContext::FontSlot& UiContext::FontSlotAt(uint32_t idx) noexcept {
    EnsureDefaultFontSlot();
    const uint32_t resolved{(idx < fontSlots_.size() && fontSlots_[idx].ready) ? idx : 0u};
    return fontSlots_[resolved];
}

const UiContext::FontSlot& UiContext::FontSlotAt(uint32_t idx) const noexcept {
    const uint32_t resolved{(idx < fontSlots_.size() && fontSlots_[idx].ready) ? idx : 0u};
    return fontSlots_[resolved];
}

bool UiContext::IsSdfFontReady() const noexcept {
    return !fontSlots_.empty() && fontSlots_[0].ready;
}

float UiContext::EffectiveTextScale(uint32_t fontSlot, float relativeScale) const noexcept {
    if (fontSlots_.empty()) {
        return relativeScale;
    }
    const auto& slot{FontSlotAt(fontSlot)};
    const float atlasSize{(slot.atlas && slot.atlas->GetPixelSize() > 0)
                              ? static_cast<float>(slot.atlas->GetPixelSize())
                              : slot.basePixelSize};
    return relativeScale * (24.0f / std::max(8.0f, atlasSize));
}

uint32_t UiContext::FindFontSlot(std::string_view slotName) const noexcept {
    for (uint32_t i{0}; i < fontSlots_.size(); ++i) {
        if (fontSlots_[i].name == slotName && fontSlots_[i].ready) {
            return i;
        }
    }
    return 0u;
}

std::vector<font::FontDescriptor> UiContext::DiscoverFonts() {
    return font::FontLibrary::Discover();
}

std::vector<font::FontDescriptor> UiContext::GetAvailableFonts() const {
    return font::FontLibrary::Discover();
}

core::Result<void> UiContext::ApplyLoadedFontSlot(std::string_view slotName, std::unique_ptr<font::FontAtlas> newAtlas,
                                                  uint32_t clampedPx) {
    EnsureDefaultFontSlot();
    const uint64_t newEpoch{newAtlas ? newAtlas->GetAtlasEpoch() : 0u};
    for (auto& slot : fontSlots_) {
        if (slot.name == slotName) {
            slot.atlas = std::move(newAtlas);
            slot.basePixelSize = static_cast<float>(clampedPx);
            slot.bindGroup.Reset();
            slot.boundGeneration = 0;
            slot.knownAtlasEpoch = newEpoch;
            slot.ready = true;
            if (gpuInitialized_) {
                SyncFontBindGroup(slot);
            }
            ++atlasEpoch_;
            MarkAllTextDirty();
            return {};
        }
    }

    FontSlot slot{};
    slot.name = std::string{slotName};
    slot.atlas = std::move(newAtlas);
    slot.basePixelSize = static_cast<float>(clampedPx);
    slot.knownAtlasEpoch = newEpoch;
    slot.ready = true;
    fontSlots_.push_back(std::move(slot));
    if (gpuInitialized_) {
        SyncFontBindGroup(fontSlots_.back());
    }
    ++atlasEpoch_;
    MarkAllTextDirty();
    return {};
}

core::Result<void> UiContext::LoadFont(std::string_view slotName, const font::FontQuery& query, float pixelSize,
                                       bool allowEmbeddedFallback) {
    if (slotName.empty()) {
        return std::unexpected("Font slot name cannot be empty");
    }
    const uint32_t clampedPx{static_cast<uint32_t>(std::clamp(pixelSize, 8.0f, 96.0f))};
    auto newAtlas{std::make_unique<font::FontAtlas>()};
    if (auto res{newAtlas->InitializeWithQuery(query, clampedPx, 1024, true, allowEmbeddedFallback)}; !res) {
        return res;
    }
    return ApplyLoadedFontSlot(slotName, std::move(newAtlas), clampedPx);
}

core::Result<void> UiContext::LoadFont(std::string_view slotName, std::string_view nameOrPath, float pixelSize) {
    return LoadFont(slotName, font::FontQuery{.nameOrPath = nameOrPath}, pixelSize, false);
}

core::Result<void> UiContext::LoadFontFamily(std::string_view slotName, std::string_view familyOrPath,
                                             float pixelSize) {
    if (auto res{LoadFont(slotName, font::FontQuery{.nameOrPath = familyOrPath}, pixelSize, false)}; !res) {
        return res;
    }
    const std::string boldName{std::string{slotName} + ":bold"};
    const std::string italicName{std::string{slotName} + ":italic"};
    uint32_t boldIdx{0};
    uint32_t italicIdx{0};
    if (LoadFont(boldName, font::FontQuery{.nameOrPath = familyOrPath, .weight = font::FontWeight::Bold}, pixelSize,
                 false)
            .has_value()) {
        boldIdx = FindFontSlot(boldName);
    }
    if (LoadFont(italicName, font::FontQuery{.nameOrPath = familyOrPath, .style = font::FontStyle::Italic}, pixelSize,
                 false)
            .has_value()) {
        italicIdx = FindFontSlot(italicName);
    }
    const uint32_t baseIdx{FindFontSlot(slotName)};
    if (baseIdx < fontSlots_.size()) {
        fontSlots_[baseIdx].boldSlot = boldIdx;
        fontSlots_[baseIdx].italicSlot = italicIdx;
    }
    return {};
}

core::Result<void> UiContext::LoadFontFromMemory(std::string_view slotName, std::span<const uint8_t> fontData,
                                                 float pixelSize) {
    if (slotName.empty()) {
        return std::unexpected("Font slot name cannot be empty");
    }
    const uint32_t clampedPx{static_cast<uint32_t>(std::clamp(pixelSize, 8.0f, 96.0f))};
    auto newAtlas{std::make_unique<font::FontAtlas>()};
    if (auto res{newAtlas->InitializeFromMemory(fontData, clampedPx, 1024, true)}; !res) {
        return res;
    }
    return ApplyLoadedFontSlot(slotName, std::move(newAtlas), clampedPx);
}

bool UiContext::SetDefaultFont(std::string_view nameOrPath, float pixelSize) {
    if (nameOrPath.empty() || nameOrPath == "embedded" || nameOrPath == "Embedded Liberation Mono") {
        return LoadFontFromMemory("default", font::GetEmbeddedFontData(), pixelSize).has_value();
    }
    return LoadFont("default", font::FontQuery{.nameOrPath = nameOrPath}, pixelSize, false).has_value();
}

void UiContext::SetHoverEffects(bool enabled) noexcept {
    if (style_.enableHoverEffects != enabled) {
        style_.enableHoverEffects = enabled;
        geometryDirty_ = true;
    }
}

void UiContext::SetAccentColor(const glm::vec3& rgb) noexcept {
    style_.accent = glm::vec4{rgb, 1.0f};
    style_.hoverHighlight = glm::vec4{rgb, 0.14f};
    style_.sparklineFill = glm::vec4{rgb, 0.24f};
    geometryDirty_ = true;
}

glm::vec3 UiContext::RgbToHsv(const glm::vec3& rgb) noexcept {
    const float r{std::clamp(rgb.r, 0.0f, 1.0f)};
    const float g{std::clamp(rgb.g, 0.0f, 1.0f)};
    const float b{std::clamp(rgb.b, 0.0f, 1.0f)};
    const float maxC{std::max({r, g, b})};
    const float minC{std::min({r, g, b})};
    const float d{maxC - minC};

    float h{0.0f};
    if (d > 1e-5f) {
        if (maxC == r) {
            h = (g - b) / d + (g < b ? 6.0f : 0.0f);
        } else if (maxC == g) {
            h = (b - r) / d + 2.0f;
        } else {
            h = (r - g) / d + 4.0f;
        }
        h /= 6.0f;
    }
    const float s{(maxC > 1e-5f) ? (d / maxC) : 0.0f};
    return {h, s, maxC};
}

glm::vec3 UiContext::HsvToRgb(const glm::vec3& hsv) noexcept {
    const float h{hsv.x - std::floor(hsv.x)};
    const float s{std::clamp(hsv.y, 0.0f, 1.0f)};
    const float v{std::clamp(hsv.z, 0.0f, 1.0f)};
    const float i{std::floor(h * 6.0f)};
    const float f{h * 6.0f - i};
    const float p{v * (1.0f - s)};
    const float q{v * (1.0f - f * s)};
    const float t{v * (1.0f - (1.0f - f) * s)};
    switch (static_cast<int>(i) % 6) {
    case 0:
        return {v, t, p};
    case 1:
        return {q, v, p};
    case 2:
        return {p, v, t};
    case 3:
        return {p, q, v};
    case 4:
        return {t, p, v};
    default:
        return {v, p, q};
    }
}

core::Result<void> UiContext::Initialize(rhi::Device* device, rhi::Format surfaceFormat, uint32_t sampleCount) {
    Shutdown();
    device_ = device;
    surfaceFormat_ = surfaceFormat;
    sampleCount_ = sampleCount;

    if (!device_ || !device_->IsValid()) {
        device_ = nullptr;
        return std::unexpected("Cannot initialize UiContext without valid rhi::Device");
    }

    const std::string_view shaderSrc{GetEmbeddedShaderSource()};
    if (shaderSrc.empty()) {
        return std::unexpected("Embedded UI WGSL shader source is unavailable");
    }

    EnsureDefaultFontSlot();
    if (!fontSlots_[0].ready) {
        if (auto fontRes{LoadFont("default", font::FontQuery{.nameOrPath = "mono"}, 24.0f, true)}; !fontRes) {
            Shutdown();
            return fontRes;
        }
    }

    auto shaderRes{device_->CreateShader({
        .label = "RetainedUI_Embedded_SDF_WGSL",
        .wgsl = shaderSrc,
        .spirv = GetEmbeddedUiSpirv(),
    })};
    if (!shaderRes) {
        Shutdown();
        return std::unexpected(shaderRes.error());
    }

    auto ubRes{device_->CreateBuffer({
        .label = "RetainedUIUniformBuffer",
        .size = sizeof(UiUniformData),
        .usage = rhi::BufferUsage::Uniform | rhi::BufferUsage::CopyDst | rhi::BufferUsage::CpuRing,
    })};
    if (!ubRes) {
        Shutdown();
        return std::unexpected(ubRes.error());
    }
    uniformBuffer_ = std::move(*ubRes);
    core::MemoryTracker::Instance().TrackBufferAlloc(sizeof(UiUniformData));

    const std::array<rhi::BindGroupLayoutEntry, 5> bglEntries{
        rhi::BindGroupLayoutEntry::UniformBuffer(0, rhi::ShaderStage::VertexFragment, false, sizeof(UiUniformData)),
        rhi::BindGroupLayoutEntry::Sampler(1, rhi::ShaderStage::Fragment, rhi::SamplerBindingType::Filtering),
        rhi::BindGroupLayoutEntry::Texture(2, rhi::ShaderStage::Fragment, rhi::TextureSampleType::Float,
                                           rhi::TextureViewDimension::View2D),
        rhi::BindGroupLayoutEntry::Sampler(3, rhi::ShaderStage::Fragment, rhi::SamplerBindingType::Filtering),
        rhi::BindGroupLayoutEntry::Texture(4, rhi::ShaderStage::Fragment, rhi::TextureSampleType::Float,
                                           rhi::TextureViewDimension::View2D),
    };
    auto bglRes{device_->CreateBindGroupLayout({
        .label = "RetainedUI_BGL",
        .entries = bglEntries,
    })};
    if (!bglRes) {
        Shutdown();
        return std::unexpected(bglRes.error());
    }
    bindGroupLayout_ = std::move(*bglRes);

    const std::array<rhi::BindGroupLayoutHandle, 1> layouts{bindGroupLayout_.Get()};
    auto plRes{device_->CreatePipelineLayout({
        .label = "RetainedUI_PL",
        .bindGroupLayouts = layouts,
    })};
    if (!plRes) {
        Shutdown();
        return std::unexpected(plRes.error());
    }

    const std::array<rhi::VertexAttribute, 6> vertAttrs{{
        {.format = rhi::VertexFormat::Float32x2, .offset = offsetof(UiVertex, pos), .shaderLocation = 0},
        {.format = rhi::VertexFormat::Float32x2, .offset = offsetof(UiVertex, uv), .shaderLocation = 1},
        {.format = rhi::VertexFormat::Float32x4, .offset = offsetof(UiVertex, color), .shaderLocation = 2},
        {.format = rhi::VertexFormat::Float32, .offset = offsetof(UiVertex, isSdf), .shaderLocation = 3},
        {.format = rhi::VertexFormat::Float32x4, .offset = offsetof(UiVertex, sdfRect), .shaderLocation = 4},
        {.format = rhi::VertexFormat::Float32x4, .offset = offsetof(UiVertex, auxColor), .shaderLocation = 5},
    }};
    const std::array<rhi::VertexBufferLayout, 1> vbLayouts{{
        {.arrayStride = sizeof(UiVertex), .stepMode = rhi::VertexStepMode::Vertex, .attributes = vertAttrs},
    }};
    const std::array<rhi::ColorTargetState, 1> colorTargets{{
        {.format = surfaceFormat_, .blend = rhi::BlendState::AlphaBlend(), .writeMask = rhi::ColorWriteMask::All},
    }};

    auto rpRes{device_->CreateRenderPipeline({
        .label = "RetainedUI_RenderPipeline",
        .layout = plRes->Get(),
        .vertexShader = shaderRes->Get(),
        .vertexEntry = "vs_main",
        .vertexBuffers = vbLayouts,
        .fragmentShader = shaderRes->Get(),
        .fragmentEntry = "fs_main",
        .colorTargets = colorTargets,
        .topology = rhi::Topology::TriangleList,
        .cullMode = rhi::CullMode::None,
        .sampleCount = sampleCount_,
    })};
    if (!rpRes) {
        Shutdown();
        return std::unexpected(rpRes.error());
    }
    pipeline_ = std::move(*rpRes);

    auto sampRes{device_->CreateSampler({
        .label = "RetainedUI_BackdropSampler",
        .addressModeU = rhi::AddressMode::ClampToEdge,
        .addressModeV = rhi::AddressMode::ClampToEdge,
        .addressModeW = rhi::AddressMode::ClampToEdge,
        .magFilter = rhi::FilterMode::Linear,
        .minFilter = rhi::FilterMode::Linear,
        .mipmapFilter = rhi::FilterMode::Linear,
        .maxAnisotropy = 1,
    })};
    auto fbTexRes{device_->CreateTexture({
        .label = "RetainedUI_FallbackBackdrop",
        .size = {1, 1, 1},
        .mipLevelCount = 1,
        .sampleCount = 1,
        .dimension = rhi::TextureDimension::Tex2D,
        .format = rhi::Format::RGBA8Unorm,
        .usage = rhi::TextureUsage::TextureBinding | rhi::TextureUsage::CopyDst,
    })};
    if (sampRes && fbTexRes) {
        backdropSampler_ = std::move(*sampRes);
        fallbackBackdropTexture_ = std::move(*fbTexRes);
        const std::array<uint8_t, 4> fallbackPx{18, 22, 28, 255};
        device_->WriteTexture(rhi::TextureWriteInfo{.texture = fallbackBackdropTexture_.Get()},
                              std::as_bytes(std::span<const uint8_t, 4>{fallbackPx}),
                              rhi::TextureDataLayout{.bytesPerRow = 4, .rowsPerImage = 1}, rhi::Extent3D{1, 1, 1});
        if (auto fbViewRes{device_->CreateTextureView(fallbackBackdropTexture_.Get())}; fbViewRes) {
            fallbackBackdropView_ = std::move(*fbViewRes);
        }
    }

    if (!backdropSampler_ || !fallbackBackdropView_) {
        Shutdown();
        return std::unexpected("Failed to create UiContext backdrop fallback resources");
    }

    RebuildAllFontBindGroups();
    if (fontSlots_.empty() || !fontSlots_[0].bindGroup) {
        Shutdown();
        return std::unexpected("Failed to create UiContext bind group");
    }

    gpuInitialized_ = true;
    gpuDirty_ = true;
    BGL_LOG_INFO("UiContext initialized (Font='{}', Atlas={}x{}, #embed WGSL shader={:.1f} KB)",
                 fontSlots_[0].atlas ? fontSlots_[0].atlas->GetFamilyName() : std::string_view{"None"},
                 fontSlots_[0].atlas ? fontSlots_[0].atlas->GetAtlasDimension() : 0u,
                 fontSlots_[0].atlas ? fontSlots_[0].atlas->GetAtlasDimension() : 0u,
                 static_cast<double>(shaderSrc.size()) / 1024.0);
    return {};
}

void UiContext::SyncFontBindGroup(FontSlot& slot) {
    if (!device_ || !device_->IsValid() || !bindGroupLayout_ || !uniformBuffer_ || !backdropSampler_ ||
        !fallbackBackdropView_ || !slot.ready || !slot.atlas) {
        return;
    }

    slot.atlas->SyncGPU(*device_);
    const uint64_t gen{slot.atlas->GetGpuTextureGeneration()};
    if (slot.bindGroup && slot.boundGeneration == gen) {
        return;
    }
    if (!slot.atlas->GetGPUSampler() || !slot.atlas->GetGPUTextureView()) {
        return;
    }

    const rhi::TextureViewHandle activeBackdrop{currentBackdropView_ ? currentBackdropView_
                                                                     : fallbackBackdropView_.Get()};
    const std::array<rhi::BindGroupEntry, 5> bgEntries{
        rhi::BindGroupEntry::Buffer(0, uniformBuffer_.Get(), 0, sizeof(UiUniformData)),
        rhi::BindGroupEntry::Sampler(1, slot.atlas->GetGPUSampler()),
        rhi::BindGroupEntry::TextureView(2, slot.atlas->GetGPUTextureView()),
        rhi::BindGroupEntry::Sampler(3, backdropSampler_.Get()),
        rhi::BindGroupEntry::TextureView(4, activeBackdrop),
    };

    if (auto bgRes{device_->CreateBindGroup({
            .label = "RetainedUI_FontBindGroup",
            .layout = bindGroupLayout_.Get(),
            .entries = bgEntries,
        })};
        bgRes) {
        slot.bindGroup = std::move(*bgRes);
        slot.boundGeneration = gen;
    }
}

void UiContext::RebuildAllFontBindGroups() {
    for (auto& slot : fontSlots_) {
        slot.boundGeneration = 0;
        SyncFontBindGroup(slot);
    }
}

void UiContext::SetBackdropTextureView(rhi::TextureViewHandle view) noexcept {
    if (view == currentBackdropView_) {
        return;
    }
    currentBackdropView_ = view;
    if (gpuInitialized_) {
        RebuildAllFontBindGroups();
    }
}

void UiContext::ReleaseDynamicBuffers() noexcept {
    if (vertexBufferBytes_ > 0) {
        core::MemoryTracker::Instance().TrackBufferFree(vertexBufferBytes_);
        vertexBufferBytes_ = 0;
    }
    if (indexBufferBytes_ > 0) {
        core::MemoryTracker::Instance().TrackBufferFree(indexBufferBytes_);
        indexBufferBytes_ = 0;
    }
    indexBuffer_.Reset();
    vertexBuffer_.Reset();
    vertexCapacity_ = 0;
    indexCapacity_ = 0;
}

void UiContext::Shutdown() noexcept {
    ReleaseDynamicBuffers();
    for (auto& slot : fontSlots_) {
        slot.bindGroup.Reset();
        slot.boundGeneration = 0;
        if (slot.atlas) {
            slot.atlas->Shutdown();
        }
        slot.ready = false;
    }
    currentBackdropView_ = nullptr;
    fallbackBackdropView_.Reset();
    fallbackBackdropTexture_.Reset();
    backdropSampler_.Reset();
    pipeline_.Reset();
    if (uniformBuffer_) {
        core::MemoryTracker::Instance().TrackBufferFree(sizeof(UiUniformData));
        uniformBuffer_.Reset();
    }
    bindGroupLayout_.Reset();
    gpuInitialized_ = false;
    device_ = nullptr;
}

void UiContext::Render(rhi::RenderPassEncoder& pass, uint32_t framebufferWidth, uint32_t framebufferHeight) {
    if (!gpuInitialized_ || !device_ || !device_->IsValid() || !pass || vertices_.empty() || indices_.empty() ||
        drawCmds_.empty()) {
        return;
    }

    for (auto& slot : fontSlots_) {
        if (slot.ready) {
            SyncFontBindGroup(slot);
        }
    }

    const bool resized{vertices_.size() > vertexCapacity_ || indices_.size() > indexCapacity_};
    EnsureGpuBuffers(vertices_.size(), indices_.size());

    const size_t vBytes{vertices_.size() * sizeof(UiVertex)};
    const size_t iBytes{indices_.size() * sizeof(uint32_t)};
    const size_t alignedIBytes{(iBytes + 3u) & ~size_t{3u}};
    if (!vertexBuffer_ || !indexBuffer_ || !uniformBuffer_ || !pipeline_ || fontSlots_.empty() ||
        !fontSlots_[0].bindGroup || vertices_.size() > vertexCapacity_ || indices_.size() > indexCapacity_ ||
        vBytes > vertexBufferBytes_ || alignedIBytes > indexBufferBytes_) {
        return;
    }

    UiUniformData ubo{};
    ubo.proj =
        glm::ortho(0.0f, static_cast<float>(viewportWidth_), static_cast<float>(viewportHeight_), 0.0f, -1.0f, 1.0f);
    ubo.sdfParams = glm::vec4{1.25f, 0.5f, currentBackdropView_ ? 1.0f : 0.0f, timeSec_};
    device_->WriteBufferValue(uniformBuffer_.Get(), ubo, 0);

    if (gpuDirty_ || resized) {
        device_->WriteBufferBytes(vertexBuffer_.Get(), 0,
                                  std::as_bytes(std::span<const UiVertex>{vertices_.data(), vertices_.size()}));
        device_->WriteBufferBytes(indexBuffer_.Get(), 0,
                                  std::as_bytes(std::span<const uint32_t>{indices_.data(), indices_.size()}));
        gpuDirty_ = false;
    }

    const uint32_t fbW{(framebufferWidth > 0) ? framebufferWidth : viewportWidth_};
    const uint32_t fbH{(framebufferHeight > 0) ? framebufferHeight : viewportHeight_};
    const float scaleX{static_cast<float>(fbW) / static_cast<float>(std::max(1u, viewportWidth_))};
    const float scaleY{static_cast<float>(fbH) / static_cast<float>(std::max(1u, viewportHeight_))};

    pass.SetPipeline(pipeline_.Get());
    pass.SetVertexBuffer(0, vertexBuffer_.Get(), 0, vBytes);
    pass.SetIndexBuffer(indexBuffer_.Get(), rhi::IndexFormat::Uint32, 0, alignedIBytes);

    const bool hasAnyScissor{drawCmds_.size() > 1u || (drawCmds_.size() == 1u && drawCmds_.front().hasScissor)};
    rhi::BindGroupHandle boundBg{};

    for (const auto& cmd : drawCmds_) {
        if (cmd.indexCount == 0u) {
            continue;
        }
        const uint32_t slotIdx{(cmd.fontSlot < fontSlots_.size() && fontSlots_[cmd.fontSlot].bindGroup) ? cmd.fontSlot
                                                                                                        : 0u};
        const rhi::BindGroupHandle desiredBg{fontSlots_[slotIdx].bindGroup.Get()};
        if (desiredBg != boundBg) {
            pass.SetBindGroup(0, desiredBg);
            boundBg = desiredBg;
        }

        if (hasAnyScissor) {
            if (cmd.hasScissor) {
                const uint32_t sx{
                    static_cast<uint32_t>(std::clamp(cmd.scissorRect.x * scaleX, 0.0f, static_cast<float>(fbW)))};
                const uint32_t sy{
                    static_cast<uint32_t>(std::clamp(cmd.scissorRect.y * scaleY, 0.0f, static_cast<float>(fbH)))};
                const uint32_t ex{static_cast<uint32_t>(
                    std::clamp((cmd.scissorRect.x + cmd.scissorRect.w) * scaleX, 0.0f, static_cast<float>(fbW)))};
                const uint32_t ey{static_cast<uint32_t>(
                    std::clamp((cmd.scissorRect.y + cmd.scissorRect.h) * scaleY, 0.0f, static_cast<float>(fbH)))};
                if (ex <= sx || ey <= sy) {
                    continue;
                }
                pass.SetScissorRect(sx, sy, ex - sx, ey - sy);
            } else {
                pass.SetScissorRect(0u, 0u, fbW, fbH);
            }
        }
        pass.DrawIndexed(cmd.indexCount, 1u, cmd.firstIndex, 0, 0);
    }
}

void UiContext::EnsureGpuBuffers(size_t vertexCount, size_t indexCount) {
    if (!device_ || !device_->IsValid()) {
        return;
    }
    if (vertexCount > vertexCapacity_) {
        const size_t nextCapacity{std::max(vertexCount * 2u, size_t{2048})};
        const uint64_t newBytes{nextCapacity * sizeof(UiVertex)};
        if (auto vbRes{device_->CreateBuffer({
                .label = "RetainedUIVertexBuffer",
                .size = newBytes,
                .usage = rhi::BufferUsage::Vertex | rhi::BufferUsage::CopyDst | rhi::BufferUsage::CpuRing,
            })};
            vbRes) {
            if (vertexBufferBytes_ > 0) {
                core::MemoryTracker::Instance().TrackBufferFree(vertexBufferBytes_);
            }
            vertexBuffer_ = std::move(*vbRes);
            vertexCapacity_ = nextCapacity;
            vertexBufferBytes_ = static_cast<size_t>(newBytes);
            core::MemoryTracker::Instance().TrackBufferAlloc(vertexBufferBytes_);
            gpuDirty_ = true;
        }
    }
    if (indexCount > indexCapacity_) {
        const size_t nextCapacity{std::max(indexCount * 2u, size_t{4096})};
        const uint64_t newBytes{((nextCapacity * sizeof(uint32_t)) + 3u) & ~size_t{3u}};
        if (auto ibRes{device_->CreateBuffer({
                .label = "RetainedUIIndexBuffer",
                .size = newBytes,
                .usage = rhi::BufferUsage::Index | rhi::BufferUsage::CopyDst | rhi::BufferUsage::CpuRing,
            })};
            ibRes) {
            if (indexBufferBytes_ > 0) {
                core::MemoryTracker::Instance().TrackBufferFree(indexBufferBytes_);
            }
            indexBuffer_ = std::move(*ibRes);
            indexCapacity_ = nextCapacity;
            indexBufferBytes_ = static_cast<size_t>(newBytes);
            core::MemoryTracker::Instance().TrackBufferAlloc(indexBufferBytes_);
            gpuDirty_ = true;
        }
    }
}

} // namespace bgl::ui
