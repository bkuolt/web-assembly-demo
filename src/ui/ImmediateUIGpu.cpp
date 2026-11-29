/**
 * @file ImmediateUIGpu.cpp
 * @brief RHI shader/pipeline/buffer setup, multi-font bind-group management,
 *        and batched submission for ImmediateUI.
 */
#include "core/Log.hpp"
#include "core/MemoryTracker.hpp"
#include "rhi/Device.hpp"
#include "ui/ImmediateUI.hpp"
#include <algorithm>
#include <array>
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
#define BGL_UI_SHADER_EMBEDDED 1
#endif
#endif

#ifndef BGL_UI_SHADER_EMBEDDED
static constexpr std::string_view kUiShaderWGSL = R"(
struct UiUniforms {
    proj : mat4x4<f32>,
    sdfParams : vec4<f32>,
};
@group(0) @binding(0) var<uniform> ubo : UiUniforms;
@group(0) @binding(1) var atlasSampler : sampler;
@group(0) @binding(2) var atlasTexture : texture_2d<f32>;
@group(0) @binding(3) var backdropSampler : sampler;
@group(0) @binding(4) var backdropTexture : texture_2d<f32>;
struct VertexInput {
    @location(0) pos : vec2<f32>,
    @location(1) uv : vec2<f32>,
    @location(2) color : vec4<f32>,
    @location(3) isSdf : f32,
    @location(4) sdfRect : vec4<f32>,
    @location(5) auxColor : vec4<f32>,
};
struct VertexOutput {
    @builtin(position) clipPos : vec4<f32>,
    @location(0) uv : vec2<f32>,
    @location(1) color : vec4<f32>,
    @location(2) isSdf : f32,
    @location(3) sdfRect : vec4<f32>,
    @location(4) auxColor : vec4<f32>,
    @location(5) screenUv : vec2<f32>,
};
fn sdRoundedBox(p : vec2<f32>, halfSize : vec2<f32>, radius : f32) -> f32 {
    let safeHalf = max(halfSize, vec2<f32>(1.0));
    let r = clamp(radius, 0.0, min(safeHalf.x, safeHalf.y));
    let q = abs(p) - safeHalf + vec2<f32>(r);
    return length(max(q, vec2<f32>(0.0))) + min(max(q.x, q.y), 0.0) - r;
}
fn hsv2rgb(c : vec3<f32>) -> vec3<f32> {
    let k = vec4<f32>(1.0, 2.0 / 3.0, 1.0 / 3.0, 3.0);
    let p = abs(fract(c.xxx + k.xyz) * 6.0 - k.www);
    return c.z * mix(k.xxx, clamp(p - k.xxx, vec3<f32>(0.0), vec3<f32>(1.0)), c.y);
}
@vertex
fn vs_main(in : VertexInput) -> VertexOutput {
    var out : VertexOutput;
    let clip = ubo.proj * vec4<f32>(in.pos, 0.0, 1.0);
    out.clipPos = clip;
    out.uv = in.uv;
    out.color = in.color;
    out.isSdf = in.isSdf;
    out.sdfRect = in.sdfRect;
    out.auxColor = in.auxColor;
    out.screenUv = vec2<f32>(clip.x * 0.5 + 0.5, 0.5 - clip.y * 0.5);
    return out;
}
@fragment
fn fs_main(in : VertexOutput) -> @location(0) vec4<f32> {
    let dist = textureSample(atlasTexture, atlasSampler, in.uv).a;
    let fwDist = max(fwidth(dist), 0.002) * max(ubo.sdfParams.x, 1.0);
    let boxDist = sdRoundedBox(in.uv, in.sdfRect.xy, in.sdfRect.z);
    let aaBox = max(fwidth(boxDist), 0.75);
    let backdropSample = textureSampleLevel(
        backdropTexture, backdropSampler, clamp(in.screenUv, vec2<f32>(0.0), vec2<f32>(1.0)), 0.0);
    let mode = i32(floor(in.isSdf + 0.5));
    if (mode == 1) {
        let sdfAlpha = smoothstep(ubo.sdfParams.y - fwDist, ubo.sdfParams.y + fwDist, dist);
        return vec4<f32>(in.color.rgb, in.color.a * sdfAlpha);
    }
    if (mode == 2 || mode == 4) {
        let outerAlpha = 1.0 - smoothstep(-aaBox, aaBox, boxDist);
        let borderW = max(in.sdfRect.w, 0.0);
        let hasBorder = step(0.01, borderW);
        let borderFactor = smoothstep(-aaBox, aaBox, boxDist + borderW) * hasBorder;
        var fillRgb = in.color.rgb;
        var fillAlpha = in.color.a;
        if (mode == 4 && ubo.sdfParams.z > 0.5) {
            let blurHdr = max(backdropSample.rgb, vec3<f32>(0.0));
            let blurLdr = blurHdr / (vec3<f32>(1.0) + blurHdr);
            let tintedGlass = blurLdr * 0.42 + in.color.rgb * in.color.a;
            let topSheen = exp(-max(in.uv.y + in.sdfRect.y, 0.0) * 0.12) * 0.06;
            fillRgb = clamp(tintedGlass + vec3<f32>(topSheen), vec3<f32>(0.0), vec3<f32>(1.0));
            fillAlpha = max(in.color.a, 0.88);
        }
        return vec4<f32>(mix(fillRgb, in.auxColor.rgb, borderFactor),
                         mix(fillAlpha, in.auxColor.a, borderFactor) * outerAlpha);
    }
    if (mode == 3) {
        let blur = max(in.sdfRect.w, 1.0);
        let falloff = exp(-max(boxDist, 0.0) * 3.2 / blur) * (1.0 - smoothstep(0.0, blur, boxDist));
        return vec4<f32>(in.color.rgb, in.color.a * falloff);
    }
    if (mode == 5) {
        let isHueBar = in.sdfRect.y >= 0.5;
        let hsvCol = select(
            hsv2rgb(vec3<f32>(fract(in.sdfRect.x), clamp(in.uv.x, 0.0, 1.0), clamp(1.0 - in.uv.y, 0.0, 1.0))),
            hsv2rgb(vec3<f32>(clamp(in.uv.y, 0.0, 1.0), 1.0, 1.0)),
            isHueBar);
        return vec4<f32>(hsvCol, in.color.a);
    }
    let hasGrad = step(0.001, in.auxColor.a);
    return mix(in.color, mix(in.color, in.auxColor, clamp(in.uv.y, 0.0, 1.0)), hasGrad);
}
)";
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

std::string_view ImmediateUI::GetEmbeddedShaderSource() noexcept {
    return kUiShaderWGSL;
}

core::Result<void> ImmediateUI::Initialize(rhi::Device* device, rhi::Format surfaceFormat, uint32_t sampleCount) {
    Shutdown();
    device_ = device;
    surfaceFormat_ = surfaceFormat;
    sampleCount_ = sampleCount;

    if (!device_ || !device_->IsValid()) {
        device_ = nullptr;
        return std::unexpected("Cannot initialize ImmediateUI without valid rhi::Device");
    }

    EnsureDefaultFontSlot();
    if (!fontSlots_[0].ready) {
        if (auto fontRes{LoadFont("default", text::FontQuery{.nameOrPath = "mono"}, 24.0f, true)}; !fontRes) {
            Shutdown();
            return fontRes;
        }
    }

    auto shaderRes = device_->CreateShader({
        .label = "ImmediateUI_Embedded_SDF_WGSL",
        .wgsl = kUiShaderWGSL,
        .spirv = GetEmbeddedUiSpirv(),
    });
    if (!shaderRes) {
        Shutdown();
        return std::unexpected(shaderRes.error());
    }

    auto ubRes = device_->CreateBuffer({
        .label = "ImmediateUIUniformBuffer",
        .size = sizeof(UiUniformData),
        .usage = rhi::BufferUsage::Uniform | rhi::BufferUsage::CopyDst | rhi::BufferUsage::CpuRing,
    });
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
    auto bglRes = device_->CreateBindGroupLayout({
        .label = "ImmediateUI_BGL",
        .entries = bglEntries,
    });
    if (!bglRes) {
        Shutdown();
        return std::unexpected(bglRes.error());
    }
    bindGroupLayout_ = std::move(*bglRes);

    const std::array<rhi::BindGroupLayoutHandle, 1> layouts{bindGroupLayout_.Get()};
    auto plRes = device_->CreatePipelineLayout({
        .label = "ImmediateUI_PL",
        .bindGroupLayouts = layouts,
    });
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

    auto rpRes = device_->CreateRenderPipeline({
        .label = "ImmediateUI_RenderPipeline",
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
    });
    if (!rpRes) {
        Shutdown();
        return std::unexpected(rpRes.error());
    }
    pipeline_ = std::move(*rpRes);

    auto sampRes = device_->CreateSampler({
        .label = "ImmediateUI_BackdropSampler",
        .addressModeU = rhi::AddressMode::ClampToEdge,
        .addressModeV = rhi::AddressMode::ClampToEdge,
        .addressModeW = rhi::AddressMode::ClampToEdge,
        .magFilter = rhi::FilterMode::Linear,
        .minFilter = rhi::FilterMode::Linear,
        .mipmapFilter = rhi::FilterMode::Linear,
        .maxAnisotropy = 1,
    });
    auto fbTexRes = device_->CreateTexture({
        .label = "ImmediateUI_FallbackBackdrop",
        .size = {1, 1, 1},
        .mipLevelCount = 1,
        .sampleCount = 1,
        .dimension = rhi::TextureDimension::Tex2D,
        .format = rhi::Format::RGBA8Unorm,
        .usage = rhi::TextureUsage::TextureBinding | rhi::TextureUsage::CopyDst,
    });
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
        return std::unexpected("Failed to create ImmediateUI backdrop fallback resources");
    }

    RebuildAllFontBindGroups();
    if (fontSlots_.empty() || !fontSlots_[0].bindGroup) {
        Shutdown();
        return std::unexpected("Failed to create ImmediateUI bind group");
    }

    gpuInitialized_ = true;
    BGL_LOG_INFO("ImmediateUI initialized (Font='{}', Atlas={}x{}, #embed WGSL shader={:.1f} KB)",
                 fontSlots_[0].atlas ? fontSlots_[0].atlas->GetFamilyName() : std::string_view{"None"},
                 fontSlots_[0].atlas ? fontSlots_[0].atlas->GetAtlasDimension() : 0u,
                 fontSlots_[0].atlas ? fontSlots_[0].atlas->GetAtlasDimension() : 0u,
                 static_cast<double>(kUiShaderWGSL.size()) / 1024.0);
    return {};
}

void ImmediateUI::SyncFontBindGroup(FontSlot& slot) {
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

    if (auto bgRes = device_->CreateBindGroup({
            .label = "ImmediateUI_FontBindGroup",
            .layout = bindGroupLayout_.Get(),
            .entries = bgEntries,
        });
        bgRes) {
        slot.bindGroup = std::move(*bgRes);
        slot.boundGeneration = gen;
    }
}

void ImmediateUI::RebuildAllFontBindGroups() {
    for (auto& slot : fontSlots_) {
        slot.boundGeneration = 0;
        SyncFontBindGroup(slot);
    }
}

void ImmediateUI::SetBackdropTextureView(rhi::TextureViewHandle view) noexcept {
    if (view == currentBackdropView_) {
        return;
    }
    currentBackdropView_ = view;
    if (gpuInitialized_) {
        RebuildAllFontBindGroups();
    }
}

void ImmediateUI::ReleaseDynamicBuffers() noexcept {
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

void ImmediateUI::Shutdown() noexcept {
    if (UI::GetContext() == this) {
        UI::SetContext(nullptr);
    }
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

void ImmediateUI::Render(rhi::RenderPassEncoder& pass, uint32_t framebufferWidth, uint32_t framebufferHeight) {
    if (!gpuInitialized_ || !device_ || !device_->IsValid() || !pass || vertices_.empty() || indices_.empty() ||
        drawCmds_.empty()) {
        return;
    }

    for (auto& slot : fontSlots_) {
        if (slot.ready) {
            SyncFontBindGroup(slot);
        }
    }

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
    device_->WriteBufferBytes(vertexBuffer_.Get(), 0,
                              std::as_bytes(std::span<const UiVertex>{vertices_.data(), vertices_.size()}));
    device_->WriteBufferBytes(indexBuffer_.Get(), 0,
                              std::as_bytes(std::span<const uint32_t>{indices_.data(), indices_.size()}));

    const uint32_t fbW{(framebufferWidth > 0) ? framebufferWidth : viewportWidth_};
    const uint32_t fbH{(framebufferHeight > 0) ? framebufferHeight : viewportHeight_};
    const float scaleX{static_cast<float>(fbW) / static_cast<float>(std::max(1u, viewportWidth_))};
    const float scaleY{static_cast<float>(fbH) / static_cast<float>(std::max(1u, viewportHeight_))};

    pass.SetPipeline(pipeline_.Get());
    pass.SetVertexBuffer(0, vertexBuffer_.Get(), 0, vBytes);
    pass.SetIndexBuffer(indexBuffer_.Get(), rhi::IndexFormat::Uint32, 0, alignedIBytes);

    const bool hasAnyScissor = drawCmds_.size() > 1 || (drawCmds_.size() == 1 && drawCmds_.front().hasScissor);
    rhi::BindGroupHandle boundBg{};

    for (const auto& cmd : drawCmds_) {
        if (cmd.indexCount == 0) {
            continue;
        }
        const uint32_t slotIdx =
            (cmd.fontSlot < fontSlots_.size() && fontSlots_[cmd.fontSlot].bindGroup) ? cmd.fontSlot : 0u;
        const rhi::BindGroupHandle desiredBg{fontSlots_[slotIdx].bindGroup.Get()};
        if (desiredBg != boundBg) {
            pass.SetBindGroup(0, desiredBg);
            boundBg = desiredBg;
        }

        if (hasAnyScissor) {
            if (cmd.hasScissor) {
                const uint32_t sx =
                    static_cast<uint32_t>(std::clamp(cmd.scissorRect.x * scaleX, 0.0f, static_cast<float>(fbW)));
                const uint32_t sy =
                    static_cast<uint32_t>(std::clamp(cmd.scissorRect.y * scaleY, 0.0f, static_cast<float>(fbH)));
                const uint32_t ex = static_cast<uint32_t>(
                    std::clamp((cmd.scissorRect.x + cmd.scissorRect.w) * scaleX, 0.0f, static_cast<float>(fbW)));
                const uint32_t ey = static_cast<uint32_t>(
                    std::clamp((cmd.scissorRect.y + cmd.scissorRect.h) * scaleY, 0.0f, static_cast<float>(fbH)));
                if (ex <= sx || ey <= sy) {
                    continue;
                }
                pass.SetScissorRect(sx, sy, ex - sx, ey - sy);
            } else {
                pass.SetScissorRect(0, 0, fbW, fbH);
            }
        }
        pass.DrawIndexed(cmd.indexCount, 1, cmd.firstIndex, 0, 0);
    }
}

void ImmediateUI::EnsureGpuBuffers(size_t vertexCount, size_t indexCount) {
    if (!device_ || !device_->IsValid()) {
        return;
    }
    if (vertexCount > vertexCapacity_) {
        const size_t nextCapacity{std::max(vertexCount * 2, size_t{2048})};
        const uint64_t newBytes{nextCapacity * sizeof(UiVertex)};
        if (auto vbRes = device_->CreateBuffer({
                .label = "ImmediateUIVertexBuffer",
                .size = newBytes,
                .usage = rhi::BufferUsage::Vertex | rhi::BufferUsage::CopyDst | rhi::BufferUsage::CpuRing,
            });
            vbRes) {
            if (vertexBufferBytes_ > 0) {
                core::MemoryTracker::Instance().TrackBufferFree(vertexBufferBytes_);
            }
            vertexBuffer_ = std::move(*vbRes);
            vertexCapacity_ = nextCapacity;
            vertexBufferBytes_ = static_cast<size_t>(newBytes);
            core::MemoryTracker::Instance().TrackBufferAlloc(vertexBufferBytes_);
        }
    }
    if (indexCount > indexCapacity_) {
        const size_t nextCapacity{std::max(indexCount * 2, size_t{4096})};
        const uint64_t newBytes{((nextCapacity * sizeof(uint32_t)) + 3u) & ~size_t{3u}};
        if (auto ibRes = device_->CreateBuffer({
                .label = "ImmediateUIIndexBuffer",
                .size = newBytes,
                .usage = rhi::BufferUsage::Index | rhi::BufferUsage::CopyDst | rhi::BufferUsage::CpuRing,
            });
            ibRes) {
            if (indexBufferBytes_ > 0) {
                core::MemoryTracker::Instance().TrackBufferFree(indexBufferBytes_);
            }
            indexBuffer_ = std::move(*ibRes);
            indexCapacity_ = nextCapacity;
            indexBufferBytes_ = static_cast<size_t>(newBytes);
            core::MemoryTracker::Instance().TrackBufferAlloc(indexBufferBytes_);
        }
    }
}

} // namespace bgl::ui
