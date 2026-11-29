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
};

struct BufferDesc {
    std::string_view label{};
    uint64_t size{0};
    BufferUsage usage{BufferUsage::Vertex | BufferUsage::CopyDst};
    std::span<const std::byte> initialData{};
};

struct TextureDesc {
    std::string_view label{};
    Extent3D size{1, 1, 1};
    uint32_t mipLevelCount{1};
    uint32_t sampleCount{1};
    TextureDimension dimension{TextureDimension::Tex2D};
    Format format{Format::RGBA8Unorm};
    TextureUsage usage{TextureUsage::TextureBinding | TextureUsage::CopyDst};
};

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

struct ShaderDesc {
    std::string_view label{};
    std::string_view wgsl{};
    std::span<const uint32_t> spirv{};
    bool validate{false};
};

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

    [[nodiscard]] static constexpr BindGroupLayoutEntry
    Sampler(uint32_t binding, ShaderStage visibility,
            SamplerBindingType type = SamplerBindingType::Filtering) noexcept {
        return BindGroupLayoutEntry{
            .binding = binding,
            .visibility = visibility,
            .samplerType = type,
        };
    }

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

struct BindGroupLayoutDesc {
    std::string_view label{};
    std::span<const BindGroupLayoutEntry> entries{};
};

struct PipelineLayoutDesc {
    std::string_view label{};
    std::span<const BindGroupLayoutHandle> bindGroupLayouts{};
};

struct BindGroupEntry {
    uint32_t binding{0};
    BufferHandle buffer{};
    uint64_t offset{0};
    uint64_t size{kWholeSize};
    SamplerHandle sampler{};
    TextureViewHandle textureView{};
    std::span<const TextureViewHandle> textureViewArray{};

    [[nodiscard]] static constexpr BindGroupEntry Buffer(uint32_t binding, BufferHandle buf, uint64_t offset = 0,
                                                         uint64_t size = kWholeSize) noexcept {
        return BindGroupEntry{.binding = binding, .buffer = buf, .offset = offset, .size = size};
    }

    [[nodiscard]] static constexpr BindGroupEntry Sampler(uint32_t binding, SamplerHandle s) noexcept {
        return BindGroupEntry{.binding = binding, .sampler = s};
    }

    [[nodiscard]] static constexpr BindGroupEntry TextureView(uint32_t binding, TextureViewHandle view) noexcept {
        return BindGroupEntry{.binding = binding, .textureView = view};
    }

    [[nodiscard]] static constexpr BindGroupEntry TextureViewArray(uint32_t binding,
                                                                   std::span<const TextureViewHandle> views) noexcept {
        return BindGroupEntry{.binding = binding, .textureViewArray = views};
    }
};

struct BindGroupDesc {
    std::string_view label{};
    BindGroupLayoutHandle layout{};
    std::span<const BindGroupEntry> entries{};
};

struct VertexAttribute {
    VertexFormat format{VertexFormat::Float32x3};
    uint64_t offset{0};
    uint32_t shaderLocation{0};
};

struct VertexBufferLayout {
    uint64_t arrayStride{0};
    VertexStepMode stepMode{VertexStepMode::Vertex};
    std::span<const VertexAttribute> attributes{};
};

struct BlendComponent {
    BlendOp operation{BlendOp::Add};
    BlendFactor srcFactor{BlendFactor::One};
    BlendFactor dstFactor{BlendFactor::Zero};
};

struct BlendState {
    BlendComponent color{};
    BlendComponent alpha{};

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

    [[nodiscard]] static constexpr BlendState Additive() noexcept {
        return BlendState{
            .color = {.operation = BlendOp::Add, .srcFactor = BlendFactor::One, .dstFactor = BlendFactor::One},
            .alpha = {.operation = BlendOp::Add, .srcFactor = BlendFactor::One, .dstFactor = BlendFactor::One},
        };
    }
};

struct ColorTargetState {
    Format format{Format::BGRA8Unorm};
    std::optional<BlendState> blend{};
    ColorWriteMask writeMask{ColorWriteMask::All};
};

struct DepthStencilState {
    Format format{Format::Depth24Plus};
    bool depthWriteEnabled{true};
    CompareOp depthCompare{CompareOp::Less};
    int32_t depthBias{0};
    float depthBiasSlopeScale{0.0f};
    float depthBiasClamp{0.0f};
};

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
};

struct ComputePipelineDesc {
    std::string_view label{};
    PipelineLayoutHandle layout{};
    ShaderHandle shader{};
    std::string_view entryPoint{"cs_main"};
};

struct QuerySetDesc {
    std::string_view label{};
    QueryType type{QueryType::Timestamp};
    uint32_t count{1};
};

struct PassTimestampWrites {
    QuerySetHandle querySet{};
    uint32_t beginningOfPassWriteIndex{kQueryIndexUndefined};
    uint32_t endOfPassWriteIndex{kQueryIndexUndefined};
};

struct RenderPassColorAttachment {
    TextureViewHandle view{};
    TextureViewHandle resolveTarget{};
    LoadOp loadOp{LoadOp::Clear};
    StoreOp storeOp{StoreOp::Store};
    Color clearValue{0.0, 0.0, 0.0, 1.0};
};

struct RenderPassDepthAttachment {
    TextureViewHandle view{};
    LoadOp depthLoadOp{LoadOp::Clear};
    StoreOp depthStoreOp{StoreOp::Store};
    float depthClearValue{1.0f};
    bool depthReadOnly{false};
};

struct RenderPassDesc {
    std::string_view label{};
    std::span<const RenderPassColorAttachment> colorAttachments{};
    std::optional<RenderPassDepthAttachment> depthAttachment{};
    std::optional<PassTimestampWrites> timestampWrites{};
};

struct ComputePassDesc {
    std::string_view label{};
    std::optional<PassTimestampWrites> timestampWrites{};
};

struct TextureDataLayout {
    uint64_t offset{0};
    uint32_t bytesPerRow{0};
    uint32_t rowsPerImage{0};
};

struct TextureWriteInfo {
    TextureHandle texture{};
    uint32_t mipLevel{0};
    Origin3D origin{};
    TextureAspect aspect{TextureAspect::All};
};

struct TextureCopyLocation {
    TextureHandle texture{};
    uint32_t mipLevel{0};
    Origin3D origin{};
    TextureAspect aspect{TextureAspect::All};
};

struct BufferCopyLocation {
    BufferHandle buffer{};
    TextureDataLayout layout{};
};

} // namespace bgl::rhi

#endif // BGL_RHI_DESCRIPTORS_HPP
