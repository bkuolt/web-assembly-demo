/**
 * @file VulkanSwapchain.cpp
 * @brief KHR swapchain creation, resize/out-of-date recovery, frame acquire/present,
 *        and semaphore lifecycle for the native Vulkan 1.3 RHI backend.
 */
#include "core/Log.hpp"
#include "rhi/vulkan/VulkanCommon.hpp"

#if defined(BGL_PLATFORM_NATIVE)

#include <algorithm>

namespace bgl::rhi::vk_backend {

core::Result<void> VulkanBackend::CreateSwapchain(uint32_t width, uint32_t height) {
    if (!surface_ || !physicalDevice_ || !device_) {
        return {};
    }

    auto [capRes, surfCaps] = physicalDevice_.getSurfaceCapabilitiesKHR(surface_);
    auto [fmtRes, surfFormats] = physicalDevice_.getSurfaceFormatsKHR(surface_);
    auto [pmRes, presentModes] = physicalDevice_.getSurfacePresentModesKHR(surface_);
    if (capRes != vk::Result::eSuccess || fmtRes != vk::Result::eSuccess || pmRes != vk::Result::eSuccess ||
        surfFormats.empty()) {
        return std::unexpected("Failed to query Vulkan surface capabilities/formats");
    }

    if (surfCaps.maxImageExtent.width == 0u || surfCaps.maxImageExtent.height == 0u || width == 0u || height == 0u) {
        DestroySwapchain();
        return {};
    }

    DestroySwapchain();

    vk::SurfaceFormatKHR chosenFormat{surfFormats.front()};
    surfaceFormat_ = Format::BGRA8Unorm;
    for (const auto& sf : surfFormats) {
        if (sf.format == vk::Format::eB8G8R8A8Unorm) {
            chosenFormat = sf;
            surfaceFormat_ = Format::BGRA8Unorm;
            break;
        }
        if (sf.format == vk::Format::eR8G8B8A8Unorm) {
            chosenFormat = sf;
            surfaceFormat_ = Format::RGBA8Unorm;
            break;
        }
        if (sf.format == vk::Format::eB8G8R8A8Srgb) {
            chosenFormat = sf;
            surfaceFormat_ = Format::BGRA8UnormSrgb;
        }
    }
    vkSurfaceFormat_ = chosenFormat.format;
    caps_.preferredSurfaceFormat = surfaceFormat_;

    vk::PresentModeKHR chosenPresentMode{vk::PresentModeKHR::eFifo};
    for (const auto& pm : presentModes) {
        if (pm == vk::PresentModeKHR::eMailbox) {
            chosenPresentMode = pm;
            break;
        }
        if (pm == vk::PresentModeKHR::eImmediate) {
            chosenPresentMode = pm;
        }
    }

    vk::Extent2D extent{width, height};
    if (surfCaps.currentExtent.width != 0xFFFFFFFFu) {
        extent = surfCaps.currentExtent;
    } else {
        extent.width = std::clamp(width, surfCaps.minImageExtent.width, surfCaps.maxImageExtent.width);
        extent.height = std::clamp(height, surfCaps.minImageExtent.height, surfCaps.maxImageExtent.height);
    }
    if (extent.width == 0u || extent.height == 0u) {
        return {};
    }
    width_ = extent.width;
    height_ = extent.height;

    uint32_t imageCount{std::max(2u, surfCaps.minImageCount + 1u)};
    if (surfCaps.maxImageCount > 0 && imageCount > surfCaps.maxImageCount) {
        imageCount = surfCaps.maxImageCount;
    }

    const vk::SwapchainCreateInfoKHR scInfo{
        .surface = surface_,
        .minImageCount = imageCount,
        .imageFormat = chosenFormat.format,
        .imageColorSpace = chosenFormat.colorSpace,
        .imageExtent = extent,
        .imageArrayLayers = 1,
        .imageUsage = vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eTransferDst,
        .imageSharingMode = vk::SharingMode::eExclusive,
        .preTransform = surfCaps.currentTransform,
        .compositeAlpha = vk::CompositeAlphaFlagBitsKHR::eOpaque,
        .presentMode = chosenPresentMode,
        .clipped = VK_TRUE,
    };

    auto [scRes, sc] = device_.createSwapchainKHR(scInfo);
    if (scRes != vk::Result::eSuccess || !sc) {
        return std::unexpected("vk::Device::createSwapchainKHR failed");
    }
    swapchain_ = sc;

    auto [imgRes, scImages] = device_.getSwapchainImagesKHR(swapchain_);
    if (imgRes != vk::Result::eSuccess || scImages.empty()) {
        DestroySwapchain();
        return std::unexpected("Failed to retrieve Vulkan swapchain images");
    }

    swapchainTextures_.reserve(scImages.size());
    swapchainViews_.reserve(scImages.size());
    renderFinishedSemaphores_.reserve(scImages.size());

    for (const auto& img : scImages) {
        VkTextureRecord texRec{
            .image = img,
            .allocation = nullptr,
            .size = {width_, height_, 1},
            .mipLevels = 1,
            .arrayLayers = 1,
            .sampleCount = 1,
            .format = surfaceFormat_,
            .dimension = TextureDimension::Tex2D,
            .usage = TextureUsage::RenderAttachment,
            .isSwapchain = true,
            .subresourceLayouts = {vk::ImageLayout::eUndefined},
        };
        const TextureHandle texHandle{textures_.Insert(std::move(texRec))};
        swapchainTextures_.push_back(texHandle);

        const vk::ImageViewCreateInfo viewInfo{
            .image = img,
            .viewType = vk::ImageViewType::e2D,
            .format = vkSurfaceFormat_,
            .subresourceRange =
                {
                    .aspectMask = vk::ImageAspectFlagBits::eColor,
                    .baseMipLevel = 0,
                    .levelCount = 1,
                    .baseArrayLayer = 0,
                    .layerCount = 1,
                },
        };
        auto [vRes, iv] = device_.createImageView(viewInfo);
        if (vRes != vk::Result::eSuccess || !iv) {
            DestroySwapchain();
            return std::unexpected("Failed to create Vulkan swapchain image view");
        }
        swapchainViews_.push_back(textureViews_.Insert(VkTextureViewRecord{
            .view = iv,
            .texture = texHandle,
            .format = surfaceFormat_,
            .baseMipLevel = 0,
            .mipLevelCount = 1,
            .baseArrayLayer = 0,
            .arrayLayerCount = 1,
            .aspectMask = vk::ImageAspectFlagBits::eColor,
        }));

        auto [sRes, sem] = device_.createSemaphore(vk::SemaphoreCreateInfo{});
        if (sRes != vk::Result::eSuccess || !sem) {
            DestroySwapchain();
            return std::unexpected("Failed to create Vulkan swapchain present semaphore");
        }
        renderFinishedSemaphores_.push_back(sem);
    }
    return {};
}

void VulkanBackend::DestroySwapchain() noexcept {
    if (!device_) {
        return;
    }
    (void)device_.waitIdle();
    imageAcquired_ = false;
    needWaitImageAvailable_ = false;

    for (const auto& sem : renderFinishedSemaphores_) {
        if (sem) {
            device_.destroySemaphore(sem);
        }
    }
    renderFinishedSemaphores_.clear();

    for (const auto& vh : swapchainViews_) {
        if (auto rec{textureViews_.Remove(vh)}; rec && rec->view) {
            device_.destroyImageView(rec->view);
        }
    }
    swapchainViews_.clear();

    for (const auto& th : swapchainTextures_) {
        (void)textures_.Remove(th);
    }
    swapchainTextures_.clear();

    if (swapchain_) {
        device_.destroySwapchainKHR(swapchain_);
        swapchain_ = vk::SwapchainKHR{};
    }
}

void VulkanBackend::ResizeSurface(uint32_t width, uint32_t height) {
    if (width == 0 || height == 0 || !surface_) {
        return;
    }
    if (auto res{CreateSwapchain(width, height)}; !res) {
        BGL_LOG_ERROR("Vulkan swapchain resize ({}x{}) failed: {}", width, height, res.error());
    }
}

TextureViewHandle VulkanBackend::AcquireNextSurfaceView() {
    if (!swapchain_ || !device_) {
        return TextureViewHandle{};
    }
    DiscardActiveSurfaceView();

    (void)device_.waitForFences(1, &frameFences_[frameIndex_], VK_TRUE, UINT64_MAX);

    uint32_t imageIdx{0};
    const vk::Result acqRes{device_.acquireNextImageKHR(swapchain_, UINT64_MAX, imageAvailableSemaphores_[frameIndex_],
                                                        vk::Fence{}, &imageIdx)};
    if (acqRes == vk::Result::eErrorOutOfDateKHR) {
        if (auto scRes{CreateSwapchain(width_, height_)}; !scRes) {
            BGL_LOG_ERROR("Vulkan swapchain recreation after out-of-date failed: {}", scRes.error());
        }
        return TextureViewHandle{};
    }
    if ((acqRes != vk::Result::eSuccess && acqRes != vk::Result::eSuboptimalKHR) ||
        imageIdx >= swapchainViews_.size()) {
        return TextureViewHandle{};
    }

    (void)device_.resetFences(1, &frameFences_[frameIndex_]);
    activeSwapchainImageIndex_ = imageIdx;
    imageAcquired_ = true;
    needWaitImageAvailable_ = true;
    return swapchainViews_[activeSwapchainImageIndex_];
}

void VulkanBackend::PresentSurface() {
    if (!swapchain_ || !device_ || !imageAcquired_) {
        return;
    }

    const vk::CommandBufferAllocateInfo allocInfo{
        .commandPool = commandPool_,
        .level = vk::CommandBufferLevel::ePrimary,
        .commandBufferCount = 1,
    };
    vk::CommandBuffer cmd{};
    if (device_.allocateCommandBuffers(&allocInfo, &cmd) == vk::Result::eSuccess && cmd) {
        const vk::CommandBufferBeginInfo beginInfo{.flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit};
        (void)cmd.begin(&beginInfo);

        if (activeSwapchainImageIndex_ < swapchainTextures_.size()) {
            if (auto* texRec{textures_.Get(swapchainTextures_[activeSwapchainImageIndex_])}) {
                TransitionImageSubresources(cmd, *texRec, vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1,
                                            vk::ImageLayout::ePresentSrcKHR);
            }
        }
        (void)cmd.end();

        vk::SemaphoreSubmitInfo waitSemInfo{
            .semaphore = imageAvailableSemaphores_[frameIndex_],
            .stageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
        };
        vk::SemaphoreSubmitInfo sigSemInfo{
            .semaphore = renderFinishedSemaphores_[activeSwapchainImageIndex_],
            .stageMask = vk::PipelineStageFlagBits2::eAllCommands,
        };
        vk::CommandBufferSubmitInfo cmdInfo{.commandBuffer = cmd};

        const vk::SubmitInfo2 subInfo{
            .waitSemaphoreInfoCount = needWaitImageAvailable_ ? 1u : 0u,
            .pWaitSemaphoreInfos = needWaitImageAvailable_ ? &waitSemInfo : nullptr,
            .commandBufferInfoCount = 1u,
            .pCommandBufferInfos = &cmdInfo,
            .signalSemaphoreInfoCount = 1u,
            .pSignalSemaphoreInfos = &sigSemInfo,
        };
        needWaitImageAvailable_ = false;
        (void)graphicsQueue_.submit2(1, &subInfo, frameFences_[frameIndex_]);
        (void)device_.waitForFences(1, &frameFences_[frameIndex_], VK_TRUE, UINT64_MAX);
        device_.freeCommandBuffers(commandPool_, 1, &cmd);
    }

    const vk::PresentInfoKHR presentInfo{
        .waitSemaphoreCount = 1,
        .pWaitSemaphores = &renderFinishedSemaphores_[activeSwapchainImageIndex_],
        .swapchainCount = 1,
        .pSwapchains = &swapchain_,
        .pImageIndices = &activeSwapchainImageIndex_,
    };
    const vk::Result presRes{graphicsQueue_.presentKHR(&presentInfo)};
    if (presRes == vk::Result::eErrorOutOfDateKHR || presRes == vk::Result::eSuboptimalKHR) {
        if (auto scRes{CreateSwapchain(width_, height_)}; !scRes) {
            BGL_LOG_ERROR("Vulkan swapchain recreation after present failed: {}", scRes.error());
        }
    }

    imageAcquired_ = false;
    frameIndex_ = (frameIndex_ + 1u) % kMaxFramesInFlight;
}

void VulkanBackend::DiscardActiveSurfaceView() noexcept {
    if (!imageAcquired_) {
        return;
    }
    if (needWaitImageAvailable_) {
        const vk::CommandBufferAllocateInfo allocInfo{
            .commandPool = commandPool_,
            .level = vk::CommandBufferLevel::ePrimary,
            .commandBufferCount = 1,
        };
        vk::CommandBuffer cmd{};
        if (device_.allocateCommandBuffers(&allocInfo, &cmd) == vk::Result::eSuccess && cmd) {
            const vk::CommandBufferBeginInfo beginInfo{.flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit};
            (void)cmd.begin(&beginInfo);
            (void)cmd.end();
            vk::SemaphoreSubmitInfo waitSemInfo{
                .semaphore = imageAvailableSemaphores_[frameIndex_],
                .stageMask = vk::PipelineStageFlagBits2::eAllCommands,
            };
            vk::CommandBufferSubmitInfo cmdInfo{.commandBuffer = cmd};
            const vk::SubmitInfo2 subInfo{
                .waitSemaphoreInfoCount = 1u,
                .pWaitSemaphoreInfos = &waitSemInfo,
                .commandBufferInfoCount = 1u,
                .pCommandBufferInfos = &cmdInfo,
            };
            (void)graphicsQueue_.submit2(1, &subInfo, frameFences_[frameIndex_]);
            (void)device_.waitForFences(1, &frameFences_[frameIndex_], VK_TRUE, UINT64_MAX);
            device_.freeCommandBuffers(commandPool_, 1, &cmd);
        }
        needWaitImageAvailable_ = false;
    } else {
        const vk::SubmitInfo2 emptySub{};
        (void)graphicsQueue_.submit2(1, &emptySub, frameFences_[frameIndex_]);
    }
    imageAcquired_ = false;
}

} // namespace bgl::rhi::vk_backend

#endif // BGL_PLATFORM_NATIVE
