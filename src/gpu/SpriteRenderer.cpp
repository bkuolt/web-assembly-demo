/**
 * @file SpriteRenderer.cpp
 * @brief Batched RHI implementation of SpriteRenderer for 2D sprites and 3D HDR billboards.
 */
#include "gpu/SpriteRenderer.hpp"
#include "core/Log.hpp"
#include "core/MemoryTracker.hpp"
#include "gpu/ShaderManager.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <glm/gtc/matrix_transform.hpp>
#include <limits>
#include <span>
#include <utility>

namespace bgl::gpu {

namespace {

void AppendQuadIndices(std::vector<uint32_t>& idxs, uint32_t baseVertex) {
    idxs.push_back(baseVertex + 0u);
    idxs.push_back(baseVertex + 1u);
    idxs.push_back(baseVertex + 2u);
    idxs.push_back(baseVertex + 0u);
    idxs.push_back(baseVertex + 2u);
    idxs.push_back(baseVertex + 3u);
}

template <typename BatchVec>
void AppendCoalescedBatch(BatchVec& batches, rhi::RenderPipelineHandle pipe, uint64_t texKey, bool nearest,
                          uint32_t firstIndex) {
    if (!batches.empty()) {
        auto& back{batches.back()};
        if (back.pipeline == pipe && back.textureKey == texKey && back.nearestFilter == nearest) {
            back.indexCount += 6u;
            return;
        }
    }
    batches.push_back(
        {.pipeline = pipe, .textureKey = texKey, .nearestFilter = nearest, .firstIndex = firstIndex, .indexCount = 6u});
}

} // namespace

void SpriteRenderer::PassBuffers::Release() noexcept {
    if (vbBytes > 0) {
        core::MemoryTracker::Instance().TrackBufferFree(vbBytes);
        vbBytes = 0;
    }
    if (ibBytes > 0) {
        core::MemoryTracker::Instance().TrackBufferFree(ibBytes);
        ibBytes = 0;
    }
    if (uboTracked) {
        core::MemoryTracker::Instance().TrackBufferFree(sizeof(SpriteUniforms));
        uboTracked = false;
    }
    uboBg.Reset();
    ubo.Reset();
    ib.Reset();
    vb.Reset();
    vertexCap = 0;
    indexCap = 0;
}

SpriteRenderer::~SpriteRenderer() {
    Shutdown();
}

SpriteRenderer::SpriteRenderer(SpriteRenderer&& other) noexcept
    : device_{std::exchange(other.device_, nullptr)}, hdrFormat_{other.hdrFormat_},
      swapchainFormat_{other.swapchainFormat_}, hdrSampleCount_{other.hdrSampleCount_},
      depthFormat_{other.depthFormat_}, gpuInitialized_{std::exchange(other.gpuInitialized_, false)},
      uboBgl_{std::move(other.uboBgl_)}, texBgl_{std::move(other.texBgl_)},
      pipelineLayout_{std::move(other.pipelineLayout_)}, linearSampler_{std::move(other.linearSampler_)},
      nearestSampler_{std::move(other.nearestSampler_)}, hdrAlphaDepth_{std::move(other.hdrAlphaDepth_)},
      hdrAdditiveDepth_{std::move(other.hdrAdditiveDepth_)}, hdrAlphaNoDepth_{std::move(other.hdrAlphaNoDepth_)},
      hdrAdditiveNoDepth_{std::move(other.hdrAdditiveNoDepth_)}, swapAlpha_{std::move(other.swapAlpha_)},
      swapAdditive_{std::move(other.swapAdditive_)}, pass3d_{std::move(other.pass3d_)},
      pass2d_{std::move(other.pass2d_)}, textureCache_{std::move(other.textureCache_)},
      pendingSprites2D_{std::move(other.pendingSprites2D_)},
      pendingBillboards3D_{std::move(other.pendingBillboards3D_)}, scratchVerts_{std::move(other.scratchVerts_)},
      scratchIndices_{std::move(other.scratchIndices_)}, scratchBatches_{std::move(other.scratchBatches_)},
      last3DBatchCount_{other.last3DBatchCount_}, last2DBatchCount_{other.last2DBatchCount_} {}

SpriteRenderer& SpriteRenderer::operator=(SpriteRenderer&& other) noexcept {
    if (this != &other) {
        Shutdown();
        device_ = std::exchange(other.device_, nullptr);
        hdrFormat_ = other.hdrFormat_;
        swapchainFormat_ = other.swapchainFormat_;
        hdrSampleCount_ = other.hdrSampleCount_;
        depthFormat_ = other.depthFormat_;
        gpuInitialized_ = std::exchange(other.gpuInitialized_, false);
        uboBgl_ = std::move(other.uboBgl_);
        texBgl_ = std::move(other.texBgl_);
        pipelineLayout_ = std::move(other.pipelineLayout_);
        linearSampler_ = std::move(other.linearSampler_);
        nearestSampler_ = std::move(other.nearestSampler_);
        hdrAlphaDepth_ = std::move(other.hdrAlphaDepth_);
        hdrAdditiveDepth_ = std::move(other.hdrAdditiveDepth_);
        hdrAlphaNoDepth_ = std::move(other.hdrAlphaNoDepth_);
        hdrAdditiveNoDepth_ = std::move(other.hdrAdditiveNoDepth_);
        swapAlpha_ = std::move(other.swapAlpha_);
        swapAdditive_ = std::move(other.swapAdditive_);
        pass3d_ = std::move(other.pass3d_);
        pass2d_ = std::move(other.pass2d_);
        textureCache_ = std::move(other.textureCache_);
        pendingSprites2D_ = std::move(other.pendingSprites2D_);
        pendingBillboards3D_ = std::move(other.pendingBillboards3D_);
        scratchVerts_ = std::move(other.scratchVerts_);
        scratchIndices_ = std::move(other.scratchIndices_);
        scratchBatches_ = std::move(other.scratchBatches_);
        last3DBatchCount_ = other.last3DBatchCount_;
        last2DBatchCount_ = other.last2DBatchCount_;
    }
    return *this;
}

core::Result<void> SpriteRenderer::Initialize(rhi::Device* device, rhi::Format hdrFormat, rhi::Format swapchainFormat,
                                              uint32_t hdrSampleCount, rhi::Format depthFormat) {
    Shutdown();
    if (!device || !device->IsValid()) {
        return std::unexpected("SpriteRenderer requires a valid RHI device");
    }

    device_ = device;
    hdrFormat_ = hdrFormat;
    swapchainFormat_ = swapchainFormat;
    hdrSampleCount_ = std::max(1u, hdrSampleCount);
    depthFormat_ = depthFormat;

    const std::array<rhi::BindGroupLayoutEntry, 1> uboEntries{{
        rhi::BindGroupLayoutEntry::UniformBuffer(0, rhi::ShaderStage::VertexFragment, false, sizeof(SpriteUniforms)),
    }};
    if (auto res{device_->CreateBindGroupLayout({.label = "SpriteUboBgl", .entries = uboEntries})}; res) {
        uboBgl_ = std::move(*res);
    }

    const std::array<rhi::BindGroupLayoutEntry, 2> texEntries{{
        rhi::BindGroupLayoutEntry::Sampler(0, rhi::ShaderStage::Fragment, rhi::SamplerBindingType::Filtering),
        rhi::BindGroupLayoutEntry::Texture(1, rhi::ShaderStage::Fragment, rhi::TextureSampleType::Float,
                                           rhi::TextureViewDimension::View2D),
    }};
    if (auto res{device_->CreateBindGroupLayout({.label = "SpriteTexBgl", .entries = texEntries})}; res) {
        texBgl_ = std::move(*res);
    }

    if (uboBgl_ && texBgl_) {
        const std::array<rhi::BindGroupLayoutHandle, 2> bgls{uboBgl_.Get(), texBgl_.Get()};
        if (auto res{device_->CreatePipelineLayout({.label = "SpritePipelineLayout", .bindGroupLayouts = bgls})}; res) {
            pipelineLayout_ = std::move(*res);
        }
    }

    if (auto res = device_->CreateSampler({
            .label = "SpriteLinearSampler",
            .addressModeU = rhi::AddressMode::ClampToEdge,
            .addressModeV = rhi::AddressMode::ClampToEdge,
            .magFilter = rhi::FilterMode::Linear,
            .minFilter = rhi::FilterMode::Linear,
            .mipmapFilter = rhi::FilterMode::Linear,
            .maxAnisotropy = 1,
        });
        res) {
        linearSampler_ = std::move(*res);
    }

    if (auto res = device_->CreateSampler({
            .label = "SpriteNearestSampler",
            .addressModeU = rhi::AddressMode::ClampToEdge,
            .addressModeV = rhi::AddressMode::ClampToEdge,
            .magFilter = rhi::FilterMode::Nearest,
            .minFilter = rhi::FilterMode::Nearest,
            .mipmapFilter = rhi::FilterMode::Nearest,
            .maxAnisotropy = 1,
        });
        res) {
        nearestSampler_ = std::move(*res);
    }

    if (!uboBgl_ || !texBgl_ || !pipelineLayout_ || !linearSampler_ || !nearestSampler_) {
        Shutdown();
        return std::unexpected("Failed to create SpriteRenderer layouts or samplers");
    }

    if (auto res{CreatePassUniformBuffer(pass3d_, "Sprite3DUbo")}; !res) {
        Shutdown();
        return res;
    }
    if (auto res{CreatePassUniformBuffer(pass2d_, "Sprite2DUbo")}; !res) {
        Shutdown();
        return res;
    }

    auto shaderRes{ReloadShader()};
    if (!shaderRes) {
        Shutdown();
        return shaderRes;
    }

    // Seed built-in 1x1 white fallback texture under ID 0
    (void)ResolveTextureBindGroup(nullptr);

    gpuInitialized_ = true;
    BGL_LOG_INFO("SpriteRenderer initialized cleanly (HDR MSAA={}x, Swapchain={})", hdrSampleCount_,
                 static_cast<int>(swapchainFormat_));
    return {};
}

core::Result<void> SpriteRenderer::CreatePassUniformBuffer(PassBuffers& pass, std::string_view label) {
    auto uboRes = device_->CreateBuffer({
        .label = label,
        .size = sizeof(SpriteUniforms),
        .usage = rhi::BufferUsage::Uniform | rhi::BufferUsage::CopyDst | rhi::BufferUsage::CpuRing,
    });
    if (!uboRes) {
        return std::unexpected("Failed to create SpriteRenderer uniform buffer");
    }
    pass.ubo = std::move(*uboRes);
    core::MemoryTracker::Instance().TrackBufferAlloc(sizeof(SpriteUniforms));
    pass.uboTracked = true;

    const std::array<rhi::BindGroupEntry, 1> bgEntries{{
        rhi::BindGroupEntry::Buffer(0, pass.ubo.Get(), 0, sizeof(SpriteUniforms)),
    }};
    auto bgRes = device_->CreateBindGroup({
        .label = label,
        .layout = uboBgl_.Get(),
        .entries = bgEntries,
    });
    if (!bgRes) {
        return std::unexpected("Failed to create SpriteRenderer uniform bind group");
    }
    pass.uboBg = std::move(*bgRes);
    return {};
}

core::Result<void> SpriteRenderer::ReloadShader() {
    if (!device_ || !device_->IsValid() || !pipelineLayout_) {
        return std::unexpected("Cannot reload sprite shader before SpriteRenderer initialization");
    }
    auto smRes{ShaderManager::Instance().LoadAndCompile(device_, "sprite.wgsl", "SpriteRendererWGSL")};
    if (!smRes) {
        return std::unexpected(smRes.error());
    }
    return BuildAllPipelines(smRes->Get());
}

RenderPipelineHandle SpriteRenderer::CreateSinglePipeline(rhi::ShaderHandle shaderModule, rhi::Format colorFormat,
                                                          uint32_t sampleCount, bool useDepth, bool depthTest,
                                                          core::SpriteBlendMode blendMode, std::string_view label) {
    const std::array<rhi::VertexAttribute, 3> attrs{{
        {rhi::VertexFormat::Float32x3, offsetof(SpriteVertex, pos), 0},
        {rhi::VertexFormat::Float32x2, offsetof(SpriteVertex, uv), 1},
        {rhi::VertexFormat::Float32x4, offsetof(SpriteVertex, color), 2},
    }};

    const std::array<rhi::VertexBufferLayout, 1> vbLayouts{{
        {
            .arrayStride = sizeof(SpriteVertex),
            .stepMode = rhi::VertexStepMode::Vertex,
            .attributes = attrs,
        },
    }};

    const rhi::BlendFactor dstFactor =
        (blendMode == core::SpriteBlendMode::Additive) ? rhi::BlendFactor::One : rhi::BlendFactor::OneMinusSrcAlpha;
    const rhi::BlendState blend{
        .color = {.operation = rhi::BlendOp::Add, .srcFactor = rhi::BlendFactor::SrcAlpha, .dstFactor = dstFactor},
        .alpha = {.operation = rhi::BlendOp::Add, .srcFactor = rhi::BlendFactor::One, .dstFactor = dstFactor},
    };

    const std::array<rhi::ColorTargetState, 1> colorTargets{{
        {
            .format = colorFormat,
            .blend = blend,
            .writeMask = rhi::ColorWriteMask::All,
        },
    }};

    std::optional<rhi::DepthStencilState> depthState{};
    if (useDepth) {
        depthState = rhi::DepthStencilState{
            .format = depthFormat_,
            .depthWriteEnabled = false,
            .depthCompare = depthTest ? rhi::CompareOp::LessEqual : rhi::CompareOp::Always,
        };
    }

    auto pipeRes = device_->CreateRenderPipeline({
        .label = label,
        .layout = pipelineLayout_.Get(),
        .vertexShader = shaderModule,
        .vertexEntry = "vs_sprite",
        .vertexBuffers = vbLayouts,
        .fragmentShader = shaderModule,
        .fragmentEntry = "fs_sprite",
        .colorTargets = colorTargets,
        .depthStencil = depthState,
        .topology = rhi::Topology::TriangleList,
        .cullMode = rhi::CullMode::None,
        .sampleCount = sampleCount,
    });
    if (!pipeRes) {
        return {};
    }
    return std::move(*pipeRes);
}

core::Result<void> SpriteRenderer::BuildAllPipelines(rhi::ShaderHandle shaderModule) {
    auto pHdrAlphaDepth = CreateSinglePipeline(shaderModule, hdrFormat_, hdrSampleCount_, true, true,
                                               core::SpriteBlendMode::Alpha, "Sprite_Hdr_Alpha_Depth");
    auto pHdrAddDepth = CreateSinglePipeline(shaderModule, hdrFormat_, hdrSampleCount_, true, true,
                                             core::SpriteBlendMode::Additive, "Sprite_Hdr_Add_Depth");
    auto pHdrAlphaNoDepth = CreateSinglePipeline(shaderModule, hdrFormat_, hdrSampleCount_, true, false,
                                                 core::SpriteBlendMode::Alpha, "Sprite_Hdr_Alpha_NoDepth");
    auto pHdrAddNoDepth = CreateSinglePipeline(shaderModule, hdrFormat_, hdrSampleCount_, true, false,
                                               core::SpriteBlendMode::Additive, "Sprite_Hdr_Add_NoDepth");
    auto pSwapAlpha = CreateSinglePipeline(shaderModule, swapchainFormat_, 1u, false, false,
                                           core::SpriteBlendMode::Alpha, "Sprite_Swap_Alpha");
    auto pSwapAdd = CreateSinglePipeline(shaderModule, swapchainFormat_, 1u, false, false,
                                         core::SpriteBlendMode::Additive, "Sprite_Swap_Add");

    if (!pHdrAlphaDepth || !pHdrAddDepth || !pHdrAlphaNoDepth || !pHdrAddNoDepth || !pSwapAlpha || !pSwapAdd) {
        return std::unexpected("Failed to create one or more SpriteRenderer RHI pipelines");
    }

    hdrAlphaDepth_ = std::move(pHdrAlphaDepth);
    hdrAdditiveDepth_ = std::move(pHdrAddDepth);
    hdrAlphaNoDepth_ = std::move(pHdrAlphaNoDepth);
    hdrAdditiveNoDepth_ = std::move(pHdrAddNoDepth);
    swapAlpha_ = std::move(pSwapAlpha);
    swapAdditive_ = std::move(pSwapAdd);
    return {};
}

void SpriteRenderer::Shutdown() noexcept {
    pass3d_.Release();
    pass2d_.Release();

    for (auto& [id, entry] : textureCache_) {
        if (entry.trackedBytes > 0) {
            core::MemoryTracker::Instance().TrackTextureFree(entry.trackedBytes);
        }
    }
    textureCache_.clear();

    hdrAlphaDepth_.Reset();
    hdrAdditiveDepth_.Reset();
    hdrAlphaNoDepth_.Reset();
    hdrAdditiveNoDepth_.Reset();
    swapAlpha_.Reset();
    swapAdditive_.Reset();
    nearestSampler_.Reset();
    linearSampler_.Reset();
    pipelineLayout_.Reset();
    texBgl_.Reset();
    uboBgl_.Reset();

    pendingSprites2D_.clear();
    pendingBillboards3D_.clear();
    scratchVerts_.clear();
    scratchIndices_.clear();
    scratchBatches_.clear();
    last3DBatchCount_ = 0;
    last2DBatchCount_ = 0;
    gpuInitialized_ = false;
    device_ = nullptr;
}

void SpriteRenderer::SubmitSprite(const core::Sprite& sprite) {
    if (!sprite.visible || sprite.color.a <= 0.001f || sprite.size.x <= 0.0f || sprite.size.y <= 0.0f) {
        return;
    }
    pendingSprites2D_.push_back(sprite);
}

void SpriteRenderer::SubmitBillboard(const core::Billboard& billboard) {
    if (!billboard.visible || billboard.color.a <= 0.001f || billboard.size.x <= 0.0f || billboard.size.y <= 0.0f) {
        return;
    }
    pendingBillboards3D_.push_back(billboard);
}

void SpriteRenderer::BuildSpriteQuad(const core::Sprite& sprite, std::vector<SpriteVertex>& outVerts) {
    const float lx0{-sprite.anchor.x * sprite.size.x};
    const float lx1{(1.0f - sprite.anchor.x) * sprite.size.x};
    const float ly0{-sprite.anchor.y * sprite.size.y};
    const float ly1{(1.0f - sprite.anchor.y) * sprite.size.y};

    const float c{std::cos(sprite.rotationRad)};
    const float s{std::sin(sprite.rotationRad)};
    auto transformPt = [&](float lx, float ly) -> glm::vec3 {
        return glm::vec3{sprite.position.x + (lx * c - ly * s), sprite.position.y + (lx * s + ly * c), 0.0f};
    };

    glm::vec2 uvMin{};
    glm::vec2 uvMax{};
    sprite.ComputeEffectiveUVs(uvMin, uvMax);

    outVerts.push_back(SpriteVertex{transformPt(lx0, ly0), {uvMin.x, uvMin.y}, sprite.color});
    outVerts.push_back(SpriteVertex{transformPt(lx1, ly0), {uvMax.x, uvMin.y}, sprite.color});
    outVerts.push_back(SpriteVertex{transformPt(lx1, ly1), {uvMax.x, uvMax.y}, sprite.color});
    outVerts.push_back(SpriteVertex{transformPt(lx0, ly1), {uvMin.x, uvMax.y}, sprite.color});
}

void SpriteRenderer::BuildBillboardQuad(const core::Billboard& billboard, const glm::vec3& cameraPos,
                                        const glm::mat4& viewMatrix, std::vector<SpriteVertex>& outVerts) {
    glm::vec3 right{1.0f, 0.0f, 0.0f};
    glm::vec3 up{0.0f, 1.0f, 0.0f};
    billboard.ComputeBasis(cameraPos, viewMatrix, right, up);

    const float minX{-billboard.anchor.x * billboard.size.x};
    const float maxX{(1.0f - billboard.anchor.x) * billboard.size.x};
    const float minY{-(1.0f - billboard.anchor.y) * billboard.size.y};
    const float maxY{billboard.anchor.y * billboard.size.y};

    glm::vec2 uvMin{};
    glm::vec2 uvMax{};
    billboard.ComputeEffectiveUVs(uvMin, uvMax);

    const glm::vec3& p{billboard.position};
    outVerts.push_back(SpriteVertex{p + right * minX + up * maxY, {uvMin.x, uvMin.y}, billboard.color});
    outVerts.push_back(SpriteVertex{p + right * maxX + up * maxY, {uvMax.x, uvMin.y}, billboard.color});
    outVerts.push_back(SpriteVertex{p + right * maxX + up * minY, {uvMax.x, uvMax.y}, billboard.color});
    outVerts.push_back(SpriteVertex{p + right * minX + up * minY, {uvMin.x, uvMax.y}, billboard.color});
}

rhi::BindGroupHandle SpriteRenderer::ResolveTextureBindGroup(const std::shared_ptr<const core::SpriteTexture>& tex) {
    if (!device_ || !device_->IsValid()) {
        return nullptr;
    }

    const uint64_t key{(tex && tex->IsValid()) ? tex->id : 0ULL};
    const bool nearest{tex ? tex->nearestFilter : true};

    if (const auto it{textureCache_.find(key)}; it != textureCache_.end()) {
        if (it->second.bindGroup && (key == 0ULL || it->second.nearestFilter == nearest)) {
            return it->second.bindGroup.Get();
        }
    }

    CachedTexture entry;
    uint32_t w{1};
    uint32_t h{1};
    rhi::Format fmt{rhi::Format::RGBA8Unorm};
    std::array<uint8_t, 4> whitePx{255, 255, 255, 255};
    const uint8_t* pxPtr{whitePx.data()};
    size_t pxSize{whitePx.size()};

    if (key != 0ULL) {
        w = tex->width;
        h = tex->height;
        fmt = tex->srgb ? rhi::Format::RGBA8UnormSrgb : rhi::Format::RGBA8Unorm;
        const uint64_t requiredBytes{static_cast<uint64_t>(w) * static_cast<uint64_t>(h) * 4ULL};
        if (w == 0 || h == 0 || w > 16384u || h > 16384u || requiredBytes > std::numeric_limits<size_t>::max() ||
            tex->rgbaPixels.size() < requiredBytes) {
            return nullptr;
        }
        pxPtr = tex->rgbaPixels.data();
        pxSize = static_cast<size_t>(requiredBytes);
        entry.owner = tex;
    }

    auto texRes = device_->CreateTexture({
        .label = "SpriteTexture",
        .size = {w, h, 1},
        .mipLevelCount = 1,
        .sampleCount = 1,
        .dimension = rhi::TextureDimension::Tex2D,
        .format = fmt,
        .usage = rhi::TextureUsage::TextureBinding | rhi::TextureUsage::CopyDst,
    });
    if (!texRes) {
        return nullptr;
    }
    entry.texture = std::move(*texRes);

    device_->WriteTexture({.texture = entry.texture.Get()}, std::as_bytes(std::span<const uint8_t>{pxPtr, pxSize}),
                          {.offset = 0, .bytesPerRow = w * 4u, .rowsPerImage = h}, {w, h, 1});

    auto viewRes = device_->CreateTextureView(entry.texture.Get(), {.label = "SpriteTextureView"});
    if (!viewRes) {
        return nullptr;
    }
    entry.view = std::move(*viewRes);
    entry.nearestFilter = nearest;

    const std::array<rhi::BindGroupEntry, 2> bgEntries{{
        rhi::BindGroupEntry::Sampler(0, nearest ? nearestSampler_.Get() : linearSampler_.Get()),
        rhi::BindGroupEntry::TextureView(1, entry.view.Get()),
    }};
    auto bgRes = device_->CreateBindGroup({
        .label = "SpriteTextureBg",
        .layout = texBgl_.Get(),
        .entries = bgEntries,
    });
    if (!bgRes) {
        return nullptr;
    }
    entry.bindGroup = std::move(*bgRes);

    entry.trackedBytes = pxSize;
    core::MemoryTracker::Instance().TrackTextureAlloc(entry.trackedBytes);

    auto& stored{textureCache_[key]};
    if (stored.trackedBytes > 0) {
        core::MemoryTracker::Instance().TrackTextureFree(stored.trackedBytes);
    }
    stored = std::move(entry);
    return stored.bindGroup.Get();
}

bool SpriteRenderer::EnsurePassGeometryCapacity(PassBuffers& pass, size_t vertexCount, size_t indexCount) {
    if (!device_ || !device_->IsValid()) {
        return false;
    }
    if (vertexCount > pass.vertexCap) {
        if (vertexCount > std::numeric_limits<size_t>::max() / (2u * sizeof(SpriteVertex))) {
            return false;
        }
        const size_t nextCap{std::max(vertexCount * 2u, size_t{256})};
        const uint64_t bufBytes{static_cast<uint64_t>(nextCap) * sizeof(SpriteVertex)};
        if (bufBytes > std::numeric_limits<size_t>::max()) {
            return false;
        }
        auto nextVb = device_->CreateBuffer({
            .label = "SpriteVertexBuffer",
            .size = bufBytes,
            .usage = rhi::BufferUsage::Vertex | rhi::BufferUsage::CopyDst | rhi::BufferUsage::CpuRing,
        });
        if (!nextVb) {
            return false;
        }
        if (pass.vbBytes > 0) {
            core::MemoryTracker::Instance().TrackBufferFree(pass.vbBytes);
        }
        pass.vb = std::move(*nextVb);
        pass.vertexCap = nextCap;
        pass.vbBytes = static_cast<size_t>(bufBytes);
        core::MemoryTracker::Instance().TrackBufferAlloc(pass.vbBytes);
    }
    if (indexCount > pass.indexCap) {
        if (indexCount > (std::numeric_limits<size_t>::max() - 3u) / (2u * sizeof(uint32_t))) {
            return false;
        }
        const size_t nextCap{std::max(indexCount * 2u, size_t{384})};
        const uint64_t alignedBytes{((static_cast<uint64_t>(nextCap) * sizeof(uint32_t)) + 3ULL) & ~uint64_t{3u}};
        if (alignedBytes > std::numeric_limits<size_t>::max()) {
            return false;
        }
        auto nextIb = device_->CreateBuffer({
            .label = "SpriteIndexBuffer",
            .size = alignedBytes,
            .usage = rhi::BufferUsage::Index | rhi::BufferUsage::CopyDst | rhi::BufferUsage::CpuRing,
        });
        if (!nextIb) {
            return false;
        }
        if (pass.ibBytes > 0) {
            core::MemoryTracker::Instance().TrackBufferFree(pass.ibBytes);
        }
        pass.ib = std::move(*nextIb);
        pass.indexCap = nextCap;
        pass.ibBytes = static_cast<size_t>(alignedBytes);
        core::MemoryTracker::Instance().TrackBufferAlloc(pass.ibBytes);
    }
    return true;
}

void SpriteRenderer::EmitBatches(rhi::RenderPassEncoder& pass, const PassBuffers& gpuBufs,
                                 const std::vector<SpriteVertex>& verts, const std::vector<uint32_t>& idxs,
                                 const SpriteUniforms& uboData, const std::vector<DrawBatch>& batches) {
    if (!pass || !device_ || !device_->IsValid() || verts.empty() || idxs.empty() || batches.empty() || !gpuBufs.vb ||
        !gpuBufs.ib || !gpuBufs.ubo || !gpuBufs.uboBg) {
        return;
    }

    const size_t vBytes{verts.size() * sizeof(SpriteVertex)};
    const size_t iBytes{idxs.size() * sizeof(uint32_t)};
    device_->WriteBufferValue(gpuBufs.ubo.Get(), uboData, 0);
    device_->WriteBuffer(gpuBufs.vb.Get(), std::span<const SpriteVertex>{verts.data(), verts.size()}, 0);
    device_->WriteBuffer(gpuBufs.ib.Get(), std::span<const uint32_t>{idxs.data(), idxs.size()}, 0);

    pass.SetVertexBuffer(0, gpuBufs.vb.Get(), 0, vBytes);
    pass.SetIndexBuffer(gpuBufs.ib.Get(), rhi::IndexFormat::Uint32, 0, iBytes);
    pass.SetBindGroup(0, gpuBufs.uboBg.Get());

    rhi::RenderPipelineHandle boundPipeline{};
    rhi::BindGroupHandle boundTexBg{};

    for (const auto& batch : batches) {
        if (!batch.pipeline || batch.indexCount == 0) {
            continue;
        }
        rhi::BindGroupHandle texBg{};
        if (const auto it{textureCache_.find(batch.textureKey)}; it != textureCache_.end()) {
            texBg = it->second.bindGroup.Get();
        }
        if (!texBg) {
            continue;
        }
        if (batch.pipeline != boundPipeline) {
            pass.SetPipeline(batch.pipeline);
            boundPipeline = batch.pipeline;
        }
        if (texBg != boundTexBg) {
            pass.SetBindGroup(1, texBg);
            boundTexBg = texBg;
        }
        pass.DrawIndexed(batch.indexCount, 1, batch.firstIndex, 0, 0);
    }
}

void SpriteRenderer::Render3D(rhi::RenderPassEncoder& hdrTransparentPass, const glm::mat4& viewProj,
                              const glm::vec3& cameraPos, const glm::mat4& viewMatrix) {
    last3DBatchCount_ = 0;
    if (!gpuInitialized_ || !hdrTransparentPass || pendingBillboards3D_.empty()) {
        return;
    }

    std::stable_sort(pendingBillboards3D_.begin(), pendingBillboards3D_.end(),
                     [&cameraPos](const core::Billboard& a, const core::Billboard& b) {
                         if (a.depthTest != b.depthTest) {
                             return a.depthTest; // Depth-tested billboards first, non-depth markers after
                         }
                         const glm::vec3 da{a.position - cameraPos};
                         const glm::vec3 db{b.position - cameraPos};
                         return glm::dot(da, da) > glm::dot(db, db); // Back-to-front sorting
                     });

    scratchVerts_.clear();
    scratchIndices_.clear();
    scratchBatches_.clear();
    scratchVerts_.reserve(pendingBillboards3D_.size() * 4u);
    scratchIndices_.reserve(pendingBillboards3D_.size() * 6u);

    for (const auto& bb : pendingBillboards3D_) {
        (void)ResolveTextureBindGroup(bb.texture);
        const uint64_t texKey{(bb.texture && bb.texture->IsValid()) ? bb.texture->id : 0ULL};
        const bool nearest{bb.texture ? bb.texture->nearestFilter : true};

        rhi::RenderPipelineHandle pipe{};
        if (bb.depthTest) {
            pipe = (bb.blend == core::SpriteBlendMode::Additive) ? hdrAdditiveDepth_.Get() : hdrAlphaDepth_.Get();
        } else {
            pipe = (bb.blend == core::SpriteBlendMode::Additive) ? hdrAdditiveNoDepth_.Get() : hdrAlphaNoDepth_.Get();
        }

        const uint32_t firstIndex{static_cast<uint32_t>(scratchIndices_.size())};
        const uint32_t baseVertex{static_cast<uint32_t>(scratchVerts_.size())};
        BuildBillboardQuad(bb, cameraPos, viewMatrix, scratchVerts_);
        AppendQuadIndices(scratchIndices_, baseVertex);
        AppendCoalescedBatch(scratchBatches_, pipe, texKey, nearest, firstIndex);
    }

    if (!EnsurePassGeometryCapacity(pass3d_, scratchVerts_.size(), scratchIndices_.size())) {
        return;
    }

    SpriteUniforms ubo{};
    ubo.viewProj = viewProj;
    ubo.params = glm::vec4{0.0f, 0.0f, 0.0f, 0.0f}; // HDR target stays linear
    EmitBatches(hdrTransparentPass, pass3d_, scratchVerts_, scratchIndices_, ubo, scratchBatches_);
    last3DBatchCount_ = scratchBatches_.size();
}

void SpriteRenderer::Render2D(rhi::RenderPassEncoder& swapchainPass, uint32_t viewportWidth, uint32_t viewportHeight) {
    last2DBatchCount_ = 0;
    if (!gpuInitialized_ || !swapchainPass || pendingSprites2D_.empty()) {
        return;
    }

    std::stable_sort(pendingSprites2D_.begin(), pendingSprites2D_.end(),
                     [](const core::Sprite& a, const core::Sprite& b) {
                         if (a.layer != b.layer) {
                             return a.layer < b.layer;
                         }
                         if (a.blend != b.blend) {
                             return a.blend < b.blend;
                         }
                         const uint64_t ta{(a.texture && a.texture->IsValid()) ? a.texture->id : 0ULL};
                         const uint64_t tb{(b.texture && b.texture->IsValid()) ? b.texture->id : 0ULL};
                         return ta < tb;
                     });

    scratchVerts_.clear();
    scratchIndices_.clear();
    scratchBatches_.clear();
    scratchVerts_.reserve(pendingSprites2D_.size() * 4u);
    scratchIndices_.reserve(pendingSprites2D_.size() * 6u);

    for (const auto& sp : pendingSprites2D_) {
        (void)ResolveTextureBindGroup(sp.texture);
        const uint64_t texKey{(sp.texture && sp.texture->IsValid()) ? sp.texture->id : 0ULL};
        const bool nearest{sp.texture ? sp.texture->nearestFilter : true};
        const rhi::RenderPipelineHandle pipe =
            (sp.blend == core::SpriteBlendMode::Additive) ? swapAdditive_.Get() : swapAlpha_.Get();

        const uint32_t firstIndex{static_cast<uint32_t>(scratchIndices_.size())};
        const uint32_t baseVertex{static_cast<uint32_t>(scratchVerts_.size())};
        BuildSpriteQuad(sp, scratchVerts_);
        AppendQuadIndices(scratchIndices_, baseVertex);
        AppendCoalescedBatch(scratchBatches_, pipe, texKey, nearest, firstIndex);
    }

    if (!EnsurePassGeometryCapacity(pass2d_, scratchVerts_.size(), scratchIndices_.size())) {
        return;
    }

    const float w{static_cast<float>(std::max(1u, viewportWidth))};
    const float h{static_cast<float>(std::max(1u, viewportHeight))};
    SpriteUniforms ubo{};
    ubo.viewProj = glm::ortho(0.0f, w, h, 0.0f, -1.0f, 1.0f);
    ubo.params = glm::vec4{rhi::IsSrgbFormat(swapchainFormat_) ? 0.0f : 1.0f, 0.0f, 0.0f, 0.0f};
    EmitBatches(swapchainPass, pass2d_, scratchVerts_, scratchIndices_, ubo, scratchBatches_);
    last2DBatchCount_ = scratchBatches_.size();
}

void SpriteRenderer::PruneExpiredTextures() noexcept {
    for (auto it{textureCache_.begin()}; it != textureCache_.end();) {
        if (it->first != 0ULL && it->second.owner.expired()) {
            if (it->second.trackedBytes > 0) {
                core::MemoryTracker::Instance().TrackTextureFree(it->second.trackedBytes);
            }
            it = textureCache_.erase(it);
        } else {
            ++it;
        }
    }
}

void SpriteRenderer::ResetFrame() noexcept {
    pendingSprites2D_.clear();
    pendingBillboards3D_.clear();
    PruneExpiredTextures();
}

} // namespace bgl::gpu
