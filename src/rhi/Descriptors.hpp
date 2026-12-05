/**
 * @file Descriptors.hpp
 * @brief Ergonomic C++23 aggregate descriptors with sensible defaults for `bgl::rhi::Device`.
 */
#ifndef BGL_RHI_DESCRIPTORS_HPP
#define BGL_RHI_DESCRIPTORS_HPP

#include "rhi/Handles.hpp"
#include "rhi/Types.hpp"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bgl::rhi {

/**
 * @struct DeviceConfig
 * @brief Configuration passed to `rhi::Device::Create()`.
 */
struct DeviceConfig {
    BackendType preferredBackend{BackendType::Auto};
    uint32_t width{1280};
    uint32_t height{720};
    void* nativeWindowHandle{nullptr}; ///< `SDL_Window*` on desktop, or `nullptr` for headless offscreen rendering.
    bool enableValidation{false};      ///< Enables Khronos Vulkan validation layers when available.
    bool vsync{true};                  ///< Enables vertical synchronization (`Fifo`) when supported.
    bool preferSrgbSurface{true};      ///< Prefers hardware sRGB swapchain formats when available.
    bool enableSurfaceCopySrc{false};  ///< Requests `CopySrc` usage on the presentation surface if supported.
};

/**
 * @struct DeviceCapabilities
 * @brief Negotiated hardware features and limits of an active `rhi::Device`.
 */
struct DeviceCapabilities {
    bool supportsBC{false};
    bool supportsASTC{false};
    bool supportsETC2{false};
    bool supportsDesktopRayTracing{false};
    bool supportsBindlessTextures{false};
    bool supportsSubgroups{false};
    bool supportsTimestampQueries{false};
    uint32_t maxStorageBuffersPerShaderStage{4};
    uint32_t maxBindingArrayElements{0};
    uint64_t maxStorageBufferBindingSize{128ULL * 1024ULL * 1024ULL};
    float timestampPeriodNs{1.0f};
    Format preferredSurfaceFormat{Format::BGRA8Unorm};
    uint32_t maxTextureDimension2D{2048};
    uint32_t maxComputeInvocationsPerWorkgroup{256};
    uint32_t maxComputeWorkgroupSizeX{256};
    uint32_t minUniformBufferOffsetAlignment{256};
    uint32_t minStorageBufferOffsetAlignment{256};
    uint32_t maxBindGroups{4};
    uint32_t maxColorAttachments{4};
    uint64_t maxBufferSize{256ULL * 1024ULL * 1024ULL};
};

/** @brief Buffer allocation parameters for `Device::CreateBuffer()`. */
struct BufferDesc {
    std::string_view label{};
    uint64_t size{0};
    BufferUsage usage{BufferUsage::Vertex | BufferUsage::CopyDst};
    std::span<const std::byte> initialData{};
};

/** @brief Texture allocation parameters for `Device::CreateTexture()`. */
struct TextureDesc {
    std::string_view label{};
    Extent3D size{1, 1, 1};
    uint32_t mipLevelCount{1};
    uint32_t sampleCount{1};
    TextureDimension dimension{TextureDimension::Tex2D};
    Format format{Format::RGBA8Unorm};
    TextureUsage usage{TextureUsage::TextureBinding | TextureUsage::CopyDst};
};

/** @brief Subresource view configuration passed to `Device::CreateTextureView()`. */
struct TextureViewDesc {
    std::string_view label{};
    Format format{Format::Undefined}; ///< `Undefined` inherits the parent texture's format.
    TextureViewDimension dimension{TextureViewDimension::Undefined}; ///< `Undefined` defaults to 2D / parent dimension.
    uint32_t baseMipLevel{0};
    uint32_t mipLevelCount{kRemainingMipLevels};
    uint32_t baseArrayLayer{0};
    uint32_t arrayLayerCount{kRemainingArrayLayers};
    TextureAspect aspect{TextureAspect::All};
};

/** @brief Texture sampler parameters passed to `Device::CreateSampler()`. */
struct SamplerDesc {
    std::string_view label{};
    AddressMode addressModeU{AddressMode::ClampToEdge};
    AddressMode addressModeV{AddressMode::ClampToEdge};
    AddressMode addressModeW{AddressMode::ClampToEdge};
    FilterMode magFilter{FilterMode::Linear};
    FilterMode minFilter{FilterMode::Linear};
    FilterMode mipmapFilter{FilterMode::Linear};
    float lodMinClamp{0.0f};
    float lodMaxClamp{32.0f};
    CompareOp compare{CompareOp::Undefined};
    uint16_t maxAnisotropy{1};
};

/** @brief Dual-source shader module descriptor supplying WGSL (WebGPU) and precompiled SPIR-V (Vulkan). */
struct ShaderDesc {
    std::string_view label{};
    std::string_view wgsl{};
    std::span<const uint32_t> spirv{};
    bool validate{false};
};

/** @brief Single slot definition inside a `BindGroupLayoutDesc`. */
struct BindGroupLayoutEntry {
    uint32_t binding{0};
    ShaderStage visibility{ShaderStage::VertexFragment};

    // Buffer binding (active when bufferType != Undefined)
    BufferBindingType bufferType{BufferBindingType::Undefined};
    bool hasDynamicOffset{false};
    uint64_t minBufferBindingSize{0};

    // Sampler binding (active when samplerType != Undefined)
    SamplerBindingType samplerType{SamplerBindingType::Undefined};

    // Sampled texture binding (active when textureSampleType != Undefined)
    TextureSampleType textureSampleType{TextureSampleType::Undefined};
    TextureViewDimension viewDimension{TextureViewDimension::View2D};
    bool multisampled{false};
    uint32_t descriptorCount{1}; ///< `> 1` creates a bindless texture binding array (e.g. 128 slots).

    // Storage texture binding (active when storageTextureAccess != Undefined)
    StorageTextureAccess storageTextureAccess{StorageTextureAccess::Undefined};
    Format storageTextureFormat{Format::Undefined};

    /** @brief Creates a uniform buffer layout entry. */
    [[nodiscard]] static constexpr BindGroupLayoutEntry
    UniformBuffer(uint32_t binding, ShaderStage visibility, bool dynamicOffset = false, uint64_t minSize = 0) noexcept {
        return BindGroupLayoutEntry{
            .binding = binding,
            .visibility = visibility,
            .bufferType = BufferBindingType::Uniform,
            .hasDynamicOffset = dynamicOffset,
            .minBufferBindingSize = minSize,
        };
    }

    /** @brief Creates a read-only or read-write storage buffer layout entry. */
    [[nodiscard]] static constexpr BindGroupLayoutEntry StorageBuffer(uint32_t binding, ShaderStage visibility,
                                                                      bool readOnly = true, bool dynamicOffset = false,
                                                                      uint64_t minSize = 0) noexcept {
        return BindGroupLayoutEntry{
            .binding = binding,
            .visibility = visibility,
            .bufferType = readOnly ? BufferBindingType::ReadOnlyStorage : BufferBindingType::Storage,
            .hasDynamicOffset = dynamicOffset,
            .minBufferBindingSize = minSize,
        };
    }

    /** @brief Creates a sampler layout entry. */
    [[nodiscard]] static constexpr BindGroupLayoutEntry
    Sampler(uint32_t binding, ShaderStage visibility,
            SamplerBindingType type = SamplerBindingType::Filtering) noexcept {
        return BindGroupLayoutEntry{
            .binding = binding,
            .visibility = visibility,
            .samplerType = type,
        };
    }

    /** @brief Creates a sampled texture or bindless texture-array (`count > 1`) layout entry. */
    [[nodiscard]] static constexpr BindGroupLayoutEntry Texture(uint32_t binding, ShaderStage visibility,
                                                                TextureSampleType sampleType = TextureSampleType::Float,
                                                                TextureViewDimension dim = TextureViewDimension::View2D,
                                                                bool isMultisampled = false,
                                                                uint32_t count = 1) noexcept {
        return BindGroupLayoutEntry{
            .binding = binding,
            .visibility = visibility,
            .textureSampleType = sampleType,
            .viewDimension = dim,
            .multisampled = isMultisampled,
            .descriptorCount = count,
        };
    }

    /** @brief Creates a storage image layout entry. */
    [[nodiscard]] static constexpr BindGroupLayoutEntry
    StorageTexture(uint32_t binding, ShaderStage visibility, Format format,
                   StorageTextureAccess access = StorageTextureAccess::WriteOnly,
                   TextureViewDimension dim = TextureViewDimension::View2D) noexcept {
        return BindGroupLayoutEntry{
            .binding = binding,
            .visibility = visibility,
            .viewDimension = dim,
            .storageTextureAccess = access,
            .storageTextureFormat = format,
        };
    }
};

/** @brief Bind-group layout creation descriptor for `Device::CreateBindGroupLayout()`. */
struct BindGroupLayoutDesc {
    std::string_view label{};
    std::span<const BindGroupLayoutEntry> entries{};
};

/** @brief Pipeline layout descriptor ordering bind-group layouts across `@group(0..N)`. */
struct PipelineLayoutDesc {
    std::string_view label{};
    std::span<const BindGroupLayoutHandle> bindGroupLayouts{};
};

/** @brief Concrete resource binding inside a `BindGroupDesc`. */
struct BindGroupEntry {
    uint32_t binding{0};
    BufferHandle buffer{};
    uint64_t offset{0};
    uint64_t size{kWholeSize};
    SamplerHandle sampler{};
    TextureViewHandle textureView{};
    std::span<const TextureViewHandle> textureViewArray{};

    /** @brief Binds a buffer slice at `binding`. */
    [[nodiscard]] static constexpr BindGroupEntry Buffer(uint32_t binding, BufferHandle buf, uint64_t offset = 0,
                                                         uint64_t size = kWholeSize) noexcept {
        return BindGroupEntry{.binding = binding, .buffer = buf, .offset = offset, .size = size};
    }

    /** @brief Binds a sampler at `binding`. */
    [[nodiscard]] static constexpr BindGroupEntry Sampler(uint32_t binding, SamplerHandle s) noexcept {
        return BindGroupEntry{.binding = binding, .sampler = s};
    }

    /** @brief Binds a single texture view at `binding`. */
    [[nodiscard]] static constexpr BindGroupEntry TextureView(uint32_t binding, TextureViewHandle view) noexcept {
        return BindGroupEntry{.binding = binding, .textureView = view};
    }

    /** @brief Binds a bindless span of texture views at `binding`. */
    [[nodiscard]] static constexpr BindGroupEntry TextureViewArray(uint32_t binding,
                                                                   std::span<const TextureViewHandle> views) noexcept {
        return BindGroupEntry{.binding = binding, .textureViewArray = views};
    }
};

/** @brief Descriptor set allocation parameters for `Device::CreateBindGroup()`. */
struct BindGroupDesc {
    std::string_view label{};
    BindGroupLayoutHandle layout{};
    std::span<const BindGroupEntry> entries{};
};

/** @brief Vertex attribute stream mapping (`location`, byte offset, and format). */
struct VertexAttribute {
    VertexFormat format{VertexFormat::Float32x3};
    uint64_t offset{0};
    uint32_t shaderLocation{0};
};

/** @brief Vertex buffer binding stride and attribute span for a render pipeline. */
struct VertexBufferLayout {
    uint64_t arrayStride{0};
    VertexStepMode stepMode{VertexStepMode::Vertex};
    std::span<const VertexAttribute> attributes{};
};

/** @brief Blend equation parameters for either color or alpha channels. */
struct BlendComponent {
    BlendOp operation{BlendOp::Add};
    BlendFactor srcFactor{BlendFactor::One};
    BlendFactor dstFactor{BlendFactor::Zero};
};

/** @brief Combined color + alpha blending state with common presets. */
struct BlendState {
    BlendComponent color{};
    BlendComponent alpha{};

    /** @brief Returns standard premultiplied-alpha / straight-alpha composite blend state. */
    [[nodiscard]] static constexpr BlendState AlphaBlend() noexcept {
        return BlendState{
            .color = {.operation = BlendOp::Add,
                      .srcFactor = BlendFactor::SrcAlpha,
                      .dstFactor = BlendFactor::OneMinusSrcAlpha},
            .alpha = {.operation = BlendOp::Add,
                      .srcFactor = BlendFactor::One,
                      .dstFactor = BlendFactor::OneMinusSrcAlpha},
        };
    }

    /** @brief Returns additive (`src + dst`) color/alpha blend state. */
    [[nodiscard]] static constexpr BlendState Additive() noexcept {
        return BlendState{
            .color = {.operation = BlendOp::Add, .srcFactor = BlendFactor::One, .dstFactor = BlendFactor::One},
            .alpha = {.operation = BlendOp::Add, .srcFactor = BlendFactor::One, .dstFactor = BlendFactor::One},
        };
    }
};

/** @brief Per-attachment format, blend state, and write mask in `RenderPipelineDesc`. */
struct ColorTargetState {
    Format format{Format::BGRA8Unorm};
    std::optional<BlendState> blend{};
    ColorWriteMask writeMask{ColorWriteMask::All};
};

/** @brief Depth test, write, and depth-bias state for a graphics pipeline. */
struct DepthStencilState {
    Format format{Format::Depth24Plus};
    bool depthWriteEnabled{true};
    CompareOp depthCompare{CompareOp::Less};
    int32_t depthBias{0};
    float depthBiasSlopeScale{0.0f};
    float depthBiasClamp{0.0f};
};

/** @brief Pipeline-overridable WGSL constant (`@id(N) override name = ...`). */
struct ShaderConstant {
    std::string_view key{};
    double value{0.0};
};

/** @brief Graphics pipeline creation parameters for `Device::CreateRenderPipeline()`. */
struct RenderPipelineDesc {
    std::string_view label{};
    PipelineLayoutHandle layout{};
    ShaderHandle vertexShader{};
    std::string_view vertexEntry{"vs_main"};
    std::span<const VertexBufferLayout> vertexBuffers{};
    ShaderHandle fragmentShader{}; ///< Optional; if invalid, inherits `vertexShader` when `fragmentEntry` is non-empty.
    std::string_view fragmentEntry{"fs_main"}; ///< Leave empty (`""`) for depth-only shadow pipelines.
    std::span<const ColorTargetState> colorTargets{};
    std::optional<DepthStencilState> depthStencil{};
    Topology topology{Topology::TriangleList};
    FrontFace frontFace{FrontFace::CCW};
    CullMode cullMode{CullMode::None};
    uint32_t sampleCount{1};
    bool alphaToCoverageEnabled{false};
    bool unclippedDepth{false};
    IndexFormat stripIndexFormat{IndexFormat::Uint32};
    std::span<const ShaderConstant> vertexConstants{};
    std::span<const ShaderConstant> fragmentConstants{};
};

/** @brief Compute pipeline creation parameters for `Device::CreateComputePipeline()`. */
struct ComputePipelineDesc {
    std::string_view label{};
    PipelineLayoutHandle layout{};
    ShaderHandle shader{};
    std::string_view entryPoint{"cs_main"};
    std::span<const ShaderConstant> computeConstants{};
};

/** @brief GPU timestamp/occlusion query pool descriptor for `Device::CreateQuerySet()`. */
struct QuerySetDesc {
    std::string_view label{};
    QueryType type{QueryType::Timestamp};
    uint32_t count{1};
};

/** @brief Pass start/end GPU timestamp write configuration. */
struct PassTimestampWrites {
    QuerySetHandle querySet{};
    uint32_t beginningOfPassWriteIndex{kQueryIndexUndefined};
    uint32_t endOfPassWriteIndex{kQueryIndexUndefined};
};

/** @brief Color attachment configuration for a `RenderPassDesc`. */
struct RenderPassColorAttachment {
    TextureViewHandle view{};
    TextureViewHandle resolveTarget{};
    LoadOp loadOp{LoadOp::Clear};
    StoreOp storeOp{StoreOp::Store};
    Color clearValue{0.0, 0.0, 0.0, 1.0};
};

/** @brief Depth attachment configuration for a `RenderPassDesc`. */
struct RenderPassDepthAttachment {
    TextureViewHandle view{};
    LoadOp depthLoadOp{LoadOp::Clear};
    StoreOp depthStoreOp{StoreOp::Store};
    float depthClearValue{1.0f};
    bool depthReadOnly{false};
};

/** @brief Graphics render pass descriptor passed to `CommandEncoder::BeginRenderPass()`. */
struct RenderPassDesc {
    std::string_view label{};
    std::span<const RenderPassColorAttachment> colorAttachments{};
    std::optional<RenderPassDepthAttachment> depthAttachment{};
    std::optional<PassTimestampWrites> timestampWrites{};
};

/** @brief Compute pass descriptor passed to `CommandEncoder::BeginComputePass()`. */
struct ComputePassDesc {
    std::string_view label{};
    std::optional<PassTimestampWrites> timestampWrites{};
};

/** @brief Linear memory stride and slice layout for texture transfers. */
struct TextureDataLayout {
    uint64_t offset{0};
    uint32_t bytesPerRow{0};
    uint32_t rowsPerImage{0};
};

/** @brief Destination mip and texel origin for `Device::WriteTexture()`. */
struct TextureWriteInfo {
    TextureHandle texture{};
    uint32_t mipLevel{0};
    Origin3D origin{};
    TextureAspect aspect{TextureAspect::All};
};

/** @brief Texture subresource copy endpoint for `CommandEncoder::CopyTextureTo*`. */
struct TextureCopyLocation {
    TextureHandle texture{};
    uint32_t mipLevel{0};
    Origin3D origin{};
    TextureAspect aspect{TextureAspect::All};
};

/** @brief Buffer copy endpoint with texel layout for `CommandEncoder::CopyTextureToBuffer`. */
struct BufferCopyLocation {
    BufferHandle buffer{};
    TextureDataLayout layout{};
};

} // namespace bgl::rhi

#endif // BGL_RHI_DESCRIPTORS_HPP
