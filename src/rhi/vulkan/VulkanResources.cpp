/**
 * @file VulkanResources.cpp
 * @brief Buffer, image, view, sampler, SPIR-V shader, and query pool allocation,
 *        staging uploads, and host readback for the native Vulkan 1.3 RHI backend.
 */
#include "core/Log.hpp"
#include "rhi/vulkan/VulkanCommon.hpp"

#if defined(BGL_PLATFORM_NATIVE)

#include <cstring>

namespace bgl::rhi::vk_backend {

core::Result<BufferHandle> VulkanBackend::CreateBuffer(const BufferDesc& desc) {
    if (!device_ || !allocator_) {
        return std::unexpected("VulkanBackend::CreateBuffer called on uninitialized device");
    }
    const uint64_t requestedSize{std::max<uint64_t>(desc.size, desc.initialData.size_bytes())};
    const uint64_t alignedSize{std::max<uint64_t>(16u, (requestedSize + 3ULL) & ~3ULL)};

    vk::BufferUsageFlags vkUsage{};
    if (HasFlag(desc.usage, BufferUsage::Vertex)) {
        vkUsage |= vk::BufferUsageFlagBits::eVertexBuffer;
    }
    if (HasFlag(desc.usage, BufferUsage::Index)) {
        vkUsage |= vk::BufferUsageFlagBits::eIndexBuffer;
    }
    if (HasFlag(desc.usage, BufferUsage::Uniform)) {
        vkUsage |= vk::BufferUsageFlagBits::eUniformBuffer;
    }
    if (HasFlag(desc.usage, BufferUsage::Storage)) {
        vkUsage |= vk::BufferUsageFlagBits::eStorageBuffer;
    }
    if (HasFlag(desc.usage, BufferUsage::Indirect)) {
        vkUsage |= vk::BufferUsageFlagBits::eIndirectBuffer;
    }
    if (HasFlag(desc.usage, BufferUsage::CopySrc)) {
        vkUsage |= vk::BufferUsageFlagBits::eTransferSrc;
    }
    if (HasFlag(desc.usage, BufferUsage::CopyDst) || HasFlag(desc.usage, BufferUsage::QueryResolve) ||
        !desc.initialData.empty()) {
        vkUsage |= vk::BufferUsageFlagBits::eTransferDst;
    }
    if (vkUsage == vk::BufferUsageFlags{}) {
        vkUsage = vk::BufferUsageFlagBits::eTransferSrc | vk::BufferUsageFlagBits::eTransferDst;
    }

    const bool hostRead{HasFlag(desc.usage, BufferUsage::MapRead)};
    const bool hostWrite{HasFlag(desc.usage, BufferUsage::CpuRing) || HasFlag(desc.usage, BufferUsage::Uniform) ||
                         HasFlag(desc.usage, BufferUsage::CopyDst) || !desc.initialData.empty()};

    VmaAllocationCreateInfo allocCreateInfo{};
    allocCreateInfo.usage = VMA_MEMORY_USAGE_AUTO;
    if (hostRead) {
        allocCreateInfo.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
    } else if (hostWrite) {
        allocCreateInfo.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
                                VMA_ALLOCATION_CREATE_HOST_ACCESS_ALLOW_TRANSFER_INSTEAD_BIT |
                                VMA_ALLOCATION_CREATE_MAPPED_BIT;
    }

    const VkBufferCreateInfo rawBufInfo{
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .size = alignedSize,
        .usage = static_cast<VkBufferUsageFlags>(vkUsage),
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .queueFamilyIndexCount = 0,
        .pQueueFamilyIndices = nullptr,
    };

    VkBuffer rawBuf{VK_NULL_HANDLE};
    VmaAllocation alloc{nullptr};
    VmaAllocationInfo allocInfo{};
    if (vmaCreateBuffer(allocator_, &rawBufInfo, &allocCreateInfo, &rawBuf, &alloc, &allocInfo) != VK_SUCCESS ||
        rawBuf == VK_NULL_HANDLE) {
        return std::unexpected("vmaCreateBuffer failed for '" + std::string{desc.label} + "'");
    }

    const BufferHandle handle{buffers_.Insert(VkBufferRecord{
        .buffer = vk::Buffer{rawBuf},
        .allocation = alloc,
        .size = alignedSize,
        .usage = desc.usage,
        .mappedPtr = allocInfo.pMappedData,
    })};

    if (!desc.initialData.empty()) {
        WriteBuffer(handle, 0, desc.initialData);
    }
    return handle;
}

core::Result<TextureHandle> VulkanBackend::CreateTexture(const TextureDesc& desc) {
    if (!device_ || !allocator_) {
        return std::unexpected("VulkanBackend::CreateTexture called on uninitialized device");
    }

    const vk::Format vkFmt{ToVkFormat(desc.format)};
    if (vkFmt == vk::Format::eUndefined) {
        return std::unexpected("Unsupported texture format in VulkanBackend::CreateTexture");
    }

    vk::ImageUsageFlags vkUsage{};
    if (HasFlag(desc.usage, TextureUsage::CopySrc)) {
        vkUsage |= vk::ImageUsageFlagBits::eTransferSrc;
    }
    if (HasFlag(desc.usage, TextureUsage::CopyDst)) {
        vkUsage |= vk::ImageUsageFlagBits::eTransferDst;
    }
    if (HasFlag(desc.usage, TextureUsage::TextureBinding)) {
        vkUsage |= vk::ImageUsageFlagBits::eSampled;
    }
    if (HasFlag(desc.usage, TextureUsage::StorageBinding)) {
        vkUsage |= vk::ImageUsageFlagBits::eStorage;
    }
    if (HasFlag(desc.usage, TextureUsage::RenderAttachment)) {
        if (IsDepthFormat(desc.format)) {
            vkUsage |= vk::ImageUsageFlagBits::eDepthStencilAttachment;
        } else {
            vkUsage |= vk::ImageUsageFlagBits::eColorAttachment;
        }
    }

    vk::ImageType imgType{vk::ImageType::e2D};
    if (desc.dimension == TextureDimension::Tex1D) {
        imgType = vk::ImageType::e1D;
    } else if (desc.dimension == TextureDimension::Tex3D) {
        imgType = vk::ImageType::e3D;
    }

    const uint32_t width{std::max(1u, desc.size.width)};
    const uint32_t height{std::max(1u, desc.size.height)};
    const uint32_t depthOrLayers{std::max(1u, desc.size.depthOrArrayLayers)};
    const uint32_t extentDepth{(desc.dimension == TextureDimension::Tex3D) ? depthOrLayers : 1u};
    const uint32_t arrayLayers{(desc.dimension == TextureDimension::Tex3D) ? 1u : depthOrLayers};
    const uint32_t mipLevels{std::max(1u, desc.mipLevelCount)};
    const uint32_t samples{std::max(1u, desc.sampleCount)};

    VkImageCreateFlags createFlags{0};
    if (desc.dimension == TextureDimension::Tex2D && arrayLayers >= 6u && width == height) {
        createFlags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
    }

    const VkImageCreateInfo rawImgInfo{
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .pNext = nullptr,
        .flags = createFlags,
        .imageType = static_cast<VkImageType>(imgType),
        .format = static_cast<VkFormat>(vkFmt),
        .extent = {width, height, extentDepth},
        .mipLevels = mipLevels,
        .arrayLayers = arrayLayers,
        .samples = static_cast<VkSampleCountFlagBits>(ToVkSampleCount(samples)),
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = static_cast<VkImageUsageFlags>(vkUsage),
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .queueFamilyIndexCount = 0,
        .pQueueFamilyIndices = nullptr,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };

    const VmaAllocationCreateInfo allocInfo{
        .flags = 0,
        .usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE,
        .requiredFlags = 0,
        .preferredFlags = 0,
        .memoryTypeBits = 0,
        .pool = nullptr,
        .pUserData = nullptr,
        .priority = 0.0f,
    };

    VkImage rawImg{VK_NULL_HANDLE};
    VmaAllocation alloc{nullptr};
    if (vmaCreateImage(allocator_, &rawImgInfo, &allocInfo, &rawImg, &alloc, nullptr) != VK_SUCCESS ||
        rawImg == VK_NULL_HANDLE) {
        return std::unexpected("vmaCreateImage failed for '" + std::string{desc.label} + "'");
    }

    std::vector<vk::ImageLayout> layouts(static_cast<size_t>(mipLevels) * arrayLayers, vk::ImageLayout::eUndefined);
    return textures_.Insert(VkTextureRecord{
        .image = vk::Image{rawImg},
        .allocation = alloc,
        .size = {width, height, depthOrLayers},
        .mipLevels = mipLevels,
        .arrayLayers = arrayLayers,
        .sampleCount = samples,
        .format = desc.format,
        .dimension = desc.dimension,
        .usage = desc.usage,
        .isSwapchain = false,
        .subresourceLayouts = std::move(layouts),
    });
}

core::Result<TextureViewHandle> VulkanBackend::CreateTextureView(TextureHandle texture, const TextureViewDesc& desc) {
    const auto* texRec{textures_.Get(texture)};
    if (!texRec || !texRec->image) {
        return std::unexpected("VulkanBackend::CreateTextureView called with invalid TextureHandle");
    }

    const Format fmt{(desc.format == Format::Undefined) ? texRec->format : desc.format};
    const vk::Format vkFmt{ToVkFormat(fmt)};
    const vk::ImageAspectFlags aspectMask{ToVkAspectMask(fmt, desc.aspect)};

    const uint32_t baseMip{desc.baseMipLevel};
    const uint32_t mipCount{(desc.mipLevelCount == 0 || desc.mipLevelCount == kRemainingMipLevels)
                                ? (texRec->mipLevels - baseMip)
                                : desc.mipLevelCount};
    const uint32_t baseLayer{desc.baseArrayLayer};
    const uint32_t layerCount{(desc.arrayLayerCount == 0 || desc.arrayLayerCount == kRemainingArrayLayers)
                                  ? (texRec->arrayLayers - baseLayer)
                                  : desc.arrayLayerCount};

    vk::ImageViewType viewType{vk::ImageViewType::e2D};
    switch (desc.dimension) {
    case TextureViewDimension::View1D:
        viewType = vk::ImageViewType::e1D;
        break;
    case TextureViewDimension::View2D:
        viewType = vk::ImageViewType::e2D;
        break;
    case TextureViewDimension::View2DArray:
        viewType = vk::ImageViewType::e2DArray;
        break;
    case TextureViewDimension::ViewCube:
        viewType = vk::ImageViewType::eCube;
        break;
    case TextureViewDimension::ViewCubeArray:
        viewType = vk::ImageViewType::eCubeArray;
        break;
    case TextureViewDimension::View3D:
        viewType = vk::ImageViewType::e3D;
        break;
    case TextureViewDimension::Undefined:
    default:
        if (texRec->dimension == TextureDimension::Tex3D) {
            viewType = vk::ImageViewType::e3D;
        } else if (layerCount > 1u) {
            viewType = vk::ImageViewType::e2DArray;
        } else {
            viewType = vk::ImageViewType::e2D;
        }
        break;
    }

    const vk::ImageViewCreateInfo viewInfo{
        .image = texRec->image,
        .viewType = viewType,
        .format = vkFmt,
        .subresourceRange =
            {
                .aspectMask = aspectMask,
                .baseMipLevel = baseMip,
                .levelCount = mipCount,
                .baseArrayLayer = baseLayer,
                .layerCount = layerCount,
            },
    };

    auto [res, iv] = device_.createImageView(viewInfo);
    if (res != vk::Result::eSuccess || !iv) {
        return std::unexpected("vk::Device::createImageView failed for '" + std::string{desc.label} + "'");
    }

    return textureViews_.Insert(VkTextureViewRecord{
        .view = iv,
        .texture = texture,
        .format = fmt,
        .baseMipLevel = baseMip,
        .mipLevelCount = mipCount,
        .baseArrayLayer = baseLayer,
        .arrayLayerCount = layerCount,
        .aspectMask = aspectMask,
    });
}

core::Result<SamplerHandle> VulkanBackend::CreateSampler(const SamplerDesc& desc) {
    const bool compareEnable{desc.compare != CompareOp::Undefined};
    const bool anisoEnable{desc.maxAnisotropy > 1u && desc.magFilter == FilterMode::Linear &&
                           desc.minFilter == FilterMode::Linear};

    const vk::SamplerCreateInfo sampInfo{
        .magFilter = ToVkFilter(desc.magFilter),
        .minFilter = ToVkFilter(desc.minFilter),
        .mipmapMode = ToVkMipmapMode(desc.mipmapFilter),
        .addressModeU = ToVkAddressMode(desc.addressModeU),
        .addressModeV = ToVkAddressMode(desc.addressModeV),
        .addressModeW = ToVkAddressMode(desc.addressModeW),
        .mipLodBias = 0.0f,
        .anisotropyEnable = anisoEnable ? VK_TRUE : VK_FALSE,
        .maxAnisotropy = anisoEnable ? static_cast<float>(std::min<uint16_t>(desc.maxAnisotropy, 16u)) : 1.0f,
        .compareEnable = compareEnable ? VK_TRUE : VK_FALSE,
        .compareOp = compareEnable ? ToVkCompareOp(desc.compare) : vk::CompareOp::eAlways,
        .minLod = desc.lodMinClamp,
        .maxLod = desc.lodMaxClamp,
        .borderColor = vk::BorderColor::eFloatOpaqueWhite,
        .unnormalizedCoordinates = VK_FALSE,
    };

    auto [res, samp] = device_.createSampler(sampInfo);
    if (res != vk::Result::eSuccess || !samp) {
        return std::unexpected("vk::Device::createSampler failed for '" + std::string{desc.label} + "'");
    }
    return samplers_.Insert(VkSamplerRecord{.sampler = samp});
}

core::Result<ShaderHandle> VulkanBackend::CreateShader(const ShaderDesc& desc) {
    if (desc.spirv.empty()) {
        return std::unexpected("VulkanBackend::CreateShader requires precompiled SPIR-V bytecode for '" +
                               std::string{desc.label} + "'");
    }

    const vk::ShaderModuleCreateInfo modInfo{
        .codeSize = desc.spirv.size_bytes(),
        .pCode = desc.spirv.data(),
    };
    auto [res, mod] = device_.createShaderModule(modInfo);
    if (res != vk::Result::eSuccess || !mod) {
        return std::unexpected("vk::Device::createShaderModule failed for '" + std::string{desc.label} + "'");
    }
    return shaders_.Insert(VkShaderRecord{.module = mod});
}

core::Result<QuerySetHandle> VulkanBackend::CreateQuerySet(const QuerySetDesc& desc) {
    const uint32_t count{std::max(1u, desc.count)};
    const vk::QueryPoolCreateInfo qpInfo{
        .queryType = vk::QueryType::eTimestamp,
        .queryCount = count,
    };
    auto [res, qp] = device_.createQueryPool(qpInfo);
    if (res != vk::Result::eSuccess || !qp) {
        return std::unexpected("vk::Device::createQueryPool failed for '" + std::string{desc.label} + "'");
    }
    return querySets_.Insert(VkQuerySetRecord{.pool = qp, .count = count});
}

void VulkanBackend::WriteBuffer(BufferHandle dst, uint64_t offset, std::span<const std::byte> data) noexcept {
    if (data.empty() || !device_ || !allocator_) {
        return;
    }
    const auto* rec{buffers_.Get(dst)};
    const uint64_t size{data.size_bytes()};
    if (!rec || !rec->buffer || offset > rec->size || size > rec->size - offset) {
        return;
    }

    if (rec->mappedPtr) {
        std::memcpy(static_cast<std::byte*>(rec->mappedPtr) + offset, data.data(), static_cast<size_t>(size));
        (void)vmaFlushAllocation(allocator_, rec->allocation, offset, size);
        return;
    }

    auto stageRes{CreateBuffer({
        .label = "Vk_WriteBufferStage",
        .size = size,
        .usage = BufferUsage::CopySrc,
    })};
    if (!stageRes) {
        return;
    }
    const BufferHandle stageHandle{*stageRes};
    if (const auto* stageRec{buffers_.Get(stageHandle)}; stageRec && stageRec->mappedPtr) {
        std::memcpy(stageRec->mappedPtr, data.data(), static_cast<size_t>(size));
        (void)vmaFlushAllocation(allocator_, stageRec->allocation, 0, size);

        const vk::CommandBufferAllocateInfo allocInfo{
            .commandPool = commandPool_,
            .level = vk::CommandBufferLevel::ePrimary,
            .commandBufferCount = 1,
        };
        vk::CommandBuffer cmd{};
        if (device_.allocateCommandBuffers(&allocInfo, &cmd) == vk::Result::eSuccess && cmd) {
            const vk::CommandBufferBeginInfo beginInfo{.flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit};
            (void)cmd.begin(&beginInfo);
            const vk::BufferCopy copyRegion{.srcOffset = 0, .dstOffset = offset, .size = size};
            cmd.copyBuffer(stageRec->buffer, rec->buffer, 1, &copyRegion);
            (void)cmd.end();

            (void)device_.resetFences(1, &submitFence_);
            vk::CommandBufferSubmitInfo cmdInfo{.commandBuffer = cmd};
            const vk::SubmitInfo2 subInfo{.commandBufferInfoCount = 1, .pCommandBufferInfos = &cmdInfo};
            (void)graphicsQueue_.submit2(1, &subInfo, submitFence_);
            (void)device_.waitForFences(1, &submitFence_, VK_TRUE, UINT64_MAX);
            device_.freeCommandBuffers(commandPool_, 1, &cmd);
        }
    }
    DestroyBuffer(stageHandle);
}

void VulkanBackend::WriteTexture(const TextureWriteInfo& dst, std::span<const std::byte> data,
                                 const TextureDataLayout& layout, const Extent3D& writeSize) noexcept {
    if (data.empty() || writeSize.width == 0 || writeSize.height == 0 || !device_ || !allocator_) {
        return;
    }
    auto* texRec{textures_.Get(dst.texture)};
    const size_t dataSize{data.size_bytes()};
    if (!texRec || !texRec->image || layout.offset >= dataSize) {
        return;
    }

    const uint64_t copyBytes{dataSize - static_cast<size_t>(layout.offset)};
    auto stageRes{CreateBuffer({
        .label = "Vk_WriteTextureStage",
        .size = copyBytes,
        .usage = BufferUsage::CopySrc | BufferUsage::CpuRing,
    })};
    if (!stageRes) {
        return;
    }
    const BufferHandle stageHandle{*stageRes};
    const auto* stageRec{buffers_.Get(stageHandle)};
    if (!stageRec || !stageRec->mappedPtr) {
        DestroyBuffer(stageHandle);
        return;
    }

    std::memcpy(stageRec->mappedPtr, data.data() + layout.offset, static_cast<size_t>(copyBytes));
    (void)vmaFlushAllocation(allocator_, stageRec->allocation, 0, copyBytes);

    uint32_t bufferRowLength{0};
    if (layout.bytesPerRow > 0) {
        const uint32_t bytesPerBlock{FormatBytesPerBlock(texRec->format)};
        if (IsCompressedFormat(texRec->format)) {
            bufferRowLength = (layout.bytesPerRow / bytesPerBlock) * 4u;
        } else {
            bufferRowLength = layout.bytesPerRow / bytesPerBlock;
        }
    }

    const uint32_t baseLayer{(texRec->dimension == TextureDimension::Tex3D) ? 0u : dst.origin.z};
    const uint32_t layerCount{
        (texRec->dimension == TextureDimension::Tex3D) ? 1u : std::max(1u, writeSize.depthOrArrayLayers)};
    const uint32_t zOffset{(texRec->dimension == TextureDimension::Tex3D) ? dst.origin.z : 0u};
    const uint32_t zExtent{(texRec->dimension == TextureDimension::Tex3D) ? std::max(1u, writeSize.depthOrArrayLayers)
                                                                          : 1u};
    const vk::ImageAspectFlags aspectMask{ToVkAspectMask(texRec->format, dst.aspect)};

    const vk::CommandBufferAllocateInfo allocInfo{
        .commandPool = commandPool_,
        .level = vk::CommandBufferLevel::ePrimary,
        .commandBufferCount = 1,
    };
    vk::CommandBuffer cmd{};
    if (device_.allocateCommandBuffers(&allocInfo, &cmd) == vk::Result::eSuccess && cmd) {
        const vk::CommandBufferBeginInfo beginInfo{.flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit};
        (void)cmd.begin(&beginInfo);

        TransitionImageSubresources(cmd, *texRec, aspectMask, dst.mipLevel, 1u, baseLayer, layerCount,
                                    vk::ImageLayout::eTransferDstOptimal);

        const vk::BufferImageCopy region{
            .bufferOffset = 0,
            .bufferRowLength = (bufferRowLength == writeSize.width) ? 0u : bufferRowLength,
            .bufferImageHeight = (layout.rowsPerImage == writeSize.height) ? 0u : layout.rowsPerImage,
            .imageSubresource =
                {
                    .aspectMask = aspectMask,
                    .mipLevel = dst.mipLevel,
                    .baseArrayLayer = baseLayer,
                    .layerCount = layerCount,
                },
            .imageOffset = {static_cast<int32_t>(dst.origin.x), static_cast<int32_t>(dst.origin.y),
                            static_cast<int32_t>(zOffset)},
            .imageExtent = {writeSize.width, writeSize.height, zExtent},
        };
        cmd.copyBufferToImage(stageRec->buffer, texRec->image, vk::ImageLayout::eTransferDstOptimal, 1, &region);

        if (HasFlag(texRec->usage, TextureUsage::TextureBinding)) {
            const vk::ImageLayout readLayout{IsDepthFormat(texRec->format)
                                                 ? vk::ImageLayout::eDepthStencilReadOnlyOptimal
                                                 : vk::ImageLayout::eShaderReadOnlyOptimal};
            TransitionImageSubresources(cmd, *texRec, aspectMask, dst.mipLevel, 1u, baseLayer, layerCount, readLayout);
        }

        (void)cmd.end();
        (void)device_.resetFences(1, &submitFence_);
        vk::CommandBufferSubmitInfo cmdInfo{.commandBuffer = cmd};
        const vk::SubmitInfo2 subInfo{.commandBufferInfoCount = 1, .pCommandBufferInfos = &cmdInfo};
        (void)graphicsQueue_.submit2(1, &subInfo, submitFence_);
        (void)device_.waitForFences(1, &submitFence_, VK_TRUE, UINT64_MAX);
        device_.freeCommandBuffers(commandPool_, 1, &cmd);
    }

    DestroyBuffer(stageHandle);
}

void VulkanBackend::MapReadAsync(BufferHandle buffer, uint64_t offset, uint64_t size, ReadbackCallback callback) {
    if (!callback) {
        return;
    }
    const auto* rec{buffers_.Get(buffer)};
    if (!rec || !rec->buffer || !rec->mappedPtr || offset >= rec->size) {
        callback(false, {});
        return;
    }
    const uint64_t readSize{(size == kWholeSize) ? (rec->size - offset) : std::min(size, rec->size - offset)};
    (void)vmaInvalidateAllocation(allocator_, rec->allocation, offset, readSize);
    const auto* ptr{static_cast<const std::byte*>(rec->mappedPtr) + offset};
    callback(true, std::span<const std::byte>{ptr, static_cast<size_t>(readSize)});
}

core::Result<void> VulkanBackend::ReadBufferSync(BufferHandle buffer, uint64_t offset, std::span<std::byte> out) {
    if (out.empty()) {
        return {};
    }
    bool ok{false};
    MapReadAsync(buffer, offset, out.size(), [&](bool success, std::span<const std::byte> bytes) {
        if (success && bytes.size() >= out.size()) {
            std::memcpy(out.data(), bytes.data(), out.size());
            ok = true;
        }
    });
    if (!ok) {
        return std::unexpected("Vulkan ReadBufferSync failed");
    }
    return {};
}

void VulkanBackend::DestroyBuffer(BufferHandle h) noexcept {
    if (auto rec{buffers_.Remove(h)}; rec && rec->buffer && allocator_) {
        vmaDestroyBuffer(allocator_, static_cast<VkBuffer>(rec->buffer), rec->allocation);
    }
}

void VulkanBackend::DestroyTexture(TextureHandle h) noexcept {
    if (auto rec{textures_.Remove(h)}; rec && !rec->isSwapchain && rec->image && allocator_) {
        vmaDestroyImage(allocator_, static_cast<VkImage>(rec->image), rec->allocation);
    }
}

void VulkanBackend::DestroyTextureView(TextureViewHandle h) noexcept {
    if (auto rec{textureViews_.Remove(h)}; rec && rec->view && device_) {
        device_.destroyImageView(rec->view);
    }
}

void VulkanBackend::DestroySampler(SamplerHandle h) noexcept {
    if (auto rec{samplers_.Remove(h)}; rec && rec->sampler && device_) {
        device_.destroySampler(rec->sampler);
    }
}

void VulkanBackend::DestroyShader(ShaderHandle h) noexcept {
    if (auto rec{shaders_.Remove(h)}; rec && rec->module && device_) {
        device_.destroyShaderModule(rec->module);
    }
}

void VulkanBackend::DestroyBindGroupLayout(BindGroupLayoutHandle h) noexcept {
    if (auto rec{bindGroupLayouts_.Remove(h)}; rec && rec->layout && device_) {
        retiredDescriptorSetLayouts_.push_back(rec->layout);
    }
}

void VulkanBackend::DestroyPipelineLayout(PipelineLayoutHandle h) noexcept {
    if (auto rec{pipelineLayouts_.Remove(h)}; rec && rec->layout && device_) {
        retiredPipelineLayouts_.push_back(rec->layout);
    }
}

void VulkanBackend::DestroyBindGroup(BindGroupHandle h) noexcept {
    if (auto rec{bindGroups_.Remove(h)}; rec && rec->set && rec->ownerPool && device_) {
        (void)device_.freeDescriptorSets(rec->ownerPool, 1, &rec->set);
    }
}

void VulkanBackend::DestroyRenderPipeline(RenderPipelineHandle h) noexcept {
    if (auto rec{renderPipelines_.Remove(h)}; rec && rec->pipeline && device_) {
        device_.destroyPipeline(rec->pipeline);
    }
}

void VulkanBackend::DestroyComputePipeline(ComputePipelineHandle h) noexcept {
    if (auto rec{computePipelines_.Remove(h)}; rec && rec->pipeline && device_) {
        device_.destroyPipeline(rec->pipeline);
    }
}

void VulkanBackend::DestroyQuerySet(QuerySetHandle h) noexcept {
    if (auto rec{querySets_.Remove(h)}; rec && rec->pool && device_) {
        device_.destroyQueryPool(rec->pool);
    }
}

} // namespace bgl::rhi::vk_backend

#endif // BGL_PLATFORM_NATIVE
