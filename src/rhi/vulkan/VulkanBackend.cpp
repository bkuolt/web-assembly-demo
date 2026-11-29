/**
 * @file VulkanBackend.cpp
 * @brief Native Vulkan 1.3 instance, physical device, logical device, VMA allocator,
 *        and swapchain lifecycle implementation for `bgl::rhi`.
 */
#include "core/Log.hpp"
#include "rhi/vulkan/VulkanCommon.hpp"

#if defined(BGL_PLATFORM_NATIVE)

VULKAN_HPP_DEFAULT_DISPATCH_LOADER_DYNAMIC_STORAGE

#define VMA_IMPLEMENTATION
#define VMA_STATIC_VULKAN_FUNCTIONS 0
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 1
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-variable"
#if defined(__clang__)
#pragma clang diagnostic ignored "-Wnullability-completeness"
#endif
#include <vk_mem_alloc.h>
#pragma GCC diagnostic pop

#include <SDL2/SDL.h>
#include <SDL2/SDL_vulkan.h>
#include <cstring>
#include <dlfcn.h>

namespace bgl::rhi::vk_backend {

VulkanBackend::~VulkanBackend() {
    Shutdown();
}

core::Result<void> VulkanBackend::Initialize(const DeviceConfig& config) {
    width_ = std::max(1u, config.width);
    height_ = std::max(1u, config.height);

    vulkanLib_ = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!vulkanLib_) {
        vulkanLib_ = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
    }
    if (!vulkanLib_) {
        return std::unexpected("Vulkan 1.3 loader (libvulkan.so.1) not found on host");
    }

    auto getInstanceProcAddr{reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(vulkanLib_, "vkGetInstanceProcAddr"))};
    if (!getInstanceProcAddr) {
        Shutdown();
        return std::unexpected("Failed to resolve vkGetInstanceProcAddr from libvulkan");
    }
    VULKAN_HPP_DEFAULT_DISPATCHER.init(getInstanceProcAddr);

    std::vector<const char*> instanceExtensions{};
    SDL_Window* sdlWin{static_cast<SDL_Window*>(config.nativeWindowHandle)};
    if (sdlWin) {
        unsigned int extCount{0};
        if (!SDL_Vulkan_GetInstanceExtensions(sdlWin, &extCount, nullptr)) {
            Shutdown();
            return std::unexpected(std::string{"SDL_Vulkan_GetInstanceExtensions failed: "} + SDL_GetError());
        }
        instanceExtensions.resize(extCount);
        if (!SDL_Vulkan_GetInstanceExtensions(sdlWin, &extCount, instanceExtensions.data())) {
            Shutdown();
            return std::unexpected(std::string{"SDL_Vulkan_GetInstanceExtensions failed: "} + SDL_GetError());
        }
    }

    std::vector<const char*> validationLayers{};
    if (config.enableValidation) {
        auto [layerRes, availLayers] = vk::enumerateInstanceLayerProperties();
        if (layerRes == vk::Result::eSuccess) {
            for (const auto& lp : availLayers) {
                if (std::strcmp(lp.layerName.data(), "VK_LAYER_KHRONOS_validation") == 0) {
                    validationLayers.push_back("VK_LAYER_KHRONOS_validation");
                    break;
                }
            }
        }
    }

    const vk::ApplicationInfo appInfo{
        .pApplicationName = "bgl_engine",
        .applicationVersion = VK_MAKE_VERSION(0, 1, 0),
        .pEngineName = "bgl",
        .engineVersion = VK_MAKE_VERSION(0, 1, 0),
        .apiVersion = VK_API_VERSION_1_3,
    };

    const vk::InstanceCreateInfo instInfo{
        .pApplicationInfo = &appInfo,
        .enabledLayerCount = static_cast<uint32_t>(validationLayers.size()),
        .ppEnabledLayerNames = validationLayers.empty() ? nullptr : validationLayers.data(),
        .enabledExtensionCount = static_cast<uint32_t>(instanceExtensions.size()),
        .ppEnabledExtensionNames = instanceExtensions.empty() ? nullptr : instanceExtensions.data(),
    };

    auto [instRes, inst] = vk::createInstance(instInfo);
    if (instRes != vk::Result::eSuccess || !inst) {
        Shutdown();
        return std::unexpected("vk::createInstance failed for Vulkan 1.3");
    }
    instance_ = inst;
    VULKAN_HPP_DEFAULT_DISPATCHER.init(instance_);

    if (sdlWin) {
        VkSurfaceKHR rawSurface{VK_NULL_HANDLE};
        if (!SDL_Vulkan_CreateSurface(sdlWin, static_cast<VkInstance>(instance_), &rawSurface) ||
            rawSurface == VK_NULL_HANDLE) {
            Shutdown();
            return std::unexpected(std::string{"SDL_Vulkan_CreateSurface failed: "} + SDL_GetError());
        }
        surface_ = vk::SurfaceKHR{rawSurface};
    }

    auto [physRes, physDevices] = instance_.enumeratePhysicalDevices();
    if (physRes != vk::Result::eSuccess || physDevices.empty()) {
        Shutdown();
        return std::unexpected("No Vulkan physical devices found");
    }

    int bestScore{-1};
    for (const auto& pd : physDevices) {
        const vk::PhysicalDeviceProperties props{pd.getProperties()};
        if (props.apiVersion < VK_API_VERSION_1_3) {
            continue;
        }
        const auto queueFamilies{pd.getQueueFamilyProperties()};
        uint32_t foundFamily{~0u};
        for (uint32_t qf{0}; qf < static_cast<uint32_t>(queueFamilies.size()); ++qf) {
            const bool hasGfxCompute{static_cast<bool>(queueFamilies[qf].queueFlags & vk::QueueFlagBits::eGraphics) &&
                                     static_cast<bool>(queueFamilies[qf].queueFlags & vk::QueueFlagBits::eCompute)};
            if (!hasGfxCompute) {
                continue;
            }
            if (surface_) {
                auto [supRes, supported] = pd.getSurfaceSupportKHR(qf, surface_);
                if (supRes != vk::Result::eSuccess || !supported) {
                    continue;
                }
            }
            foundFamily = qf;
            break;
        }
        if (foundFamily == ~0u) {
            continue;
        }

        int score{10};
        if (props.deviceType == vk::PhysicalDeviceType::eDiscreteGpu) {
            score = 1000;
        } else if (props.deviceType == vk::PhysicalDeviceType::eIntegratedGpu) {
            score = 500;
        } else if (props.deviceType == vk::PhysicalDeviceType::eVirtualGpu) {
            score = 200;
        }
        if (score > bestScore) {
            bestScore = score;
            physicalDevice_ = pd;
            graphicsQueueFamily_ = foundFamily;
        }
    }

    if (!physicalDevice_) {
        Shutdown();
        return std::unexpected("No suitable Vulkan 1.3 physical device found");
    }

    const vk::PhysicalDeviceProperties props{physicalDevice_.getProperties()};
    vk::PhysicalDeviceFeatures2 supportedFeat2{};
    vk::PhysicalDeviceVulkan12Features supportedVk12{};
    vk::PhysicalDeviceVulkan13Features supportedVk13{};
    supportedFeat2.pNext = &supportedVk12;
    supportedVk12.pNext = &supportedVk13;
    physicalDevice_.getFeatures2(&supportedFeat2);

    if (!supportedVk13.dynamicRendering || !supportedVk13.synchronization2) {
        Shutdown();
        return std::unexpected("Vulkan 1.3 dynamicRendering or synchronization2 not supported by adapter");
    }

    const bool hasBindless{static_cast<bool>(supportedVk12.descriptorIndexing) &&
                           static_cast<bool>(supportedVk12.shaderSampledImageArrayNonUniformIndexing) &&
                           static_cast<bool>(supportedVk12.descriptorBindingPartiallyBound) &&
                           static_cast<bool>(supportedVk12.descriptorBindingSampledImageUpdateAfterBind) &&
                           static_cast<bool>(supportedVk12.descriptorBindingUpdateUnusedWhilePending) &&
                           static_cast<bool>(supportedVk12.runtimeDescriptorArray)};

    vk::PhysicalDeviceFeatures2 enabledFeat2{};
    vk::PhysicalDeviceVulkan12Features enabledVk12{};
    vk::PhysicalDeviceVulkan13Features enabledVk13{};
    enabledFeat2.pNext = &enabledVk12;
    enabledVk12.pNext = &enabledVk13;

    enabledFeat2.features.samplerAnisotropy = supportedFeat2.features.samplerAnisotropy;
    enabledFeat2.features.fillModeNonSolid = supportedFeat2.features.fillModeNonSolid;
    enabledFeat2.features.multiDrawIndirect = supportedFeat2.features.multiDrawIndirect;
    enabledFeat2.features.textureCompressionBC = supportedFeat2.features.textureCompressionBC;
    enabledFeat2.features.textureCompressionASTC_LDR = supportedFeat2.features.textureCompressionASTC_LDR;
    enabledFeat2.features.textureCompressionETC2 = supportedFeat2.features.textureCompressionETC2;

    enabledVk12.scalarBlockLayout = supportedVk12.scalarBlockLayout;
    enabledVk12.hostQueryReset = supportedVk12.hostQueryReset;
    if (hasBindless) {
        enabledVk12.descriptorIndexing = VK_TRUE;
        enabledVk12.shaderSampledImageArrayNonUniformIndexing = VK_TRUE;
        enabledVk12.descriptorBindingPartiallyBound = VK_TRUE;
        enabledVk12.descriptorBindingSampledImageUpdateAfterBind = VK_TRUE;
        enabledVk12.descriptorBindingUpdateUnusedWhilePending = VK_TRUE;
        enabledVk12.runtimeDescriptorArray = VK_TRUE;
    }

    enabledVk13.dynamicRendering = VK_TRUE;
    enabledVk13.synchronization2 = VK_TRUE;

    const float queuePriority{1.0f};
    const vk::DeviceQueueCreateInfo queueInfo{
        .queueFamilyIndex = graphicsQueueFamily_,
        .queueCount = 1,
        .pQueuePriorities = &queuePriority,
    };

    std::vector<const char*> deviceExtensions{};
    if (surface_) {
        deviceExtensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
    }

    const vk::DeviceCreateInfo devInfo{
        .pNext = &enabledFeat2,
        .queueCreateInfoCount = 1,
        .pQueueCreateInfos = &queueInfo,
        .enabledExtensionCount = static_cast<uint32_t>(deviceExtensions.size()),
        .ppEnabledExtensionNames = deviceExtensions.empty() ? nullptr : deviceExtensions.data(),
    };

    auto [devRes, dev] = physicalDevice_.createDevice(devInfo);
    if (devRes != vk::Result::eSuccess || !dev) {
        Shutdown();
        return std::unexpected("vk::PhysicalDevice::createDevice failed for Vulkan 1.3");
    }
    device_ = dev;
    VULKAN_HPP_DEFAULT_DISPATCHER.init(device_);
    graphicsQueue_ = device_.getQueue(graphicsQueueFamily_, 0);

    VmaVulkanFunctions vmaFuncs{};
    vmaFuncs.vkGetInstanceProcAddr = VULKAN_HPP_DEFAULT_DISPATCHER.vkGetInstanceProcAddr;
    vmaFuncs.vkGetDeviceProcAddr = VULKAN_HPP_DEFAULT_DISPATCHER.vkGetDeviceProcAddr;

    const VmaAllocatorCreateInfo vmaInfo{
        .flags = 0,
        .physicalDevice = static_cast<VkPhysicalDevice>(physicalDevice_),
        .device = static_cast<VkDevice>(device_),
        .preferredLargeHeapBlockSize = 0,
        .pAllocationCallbacks = nullptr,
        .pDeviceMemoryCallbacks = nullptr,
        .pHeapSizeLimit = nullptr,
        .pVulkanFunctions = &vmaFuncs,
        .instance = static_cast<VkInstance>(instance_),
        .vulkanApiVersion = VK_API_VERSION_1_3,
        .pTypeExternalMemoryHandleTypes = nullptr,
    };
    if (vmaCreateAllocator(&vmaInfo, &allocator_) != VK_SUCCESS || !allocator_) {
        Shutdown();
        return std::unexpected("vmaCreateAllocator failed");
    }

    const vk::CommandPoolCreateInfo poolInfo{
        .flags = vk::CommandPoolCreateFlagBits::eResetCommandBuffer | vk::CommandPoolCreateFlagBits::eTransient,
        .queueFamilyIndex = graphicsQueueFamily_,
    };
    auto [cpRes, cp] = device_.createCommandPool(poolInfo);
    if (cpRes != vk::Result::eSuccess || !cp) {
        Shutdown();
        return std::unexpected("Failed to create Vulkan command pool");
    }
    commandPool_ = cp;

    auto [fenceRes, subFence] = device_.createFence(vk::FenceCreateInfo{});
    if (fenceRes != vk::Result::eSuccess || !subFence) {
        Shutdown();
        return std::unexpected("Failed to create Vulkan submit fence");
    }
    submitFence_ = subFence;

    for (uint32_t i{0}; i < kMaxFramesInFlight; ++i) {
        auto [semRes, sem] = device_.createSemaphore(vk::SemaphoreCreateInfo{});
        auto [fRes, f] = device_.createFence(vk::FenceCreateInfo{.flags = vk::FenceCreateFlagBits::eSignaled});
        if (semRes != vk::Result::eSuccess || fRes != vk::Result::eSuccess) {
            Shutdown();
            return std::unexpected("Failed to create Vulkan frame synchronization primitives");
        }
        imageAvailableSemaphores_[i] = sem;
        frameFences_[i] = f;
    }

    if (surface_) {
        if (auto scRes = CreateSwapchain(width_, height_); !scRes) {
            Shutdown();
            return scRes;
        }
    }

    adapterName_ = std::string{props.deviceName.data()};
    caps_.preferredSurfaceFormat = surfaceFormat_;
    caps_.supportsDesktopRayTracing = true;
    caps_.supportsBindlessTextures = hasBindless;
    caps_.supportsTimestampQueries = (props.limits.timestampComputeAndGraphics == VK_TRUE);
    caps_.supportsBC = static_cast<bool>(enabledFeat2.features.textureCompressionBC);
    caps_.supportsASTC = static_cast<bool>(enabledFeat2.features.textureCompressionASTC_LDR);
    caps_.supportsETC2 = static_cast<bool>(enabledFeat2.features.textureCompressionETC2);
    caps_.maxStorageBuffersPerShaderStage = std::max<uint32_t>(8u, props.limits.maxPerStageDescriptorStorageBuffers);
    caps_.maxBindingArrayElements = hasBindless ? 128u : 0u;
    caps_.maxStorageBufferBindingSize =
        std::max<uint64_t>(128ULL * 1024ULL * 1024ULL, props.limits.maxStorageBufferRange);
    caps_.timestampPeriodNs = props.limits.timestampPeriod;

    BGL_LOG_INFO("Vulkan 1.3 RHI initialized on '{}' (Bindless={}, Timestamps={}, BC7={})", adapterName_,
                 caps_.supportsBindlessTextures ? "YES" : "NO", caps_.supportsTimestampQueries ? "YES" : "NO",
                 caps_.supportsBC ? "YES" : "NO");
    return {};
}

core::Result<void> VulkanBackend::CreateSwapchain(uint32_t width, uint32_t height) {
    if (!surface_ || !physicalDevice_ || !device_) {
        return {};
    }
    DestroySwapchain();

    auto [capRes, surfCaps] = physicalDevice_.getSurfaceCapabilitiesKHR(surface_);
    auto [fmtRes, surfFormats] = physicalDevice_.getSurfaceFormatsKHR(surface_);
    auto [pmRes, presentModes] = physicalDevice_.getSurfacePresentModesKHR(surface_);
    if (capRes != vk::Result::eSuccess || fmtRes != vk::Result::eSuccess || surfFormats.empty()) {
        return std::unexpected("Failed to query Vulkan surface capabilities/formats");
    }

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
    width_ = std::max(1u, extent.width);
    height_ = std::max(1u, extent.height);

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
            return std::unexpected("Failed to create Vulkan swapchain image view");
        }
        VkTextureViewRecord viewRec{
            .view = iv,
            .texture = texHandle,
            .format = surfaceFormat_,
            .baseMipLevel = 0,
            .mipLevelCount = 1,
            .baseArrayLayer = 0,
            .arrayLayerCount = 1,
            .aspectMask = vk::ImageAspectFlagBits::eColor,
        };
        swapchainViews_.push_back(textureViews_.Insert(std::move(viewRec)));

        auto [sRes, sem] = device_.createSemaphore(vk::SemaphoreCreateInfo{});
        if (sRes != vk::Result::eSuccess || !sem) {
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
        if (auto rec = textureViews_.Remove(vh); rec && rec->view) {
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
    (void)CreateSwapchain(width, height);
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
        (void)CreateSwapchain(width_, height_);
        return TextureViewHandle{};
    }
    if (acqRes != vk::Result::eSuccess && acqRes != vk::Result::eSuboptimalKHR) {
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
            if (auto* texRec = textures_.Get(swapchainTextures_[activeSwapchainImageIndex_])) {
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
        (void)CreateSwapchain(width_, height_);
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

void VulkanBackend::Shutdown() noexcept {
    if (device_) {
        (void)device_.waitIdle();
    }
    DestroySwapchain();

    querySets_.ForEachActive([&](VkQuerySetRecord& r) {
        if (r.pool) {
            device_.destroyQueryPool(r.pool);
        }
    });
    querySets_.Clear();

    computePipelines_.ForEachActive([&](VkComputePipelineRecord& r) {
        if (r.pipeline) {
            device_.destroyPipeline(r.pipeline);
        }
    });
    computePipelines_.Clear();

    renderPipelines_.ForEachActive([&](VkRenderPipelineRecord& r) {
        if (r.pipeline) {
            device_.destroyPipeline(r.pipeline);
        }
    });
    renderPipelines_.Clear();

    bindGroups_.Clear();
    for (const auto& dp : descriptorPools_) {
        if (dp) {
            device_.destroyDescriptorPool(dp);
        }
    }
    descriptorPools_.clear();

    pipelineLayouts_.ForEachActive([&](VkPipelineLayoutRecord& r) {
        if (r.layout) {
            device_.destroyPipelineLayout(r.layout);
        }
    });
    pipelineLayouts_.Clear();
    for (const auto& pl : retiredPipelineLayouts_) {
        if (pl) {
            device_.destroyPipelineLayout(pl);
        }
    }
    retiredPipelineLayouts_.clear();

    bindGroupLayouts_.ForEachActive([&](VkBindGroupLayoutRecord& r) {
        if (r.layout) {
            device_.destroyDescriptorSetLayout(r.layout);
        }
    });
    bindGroupLayouts_.Clear();
    for (const auto& dsl : retiredDescriptorSetLayouts_) {
        if (dsl) {
            device_.destroyDescriptorSetLayout(dsl);
        }
    }
    retiredDescriptorSetLayouts_.clear();

    shaders_.ForEachActive([&](VkShaderRecord& r) {
        if (r.module) {
            device_.destroyShaderModule(r.module);
        }
    });
    shaders_.Clear();

    samplers_.ForEachActive([&](VkSamplerRecord& r) {
        if (r.sampler) {
            device_.destroySampler(r.sampler);
        }
    });
    samplers_.Clear();

    textureViews_.ForEachActive([&](VkTextureViewRecord& r) {
        if (r.view) {
            device_.destroyImageView(r.view);
        }
    });
    textureViews_.Clear();

    textures_.ForEachActive([&](VkTextureRecord& r) {
        if (!r.isSwapchain && r.image && allocator_) {
            vmaDestroyImage(allocator_, static_cast<VkImage>(r.image), r.allocation);
        }
    });
    textures_.Clear();

    buffers_.ForEachActive([&](VkBufferRecord& r) {
        if (r.buffer && allocator_) {
            vmaDestroyBuffer(allocator_, static_cast<VkBuffer>(r.buffer), r.allocation);
        }
    });
    buffers_.Clear();

    if (device_) {
        for (uint32_t i{0}; i < kMaxFramesInFlight; ++i) {
            if (imageAvailableSemaphores_[i]) {
                device_.destroySemaphore(imageAvailableSemaphores_[i]);
                imageAvailableSemaphores_[i] = vk::Semaphore{};
            }
            if (frameFences_[i]) {
                device_.destroyFence(frameFences_[i]);
                frameFences_[i] = vk::Fence{};
            }
        }
        if (submitFence_) {
            device_.destroyFence(submitFence_);
            submitFence_ = vk::Fence{};
        }
        if (commandPool_) {
            device_.destroyCommandPool(commandPool_);
            commandPool_ = vk::CommandPool{};
        }
    }

    if (allocator_) {
        vmaDestroyAllocator(allocator_);
        allocator_ = nullptr;
    }
    if (device_) {
        device_.destroy();
        device_ = vk::Device{};
    }
    if (surface_ && instance_) {
        instance_.destroySurfaceKHR(surface_);
        surface_ = vk::SurfaceKHR{};
    }
    if (instance_) {
        instance_.destroy();
        instance_ = vk::Instance{};
    }
    if (vulkanLib_) {
        dlclose(vulkanLib_);
        vulkanLib_ = nullptr;
    }
}

} // namespace bgl::rhi::vk_backend

#endif // BGL_PLATFORM_NATIVE

namespace bgl::rhi {

core::Result<std::shared_ptr<IDeviceBackend>> CreateVulkanBackend(const DeviceConfig& config) {
#if defined(BGL_PLATFORM_NATIVE)
    auto backend{std::make_shared<vk_backend::VulkanBackend>()};
    if (auto res = backend->Initialize(config); !res) {
        return std::unexpected(res.error());
    }
    return backend;
#else
    (void)config;
    return std::unexpected("Vulkan RHI backend is only supported on native desktop builds");
#endif
}

} // namespace bgl::rhi
