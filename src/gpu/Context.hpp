/**
 * @file Context.hpp
 * @brief Backend-agnostic GPU Context managing `rhi::Device`, swapchain presentation, and 4x MSAA HDR render targets.
 */
#ifndef BGL_GPU_CONTEXT_HPP
#define BGL_GPU_CONTEXT_HPP

#include "core/Types.hpp"
#include "gpu/Handle.hpp"
#include "rhi/CommandList.hpp"
#include "rhi/Device.hpp"
#include <cstdint>
#include <string>
#include <string_view>

namespace bgl::gpu {

/**
 * @struct ContextConfig
 * @brief Window, surface, MSAA, and runtime backend configuration for `gpu::Context`.
 */
struct ContextConfig {
    uint32_t width{1280};
    uint32_t height{720};
    uint32_t sampleCount{4}; // 4x MSAA by default
    rhi::BackendType backend{rhi::BackendType::Auto};
    bool enableValidation{false};
    std::string_view canvasId{"#canvas"};
    void* nativeWindowHandle{nullptr};
};

/**
 * @class Context
 * @brief RAII Manager for `rhi::Device`, Swapchain/Headless Surface, MSAA HDR targets, and Frame RenderPass encoding.
 */
class Context {
public:
    Context();
    ~Context();

    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;

    /**
     * @brief Creates the requested RHI backend device (`Vulkan` or `WebGpu`), swapchain, and multisampled HDR targets.
     */
    core::Result<void> Initialize(const ContextConfig& config);

    /**
     * @brief Releases all allocated RHI swapchain views, offscreen targets, and device handles.
     */
    void Shutdown() noexcept;

    [[nodiscard]] bool IsInitialized() const noexcept { return initialized_; }
    [[nodiscard]] uint32_t GetWidth() const noexcept { return width_; }
    [[nodiscard]] uint32_t GetHeight() const noexcept { return height_; }
    [[nodiscard]] rhi::Device& GetDevice() noexcept { return device_; }
    [[nodiscard]] const rhi::Device& GetDevice() const noexcept { return device_; }
    [[nodiscard]] rhi::Device* GetDevicePtr() noexcept { return initialized_ ? &device_ : nullptr; }
    [[nodiscard]] rhi::BackendType GetBackendType() const noexcept { return device_.GetBackendType(); }
    [[nodiscard]] std::string_view GetAdapterName() const noexcept { return device_.GetAdapterName(); }
    [[nodiscard]] rhi::Format GetPreferredFormat() const noexcept { return format_; }
    [[nodiscard]] static constexpr rhi::Format GetHdrFormat() noexcept { return rhi::Format::RGBA16Float; }
    [[nodiscard]] rhi::TextureViewHandle GetHdrResolveView() const noexcept { return hdrResolveView_.Get(); }
    [[nodiscard]] rhi::TextureHandle GetHdrResolveTexture() const noexcept { return hdrResolveTexture_.Get(); }
    [[nodiscard]] rhi::TextureViewHandle GetDepthReadView() const noexcept { return depthReadView_.Get(); }
    [[nodiscard]] uint32_t GetSampleCount() const noexcept { return sampleCount_; }

    [[nodiscard]] bool SupportsBC() const noexcept { return device_.Capabilities().supportsBC; }
    [[nodiscard]] bool SupportsASTC() const noexcept { return device_.Capabilities().supportsASTC; }
    [[nodiscard]] bool SupportsETC2() const noexcept { return device_.Capabilities().supportsETC2; }
    [[nodiscard]] bool SupportsDesktopRayTracing() const noexcept {
        return device_.Capabilities().supportsDesktopRayTracing;
    }
    [[nodiscard]] bool SupportsBindlessTextures() const noexcept {
        return device_.Capabilities().supportsBindlessTextures;
    }
    [[nodiscard]] bool SupportsSubgroups() const noexcept { return device_.Capabilities().supportsSubgroups; }
    [[nodiscard]] bool SupportsTimestampQueries() const noexcept {
        return device_.Capabilities().supportsTimestampQueries;
    }
    [[nodiscard]] uint32_t GetMaxStorageBuffersPerShaderStage() const noexcept {
        return device_.Capabilities().maxStorageBuffersPerShaderStage;
    }
    [[nodiscard]] uint32_t GetMaxBindingArrayElements() const noexcept {
        return device_.Capabilities().maxBindingArrayElements;
    }

    /**
     * @brief Reconfigures swapchain surface and recreates multisampled HDR buffers upon window resize.
     */
    void Resize(uint32_t width, uint32_t height);

    /**
     * @brief Obtains the next swapchain (or headless offscreen) presentation view and begins frame command encoding.
     */
    bool PrepareFrame();

    [[nodiscard]] rhi::CommandEncoder& GetCommandEncoder() noexcept { return encoder_; }

    /**
     * @brief Begins the primary multisampled RGBA16Float HDR render pass.
     */
    [[nodiscard]] rhi::RenderPassEncoder BeginFrame();

    /**
     * @brief Resolves and snapshots the opaque+skybox HDR buffer into Mip-0 of `opaqueCopyDst` and closes opaque pass.
     */
    void SnapshotOpaqueToCopy(rhi::RenderPassEncoder& opaquePass, rhi::TextureHandle opaqueCopyDst, uint32_t copyW,
                              uint32_t copyH);

    /**
     * @brief Opens the transparent/transmissive HDR pass loading preserved MSAA color & depth.
     */
    [[nodiscard]] rhi::RenderPassEncoder OpenTransparentPass();

    /**
     * @brief Resolves and snapshots the opaque+skybox HDR buffer, then opens the transparent/transmissive pass.
     */
    [[nodiscard]] rhi::RenderPassEncoder BeginTransparentPass(rhi::RenderPassEncoder& opaquePass,
                                                              rhi::TextureHandle opaqueCopyDst, uint32_t copyW,
                                                              uint32_t copyH);

    /**
     * @brief Ends the active HDR pass so resolved color & depth views can be sampled by post-processing.
     */
    void FinishHdrPass(rhi::RenderPassEncoder& hdrPass);

    /**
     * @brief Opens the single-sampled presentation swapchain render pass.
     */
    [[nodiscard]] rhi::RenderPassEncoder BeginSwapchainPass();

    /**
     * @brief Transitions from the HDR pass to the single-sampled swapchain post-processing pass.
     */
    [[nodiscard]] rhi::RenderPassEncoder BeginPostProcessPass(rhi::RenderPassEncoder& hdrPass);

    /**
     * @brief Ends the active render pass, submits the recorded command stream, and presents the swapchain.
     */
    void EndFrame(rhi::RenderPassEncoder& pass);

    /**
     * @brief Discards an active in-progress frame without submitting.
     */
    void AbortFrame() noexcept;

private:
    [[nodiscard]] bool CreateRenderBuffers();

    bool initialized_{false};
    bool frameActive_{false};
    uint32_t width_{1280};
    uint32_t height_{720};
    uint32_t sampleCount_{4};
    rhi::Format format_{rhi::Format::BGRA8Unorm};

    rhi::Device device_{};
    rhi::CommandEncoder encoder_{"FrameCommandEncoder"};

    TextureHandle msaaColorTexture_{};
    TextureViewHandle msaaColorView_{};

    TextureHandle hdrResolveTexture_{};
    TextureViewHandle hdrResolveView_{};

    TextureHandle depthTexture_{};
    TextureViewHandle depthView_{};
    TextureViewHandle depthReadView_{};

    TextureHandle headlessSurfaceTexture_{};
    TextureViewHandle headlessSurfaceView_{};
    rhi::TextureViewHandle currentView_{};

    void* nativeWindow_{nullptr};
};

} // namespace bgl::gpu

#endif // BGL_GPU_CONTEXT_HPP
