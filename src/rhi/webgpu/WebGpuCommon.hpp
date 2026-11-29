/**
 * @file WebGpuCommon.hpp
 * @brief Internal shared declarations, wgpu-native RAII wrappers, resource records,
 *        and enum conversion helpers for the WebGPU RHI backend.
 */
#ifndef BGL_RHI_WEBGPU_WEBGPUCOMMON_HPP
#define BGL_RHI_WEBGPU_WEBGPUCOMMON_HPP

#include "rhi/Backend.hpp"
#include "rhi/SlotPool.hpp"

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

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bgl::rhi::wgpu_backend {

[[nodiscard]] constexpr WGPUStringView ToWgpuStr(std::string_view sv) noexcept {
    return WGPUStringView{sv.data(), sv.size()};
}

[[nodiscard]] inline std::string_view FromWgpuStr(WGPUStringView sv, std::string_view fallback = {}) noexcept {
    if (!sv.data) {
        return fallback;
    }
    if (sv.length == WGPU_STRLEN) {
        return std::string_view{sv.data};
    }
    return std::string_view{sv.data, sv.length};
}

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

[[nodiscard]] inline WGPUTextureFormat ToWgpuFormat(Format fmt) noexcept {
    switch (fmt) {
    case Format::Undefined:
        return WGPUTextureFormat_Undefined;
    case Format::R8Unorm:
        return WGPUTextureFormat_R8Unorm;
    case Format::RG8Unorm:
        return WGPUTextureFormat_RG8Unorm;
    case Format::RGBA8Unorm:
        return WGPUTextureFormat_RGBA8Unorm;
    case Format::RGBA8UnormSrgb:
        return WGPUTextureFormat_RGBA8UnormSrgb;
    case Format::BGRA8Unorm:
        return WGPUTextureFormat_BGRA8Unorm;
    case Format::BGRA8UnormSrgb:
        return WGPUTextureFormat_BGRA8UnormSrgb;
    case Format::R16Float:
        return WGPUTextureFormat_R16Float;
    case Format::RG16Float:
        return WGPUTextureFormat_RG16Float;
    case Format::RGBA16Float:
        return WGPUTextureFormat_RGBA16Float;
    case Format::R32Float:
        return WGPUTextureFormat_R32Float;
    case Format::RG32Float:
        return WGPUTextureFormat_RG32Float;
    case Format::RGBA32Float:
        return WGPUTextureFormat_RGBA32Float;
    case Format::R32Uint:
        return WGPUTextureFormat_R32Uint;
    case Format::Depth24Plus:
        return WGPUTextureFormat_Depth24Plus;
    case Format::Depth32Float:
        return WGPUTextureFormat_Depth32Float;
    case Format::BC7RGBAUnorm:
        return WGPUTextureFormat_BC7RGBAUnorm;
    case Format::BC7RGBAUnormSrgb:
        return WGPUTextureFormat_BC7RGBAUnormSrgb;
    case Format::ASTC4x4Unorm:
        return WGPUTextureFormat_ASTC4x4Unorm;
    case Format::ASTC4x4UnormSrgb:
        return WGPUTextureFormat_ASTC4x4UnormSrgb;
    case Format::ETC2RGBA8Unorm:
        return WGPUTextureFormat_ETC2RGBA8Unorm;
    case Format::ETC2RGBA8UnormSrgb:
        return WGPUTextureFormat_ETC2RGBA8UnormSrgb;
    }
    return WGPUTextureFormat_RGBA8Unorm;
}

[[nodiscard]] inline Format FromWgpuFormat(WGPUTextureFormat fmt) noexcept {
    switch (fmt) {
    case WGPUTextureFormat_RGBA8Unorm:
        return Format::RGBA8Unorm;
    case WGPUTextureFormat_RGBA8UnormSrgb:
        return Format::RGBA8UnormSrgb;
    case WGPUTextureFormat_BGRA8Unorm:
        return Format::BGRA8Unorm;
    case WGPUTextureFormat_BGRA8UnormSrgb:
        return Format::BGRA8UnormSrgb;
    case WGPUTextureFormat_RGBA16Float:
        return Format::RGBA16Float;
    case WGPUTextureFormat_R32Float:
        return Format::R32Float;
    case WGPUTextureFormat_Depth24Plus:
        return Format::Depth24Plus;
    case WGPUTextureFormat_Depth32Float:
        return Format::Depth32Float;
    default:
        return Format::BGRA8Unorm;
    }
}

[[nodiscard]] inline WGPUBufferUsage ToWgpuBufferUsage(BufferUsage usage) noexcept {
    WGPUBufferUsage out{WGPUBufferUsage_None};
    if (HasFlag(usage, BufferUsage::MapRead)) {
        out |= WGPUBufferUsage_MapRead;
        if (HasFlag(usage, BufferUsage::CopyDst)) {
            out |= WGPUBufferUsage_CopyDst;
        }
        return out;
    }
    if (HasFlag(usage, BufferUsage::Vertex)) {
        out |= WGPUBufferUsage_Vertex;
    }
    if (HasFlag(usage, BufferUsage::Index)) {
        out |= WGPUBufferUsage_Index;
    }
    if (HasFlag(usage, BufferUsage::Uniform)) {
        out |= WGPUBufferUsage_Uniform;
    }
    if (HasFlag(usage, BufferUsage::Storage)) {
        out |= WGPUBufferUsage_Storage;
    }
    if (HasFlag(usage, BufferUsage::Indirect)) {
        out |= WGPUBufferUsage_Indirect;
    }
    if (HasFlag(usage, BufferUsage::CopySrc)) {
        out |= WGPUBufferUsage_CopySrc;
    }
    if (HasFlag(usage, BufferUsage::CopyDst) || HasFlag(usage, BufferUsage::CpuRing)) {
        out |= WGPUBufferUsage_CopyDst;
    }
    if (HasFlag(usage, BufferUsage::QueryResolve)) {
        out |= WGPUBufferUsage_QueryResolve;
    }
    return out;
}

[[nodiscard]] inline WGPUTextureUsage ToWgpuTextureUsage(TextureUsage usage) noexcept {
    WGPUTextureUsage out{WGPUTextureUsage_None};
    if (HasFlag(usage, TextureUsage::CopySrc)) {
        out |= WGPUTextureUsage_CopySrc;
    }
    if (HasFlag(usage, TextureUsage::CopyDst)) {
        out |= WGPUTextureUsage_CopyDst;
    }
    if (HasFlag(usage, TextureUsage::TextureBinding)) {
        out |= WGPUTextureUsage_TextureBinding;
    }
    if (HasFlag(usage, TextureUsage::StorageBinding)) {
        out |= WGPUTextureUsage_StorageBinding;
    }
    if (HasFlag(usage, TextureUsage::RenderAttachment)) {
        out |= WGPUTextureUsage_RenderAttachment;
    }
    return out;
}

[[nodiscard]] inline WGPUShaderStage ToWgpuShaderStage(ShaderStage st) noexcept {
    WGPUShaderStage out{WGPUShaderStage_None};
    if (HasFlag(st, ShaderStage::Vertex)) {
        out |= WGPUShaderStage_Vertex;
    }
    if (HasFlag(st, ShaderStage::Fragment)) {
        out |= WGPUShaderStage_Fragment;
    }
    if (HasFlag(st, ShaderStage::Compute)) {
        out |= WGPUShaderStage_Compute;
    }
    return out;
}

[[nodiscard]] inline WGPUTextureDimension ToWgpuTexDim(TextureDimension d) noexcept {
    switch (d) {
    case TextureDimension::Tex1D:
        return WGPUTextureDimension_1D;
    case TextureDimension::Tex2D:
        return WGPUTextureDimension_2D;
    case TextureDimension::Tex3D:
        return WGPUTextureDimension_3D;
    }
    return WGPUTextureDimension_2D;
}

[[nodiscard]] inline WGPUTextureViewDimension ToWgpuViewDim(TextureViewDimension d) noexcept {
    switch (d) {
    case TextureViewDimension::Undefined:
        return WGPUTextureViewDimension_Undefined;
    case TextureViewDimension::View1D:
        return WGPUTextureViewDimension_1D;
    case TextureViewDimension::View2D:
        return WGPUTextureViewDimension_2D;
    case TextureViewDimension::View2DArray:
        return WGPUTextureViewDimension_2DArray;
    case TextureViewDimension::ViewCube:
        return WGPUTextureViewDimension_Cube;
    case TextureViewDimension::ViewCubeArray:
        return WGPUTextureViewDimension_CubeArray;
    case TextureViewDimension::View3D:
        return WGPUTextureViewDimension_3D;
    }
    return WGPUTextureViewDimension_2D;
}

[[nodiscard]] inline WGPUTextureAspect ToWgpuAspect(TextureAspect a) noexcept {
    switch (a) {
    case TextureAspect::All:
        return WGPUTextureAspect_All;
    case TextureAspect::DepthOnly:
        return WGPUTextureAspect_DepthOnly;
    case TextureAspect::StencilOnly:
        return WGPUTextureAspect_StencilOnly;
    }
    return WGPUTextureAspect_All;
}

[[nodiscard]] inline WGPUAddressMode ToWgpuAddress(AddressMode m) noexcept {
    switch (m) {
    case AddressMode::ClampToEdge:
        return WGPUAddressMode_ClampToEdge;
    case AddressMode::Repeat:
        return WGPUAddressMode_Repeat;
    case AddressMode::MirrorRepeat:
        return WGPUAddressMode_MirrorRepeat;
    }
    return WGPUAddressMode_ClampToEdge;
}

[[nodiscard]] inline WGPUFilterMode ToWgpuFilter(FilterMode m) noexcept {
    return (m == FilterMode::Nearest) ? WGPUFilterMode_Nearest : WGPUFilterMode_Linear;
}

[[nodiscard]] inline WGPUMipmapFilterMode ToWgpuMipFilter(FilterMode m) noexcept {
    return (m == FilterMode::Nearest) ? WGPUMipmapFilterMode_Nearest : WGPUMipmapFilterMode_Linear;
}

[[nodiscard]] inline WGPUCompareFunction ToWgpuCompare(CompareOp op) noexcept {
    switch (op) {
    case CompareOp::Undefined:
        return WGPUCompareFunction_Undefined;
    case CompareOp::Never:
        return WGPUCompareFunction_Never;
    case CompareOp::Less:
        return WGPUCompareFunction_Less;
    case CompareOp::Equal:
        return WGPUCompareFunction_Equal;
    case CompareOp::LessEqual:
        return WGPUCompareFunction_LessEqual;
    case CompareOp::Greater:
        return WGPUCompareFunction_Greater;
    case CompareOp::NotEqual:
        return WGPUCompareFunction_NotEqual;
    case CompareOp::GreaterEqual:
        return WGPUCompareFunction_GreaterEqual;
    case CompareOp::Always:
        return WGPUCompareFunction_Always;
    }
    return WGPUCompareFunction_Undefined;
}

[[nodiscard]] inline WGPUVertexFormat ToWgpuVertexFormat(VertexFormat fmt) noexcept {
    switch (fmt) {
    case VertexFormat::Float32:
        return WGPUVertexFormat_Float32;
    case VertexFormat::Float32x2:
        return WGPUVertexFormat_Float32x2;
    case VertexFormat::Float32x3:
        return WGPUVertexFormat_Float32x3;
    case VertexFormat::Float32x4:
        return WGPUVertexFormat_Float32x4;
    case VertexFormat::Uint32:
        return WGPUVertexFormat_Uint32;
    case VertexFormat::Uint32x2:
        return WGPUVertexFormat_Uint32x2;
    case VertexFormat::Uint32x3:
        return WGPUVertexFormat_Uint32x3;
    case VertexFormat::Uint32x4:
        return WGPUVertexFormat_Uint32x4;
    case VertexFormat::Sint32x4:
        return WGPUVertexFormat_Sint32x4;
    case VertexFormat::Unorm8x4:
        return WGPUVertexFormat_Unorm8x4;
    }
    return WGPUVertexFormat_Float32x3;
}

[[nodiscard]] inline WGPUBlendFactor ToWgpuBlendFactor(BlendFactor f) noexcept {
    switch (f) {
    case BlendFactor::Zero:
        return WGPUBlendFactor_Zero;
    case BlendFactor::One:
        return WGPUBlendFactor_One;
    case BlendFactor::Src:
        return WGPUBlendFactor_Src;
    case BlendFactor::OneMinusSrc:
        return WGPUBlendFactor_OneMinusSrc;
    case BlendFactor::SrcAlpha:
        return WGPUBlendFactor_SrcAlpha;
    case BlendFactor::OneMinusSrcAlpha:
        return WGPUBlendFactor_OneMinusSrcAlpha;
    case BlendFactor::Dst:
        return WGPUBlendFactor_Dst;
    case BlendFactor::OneMinusDst:
        return WGPUBlendFactor_OneMinusDst;
    case BlendFactor::DstAlpha:
        return WGPUBlendFactor_DstAlpha;
    case BlendFactor::OneMinusDstAlpha:
        return WGPUBlendFactor_OneMinusDstAlpha;
    }
    return WGPUBlendFactor_One;
}

[[nodiscard]] inline WGPUBlendOperation ToWgpuBlendOp(BlendOp op) noexcept {
    switch (op) {
    case BlendOp::Add:
        return WGPUBlendOperation_Add;
    case BlendOp::Subtract:
        return WGPUBlendOperation_Subtract;
    case BlendOp::ReverseSubtract:
        return WGPUBlendOperation_ReverseSubtract;
    case BlendOp::Min:
        return WGPUBlendOperation_Min;
    case BlendOp::Max:
        return WGPUBlendOperation_Max;
    }
    return WGPUBlendOperation_Add;
}

[[nodiscard]] inline WGPUPrimitiveTopology ToWgpuTopology(Topology t) noexcept {
    switch (t) {
    case Topology::PointList:
        return WGPUPrimitiveTopology_PointList;
    case Topology::LineList:
        return WGPUPrimitiveTopology_LineList;
    case Topology::LineStrip:
        return WGPUPrimitiveTopology_LineStrip;
    case Topology::TriangleList:
        return WGPUPrimitiveTopology_TriangleList;
    case Topology::TriangleStrip:
        return WGPUPrimitiveTopology_TriangleStrip;
    }
    return WGPUPrimitiveTopology_TriangleList;
}

[[nodiscard]] inline WGPUCullMode ToWgpuCullMode(CullMode c) noexcept {
    switch (c) {
    case CullMode::None:
        return WGPUCullMode_None;
    case CullMode::Front:
        return WGPUCullMode_Front;
    case CullMode::Back:
        return WGPUCullMode_Back;
    }
    return WGPUCullMode_None;
}

struct BufferRecord {
    WgpuBuffer buffer{};
    uint64_t size{0};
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

    uint32_t width_{1280};
    uint32_t height_{720};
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

#endif // BGL_PLATFORM_NATIVE
#endif // BGL_RHI_WEBGPU_WEBGPUCOMMON_HPP
