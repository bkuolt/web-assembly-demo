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

[[nodiscard]] vk::Format ToVkFormat(Format fmt) noexcept;
[[nodiscard]] vk::ImageAspectFlags ToVkAspectMask(Format fmt, TextureAspect aspect) noexcept;
[[nodiscard]] vk::ImageViewType ToVkImageViewType(TextureViewDimension dim, TextureDimension texDim,
                                                  uint32_t layerCount) noexcept;
[[nodiscard]] vk::BufferUsageFlags ToVkBufferUsage(BufferUsage usage, bool hasInitialData) noexcept;
[[nodiscard]] vk::ImageUsageFlags ToVkImageUsage(TextureUsage usage, Format format) noexcept;
[[nodiscard]] vk::ShaderStageFlags ToVkShaderStages(ShaderStage stage) noexcept;
[[nodiscard]] vk::Filter ToVkFilter(FilterMode mode) noexcept;
[[nodiscard]] vk::SamplerMipmapMode ToVkMipmapMode(FilterMode mode) noexcept;
[[nodiscard]] vk::SamplerAddressMode ToVkAddressMode(AddressMode mode) noexcept;
[[nodiscard]] vk::CompareOp ToVkCompareOp(CompareOp op) noexcept;
[[nodiscard]] vk::BlendFactor ToVkBlendFactor(BlendFactor f) noexcept;
[[nodiscard]] vk::BlendOp ToVkBlendOp(BlendOp op) noexcept;
[[nodiscard]] vk::PrimitiveTopology ToVkTopology(Topology t) noexcept;
[[nodiscard]] vk::CullModeFlags ToVkCullMode(CullMode c) noexcept;
[[nodiscard]] vk::FrontFace ToVkFrontFace(FrontFace ff) noexcept;
[[nodiscard]] vk::Format ToVkVertexFormat(VertexFormat vf) noexcept;
[[nodiscard]] vk::SampleCountFlagBits ToVkSampleCount(uint32_t samples) noexcept;
[[nodiscard]] vk::ImageLayout ResolveDescriptorImageLayout(bool isStorage, Format fmt) noexcept;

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
    [[nodiscard]] core::Result<std::pair<vk::DescriptorSet, vk::DescriptorPool>>
    AllocateDescriptorSet(vk::DescriptorSetLayout layout, std::string_view label);
    [[nodiscard]] vk::CommandBuffer BeginOneTimeCommands() noexcept;
    void EndAndSubmitOneTimeCommands(vk::CommandBuffer cmd, vk::Fence fence = {}, vk::Semaphore waitSem = {},
                                     vk::PipelineStageFlags2 waitStage = {}, vk::Semaphore signalSem = {},
                                     vk::PipelineStageFlags2 signalStage = {}) noexcept;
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
