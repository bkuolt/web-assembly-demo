/**
 * @file TextRenderer.cpp
 * @brief RHI 2D Batched Quad and Text Renderer implementation.
 */
#include "text/TextRenderer.hpp"
#include "core/Log.hpp"
#include "rhi/Device.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <glm/gtc/matrix_transform.hpp>

namespace bgl::text {

namespace {

#if defined(__has_embed)
#if __has_embed("shaders/text.wgsl")
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wc++26-extensions"
#endif
static constexpr char kEmbeddedTextWgslBytes[] = {
#embed "shaders/text.wgsl"
};
#if __has_embed("shaders/text.spv")
alignas(4) static constexpr unsigned char kEmbeddedTextSpvBytes[] = {
#embed "shaders/text.spv"
};
#define BGL_TEXT_SPIRV_EMBEDDED 1
#endif
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
static constexpr std::string_view kTextWGSL{kEmbeddedTextWgslBytes, sizeof(kEmbeddedTextWgslBytes)};
#define BGL_TEXT_SHADER_EMBEDDED 1
#endif
#endif

#ifndef BGL_TEXT_SHADER_EMBEDDED
constexpr std::string_view kTextWGSL = R"(
struct Uniforms {
    proj : mat4x4<f32>,
};
@group(0) @binding(0) var<uniform> ubo : Uniforms;
@group(0) @binding(1) var atlasSampler : sampler;
@group(0) @binding(2) var atlasTexture : texture_2d<f32>;
struct VertexInput {
    @location(0) pos : vec2<f32>,
    @location(1) uv : vec2<f32>,
    @location(2) color : vec4<f32>,
};
struct VertexOutput {
    @builtin(position) clipPos : vec4<f32>,
    @location(0) uv : vec2<f32>,
    @location(1) color : vec4<f32>,
};
@vertex
fn vs_main(in : VertexInput) -> VertexOutput {
    var out : VertexOutput;
    out.clipPos = ubo.proj * vec4<f32>(in.pos, 0.0, 1.0);
    out.uv = in.uv;
    out.color = in.color;
    return out;
}
@fragment
fn fs_main(in : VertexOutput) -> @location(0) vec4<f32> {
    let tex = textureSample(atlasTexture, atlasSampler, in.uv);
    return in.color * tex;
}
)";
#endif

[[nodiscard]] std::span<const uint32_t> GetEmbeddedTextSpirv() noexcept {
#if defined(BGL_TEXT_SPIRV_EMBEDDED)
    return std::span<const uint32_t>{reinterpret_cast<const uint32_t*>(kEmbeddedTextSpvBytes),
                                     sizeof(kEmbeddedTextSpvBytes) / sizeof(uint32_t)};
#else
    return {};
#endif
}

} // namespace

std::string_view TextRenderer::GetEmbeddedShaderSource() noexcept {
    return kTextWGSL;
}

TextRenderer::TextRenderer() = default;

TextRenderer::~TextRenderer() {
    Shutdown();
}

void TextRenderer::Shutdown() noexcept {
    vertexBatch_.clear();
    indexBatch_.clear();
    indexBuffer_.Reset();
    vertexBuffer_.Reset();
    vertexBufferCapacity_ = 0;
    indexBufferCapacity_ = 0;
    bindGroup_.Reset();
    uniformBuffer_.Reset();
    pipeline_.Reset();
    bindGroupLayout_.Reset();
    fontAtlas_ = nullptr;
    device_ = nullptr;
}

core::Result<void> TextRenderer::Initialize(rhi::Device* device, rhi::Format surfaceFormat, uint32_t sampleCount,
                                            FontAtlas& fontAtlas) {
    Shutdown();
    device_ = device;
    surfaceFormat_ = surfaceFormat;
    sampleCount_ = sampleCount;
    fontAtlas_ = &fontAtlas;

    if (!device_ || !device_->IsValid()) {
        device_ = nullptr;
        return std::unexpected("Cannot initialize TextRenderer without valid rhi::Device");
    }

    fontAtlas_->SyncGPU(*device_);

    auto shaderRes = device_->CreateShader({
        .label = "TextShader_WGSL",
        .wgsl = kTextWGSL,
        .spirv = GetEmbeddedTextSpirv(),
    });
    if (!shaderRes) {
        Shutdown();
        return std::unexpected(shaderRes.error());
    }

    auto ubRes = device_->CreateBuffer({
        .label = "TextUniformBuffer",
        .size = sizeof(glm::mat4),
        .usage = rhi::BufferUsage::Uniform | rhi::BufferUsage::CopyDst | rhi::BufferUsage::CpuRing,
    });
    if (!ubRes) {
        Shutdown();
        return std::unexpected(ubRes.error());
    }
    uniformBuffer_ = std::move(*ubRes);

    const std::array<rhi::BindGroupLayoutEntry, 3> bglEntries{
        rhi::BindGroupLayoutEntry::UniformBuffer(0, rhi::ShaderStage::Vertex, false, sizeof(glm::mat4)),
        rhi::BindGroupLayoutEntry::Sampler(1, rhi::ShaderStage::Fragment, rhi::SamplerBindingType::Filtering),
        rhi::BindGroupLayoutEntry::Texture(2, rhi::ShaderStage::Fragment, rhi::TextureSampleType::Float,
                                           rhi::TextureViewDimension::View2D),
    };
    auto bglRes = device_->CreateBindGroupLayout({
        .label = "TextRenderer_BGL",
        .entries = bglEntries,
    });
    if (!bglRes) {
        Shutdown();
        return std::unexpected(bglRes.error());
    }
    bindGroupLayout_ = std::move(*bglRes);

    const std::array<rhi::BindGroupLayoutHandle, 1> layouts{bindGroupLayout_.Get()};
    auto plRes = device_->CreatePipelineLayout({
        .label = "TextRenderer_PL",
        .bindGroupLayouts = layouts,
    });
    if (!plRes) {
        Shutdown();
        return std::unexpected(plRes.error());
    }

    const std::array<rhi::VertexAttribute, 3> vertAttrs{{
        {.format = rhi::VertexFormat::Float32x2, .offset = offsetof(TextVertex, pos), .shaderLocation = 0},
        {.format = rhi::VertexFormat::Float32x2, .offset = offsetof(TextVertex, uv), .shaderLocation = 1},
        {.format = rhi::VertexFormat::Float32x4, .offset = offsetof(TextVertex, color), .shaderLocation = 2},
    }};
    const std::array<rhi::VertexBufferLayout, 1> vbLayouts{{
        {.arrayStride = sizeof(TextVertex), .stepMode = rhi::VertexStepMode::Vertex, .attributes = vertAttrs},
    }};
    const std::array<rhi::ColorTargetState, 1> colorTargets{{
        {.format = surfaceFormat_, .blend = rhi::BlendState::AlphaBlend(), .writeMask = rhi::ColorWriteMask::All},
    }};

    auto rpRes = device_->CreateRenderPipeline({
        .label = "TextRenderer_Pipeline",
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
    RebuildBindGroup();

    BGL_LOG_INFO("TextRenderer initialized: format={}, sampleCount={}", static_cast<int>(surfaceFormat_), sampleCount_);
    return {};
}

void TextRenderer::RebuildBindGroup() {
    if (!device_ || !device_->IsValid() || !bindGroupLayout_ || !uniformBuffer_ || !fontAtlas_ ||
        !fontAtlas_->GetGPUSampler() || !fontAtlas_->GetGPUTextureView()) {
        return;
    }

    const std::array<rhi::BindGroupEntry, 3> bgEntries{
        rhi::BindGroupEntry::Buffer(0, uniformBuffer_.Get(), 0, sizeof(glm::mat4)),
        rhi::BindGroupEntry::Sampler(1, fontAtlas_->GetGPUSampler()),
        rhi::BindGroupEntry::TextureView(2, fontAtlas_->GetGPUTextureView()),
    };
    if (auto bgRes = device_->CreateBindGroup({
            .label = "TextRenderer_BindGroup",
            .layout = bindGroupLayout_.Get(),
            .entries = bgEntries,
        });
        bgRes) {
        bindGroup_ = std::move(*bgRes);
        boundAtlasGeneration_ = fontAtlas_->GetGpuTextureGeneration();
    }
}

void TextRenderer::SetFontAtlas(FontAtlas& fontAtlas) {
    fontAtlas_ = &fontAtlas;
    boundAtlasGeneration_ = 0;
    if (device_ && device_->IsValid()) {
        fontAtlas_->SyncGPU(*device_);
        RebuildBindGroup();
    }
}

glm::vec2 TextRenderer::MeasureText(std::string_view text, float scale) const {
    if (!fontAtlas_ || text.empty()) {
        return glm::vec2{0.0f};
    }
    return TextShaper::Measure(*fontAtlas_, text, scale);
}

void TextRenderer::DrawTextAligned(std::string_view text, float x, float y, float alignX, const glm::vec4& color,
                                   float scale) {
    if (!fontAtlas_ || text.empty()) {
        return;
    }
    const glm::vec2 dims{TextShaper::Measure(*fontAtlas_, text, scale)};
    DrawText(text, x - dims.x * alignX, y, color, scale);
}

void TextRenderer::EnsureBuffers(size_t vertexCount, size_t indexCount) {
    if (!device_ || !device_->IsValid()) {
        return;
    }
    if (vertexCount > vertexBufferCapacity_) {
        const size_t nextCapacity{std::max(vertexCount * 2, size_t{1024})};
        if (auto vbRes = device_->CreateBuffer({
                .label = "TextVertexBuffer",
                .size = (nextCapacity * sizeof(TextVertex) + 3u) & ~size_t{3u},
                .usage = rhi::BufferUsage::Vertex | rhi::BufferUsage::CopyDst | rhi::BufferUsage::CpuRing,
            });
            vbRes) {
            vertexBuffer_ = std::move(*vbRes);
            vertexBufferCapacity_ = nextCapacity;
        }
    }

    if (indexCount > indexBufferCapacity_) {
        const size_t nextCapacity{std::max(indexCount * 2, size_t{2048})};
        if (auto ibRes = device_->CreateBuffer({
                .label = "TextIndexBuffer",
                .size = (nextCapacity * sizeof(uint32_t) + 3u) & ~size_t{3u},
                .usage = rhi::BufferUsage::Index | rhi::BufferUsage::CopyDst | rhi::BufferUsage::CpuRing,
            });
            ibRes) {
            indexBuffer_ = std::move(*ibRes);
            indexBufferCapacity_ = nextCapacity;
        }
    }
}

void TextRenderer::DrawRect(float x, float y, float width, float height, const glm::vec4& color) {
    if (!fontAtlas_ || width <= 0.0f || height <= 0.0f)
        return;

    glm::vec2 whiteUV{fontAtlas_->GetWhitePixelUV()};
    uint32_t baseIdx{static_cast<uint32_t>(vertexBatch_.size())};

    vertexBatch_.push_back(TextVertex{.pos = glm::vec2(x, y), .uv = whiteUV, .color = color});
    vertexBatch_.push_back(TextVertex{.pos = glm::vec2(x + width, y), .uv = whiteUV, .color = color});
    vertexBatch_.push_back(TextVertex{.pos = glm::vec2(x + width, y + height), .uv = whiteUV, .color = color});
    vertexBatch_.push_back(TextVertex{.pos = glm::vec2(x, y + height), .uv = whiteUV, .color = color});

    indexBatch_.push_back(baseIdx + 0);
    indexBatch_.push_back(baseIdx + 1);
    indexBatch_.push_back(baseIdx + 2);
    indexBatch_.push_back(baseIdx + 0);
    indexBatch_.push_back(baseIdx + 2);
    indexBatch_.push_back(baseIdx + 3);
}

void TextRenderer::DrawRectWithBorder(float x, float y, float width, float height, const glm::vec4& fillColor,
                                      const glm::vec4& borderColor, float borderWidth) {
    DrawRect(x, y, width, height, fillColor);
    DrawRect(x, y, width, borderWidth, borderColor);
    DrawRect(x, y + height - borderWidth, width, borderWidth, borderColor);
    DrawRect(x, y + borderWidth, borderWidth, height - 2.0f * borderWidth, borderColor);
    DrawRect(x + width - borderWidth, y + borderWidth, borderWidth, height - 2.0f * borderWidth, borderColor);
}

void TextRenderer::DrawQuads(std::span<const TextQuad> quads) {
    for (const auto& quad : quads) {
        const uint32_t baseIdx{static_cast<uint32_t>(vertexBatch_.size())};

        vertexBatch_.push_back(TextVertex{.pos = glm::vec2{quad.posMin.x, quad.posMin.y},
                                          .uv = glm::vec2{quad.uvMin.x, quad.uvMin.y},
                                          .color = quad.color});
        vertexBatch_.push_back(TextVertex{.pos = glm::vec2{quad.posMax.x, quad.posMin.y},
                                          .uv = glm::vec2{quad.uvMax.x, quad.uvMin.y},
                                          .color = quad.color});
        vertexBatch_.push_back(TextVertex{.pos = glm::vec2{quad.posMax.x, quad.posMax.y},
                                          .uv = glm::vec2{quad.uvMax.x, quad.uvMax.y},
                                          .color = quad.color});
        vertexBatch_.push_back(TextVertex{.pos = glm::vec2{quad.posMin.x, quad.posMax.y},
                                          .uv = glm::vec2{quad.uvMin.x, quad.uvMax.y},
                                          .color = quad.color});

        indexBatch_.push_back(baseIdx + 0);
        indexBatch_.push_back(baseIdx + 1);
        indexBatch_.push_back(baseIdx + 2);
        indexBatch_.push_back(baseIdx + 0);
        indexBatch_.push_back(baseIdx + 2);
        indexBatch_.push_back(baseIdx + 3);
    }
}

void TextRenderer::DrawText(std::string_view text, float x, float y, const glm::vec4& color, float scale) {
    if (!fontAtlas_ || text.empty())
        return;

    const TextLayout layout{TextShaper::Shape(*fontAtlas_, text, x, y, color, scale)};
    DrawQuads(std::span<const TextQuad>{layout.quads});
}

void TextRenderer::Render(rhi::RenderPassEncoder& pass, uint32_t viewportWidth, uint32_t viewportHeight) {
    if (!pass || !device_ || !device_->IsValid() || !pipeline_ || !fontAtlas_ || indexBatch_.empty() ||
        viewportWidth == 0 || viewportHeight == 0) {
        vertexBatch_.clear();
        indexBatch_.clear();
        return;
    }

    fontAtlas_->SyncGPU(*device_);
    if (fontAtlas_->GetGpuTextureGeneration() != boundAtlasGeneration_ || !bindGroup_) {
        RebuildBindGroup();
    }
    if (!bindGroup_) {
        vertexBatch_.clear();
        indexBatch_.clear();
        return;
    }

    const glm::mat4 ortho =
        glm::ortho(0.0f, static_cast<float>(viewportWidth), static_cast<float>(viewportHeight), 0.0f, -1.0f, 1.0f);
    device_->WriteBufferValue(uniformBuffer_.Get(), ortho, 0);

    EnsureBuffers(vertexBatch_.size(), indexBatch_.size());
    if (!vertexBuffer_ || !indexBuffer_ || vertexBatch_.size() > vertexBufferCapacity_ ||
        indexBatch_.size() > indexBufferCapacity_) {
        vertexBatch_.clear();
        indexBatch_.clear();
        return;
    }
    device_->WriteBuffer(vertexBuffer_.Get(), std::span<const TextVertex>{vertexBatch_}, 0);
    device_->WriteBuffer(indexBuffer_.Get(), std::span<const uint32_t>{indexBatch_}, 0);

    pass.SetPipeline(pipeline_.Get());
    pass.SetBindGroup(0, bindGroup_.Get());
    pass.SetVertexBuffer(0, vertexBuffer_.Get(), 0, vertexBatch_.size() * sizeof(TextVertex));
    pass.SetIndexBuffer(indexBuffer_.Get(), rhi::IndexFormat::Uint32, 0, indexBatch_.size() * sizeof(uint32_t));
    pass.DrawIndexed(static_cast<uint32_t>(indexBatch_.size()), 1, 0, 0, 0);

    vertexBatch_.clear();
    indexBatch_.clear();
}

} // namespace bgl::text
