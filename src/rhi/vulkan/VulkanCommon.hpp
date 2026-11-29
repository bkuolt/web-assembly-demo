/**
 * @file VulkanCommon.hpp
 * @brief Internal shared declarations, Vulkan-Hpp / VMA configuration, resource records,
 *        and enum conversion helpers for the native Vulkan 1.3 RHI backend.
 */
#ifndef BGL_RHI_VULKAN_VULKANCOMMON_HPP
#define BGL_RHI_VULKAN_VULKANCOMMON_HPP

#include "rhi/Backend.hpp"
#include "rhi/SlotPool.hpp"

#if defined(BGL_PLATFORM_NATIVE)

#define VULKAN_HPP_NO_EXCEPTIONS
#define VULKAN_HPP_NO_CONSTRUCTORS
#define VULKAN_HPP_DISPATCH_LOADER_DYNAMIC 1
#include <vulkan/vulkan.hpp>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-variable"
#include <vk_mem_alloc.h>
#pragma GCC diagnostic pop

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bgl::rhi::vk_backend {

struct VkBufferRecord {
    vk::Buffer buffer{};
    VmaAllocation allocation{nullptr};
    uint64_t size{0};
    BufferUsage usage{BufferUsage::None};
    void* mappedPtr{nullptr};
};

struct VkTextureRecord {
    vk::Image image{};
    VmaAllocation allocation{nullptr};
    Extent3D size{};
    uint32_t mipLevels{1};
    uint32_t arrayLayers{1};
    uint32_t sampleCount{1};
    Format format{Format::Undefined};
    TextureDimension dimension{TextureDimension::Tex2D};
    TextureUsage usage{TextureUsage::None};
    bool isSwapchain{false};
    std::vector<vk::ImageLayout> subresourceLayouts{};

    [[nodiscard]] uint32_t SubresourceIndex(uint32_t mip, uint32_t layer) const noexcept {
        return layer * mipLevels + mip;
    }

    [[nodiscard]] vk::ImageLayout GetLayout(uint32_t mip, uint32_t layer) const noexcept {
        const uint32_t idx{SubresourceIndex(mip, layer)};
        if (idx < subresourceLayouts.size()) {
            return subresourceLayouts[idx];
        }
        return vk::ImageLayout::eUndefined;
    }

    void SetLayout(uint32_t mip, uint32_t layer, vk::ImageLayout layout) noexcept {
        const uint32_t idx{SubresourceIndex(mip, layer)};
        if (idx < subresourceLayouts.size()) {
            subresourceLayouts[idx] = layout;
        }
    }
};

struct VkTextureViewRecord {
    vk::ImageView view{};
    TextureHandle texture{};
    Format format{Format::Undefined};
    uint32_t baseMipLevel{0};
    uint32_t mipLevelCount{1};
    uint32_t baseArrayLayer{0};
    uint32_t arrayLayerCount{1};
    vk::ImageAspectFlags aspectMask{vk::ImageAspectFlagBits::eColor};
};

struct VkSamplerRecord {
    vk::Sampler sampler{};
};

struct VkShaderRecord {
    vk::ShaderModule module{};
};

struct VkBindGroupLayoutRecord {
    vk::DescriptorSetLayout layout{};
    std::vector<BindGroupLayoutEntry> entries{};
    bool hasBindless{false};
    uint32_t bindlessBinding{0};
    uint32_t bindlessMaxCount{0};
};

struct VkPipelineLayoutRecord {
    vk::PipelineLayout layout{};
    std::vector<BindGroupLayoutHandle> setLayouts{};
};

struct VkBoundTextureTransition {
    TextureViewHandle view{};
    vk::ImageLayout requiredLayout{vk::ImageLayout::eShaderReadOnlyOptimal};
};

struct VkBindGroupRecord {
    vk::DescriptorSet set{};
    vk::DescriptorPool ownerPool{};
    BindGroupLayoutHandle layout{};
    std::vector<VkBoundTextureTransition> textureTransitions{};
};

struct VkRenderPipelineRecord {
    vk::Pipeline pipeline{};
    vk::PipelineLayout pipelineLayout{};
    std::vector<BindGroupLayoutHandle> setLayouts{};
    uint32_t colorAttachmentCount{0};
};

struct VkComputePipelineRecord {
    vk::Pipeline pipeline{};
    vk::PipelineLayout pipelineLayout{};
    std::vector<BindGroupLayoutHandle> setLayouts{};
};

struct VkQuerySetRecord {
    vk::QueryPool pool{};
    uint32_t count{0};
};

[[nodiscard]] inline vk::Format ToVkFormat(Format fmt) noexcept {
    switch (fmt) {
    case Format::R8Unorm:
        return vk::Format::eR8Unorm;
    case Format::RG8Unorm:
        return vk::Format::eR8G8Unorm;
    case Format::RGBA8Unorm:
        return vk::Format::eR8G8B8A8Unorm;
    case Format::RGBA8UnormSrgb:
        return vk::Format::eR8G8B8A8Srgb;
    case Format::BGRA8Unorm:
        return vk::Format::eB8G8R8A8Unorm;
    case Format::BGRA8UnormSrgb:
        return vk::Format::eB8G8R8A8Srgb;
    case Format::R16Float:
        return vk::Format::eR16Sfloat;
    case Format::RG16Float:
        return vk::Format::eR16G16Sfloat;
    case Format::RGBA16Float:
        return vk::Format::eR16G16B16A16Sfloat;
    case Format::R32Float:
        return vk::Format::eR32Sfloat;
    case Format::R32Uint:
        return vk::Format::eR32Uint;
    case Format::RG32Float:
        return vk::Format::eR32G32Sfloat;
    case Format::RGBA32Float:
        return vk::Format::eR32G32B32A32Sfloat;
    case Format::Depth24Plus:
        return vk::Format::eD32Sfloat;
    case Format::Depth32Float:
        return vk::Format::eD32Sfloat;
    case Format::BC7RGBAUnorm:
        return vk::Format::eBc7UnormBlock;
    case Format::BC7RGBAUnormSrgb:
        return vk::Format::eBc7SrgbBlock;
    case Format::ASTC4x4Unorm:
        return vk::Format::eAstc4x4UnormBlock;
    case Format::ASTC4x4UnormSrgb:
        return vk::Format::eAstc4x4SrgbBlock;
    case Format::ETC2RGBA8Unorm:
        return vk::Format::eEtc2R8G8B8A8UnormBlock;
    case Format::ETC2RGBA8UnormSrgb:
        return vk::Format::eEtc2R8G8B8A8SrgbBlock;
    case Format::Undefined:
    default:
        return vk::Format::eUndefined;
    }
}

[[nodiscard]] inline vk::ImageAspectFlags ToVkAspectMask(Format fmt, TextureAspect aspect) noexcept {
    if (aspect == TextureAspect::DepthOnly || IsDepthFormat(fmt)) {
        return vk::ImageAspectFlagBits::eDepth;
    }
    return vk::ImageAspectFlagBits::eColor;
}

[[nodiscard]] inline vk::ShaderStageFlags ToVkShaderStages(ShaderStage stage) noexcept {
    vk::ShaderStageFlags out{};
    if (HasFlag(stage, ShaderStage::Vertex)) {
        out |= vk::ShaderStageFlagBits::eVertex;
    }
    if (HasFlag(stage, ShaderStage::Fragment)) {
        out |= vk::ShaderStageFlagBits::eFragment;
    }
    if (HasFlag(stage, ShaderStage::Compute)) {
        out |= vk::ShaderStageFlagBits::eCompute;
    }
    return out;
}

[[nodiscard]] inline vk::Filter ToVkFilter(FilterMode mode) noexcept {
    return (mode == FilterMode::Nearest) ? vk::Filter::eNearest : vk::Filter::eLinear;
}

[[nodiscard]] inline vk::SamplerMipmapMode ToVkMipmapMode(FilterMode mode) noexcept {
    return (mode == FilterMode::Nearest) ? vk::SamplerMipmapMode::eNearest : vk::SamplerMipmapMode::eLinear;
}

[[nodiscard]] inline vk::SamplerAddressMode ToVkAddressMode(AddressMode mode) noexcept {
    switch (mode) {
    case AddressMode::Repeat:
        return vk::SamplerAddressMode::eRepeat;
    case AddressMode::MirrorRepeat:
        return vk::SamplerAddressMode::eMirroredRepeat;
    case AddressMode::ClampToEdge:
    default:
        return vk::SamplerAddressMode::eClampToEdge;
    }
}

[[nodiscard]] inline vk::CompareOp ToVkCompareOp(CompareOp op) noexcept {
    switch (op) {
    case CompareOp::Never:
        return vk::CompareOp::eNever;
    case CompareOp::Less:
        return vk::CompareOp::eLess;
    case CompareOp::Equal:
        return vk::CompareOp::eEqual;
    case CompareOp::LessEqual:
        return vk::CompareOp::eLessOrEqual;
    case CompareOp::Greater:
        return vk::CompareOp::eGreater;
    case CompareOp::NotEqual:
        return vk::CompareOp::eNotEqual;
    case CompareOp::GreaterEqual:
        return vk::CompareOp::eGreaterOrEqual;
    case CompareOp::Always:
    default:
        return vk::CompareOp::eAlways;
    }
}

[[nodiscard]] inline vk::BlendFactor ToVkBlendFactor(BlendFactor f) noexcept {
    switch (f) {
    case BlendFactor::Zero:
        return vk::BlendFactor::eZero;
    case BlendFactor::One:
        return vk::BlendFactor::eOne;
    case BlendFactor::Src:
        return vk::BlendFactor::eSrcColor;
    case BlendFactor::OneMinusSrc:
        return vk::BlendFactor::eOneMinusSrcColor;
    case BlendFactor::SrcAlpha:
        return vk::BlendFactor::eSrcAlpha;
    case BlendFactor::OneMinusSrcAlpha:
        return vk::BlendFactor::eOneMinusSrcAlpha;
    case BlendFactor::Dst:
        return vk::BlendFactor::eDstColor;
    case BlendFactor::OneMinusDst:
        return vk::BlendFactor::eOneMinusDstColor;
    case BlendFactor::DstAlpha:
        return vk::BlendFactor::eDstAlpha;
    case BlendFactor::OneMinusDstAlpha:
        return vk::BlendFactor::eOneMinusDstAlpha;
    default:
        return vk::BlendFactor::eOne;
    }
}

[[nodiscard]] inline vk::BlendOp ToVkBlendOp(BlendOp op) noexcept {
    switch (op) {
    case BlendOp::Subtract:
        return vk::BlendOp::eSubtract;
    case BlendOp::ReverseSubtract:
        return vk::BlendOp::eReverseSubtract;
    case BlendOp::Min:
        return vk::BlendOp::eMin;
    case BlendOp::Max:
        return vk::BlendOp::eMax;
    case BlendOp::Add:
    default:
        return vk::BlendOp::eAdd;
    }
}

[[nodiscard]] inline vk::PrimitiveTopology ToVkTopology(Topology t) noexcept {
    switch (t) {
    case Topology::LineList:
        return vk::PrimitiveTopology::eLineList;
    case Topology::LineStrip:
        return vk::PrimitiveTopology::eLineStrip;
    case Topology::PointList:
        return vk::PrimitiveTopology::ePointList;
    case Topology::TriangleStrip:
        return vk::PrimitiveTopology::eTriangleStrip;
    case Topology::TriangleList:
    default:
        return vk::PrimitiveTopology::eTriangleList;
    }
}

[[nodiscard]] inline vk::CullModeFlags ToVkCullMode(CullMode c) noexcept {
    switch (c) {
    case CullMode::Front:
        return vk::CullModeFlagBits::eFront;
    case CullMode::Back:
        return vk::CullModeFlagBits::eBack;
    case CullMode::None:
    default:
        return vk::CullModeFlagBits::eNone;
    }
}

[[nodiscard]] inline vk::FrontFace ToVkFrontFace(FrontFace ff) noexcept {
    return (ff == FrontFace::CW) ? vk::FrontFace::eClockwise : vk::FrontFace::eCounterClockwise;
}

[[nodiscard]] inline vk::Format ToVkVertexFormat(VertexFormat vf) noexcept {
    switch (vf) {
    case VertexFormat::Float32:
        return vk::Format::eR32Sfloat;
    case VertexFormat::Float32x2:
        return vk::Format::eR32G32Sfloat;
    case VertexFormat::Float32x3:
        return vk::Format::eR32G32B32Sfloat;
    case VertexFormat::Float32x4:
        return vk::Format::eR32G32B32A32Sfloat;
    case VertexFormat::Uint32:
        return vk::Format::eR32Uint;
    case VertexFormat::Uint32x2:
        return vk::Format::eR32G32Uint;
    case VertexFormat::Uint32x3:
        return vk::Format::eR32G32B32Uint;
    case VertexFormat::Uint32x4:
        return vk::Format::eR32G32B32A32Uint;
    case VertexFormat::Sint32x4:
        return vk::Format::eR32G32B32A32Sint;
    case VertexFormat::Unorm8x4:
        return vk::Format::eR8G8B8A8Unorm;
    default:
        return vk::Format::eR32G32B32A32Sfloat;
    }
}

[[nodiscard]] inline vk::SampleCountFlagBits ToVkSampleCount(uint32_t samples) noexcept {
    switch (samples) {
    case 8:
        return vk::SampleCountFlagBits::e8;
    case 4:
        return vk::SampleCountFlagBits::e4;
    case 2:
        return vk::SampleCountFlagBits::e2;
    case 1:
    default:
        return vk::SampleCountFlagBits::e1;
    }
}

class VulkanBackend final : public IDeviceBackend {
public:
    static constexpr uint32_t kMaxFramesInFlight{2u};

    VulkanBackend() = default;
    ~VulkanBackend() override;

    VulkanBackend(const VulkanBackend&) = delete;
    VulkanBackend& operator=(const VulkanBackend&) = delete;

    [[nodiscard]] core::Result<void> Initialize(const DeviceConfig& config);
    void Shutdown() noexcept;

    [[nodiscard]] BackendType GetBackendType() const noexcept override { return BackendType::Vulkan; }
    [[nodiscard]] std::string_view GetAdapterName() const noexcept override { return adapterName_; }
    [[nodiscard]] const DeviceCapabilities& GetCapabilities() const noexcept override { return caps_; }

    // Resource creation (implemented in VulkanResources.cpp)
    [[nodiscard]] core::Result<BufferHandle> CreateBuffer(const BufferDesc& desc) override;
    [[nodiscard]] core::Result<TextureHandle> CreateTexture(const TextureDesc& desc) override;
    [[nodiscard]] core::Result<TextureViewHandle> CreateTextureView(TextureHandle texture,
                                                                    const TextureViewDesc& desc) override;
    [[nodiscard]] core::Result<SamplerHandle> CreateSampler(const SamplerDesc& desc) override;
    [[nodiscard]] core::Result<ShaderHandle> CreateShader(const ShaderDesc& desc) override;
    [[nodiscard]] core::Result<BindGroupLayoutHandle> CreateBindGroupLayout(const BindGroupLayoutDesc& desc) override;
    [[nodiscard]] core::Result<PipelineLayoutHandle> CreatePipelineLayout(const PipelineLayoutDesc& desc) override;
    [[nodiscard]] core::Result<BindGroupHandle> CreateBindGroup(const BindGroupDesc& desc) override;
    [[nodiscard]] core::Result<RenderPipelineHandle> CreateRenderPipeline(const RenderPipelineDesc& desc) override;
    [[nodiscard]] core::Result<ComputePipelineHandle> CreateComputePipeline(const ComputePipelineDesc& desc) override;
    [[nodiscard]] core::Result<QuerySetHandle> CreateQuerySet(const QuerySetDesc& desc) override;

    // Resource updates & readback (implemented in VulkanResources.cpp)
    void WriteBuffer(BufferHandle dst, uint64_t offset, std::span<const std::byte> data) noexcept override;
    void WriteTexture(const TextureWriteInfo& dst, std::span<const std::byte> data, const TextureDataLayout& layout,
                      const Extent3D& writeSize) noexcept override;
    void MapReadAsync(BufferHandle buffer, uint64_t offset, uint64_t size, ReadbackCallback callback) override;
    [[nodiscard]] core::Result<void> ReadBufferSync(BufferHandle buffer, uint64_t offset,
                                                    std::span<std::byte> out) override;

    // Command submission & synchronization (implemented in VulkanCommand.cpp)
    void Submit(std::span<const cmd::EncoderCommand> commands, std::string_view label) override;
    void Poll(bool wait = false) noexcept override;

    // Swapchain lifecycle (implemented in VulkanBackend.cpp)
    void ResizeSurface(uint32_t width, uint32_t height) override;
    [[nodiscard]] TextureViewHandle AcquireNextSurfaceView() override;
    void PresentSurface() override;
    void DiscardActiveSurfaceView() noexcept override;

    // IDeviceDeleter (implemented in VulkanResources.cpp)
    void DestroyBuffer(BufferHandle h) noexcept override;
    void DestroyTexture(TextureHandle h) noexcept override;
    void DestroyTextureView(TextureViewHandle h) noexcept override;
    void DestroySampler(SamplerHandle h) noexcept override;
    void DestroyShader(ShaderHandle h) noexcept override;
    void DestroyBindGroupLayout(BindGroupLayoutHandle h) noexcept override;
    void DestroyPipelineLayout(PipelineLayoutHandle h) noexcept override;
    void DestroyBindGroup(BindGroupHandle h) noexcept override;
    void DestroyRenderPipeline(RenderPipelineHandle h) noexcept override;
    void DestroyComputePipeline(ComputePipelineHandle h) noexcept override;
    void DestroyQuerySet(QuerySetHandle h) noexcept override;

private:
    [[nodiscard]] core::Result<vk::DescriptorPool> AllocateDescriptorPool();
    [[nodiscard]] core::Result<void> CreateSwapchain(uint32_t width, uint32_t height);
    void DestroySwapchain() noexcept;

    void TransitionImageSubresources(vk::CommandBuffer cmd, VkTextureRecord& texRec, vk::ImageAspectFlags aspectMask,
                                     uint32_t baseMip, uint32_t mipCount, uint32_t baseLayer, uint32_t layerCount,
                                     vk::ImageLayout newLayout);
    void TransitionTextureView(vk::CommandBuffer cmd, TextureViewHandle viewHandle, vk::ImageLayout newLayout);
    void ReplayRenderPass(vk::CommandBuffer cmd, const cmd::RenderPassRecord& rec);
    void ReplayComputePass(vk::CommandBuffer cmd, const cmd::ComputePassRecord& rec);

    void* vulkanLib_{nullptr};
    vk::Instance instance_{};
    vk::SurfaceKHR surface_{};
    vk::PhysicalDevice physicalDevice_{};
    vk::Device device_{};
    vk::Queue graphicsQueue_{};
    uint32_t graphicsQueueFamily_{0};
    VmaAllocator allocator_{nullptr};
    vk::CommandPool commandPool_{};
    vk::Fence submitFence_{};

    std::vector<vk::DescriptorPool> descriptorPools_{};
    std::vector<vk::PipelineLayout> retiredPipelineLayouts_{};
    std::vector<vk::DescriptorSetLayout> retiredDescriptorSetLayouts_{};

    // Swapchain state
    vk::SwapchainKHR swapchain_{};
    Format surfaceFormat_{Format::BGRA8Unorm};
    vk::Format vkSurfaceFormat_{vk::Format::eB8G8R8A8Unorm};
    uint32_t width_{1280};
    uint32_t height_{720};
    std::vector<TextureHandle> swapchainTextures_{};
    std::vector<TextureViewHandle> swapchainViews_{};
    std::vector<vk::Semaphore> renderFinishedSemaphores_{};
    std::array<vk::Semaphore, kMaxFramesInFlight> imageAvailableSemaphores_{};
    std::array<vk::Fence, kMaxFramesInFlight> frameFences_{};
    uint32_t frameIndex_{0};
    uint32_t activeSwapchainImageIndex_{0};
    bool imageAcquired_{false};
    bool needWaitImageAvailable_{false};

    std::string adapterName_{};
    DeviceCapabilities caps_{};

    SlotPool<VkBufferRecord, BufferTag> buffers_{};
    SlotPool<VkTextureRecord, TextureTag> textures_{};
    SlotPool<VkTextureViewRecord, TextureViewTag> textureViews_{};
    SlotPool<VkSamplerRecord, SamplerTag> samplers_{};
    SlotPool<VkShaderRecord, ShaderTag> shaders_{};
    SlotPool<VkBindGroupLayoutRecord, BindGroupLayoutTag> bindGroupLayouts_{};
    SlotPool<VkPipelineLayoutRecord, PipelineLayoutTag> pipelineLayouts_{};
    SlotPool<VkBindGroupRecord, BindGroupTag> bindGroups_{};
    SlotPool<VkRenderPipelineRecord, RenderPipelineTag> renderPipelines_{};
    SlotPool<VkComputePipelineRecord, ComputePipelineTag> computePipelines_{};
    SlotPool<VkQuerySetRecord, QuerySetTag> querySets_{};
};

} // namespace bgl::rhi::vk_backend

#endif // BGL_PLATFORM_NATIVE
#endif // BGL_RHI_VULKAN_VULKANCOMMON_HPP
