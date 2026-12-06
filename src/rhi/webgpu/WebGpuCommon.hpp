/**
 * @file WebGpuCommon.hpp
 * @brief Internal shared declarations, wgpu-native RAII wrappers, resource records,
 *        and enum conversion helpers for the WebGPU RHI backend.
 */
#ifndef BGL_RHI_WEBGPU_WEBGPUCOMMON_HPP
#define BGL_RHI_WEBGPU_WEBGPUCOMMON_HPP

#include "rhi/Backend.hpp"
#include "rhi/SlotPool.hpp"

#if defined(BGL_PLATFORM_NATIVE) || defined(BGL_PLATFORM_WASM)

#if defined(BGL_PLATFORM_NATIVE)
#include <SDL2/SDL.h>
#include <SDL2/SDL_syswm.h>
#undef None
#undef Always
#undef Success
#undef Status
#undef Bool
#include <webgpu/webgpu.h>
#include <webgpu/wgpu.h>
#else
#include <emscripten/emscripten.h>
#include <webgpu/webgpu.h>
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bgl::rhi::wgpu_backend {

[[nodiscard]] constexpr WGPUStringView ToWgpuStr(std::string_view sv) noexcept {
    return sv.empty() ? WGPUStringView{nullptr, WGPU_STRLEN} : WGPUStringView{sv.data(), sv.size()};
}

[[nodiscard]] std::string_view FromWgpuStr(WGPUStringView sv, std::string_view fallback = {}) noexcept;

template <typename T, auto Deleter>
class WgpuObj {
public:
    constexpr WgpuObj() noexcept = default;
    explicit constexpr WgpuObj(T h) noexcept : h_{h} {}
    ~WgpuObj() noexcept { Reset(); }

    WgpuObj(const WgpuObj&) = delete;
    WgpuObj& operator=(const WgpuObj&) = delete;

    constexpr WgpuObj(WgpuObj&& o) noexcept : h_{std::exchange(o.h_, nullptr)} {}
    constexpr WgpuObj& operator=(WgpuObj&& o) noexcept {
        if (this != &o) {
            Reset(std::exchange(o.h_, nullptr));
        }
        return *this;
    }

    void Reset(T next = nullptr) noexcept {
        if (h_ != nullptr && h_ != next) {
            Deleter(h_);
        }
        h_ = next;
    }

    [[nodiscard]] constexpr T Get() const noexcept { return h_; }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return h_ != nullptr; }

private:
    T h_{nullptr};
};

using WgpuInstance = WgpuObj<WGPUInstance, wgpuInstanceRelease>;
using WgpuAdapter = WgpuObj<WGPUAdapter, wgpuAdapterRelease>;
using WgpuDevice = WgpuObj<WGPUDevice, wgpuDeviceRelease>;
using WgpuQueue = WgpuObj<WGPUQueue, wgpuQueueRelease>;
using WgpuSurface = WgpuObj<WGPUSurface, wgpuSurfaceRelease>;
using WgpuBuffer = WgpuObj<WGPUBuffer, wgpuBufferRelease>;
using WgpuTexture = WgpuObj<WGPUTexture, wgpuTextureRelease>;
using WgpuTextureView = WgpuObj<WGPUTextureView, wgpuTextureViewRelease>;
using WgpuSampler = WgpuObj<WGPUSampler, wgpuSamplerRelease>;
using WgpuShaderModule = WgpuObj<WGPUShaderModule, wgpuShaderModuleRelease>;
using WgpuBindGroupLayout = WgpuObj<WGPUBindGroupLayout, wgpuBindGroupLayoutRelease>;
using WgpuPipelineLayout = WgpuObj<WGPUPipelineLayout, wgpuPipelineLayoutRelease>;
using WgpuBindGroup = WgpuObj<WGPUBindGroup, wgpuBindGroupRelease>;
using WgpuRenderPipeline = WgpuObj<WGPURenderPipeline, wgpuRenderPipelineRelease>;
using WgpuComputePipeline = WgpuObj<WGPUComputePipeline, wgpuComputePipelineRelease>;
using WgpuQuerySet = WgpuObj<WGPUQuerySet, wgpuQuerySetRelease>;
using WgpuCommandEncoder = WgpuObj<WGPUCommandEncoder, wgpuCommandEncoderRelease>;
using WgpuCommandBuffer = WgpuObj<WGPUCommandBuffer, wgpuCommandBufferRelease>;

[[nodiscard]] WGPUTextureFormat ToWgpuFormat(Format fmt) noexcept;
[[nodiscard]] Format FromWgpuFormat(WGPUTextureFormat fmt) noexcept;
[[nodiscard]] WGPUBufferUsage ToWgpuBufferUsage(BufferUsage usage) noexcept;
[[nodiscard]] WGPUTextureUsage ToWgpuTextureUsage(TextureUsage usage) noexcept;
[[nodiscard]] WGPUShaderStage ToWgpuShaderStage(ShaderStage st) noexcept;
[[nodiscard]] WGPUTextureDimension ToWgpuTexDim(TextureDimension d) noexcept;
[[nodiscard]] WGPUTextureViewDimension ToWgpuViewDim(TextureViewDimension d) noexcept;
[[nodiscard]] WGPUTextureAspect ToWgpuAspect(TextureAspect a) noexcept;
[[nodiscard]] WGPUAddressMode ToWgpuAddress(AddressMode m) noexcept;
[[nodiscard]] WGPUFilterMode ToWgpuFilter(FilterMode m) noexcept;
[[nodiscard]] WGPUMipmapFilterMode ToWgpuMipFilter(FilterMode m) noexcept;
[[nodiscard]] WGPUCompareFunction ToWgpuCompare(CompareOp op) noexcept;
[[nodiscard]] WGPUVertexFormat ToWgpuVertexFormat(VertexFormat fmt) noexcept;
[[nodiscard]] WGPUBlendFactor ToWgpuBlendFactor(BlendFactor f) noexcept;
[[nodiscard]] WGPUBlendOperation ToWgpuBlendOp(BlendOp op) noexcept;
[[nodiscard]] WGPUPrimitiveTopology ToWgpuTopology(Topology t) noexcept;
[[nodiscard]] WGPUCullMode ToWgpuCullMode(CullMode c) noexcept;

struct ScopedErrorResult {
    bool ok{true};
    std::string message{};
};

/// Pops a WebGPU validation error scope, polling until completion or maxPolls.
[[nodiscard]] ScopedErrorResult PopValidationScopeBlocking(WGPUInstance instance, WGPUDevice device,
                                                           uint32_t maxPolls = 1000);

struct BufferRecord {
    WgpuBuffer buffer{};
    uint64_t size{0};
    uint64_t gpuSize{0};
    BufferUsage usage{BufferUsage::None};
};

struct TextureRecord {
    WgpuTexture texture{};
    Format format{Format::RGBA8Unorm};
};

class WebGpuBackend final : public IDeviceBackend {
public:
    WebGpuBackend() = default;
    ~WebGpuBackend() override;

    WebGpuBackend(const WebGpuBackend&) = delete;
    WebGpuBackend& operator=(const WebGpuBackend&) = delete;

    [[nodiscard]] core::Result<void> Initialize(const DeviceConfig& config);
    void Shutdown() noexcept;

    [[nodiscard]] BackendType GetBackendType() const noexcept override { return BackendType::WebGpu; }
    [[nodiscard]] std::string_view GetAdapterName() const noexcept override { return adapterName_; }
    [[nodiscard]] const DeviceCapabilities& GetCapabilities() const noexcept override { return caps_; }
    [[nodiscard]] bool IsDeviceLost() const noexcept override {
        return health_ ? health_->deviceLost.load(std::memory_order_acquire) : false;
    }
    [[nodiscard]] uint64_t GetUncapturedErrorCount() const noexcept override {
        return health_ ? health_->uncapturedErrors.load(std::memory_order_acquire) : 0;
    }

    // Resource creation (implemented in WebGpuResources.cpp)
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

    // Queue uploads & readback (implemented in WebGpuResources.cpp)
    void WriteBuffer(BufferHandle dst, uint64_t offset, std::span<const std::byte> data) noexcept override;
    void WriteTexture(const TextureWriteInfo& dst, std::span<const std::byte> data, const TextureDataLayout& layout,
                      const Extent3D& writeSize) noexcept override;
    void MapReadAsync(BufferHandle buffer, uint64_t offset, uint64_t size, ReadbackCallback callback) override;
    [[nodiscard]] core::Result<void> ReadBufferSync(BufferHandle buffer, uint64_t offset,
                                                    std::span<std::byte> out) override;

    // Command submission & synchronization (implemented in WebGpuCommand.cpp)
    void Submit(std::span<const cmd::EncoderCommand> commands, std::string_view label) override;
    void Poll(bool wait = false) noexcept override;

    // Surface lifecycle (implemented in WebGpuBackend.cpp)
    void ResizeSurface(uint32_t width, uint32_t height) override;
    [[nodiscard]] TextureViewHandle AcquireNextSurfaceView() override;
    void PresentSurface() override;
    void DiscardActiveSurfaceView() noexcept override;

    // IDeviceDeleter (implemented in WebGpuResources.cpp)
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
    void ConfigureSurface();
    void ReplayRenderPass(WGPUCommandEncoder enc, const cmd::RenderPassRecord& rec);
    void ReplayComputePass(WGPUCommandEncoder enc, const cmd::ComputePassRecord& rec);

    struct BackendHealth {
        std::atomic<bool> deviceLost{false};
        std::atomic<uint64_t> uncapturedErrors{0};
    };

    uint32_t width_{1280};
    uint32_t height_{720};
    bool enableValidation_{false};
    bool supportsDepthClipControl_{false};
    bool vsync_{true};
    bool enableSurfaceCopySrc_{false};
    bool surfaceNeedsReconfigure_{false};
    std::shared_ptr<BackendHealth> health_{std::make_shared<BackendHealth>()};
    std::string adapterName_{"WebGPU"};
    DeviceCapabilities caps_{};
    WGPUTextureFormat wgpuSurfaceFormat_{WGPUTextureFormat_BGRA8Unorm};

    WgpuInstance instance_{};
    WgpuAdapter adapter_{};
    WgpuDevice device_{};
    WgpuQueue queue_{};
    WgpuSurface surface_{};

    WGPUSurfaceTexture activeSurfaceTexture_{};
    TextureViewHandle activeSurfaceViewHandle_{};

    SlotPool<BufferRecord, BufferTag> buffers_{};
    SlotPool<TextureRecord, TextureTag> textures_{};
    SlotPool<WgpuTextureView, TextureViewTag> textureViews_{};
    SlotPool<WgpuSampler, SamplerTag> samplers_{};
    SlotPool<WgpuShaderModule, ShaderTag> shaders_{};
    SlotPool<WgpuBindGroupLayout, BindGroupLayoutTag> bindGroupLayouts_{};
    SlotPool<WgpuPipelineLayout, PipelineLayoutTag> pipelineLayouts_{};
    SlotPool<WgpuBindGroup, BindGroupTag> bindGroups_{};
    SlotPool<WgpuRenderPipeline, RenderPipelineTag> renderPipelines_{};
    SlotPool<WgpuComputePipeline, ComputePipelineTag> computePipelines_{};
    SlotPool<WgpuQuerySet, QuerySetTag> querySets_{};
};

} // namespace bgl::rhi::wgpu_backend

#endif // BGL_PLATFORM_NATIVE || BGL_PLATFORM_WASM
#endif // BGL_RHI_WEBGPU_WEBGPUCOMMON_HPP
