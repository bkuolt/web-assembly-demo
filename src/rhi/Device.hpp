/**
 * @file Device.hpp
 * @brief Modern C++23 Render Hardware Interface (RHI) Device facade hiding Vulkan 1.3 and WebGPU backends.
 */
#ifndef BGL_RHI_DEVICE_HPP
#define BGL_RHI_DEVICE_HPP

#include "core/Types.hpp"
#include "rhi/Backend.hpp"
#include "rhi/CommandList.hpp"
#include "rhi/Descriptors.hpp"
#include "rhi/Handles.hpp"
#include "rhi/Types.hpp"
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <type_traits>

namespace bgl::rhi {

/**
 * @class Device
 * @brief High-level, value-semantic C++23 graphics device owning the active RHI backend (`Vulkan` or `WebGpu`).
 */
class Device {
public:
    Device() = default;
    explicit Device(std::shared_ptr<IDeviceBackend> backend) noexcept : backend_{std::move(backend)} {}

    /**
     * @brief Creates and initializes an RHI device using the requested backend (`Auto`, `Vulkan`, or `WebGpu`).
     *        Honors the `BGL_BACKEND` environment variable when `config.preferredBackend == BackendType::Auto`.
     */
    [[nodiscard]] static core::Result<Device> Create(const DeviceConfig& config = {});

    [[nodiscard]] bool IsValid() const noexcept { return backend_ != nullptr; }
    [[nodiscard]] explicit operator bool() const noexcept { return IsValid(); }

    void Shutdown() noexcept { backend_.reset(); }

    [[nodiscard]] BackendType GetBackendType() const noexcept {
        return backend_ ? backend_->GetBackendType() : BackendType::Auto;
    }
    [[nodiscard]] std::string_view GetAdapterName() const noexcept {
        return backend_ ? backend_->GetAdapterName() : std::string_view{"Uninitialized"};
    }
    [[nodiscard]] const DeviceCapabilities& Capabilities() const noexcept;
    [[nodiscard]] bool IsDeviceLost() const noexcept { return backend_ ? backend_->IsDeviceLost() : false; }
    [[nodiscard]] uint64_t GetUncapturedErrorCount() const noexcept {
        return backend_ ? backend_->GetUncapturedErrorCount() : 0;
    }

    // =========================================================================
    // RAII Resource Creation
    // =========================================================================
    [[nodiscard]] core::Result<UniqueBuffer> CreateBuffer(const BufferDesc& desc);
    [[nodiscard]] core::Result<UniqueTexture> CreateTexture(const TextureDesc& desc);
    [[nodiscard]] core::Result<UniqueTextureView> CreateTextureView(TextureHandle texture,
                                                                    const TextureViewDesc& desc = {});
    [[nodiscard]] core::Result<UniqueSampler> CreateSampler(const SamplerDesc& desc = {});
    [[nodiscard]] core::Result<UniqueShader> CreateShader(const ShaderDesc& desc);
    [[nodiscard]] core::Result<UniqueBindGroupLayout> CreateBindGroupLayout(const BindGroupLayoutDesc& desc);
    [[nodiscard]] core::Result<UniquePipelineLayout> CreatePipelineLayout(const PipelineLayoutDesc& desc);
    [[nodiscard]] core::Result<UniqueBindGroup> CreateBindGroup(const BindGroupDesc& desc);
    [[nodiscard]] core::Result<UniqueRenderPipeline> CreateRenderPipeline(const RenderPipelineDesc& desc);
    [[nodiscard]] core::Result<UniqueComputePipeline> CreateComputePipeline(const ComputePipelineDesc& desc);
    [[nodiscard]] core::Result<UniqueQuerySet> CreateQuerySet(const QuerySetDesc& desc);

    // =========================================================================
    // Typed Uploads & Readbacks
    // =========================================================================
    template <typename T>
    static constexpr bool kIsGpuPod = std::is_trivially_copyable_v<T> && (!std::is_pointer_v<T>);

    void WriteBufferBytes(BufferHandle dst, uint64_t offset, std::span<const std::byte> bytes) noexcept {
        if (backend_ && dst.IsValid() && !bytes.empty()) {
            backend_->WriteBuffer(dst, offset, bytes);
        }
    }

    template <typename T>
        requires kIsGpuPod<T>
    void WriteBuffer(BufferHandle dst, std::span<const T> items, uint64_t byteOffset = 0) noexcept {
        WriteBufferBytes(dst, byteOffset, std::as_bytes(items));
    }

    template <typename T>
        requires kIsGpuPod<T>
    void WriteBufferValue(BufferHandle dst, const T& value, uint64_t byteOffset = 0) noexcept {
        WriteBufferBytes(dst, byteOffset, std::as_bytes(std::span<const T, 1>{&value, 1}));
    }

    void WriteTexture(const TextureWriteInfo& dst, std::span<const std::byte> data, const TextureDataLayout& layout,
                      const Extent3D& writeSize) noexcept {
        if (backend_ && dst.texture.IsValid() && !data.empty()) {
            backend_->WriteTexture(dst, data, layout, writeSize);
        }
    }

    void MapReadAsync(BufferHandle buffer, uint64_t offset, uint64_t size, ReadbackCallback callback) {
        if (backend_ && buffer.IsValid()) {
            backend_->MapReadAsync(buffer, offset, size, std::move(callback));
        } else if (callback) {
            callback(false, {});
        }
    }

    [[nodiscard]] core::Result<void> ReadBufferSync(BufferHandle buffer, uint64_t offset, std::span<std::byte> out) {
        if (!backend_ || !buffer.IsValid()) {
            return std::unexpected("Cannot read from invalid RHI device or buffer");
        }
        return backend_->ReadBufferSync(buffer, offset, out);
    }

    template <typename T>
        requires kIsGpuPod<T>
    [[nodiscard]] core::Result<T> ReadBufferSyncValue(BufferHandle buffer, uint64_t byteOffset = 0) {
        T out{};
        return ReadBufferSync(buffer, byteOffset, std::as_writable_bytes(std::span<T, 1>{&out, 1}))
            .transform([&]() noexcept { return out; });
    }

    // =========================================================================
    // Command Submission & Swapchain Presentation
    // =========================================================================
    void Submit(CommandEncoder& encoder) {
        if (backend_ && !encoder.Empty()) {
            backend_->Submit(encoder.Commands(), encoder.GetLabel());
        }
        encoder.Reset();
    }

    void Poll(bool wait = false) noexcept {
        if (backend_) {
            backend_->Poll(wait);
        }
    }

    void WaitIdle() noexcept { Poll(true); }

    void ResizeSurface(uint32_t width, uint32_t height) {
        if (backend_) {
            backend_->ResizeSurface(width, height);
        }
    }

    [[nodiscard]] TextureViewHandle AcquireNextSurfaceView() {
        return backend_ ? backend_->AcquireNextSurfaceView() : TextureViewHandle{};
    }

    void PresentSurface() {
        if (backend_) {
            backend_->PresentSurface();
        }
    }

    void DiscardActiveSurfaceView() noexcept {
        if (backend_) {
            backend_->DiscardActiveSurfaceView();
        }
    }

    [[nodiscard]] std::weak_ptr<IDeviceDeleter> GetDeleterWeak() const noexcept { return backend_; }

private:
    std::shared_ptr<IDeviceBackend> backend_{};
};

} // namespace bgl::rhi

#endif // BGL_RHI_DEVICE_HPP
