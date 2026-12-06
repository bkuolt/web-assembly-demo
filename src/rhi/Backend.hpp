/**
 * @file Backend.hpp
 * @brief Internal polymorphic backend interface implemented by `VulkanBackend` and `WebGpuBackend`.
 */
#ifndef BGL_RHI_BACKEND_HPP
#define BGL_RHI_BACKEND_HPP

#include "core/Types.hpp"
#include "rhi/CommandList.hpp"
#include "rhi/Descriptors.hpp"
#include "rhi/Handles.hpp"
#include "rhi/Types.hpp"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string_view>

namespace bgl::rhi {

#if defined(__cpp_lib_move_only_function) && __cpp_lib_move_only_function >= 202110L
/** @brief Move-only completion callback invoked with mapped buffer bytes on readback completion. */
using ReadbackCallback = std::move_only_function<void(bool success, std::span<const std::byte> data)>;
#else
/** @brief Completion callback invoked with mapped buffer bytes on readback completion. */
using ReadbackCallback = std::function<void(bool success, std::span<const std::byte> data)>;
#endif

/**
 * @class IDeviceBackend
 * @brief Internal control-plane contract for hardware graphics backends.
 *        Hot-path draw and compute commands are recorded inline in `CommandEncoder` and submitted in batches.
 */
class IDeviceBackend : public IDeviceDeleter {
public:
    ~IDeviceBackend() override = default;

    [[nodiscard]] virtual BackendType GetBackendType() const noexcept = 0;
    [[nodiscard]] virtual std::string_view GetAdapterName() const noexcept = 0;
    [[nodiscard]] virtual const DeviceCapabilities& GetCapabilities() const noexcept = 0;
    [[nodiscard]] virtual bool IsDeviceLost() const noexcept { return false; }
    [[nodiscard]] virtual uint64_t GetUncapturedErrorCount() const noexcept { return 0; }

    // Resource creation (returns raw Handle<Tag>, wrapped into Unique<H> by rhi::Device)
    [[nodiscard]] virtual core::Result<BufferHandle> CreateBuffer(const BufferDesc& desc) = 0;
    [[nodiscard]] virtual core::Result<TextureHandle> CreateTexture(const TextureDesc& desc) = 0;
    [[nodiscard]] virtual core::Result<TextureViewHandle> CreateTextureView(TextureHandle texture,
                                                                            const TextureViewDesc& desc) = 0;
    [[nodiscard]] virtual core::Result<SamplerHandle> CreateSampler(const SamplerDesc& desc) = 0;
    [[nodiscard]] virtual core::Result<ShaderHandle> CreateShader(const ShaderDesc& desc) = 0;
    [[nodiscard]] virtual core::Result<BindGroupLayoutHandle>
    CreateBindGroupLayout(const BindGroupLayoutDesc& desc) = 0;
    [[nodiscard]] virtual core::Result<PipelineLayoutHandle> CreatePipelineLayout(const PipelineLayoutDesc& desc) = 0;
    [[nodiscard]] virtual core::Result<BindGroupHandle> CreateBindGroup(const BindGroupDesc& desc) = 0;
    [[nodiscard]] virtual core::Result<RenderPipelineHandle> CreateRenderPipeline(const RenderPipelineDesc& desc) = 0;
    [[nodiscard]] virtual core::Result<ComputePipelineHandle>
    CreateComputePipeline(const ComputePipelineDesc& desc) = 0;
    [[nodiscard]] virtual core::Result<QuerySetHandle> CreateQuerySet(const QuerySetDesc& desc) = 0;

    // Queue uploads & readback
    virtual void WriteBuffer(BufferHandle dst, uint64_t offset, std::span<const std::byte> data) noexcept = 0;
    virtual void WriteTexture(const TextureWriteInfo& dst, std::span<const std::byte> data,
                              const TextureDataLayout& layout, const Extent3D& writeSize) noexcept = 0;
    virtual void MapReadAsync(BufferHandle buffer, uint64_t offset, uint64_t size, ReadbackCallback callback) = 0;
    [[nodiscard]] virtual core::Result<void> ReadBufferSync(BufferHandle buffer, uint64_t offset,
                                                            std::span<std::byte> out) = 0;

    // Command submission & synchronization
    virtual void Submit(std::span<const cmd::EncoderCommand> commands, std::string_view label) = 0;
    virtual void Poll(bool wait = false) noexcept = 0;

    // Presentation surface & swapchain lifecycle
    virtual void ResizeSurface(uint32_t width, uint32_t height) = 0;
    [[nodiscard]] virtual TextureViewHandle AcquireNextSurfaceView() = 0;
    virtual void PresentSurface() = 0;
    virtual void DiscardActiveSurfaceView() noexcept = 0;
};

/**
 * @brief Initializes and returns a runtime WebGPU (`wgpu-native`) backend implementation.
 * @param config Device, surface, and validation configuration.
 * @return Initialized backend pointer on success, or an error string on failure.
 */
[[nodiscard]] core::Result<std::shared_ptr<IDeviceBackend>> CreateWebGpuBackend(const DeviceConfig& config);

/**
 * @brief Initializes and returns a native Vulkan 1.3 (`vulkan.hpp` + VMA) backend implementation.
 * @param config Device, surface, and validation configuration.
 * @return Initialized backend pointer on success, or an error string on failure.
 */
[[nodiscard]] core::Result<std::shared_ptr<IDeviceBackend>> CreateVulkanBackend(const DeviceConfig& config);

} // namespace bgl::rhi

#endif // BGL_RHI_BACKEND_HPP
