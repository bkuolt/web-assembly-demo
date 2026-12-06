/**
 * @file WebGpuBackend.cpp
 * @brief WebGPU instance, SDL2 surface, adapter/device negotiation, and swapchain lifecycle for `bgl::rhi`.
 */
#include "core/Log.hpp"
#include "rhi/webgpu/WebGpuCommon.hpp"

#if defined(BGL_PLATFORM_NATIVE) || defined(BGL_PLATFORM_WASM)

#include <atomic>
#include <chrono>
#include <thread>

namespace bgl::rhi::wgpu_backend {

namespace {

[[nodiscard]] WGPUPresentMode SelectPresentMode(WGPUSurface surface, WGPUAdapter adapter, bool vsync) noexcept {
    WGPUPresentMode chosen{WGPUPresentMode_Fifo};
    if (!surface || !adapter) {
        return chosen;
    }
    WGPUSurfaceCapabilities caps{WGPU_SURFACE_CAPABILITIES_INIT};
    wgpuSurfaceGetCapabilities(surface, adapter, &caps);
    if (caps.presentModeCount > 0 && caps.presentModes != nullptr) {
        auto hasMode{[&](WGPUPresentMode m) {
            for (size_t i{0}; i < caps.presentModeCount; ++i) {
                if (caps.presentModes[i] == m) {
                    return true;
                }
            }
            return false;
        }};
        if (vsync) {
            if (hasMode(WGPUPresentMode_Fifo)) {
                chosen = WGPUPresentMode_Fifo;
            } else if (hasMode(WGPUPresentMode_FifoRelaxed)) {
                chosen = WGPUPresentMode_FifoRelaxed;
            } else if (hasMode(WGPUPresentMode_Mailbox)) {
                chosen = WGPUPresentMode_Mailbox;
            }
        } else {
            if (hasMode(WGPUPresentMode_Mailbox)) {
                chosen = WGPUPresentMode_Mailbox;
            } else if (hasMode(WGPUPresentMode_Immediate)) {
                chosen = WGPUPresentMode_Immediate;
            } else if (hasMode(WGPUPresentMode_Fifo)) {
                chosen = WGPUPresentMode_Fifo;
            }
        }
    }
    wgpuSurfaceCapabilitiesFreeMembers(caps);
    return chosen;
}

} // namespace

WebGpuBackend::~WebGpuBackend() {
    Shutdown();
}

core::Result<void> WebGpuBackend::Initialize(const DeviceConfig& config) {
    width_ = std::max(1u, config.width);
    height_ = std::max(1u, config.height);

    WGPUInstanceDescriptor instanceDesc{WGPU_INSTANCE_DESCRIPTOR_INIT};
#if defined(BGL_PLATFORM_NATIVE)
    WGPUInstanceFeatureName instFeat{WGPUInstanceFeatureName_ShaderSourceSPIRV};
    instanceDesc.requiredFeatureCount = 1;
    instanceDesc.requiredFeatures = &instFeat;
    instance_ = WgpuInstance{wgpuCreateInstance(&instanceDesc)};
    if (!instance_) {
        WGPUInstanceDescriptor fallbackDesc{WGPU_INSTANCE_DESCRIPTOR_INIT};
        instance_ = WgpuInstance{wgpuCreateInstance(&fallbackDesc)};
    }
#else
    WGPUInstanceFeatureName instFeat{WGPUInstanceFeatureName_TimedWaitAny};
    instanceDesc.requiredFeatureCount = 1;
    instanceDesc.requiredFeatures = &instFeat;
    instance_ = WgpuInstance{wgpuCreateInstance(&instanceDesc)};
    if (!instance_) {
        WGPUInstanceDescriptor fallbackDesc{WGPU_INSTANCE_DESCRIPTOR_INIT};
        instance_ = WgpuInstance{wgpuCreateInstance(&fallbackDesc)};
    }
#endif
    if (!instance_) {
        return std::unexpected("Failed to create WGPUInstance");
    }

#if defined(BGL_PLATFORM_NATIVE)
    if (config.nativeWindowHandle != nullptr) {
        auto* sdlWindow{static_cast<SDL_Window*>(config.nativeWindowHandle)};
        SDL_SysWMinfo wmInfo{};
        SDL_VERSION(&wmInfo.version);
        if (!SDL_GetWindowWMInfo(sdlWindow, &wmInfo)) {
            return std::unexpected("Failed to query SDL_SysWMinfo for WebGPU surface");
        }
        if (wmInfo.subsystem == SDL_SYSWM_X11) {
            WGPUSurfaceSourceXlibWindow fromXlib{WGPU_SURFACE_SOURCE_XLIB_WINDOW_INIT};
            fromXlib.display = wmInfo.info.x11.display;
            fromXlib.window = wmInfo.info.x11.window;
            WGPUSurfaceDescriptor surfDesc{WGPU_SURFACE_DESCRIPTOR_INIT};
            surfDesc.nextInChain = reinterpret_cast<WGPUChainedStruct*>(&fromXlib);
            surface_ = WgpuSurface{wgpuInstanceCreateSurface(instance_.Get(), &surfDesc)};
        }
#if defined(SDL_VIDEO_DRIVER_WAYLAND)
        else if (wmInfo.subsystem == SDL_SYSWM_WAYLAND) {
            WGPUSurfaceSourceWaylandSurface fromWayland{WGPU_SURFACE_SOURCE_WAYLAND_SURFACE_INIT};
            fromWayland.display = wmInfo.info.wl.display;
            fromWayland.surface = wmInfo.info.wl.surface;
            WGPUSurfaceDescriptor surfDesc{WGPU_SURFACE_DESCRIPTOR_INIT};
            surfDesc.nextInChain = reinterpret_cast<WGPUChainedStruct*>(&fromWayland);
            surface_ = WgpuSurface{wgpuInstanceCreateSurface(instance_.Get(), &surfDesc)};
        }
#endif
        else {
            return std::unexpected("Unsupported Linux windowing system for WebGPU surface");
        }
        if (!surface_) {
            return std::unexpected("Failed to create WGPUSurface from native SDL2 window");
        }
    }
#else
    WGPUEmscriptenSurfaceSourceCanvasHTMLSelector canvasSel = WGPU_EMSCRIPTEN_SURFACE_SOURCE_CANVAS_HTML_SELECTOR_INIT;
    canvasSel.selector = ToWgpuStr("#canvas");
    WGPUSurfaceDescriptor surfDesc{WGPU_SURFACE_DESCRIPTOR_INIT};
    surfDesc.nextInChain = reinterpret_cast<WGPUChainedStruct*>(&canvasSel);
    surface_ = WgpuSurface{wgpuInstanceCreateSurface(instance_.Get(), &surfDesc)};
#endif

    WGPURequestAdapterOptions adapterOpts{WGPU_REQUEST_ADAPTER_OPTIONS_INIT};
    adapterOpts.compatibleSurface = surface_.Get();
    adapterOpts.powerPreference = WGPUPowerPreference_HighPerformance;

    struct AdapterReq {
        WGPUAdapter adapter{nullptr};
        std::atomic<bool> done{false};
    } adapterReq{};

    WGPURequestAdapterCallbackInfo adapterCb{WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT};
#if defined(BGL_PLATFORM_NATIVE)
    adapterCb.mode = WGPUCallbackMode_AllowProcessEvents;
#else
    adapterCb.mode = WGPUCallbackMode_WaitAnyOnly;
#endif
    adapterCb.userdata1 = &adapterReq;
    adapterCb.callback = [](WGPURequestAdapterStatus status, WGPUAdapter adapter, WGPUStringView msg, void* ud1,
                            void*) {
        auto* st{static_cast<AdapterReq*>(ud1)};
        if (status == WGPURequestAdapterStatus_Success) {
            st->adapter = adapter;
        } else {
            BGL_LOG_ERROR("WebGPU RequestAdapter failed: {}", FromWgpuStr(msg, "Unknown"));
        }
        st->done.store(true, std::memory_order_release);
    };
#if defined(BGL_PLATFORM_NATIVE)
    wgpuInstanceRequestAdapter(instance_.Get(), &adapterOpts, adapterCb);
    for (int i{0}; !adapterReq.done.load(std::memory_order_acquire) && i < 1000; ++i) {
        wgpuInstanceProcessEvents(instance_.Get());
        if (!adapterReq.done.load(std::memory_order_acquire)) {
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
    }
#else
    WGPUFutureWaitInfo adapterWait{};
    adapterWait.future = wgpuInstanceRequestAdapter(instance_.Get(), &adapterOpts, adapterCb);
    (void)wgpuInstanceWaitAny(instance_.Get(), 1u, &adapterWait, 5'000'000'000ull);
#endif
    if (!adapterReq.adapter) {
        return std::unexpected("Failed to acquire suitable WebGPU hardware adapter");
    }
    adapter_ = WgpuAdapter{adapterReq.adapter};

    WGPUAdapterInfo info{WGPU_ADAPTER_INFO_INIT};
    wgpuAdapterGetInfo(adapter_.Get(), &info);
    adapterName_ = std::string{FromWgpuStr(info.device, "WebGPU Adapter")};
    wgpuAdapterInfoFreeMembers(info);

    std::vector<WGPUFeatureName> requestedFeatures{};
    if (wgpuAdapterHasFeature(adapter_.Get(), WGPUFeatureName_TextureCompressionBC)) {
        requestedFeatures.push_back(WGPUFeatureName_TextureCompressionBC);
        caps_.supportsBC = true;
    }
    if (wgpuAdapterHasFeature(adapter_.Get(), WGPUFeatureName_TextureCompressionASTC)) {
        requestedFeatures.push_back(WGPUFeatureName_TextureCompressionASTC);
        caps_.supportsASTC = true;
    }
    if (wgpuAdapterHasFeature(adapter_.Get(), WGPUFeatureName_TextureCompressionETC2)) {
        requestedFeatures.push_back(WGPUFeatureName_TextureCompressionETC2);
        caps_.supportsETC2 = true;
    }
    if (wgpuAdapterHasFeature(adapter_.Get(), WGPUFeatureName_TimestampQuery)) {
        requestedFeatures.push_back(WGPUFeatureName_TimestampQuery);
        caps_.supportsTimestampQueries = true;
    }
    if (wgpuAdapterHasFeature(adapter_.Get(), WGPUFeatureName_DepthClipControl)) {
        requestedFeatures.push_back(WGPUFeatureName_DepthClipControl);
        supportsDepthClipControl_ = true;
    }

    WGPULimits supportedLimits{WGPU_LIMITS_INIT};
    WGPULimits requiredLimits{WGPU_LIMITS_INIT};
#if defined(BGL_PLATFORM_NATIVE)
    const auto subgroupFeat{static_cast<WGPUFeatureName>(WGPUNativeFeature_Subgroup)};
    if (wgpuAdapterHasFeature(adapter_.Get(), subgroupFeat)) {
        requestedFeatures.push_back(subgroupFeat);
        caps_.supportsSubgroups = true;
    }

    const auto texArrayFeat{static_cast<WGPUFeatureName>(WGPUNativeFeature_TextureBindingArray)};
    const auto nonUniformFeat{
        static_cast<WGPUFeatureName>(WGPUNativeFeature_SampledTextureAndStorageBufferArrayNonUniformIndexing)};
    const auto partialArrayFeat{static_cast<WGPUFeatureName>(WGPUNativeFeature_PartiallyBoundBindingArray)};
    const bool hasBindlessBase{wgpuAdapterHasFeature(adapter_.Get(), texArrayFeat) != 0u &&
                               wgpuAdapterHasFeature(adapter_.Get(), nonUniformFeat) != 0u};
    const bool hasPartialBind{wgpuAdapterHasFeature(adapter_.Get(), partialArrayFeat) != 0u};

    WGPUNativeLimits supportedNativeLimits{WGPU_NATIVE_LIMITS_INIT};
    supportedLimits.nextInChain = reinterpret_cast<WGPUChainedStruct*>(&supportedNativeLimits);
    WGPUNativeLimits requiredNativeLimits{WGPU_NATIVE_LIMITS_INIT};
#endif

    if (wgpuAdapterGetLimits(adapter_.Get(), &supportedLimits) == WGPUStatus_Success) {
        if (supportedLimits.maxTextureDimension2D != WGPU_LIMIT_U32_UNDEFINED &&
            supportedLimits.maxTextureDimension2D >= 2048u) {
            requiredLimits.maxTextureDimension2D = std::min(supportedLimits.maxTextureDimension2D, 8192u);
            caps_.maxTextureDimension2D = requiredLimits.maxTextureDimension2D;
        }
        if (supportedLimits.maxComputeInvocationsPerWorkgroup != WGPU_LIMIT_U32_UNDEFINED &&
            supportedLimits.maxComputeInvocationsPerWorkgroup >= 256u) {
            requiredLimits.maxComputeInvocationsPerWorkgroup =
                std::min(supportedLimits.maxComputeInvocationsPerWorkgroup, 1024u);
            caps_.maxComputeInvocationsPerWorkgroup = requiredLimits.maxComputeInvocationsPerWorkgroup;
        }
        if (supportedLimits.maxComputeWorkgroupSizeX != WGPU_LIMIT_U32_UNDEFINED &&
            supportedLimits.maxComputeWorkgroupSizeX >= 256u) {
            requiredLimits.maxComputeWorkgroupSizeX = std::min(supportedLimits.maxComputeWorkgroupSizeX, 1024u);
            caps_.maxComputeWorkgroupSizeX = requiredLimits.maxComputeWorkgroupSizeX;
        }
        if (supportedLimits.maxBindGroups >= 4u) {
            requiredLimits.maxBindGroups = std::min(supportedLimits.maxBindGroups, 8u);
            caps_.maxBindGroups = requiredLimits.maxBindGroups;
        }
        if (supportedLimits.maxColorAttachments != WGPU_LIMIT_U32_UNDEFINED &&
            supportedLimits.maxColorAttachments >= 4u) {
            requiredLimits.maxColorAttachments = std::min(supportedLimits.maxColorAttachments, 8u);
            caps_.maxColorAttachments = requiredLimits.maxColorAttachments;
        }
        if (supportedLimits.maxDynamicUniformBuffersPerPipelineLayout >= 2u) {
            requiredLimits.maxDynamicUniformBuffersPerPipelineLayout = 2u;
        }
        if (supportedLimits.maxStorageBuffersPerShaderStage >= 4u) {
            caps_.maxStorageBuffersPerShaderStage = std::min(supportedLimits.maxStorageBuffersPerShaderStage, 10u);
            requiredLimits.maxStorageBuffersPerShaderStage = caps_.maxStorageBuffersPerShaderStage;
        }
        if (supportedLimits.maxStorageTexturesPerShaderStage >= 4u) {
            requiredLimits.maxStorageTexturesPerShaderStage =
                std::min(supportedLimits.maxStorageTexturesPerShaderStage, 8u);
        }
        if (supportedLimits.maxStorageBufferBindingSize >= (128ull * 1024ull * 1024ull)) {
            requiredLimits.maxStorageBufferBindingSize =
                std::min<uint64_t>(supportedLimits.maxStorageBufferBindingSize, 256ull * 1024ull * 1024ull);
            caps_.maxStorageBufferBindingSize = requiredLimits.maxStorageBufferBindingSize;
        }
        if (supportedLimits.maxBufferSize >= (256ull * 1024ull * 1024ull)) {
            requiredLimits.maxBufferSize =
                std::min<uint64_t>(supportedLimits.maxBufferSize, 512ull * 1024ull * 1024ull);
            caps_.maxBufferSize = requiredLimits.maxBufferSize;
        }
        if (supportedLimits.minUniformBufferOffsetAlignment <= 256u) {
            requiredLimits.minUniformBufferOffsetAlignment = 256u;
            caps_.minUniformBufferOffsetAlignment = supportedLimits.minUniformBufferOffsetAlignment;
        }
        if (supportedLimits.minStorageBufferOffsetAlignment != WGPU_LIMIT_U32_UNDEFINED &&
            supportedLimits.minStorageBufferOffsetAlignment <= 256u) {
            caps_.minStorageBufferOffsetAlignment = supportedLimits.minStorageBufferOffsetAlignment;
        }

#if defined(BGL_PLATFORM_NATIVE)
        if (hasBindlessBase &&
            supportedNativeLimits.maxBindingArrayElementsPerShaderStage != WGPU_LIMIT_U32_UNDEFINED &&
            supportedNativeLimits.maxBindingArrayElementsPerShaderStage >= 128u) {
            caps_.maxBindingArrayElements = 128u;
            requiredNativeLimits.maxBindingArrayElementsPerShaderStage = caps_.maxBindingArrayElements;
            requiredLimits.nextInChain = reinterpret_cast<WGPUChainedStruct*>(&requiredNativeLimits);
            requestedFeatures.push_back(texArrayFeat);
            requestedFeatures.push_back(nonUniformFeat);
            if (hasPartialBind) {
                requestedFeatures.push_back(partialArrayFeat);
            }
            caps_.supportsBindlessTextures = true;
        }
#endif
    }
    caps_.supportsDesktopRayTracing = (caps_.maxStorageBuffersPerShaderStage >= 7u);

    enableValidation_ = config.enableValidation;
    vsync_ = config.vsync;
    enableSurfaceCopySrc_ = config.enableSurfaceCopySrc;

    WGPUDeviceDescriptor devDesc{WGPU_DEVICE_DESCRIPTOR_INIT};
    devDesc.label = ToWgpuStr("BglRhiWebGpuDevice");
    devDesc.requiredFeatureCount = requestedFeatures.size();
    devDesc.requiredFeatures = requestedFeatures.empty() ? nullptr : requestedFeatures.data();
    devDesc.requiredLimits = &requiredLimits;
    devDesc.deviceLostCallbackInfo.mode = WGPUCallbackMode_AllowProcessEvents;
    devDesc.deviceLostCallbackInfo.userdata1 = health_.get();
    devDesc.deviceLostCallbackInfo.callback = [](WGPUDevice const*, WGPUDeviceLostReason reason, WGPUStringView msg,
                                                 void* ud1, void*) {
        if (reason != WGPUDeviceLostReason_Destroyed && ud1 != nullptr) {
            static_cast<BackendHealth*>(ud1)->deviceLost.store(true, std::memory_order_release);
        }
        BGL_LOG_ERROR("WebGPU device lost (reason={}): {}", static_cast<int>(reason), FromWgpuStr(msg, "none"));
    };
    devDesc.uncapturedErrorCallbackInfo.userdata1 = health_.get();
    devDesc.uncapturedErrorCallbackInfo.callback = [](WGPUDevice const*, WGPUErrorType type, WGPUStringView msg,
                                                      void* ud1, void*) {
        if (ud1 != nullptr) {
            static_cast<BackendHealth*>(ud1)->uncapturedErrors.fetch_add(1, std::memory_order_relaxed);
        }
        BGL_LOG_ERROR("WebGPU uncaptured error (type={}): {}", static_cast<int>(type), FromWgpuStr(msg, "unknown"));
    };

    struct DeviceReq {
        WGPUDevice device{nullptr};
        std::atomic<bool> done{false};
    } devReq{};

    WGPURequestDeviceCallbackInfo devCb{WGPU_REQUEST_DEVICE_CALLBACK_INFO_INIT};
#if defined(BGL_PLATFORM_NATIVE)
    devCb.mode = WGPUCallbackMode_AllowProcessEvents;
#else
    devCb.mode = WGPUCallbackMode_WaitAnyOnly;
#endif
    devCb.userdata1 = &devReq;
    devCb.callback = [](WGPURequestDeviceStatus status, WGPUDevice device, WGPUStringView msg, void* ud1, void*) {
        auto* st{static_cast<DeviceReq*>(ud1)};
        if (status == WGPURequestDeviceStatus_Success) {
            st->device = device;
        } else {
            BGL_LOG_ERROR("WebGPU RequestDevice failed: {}", FromWgpuStr(msg, "Unknown"));
        }
        st->done.store(true, std::memory_order_release);
    };
#if defined(BGL_PLATFORM_NATIVE)
    wgpuAdapterRequestDevice(adapter_.Get(), &devDesc, devCb);
    for (int i{0}; !devReq.done.load(std::memory_order_acquire) && i < 1000; ++i) {
        wgpuInstanceProcessEvents(instance_.Get());
        if (!devReq.done.load(std::memory_order_acquire)) {
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
    }
#else
    WGPUFutureWaitInfo devWait{};
    devWait.future = wgpuAdapterRequestDevice(adapter_.Get(), &devDesc, devCb);
    (void)wgpuInstanceWaitAny(instance_.Get(), 1u, &devWait, 5'000'000'000ull);
#endif
    if (!devReq.device) {
        return std::unexpected("Failed to create WebGPU logical device");
    }
    device_ = WgpuDevice{devReq.device};
    queue_ = WgpuQueue{wgpuDeviceGetQueue(device_.Get())};
#if defined(BGL_PLATFORM_NATIVE)
    const float period{wgpuQueueGetTimestampPeriod(queue_.Get())};
    if (period > 0.0f) {
        caps_.timestampPeriodNs = period;
    }
#endif

    if (surface_) {
        WGPUSurfaceCapabilities surfCaps{WGPU_SURFACE_CAPABILITIES_INIT};
        wgpuSurfaceGetCapabilities(surface_.Get(), adapter_.Get(), &surfCaps);
        if (surfCaps.formatCount > 0 && surfCaps.formats != nullptr) {
            auto hasFmt{[&](WGPUTextureFormat f) {
                for (size_t i{0}; i < surfCaps.formatCount; ++i) {
                    if (surfCaps.formats[i] == f) {
                        return true;
                    }
                }
                return false;
            }};
            wgpuSurfaceFormat_ = surfCaps.formats[0];
            if (config.preferSrgbSurface) {
                if (hasFmt(WGPUTextureFormat_BGRA8UnormSrgb)) {
                    wgpuSurfaceFormat_ = WGPUTextureFormat_BGRA8UnormSrgb;
                } else if (hasFmt(WGPUTextureFormat_RGBA8UnormSrgb)) {
                    wgpuSurfaceFormat_ = WGPUTextureFormat_RGBA8UnormSrgb;
                }
            } else {
                if (hasFmt(WGPUTextureFormat_BGRA8Unorm)) {
                    wgpuSurfaceFormat_ = WGPUTextureFormat_BGRA8Unorm;
                } else if (hasFmt(WGPUTextureFormat_RGBA8Unorm)) {
                    wgpuSurfaceFormat_ = WGPUTextureFormat_RGBA8Unorm;
                }
            }
            caps_.preferredSurfaceFormat = FromWgpuFormat(wgpuSurfaceFormat_);
        }
        wgpuSurfaceCapabilitiesFreeMembers(surfCaps);
        ConfigureSurface();
    }
    return {};
}

void WebGpuBackend::Shutdown() noexcept {
    DiscardActiveSurfaceView();
    computePipelines_.Clear();
    renderPipelines_.Clear();
    bindGroups_.Clear();
    pipelineLayouts_.Clear();
    bindGroupLayouts_.Clear();
    shaders_.Clear();
    samplers_.Clear();
    textureViews_.Clear();
    textures_.Clear();
    buffers_.Clear();
    querySets_.Clear();
    queue_.Reset();
    device_.Reset();
    surface_.Reset();
    adapter_.Reset();
    instance_.Reset();
}

void WebGpuBackend::ConfigureSurface() {
    if (!surface_ || !adapter_ || !device_) {
        return;
    }
    WGPUTextureUsage usage{WGPUTextureUsage_RenderAttachment};
    if (enableSurfaceCopySrc_) {
#if defined(BGL_PLATFORM_NATIVE)
        WGPUSurfaceCapabilities surfCaps{WGPU_SURFACE_CAPABILITIES_INIT};
        wgpuSurfaceGetCapabilities(surface_.Get(), adapter_.Get(), &surfCaps);
        if ((surfCaps.usages & WGPUTextureUsage_CopySrc) != 0) {
            usage |= WGPUTextureUsage_CopySrc;
        }
        wgpuSurfaceCapabilitiesFreeMembers(surfCaps);
#else
        usage |= WGPUTextureUsage_CopySrc;
#endif
    }
    WGPUSurfaceConfiguration cfg{};
    cfg.device = device_.Get();
    cfg.format = wgpuSurfaceFormat_;
    cfg.usage = usage;
    cfg.width = width_;
    cfg.height = height_;
    cfg.presentMode = SelectPresentMode(surface_.Get(), adapter_.Get(), vsync_);
    cfg.alphaMode = WGPUCompositeAlphaMode_Auto;
    wgpuSurfaceConfigure(surface_.Get(), &cfg);
    surfaceNeedsReconfigure_ = false;
}

void WebGpuBackend::ResizeSurface(uint32_t width, uint32_t height) {
    if (width == 0 || height == 0) {
        return;
    }
    width_ = width;
    height_ = height;
    ConfigureSurface();
}

TextureViewHandle WebGpuBackend::AcquireNextSurfaceView() {
    if (!surface_ || !device_) {
        return TextureViewHandle{};
    }
    DiscardActiveSurfaceView();

    if (surfaceNeedsReconfigure_) {
        ConfigureSurface();
    }
    wgpuSurfaceGetCurrentTexture(surface_.Get(), &activeSurfaceTexture_);
    if (activeSurfaceTexture_.status == WGPUSurfaceGetCurrentTextureStatus_Timeout ||
        activeSurfaceTexture_.status == WGPUSurfaceGetCurrentTextureStatus_Outdated ||
        activeSurfaceTexture_.status == WGPUSurfaceGetCurrentTextureStatus_Lost) {
        DiscardActiveSurfaceView();
        ConfigureSurface();
        wgpuSurfaceGetCurrentTexture(surface_.Get(), &activeSurfaceTexture_);
    }
    if (activeSurfaceTexture_.status == WGPUSurfaceGetCurrentTextureStatus_SuccessSuboptimal) {
        surfaceNeedsReconfigure_ = true;
    } else if (activeSurfaceTexture_.status != WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal) {
        DiscardActiveSurfaceView();
        return TextureViewHandle{};
    }

    WgpuTextureView view{wgpuTextureCreateView(activeSurfaceTexture_.texture, nullptr)};
    if (!view) {
        DiscardActiveSurfaceView();
        return TextureViewHandle{};
    }
    activeSurfaceViewHandle_ = textureViews_.Insert(std::move(view));
    return activeSurfaceViewHandle_;
}

void WebGpuBackend::PresentSurface() {
#if defined(BGL_PLATFORM_NATIVE)
    if (surface_) {
        wgpuSurfacePresent(surface_.Get());
    }
#endif
    DiscardActiveSurfaceView();
}

void WebGpuBackend::DiscardActiveSurfaceView() noexcept {
    if (activeSurfaceViewHandle_.IsValid()) {
        (void)textureViews_.Remove(activeSurfaceViewHandle_);
        activeSurfaceViewHandle_ = TextureViewHandle{};
    }
    if (activeSurfaceTexture_.texture) {
        wgpuTextureRelease(activeSurfaceTexture_.texture);
        activeSurfaceTexture_.texture = nullptr;
    }
}

} // namespace bgl::rhi::wgpu_backend

#endif // BGL_PLATFORM_NATIVE || BGL_PLATFORM_WASM

namespace bgl::rhi {

core::Result<std::shared_ptr<IDeviceBackend>> CreateWebGpuBackend(const DeviceConfig& config) {
#if defined(BGL_PLATFORM_NATIVE) || defined(BGL_PLATFORM_WASM)
    auto backend{std::make_shared<wgpu_backend::WebGpuBackend>()};
    if (auto res = backend->Initialize(config); !res) {
        return std::unexpected(res.error());
    }
    return backend;
#else
    (void)config;
    return std::unexpected("WebGpuBackend unavailable on this target");
#endif
}

} // namespace bgl::rhi
