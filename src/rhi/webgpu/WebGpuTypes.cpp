/**
 * @file WebGpuTypes.cpp
 * @brief Conversion helpers mapping backend-agnostic `bgl::rhi` enums and strings
 *        to native WebGPU (`wgpu-native`) descriptors and flags.
 */
#include "rhi/webgpu/WebGpuCommon.hpp"

#if defined(BGL_PLATFORM_NATIVE) || defined(BGL_PLATFORM_WASM)

namespace bgl::rhi::wgpu_backend {

std::string_view FromWgpuStr(WGPUStringView sv, std::string_view fallback) noexcept {
    if (!sv.data) {
        return fallback;
    }
    if (sv.length == WGPU_STRLEN) {
        return (sv.data[0] == '\0') ? fallback : std::string_view{sv.data};
    }
    return (sv.length == 0u) ? fallback : std::string_view{sv.data, sv.length};
}

WGPUTextureFormat ToWgpuFormat(Format fmt) noexcept {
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

Format FromWgpuFormat(WGPUTextureFormat fmt) noexcept {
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

WGPUBufferUsage ToWgpuBufferUsage(BufferUsage usage) noexcept {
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

WGPUTextureUsage ToWgpuTextureUsage(TextureUsage usage) noexcept {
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

WGPUShaderStage ToWgpuShaderStage(ShaderStage st) noexcept {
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

WGPUTextureDimension ToWgpuTexDim(TextureDimension d) noexcept {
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

WGPUTextureViewDimension ToWgpuViewDim(TextureViewDimension d) noexcept {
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

WGPUTextureAspect ToWgpuAspect(TextureAspect a) noexcept {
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

WGPUAddressMode ToWgpuAddress(AddressMode m) noexcept {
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

WGPUFilterMode ToWgpuFilter(FilterMode m) noexcept {
    return (m == FilterMode::Nearest) ? WGPUFilterMode_Nearest : WGPUFilterMode_Linear;
}

WGPUMipmapFilterMode ToWgpuMipFilter(FilterMode m) noexcept {
    return (m == FilterMode::Nearest) ? WGPUMipmapFilterMode_Nearest : WGPUMipmapFilterMode_Linear;
}

WGPUCompareFunction ToWgpuCompare(CompareOp op) noexcept {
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

WGPUVertexFormat ToWgpuVertexFormat(VertexFormat fmt) noexcept {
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

WGPUBlendFactor ToWgpuBlendFactor(BlendFactor f) noexcept {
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

WGPUBlendOperation ToWgpuBlendOp(BlendOp op) noexcept {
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

WGPUPrimitiveTopology ToWgpuTopology(Topology t) noexcept {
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

WGPUCullMode ToWgpuCullMode(CullMode c) noexcept {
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

} // namespace bgl::rhi::wgpu_backend

#endif // BGL_PLATFORM_NATIVE || BGL_PLATFORM_WASM
