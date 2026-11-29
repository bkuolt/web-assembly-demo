/**
 * @file Types.hpp
 * @brief Backend-agnostic C++23 Render Hardware Interface (RHI) enums, bitmasks, and fundamental value types.
 */
#ifndef BGL_RHI_TYPES_HPP
#define BGL_RHI_TYPES_HPP

#include "core/Types.hpp"
#include <cstdint>
#include <limits>
#include <type_traits>
#include <utility>

namespace bgl::rhi {

using BackendType = core::BackendType;

/** @brief Trait opting an enum class into strongly-typed constexpr bitwise operators. */
template <typename E>
struct EnableBitmaskOperators : std::false_type {};

/** @brief Concept satisfied by enum types opted into `EnableBitmaskOperators`. */
template <typename E>
concept BitmaskEnum = std::is_enum_v<E> && EnableBitmaskOperators<E>::value;

/** @brief Bitwise OR for `BitmaskEnum` flags. */
template <BitmaskEnum E>
[[nodiscard]] constexpr E operator|(E lhs, E rhs) noexcept {
    return static_cast<E>(std::to_underlying(lhs) | std::to_underlying(rhs));
}

/** @brief Bitwise AND for `BitmaskEnum` flags. */
template <BitmaskEnum E>
[[nodiscard]] constexpr E operator&(E lhs, E rhs) noexcept {
    return static_cast<E>(std::to_underlying(lhs) & std::to_underlying(rhs));
}

/** @brief Bitwise XOR for `BitmaskEnum` flags. */
template <BitmaskEnum E>
[[nodiscard]] constexpr E operator^(E lhs, E rhs) noexcept {
    return static_cast<E>(std::to_underlying(lhs) ^ std::to_underlying(rhs));
}

/** @brief Bitwise NOT for `BitmaskEnum` flags. */
template <BitmaskEnum E>
[[nodiscard]] constexpr E operator~(E val) noexcept {
    return static_cast<E>(~std::to_underlying(val));
}

/** @brief Compound bitwise OR assignment for `BitmaskEnum` flags. */
template <BitmaskEnum E>
constexpr E& operator|=(E& lhs, E rhs) noexcept {
    lhs = lhs | rhs;
    return lhs;
}

/** @brief Compound bitwise AND assignment for `BitmaskEnum` flags. */
template <BitmaskEnum E>
constexpr E& operator&=(E& lhs, E rhs) noexcept {
    lhs = lhs & rhs;
    return lhs;
}

/**
 * @brief Checks whether all bits of `bit` are set in `mask`.
 * @param mask Combined bitmask value to test.
 * @param bit Bitmask flag(s) to check.
 * @return `true` if the intersection is non-zero.
 */
template <BitmaskEnum E>
[[nodiscard]] constexpr bool HasFlag(E mask, E bit) noexcept {
    return (std::to_underlying(mask) & std::to_underlying(bit)) != 0;
}

inline constexpr uint64_t kWholeSize{std::numeric_limits<uint64_t>::max()}; ///< Sentinel for full buffer range.
inline constexpr uint32_t kRemainingMipLevels{
    std::numeric_limits<uint32_t>::max()}; ///< Sentinel for all remaining mips.
inline constexpr uint32_t kRemainingArrayLayers{
    std::numeric_limits<uint32_t>::max()}; ///< Sentinel for all remaining layers.
inline constexpr uint32_t kQueryIndexUndefined{
    std::numeric_limits<uint32_t>::max()}; ///< Sentinel for omitted pass timestamp.

/**
 * @enum Format
 * @brief GPU pixel and depth-stencil formats shared across Vulkan and WebGPU backends.
 */
enum class Format : uint8_t {
    Undefined = 0,
    R8Unorm,
    RG8Unorm,
    RGBA8Unorm,
    RGBA8UnormSrgb,
    BGRA8Unorm,
    BGRA8UnormSrgb,
    R16Float,
    RG16Float,
    RGBA16Float,
    R32Float,
    RG32Float,
    RGBA32Float,
    R32Uint,
    Depth24Plus,
    Depth32Float,
    BC7RGBAUnorm,
    BC7RGBAUnormSrgb,
    ASTC4x4Unorm,
    ASTC4x4UnormSrgb,
    ETC2RGBA8Unorm,
    ETC2RGBA8UnormSrgb,
};

/** @brief Returns `true` if `fmt` is a depth or depth-stencil format. */
[[nodiscard]] constexpr bool IsDepthFormat(Format fmt) noexcept {
    return fmt == Format::Depth24Plus || fmt == Format::Depth32Float;
}

/** @brief Returns `true` if `fmt` uses hardware sRGB-to-linear decode / linear-to-sRGB encode. */
[[nodiscard]] constexpr bool IsSrgbFormat(Format fmt) noexcept {
    return fmt == Format::RGBA8UnormSrgb || fmt == Format::BGRA8UnormSrgb || fmt == Format::BC7RGBAUnormSrgb ||
           fmt == Format::ASTC4x4UnormSrgb || fmt == Format::ETC2RGBA8UnormSrgb;
}

/** @brief Returns `true` if `fmt` is a block-compressed GPU format (BC7, ASTC, ETC2). */
[[nodiscard]] constexpr bool IsCompressedFormat(Format fmt) noexcept {
    return fmt == Format::BC7RGBAUnorm || fmt == Format::BC7RGBAUnormSrgb || fmt == Format::ASTC4x4Unorm ||
           fmt == Format::ASTC4x4UnormSrgb || fmt == Format::ETC2RGBA8Unorm || fmt == Format::ETC2RGBA8UnormSrgb;
}

/** @brief Returns the byte size of one texel or 4x4 compressed block for `fmt`. */
[[nodiscard]] constexpr uint32_t FormatBytesPerBlock(Format fmt) noexcept {
    switch (fmt) {
    case Format::R8Unorm:
        return 1u;
    case Format::RG8Unorm:
    case Format::R16Float:
        return 2u;
    case Format::RG16Float:
    case Format::R32Float:
    case Format::R32Uint:
    case Format::RGBA8Unorm:
    case Format::RGBA8UnormSrgb:
    case Format::BGRA8Unorm:
    case Format::BGRA8UnormSrgb:
    case Format::Depth24Plus:
    case Format::Depth32Float:
        return 4u;
    case Format::RGBA16Float:
    case Format::RG32Float:
        return 8u;
    case Format::RGBA32Float:
    case Format::BC7RGBAUnorm:
    case Format::BC7RGBAUnormSrgb:
    case Format::ASTC4x4Unorm:
    case Format::ASTC4x4UnormSrgb:
    case Format::ETC2RGBA8Unorm:
    case Format::ETC2RGBA8UnormSrgb:
        return 16u;
    case Format::Undefined:
    default:
        return 4u;
    }
}

/**
 * @enum BufferUsage
 * @brief Bitmask describing valid GPU and CPU access usages for a buffer.
 */
enum class BufferUsage : uint32_t {
    None = 0,
    Vertex = 1u << 0,
    Index = 1u << 1,
    Uniform = 1u << 2,
    Storage = 1u << 3,
    Indirect = 1u << 4,
    CopySrc = 1u << 5,
    CopyDst = 1u << 6,
    MapRead = 1u << 7,
    CpuRing = 1u << 8,      ///< Frequent sequential CPU->GPU updates (persistently mapped on Vulkan).
    QueryResolve = 1u << 9, ///< Destination buffer for `CommandEncoder::ResolveQuerySet`.
};

template <>
struct EnableBitmaskOperators<BufferUsage> : std::true_type {};

/**
 * @enum TextureUsage
 * @brief Bitmask describing valid GPU access usages for a texture.
 */
enum class TextureUsage : uint32_t {
    None = 0,
    CopySrc = 1u << 0,
    CopyDst = 1u << 1,
    TextureBinding = 1u << 2,
    StorageBinding = 1u << 3,
    RenderAttachment = 1u << 4,
};

template <>
struct EnableBitmaskOperators<TextureUsage> : std::true_type {};

/**
 * @enum ShaderStage
 * @brief Bitmask of pipeline stages where a resource binding is visible.
 */
enum class ShaderStage : uint32_t {
    None = 0,
    Vertex = 1u << 0,
    Fragment = 1u << 1,
    Compute = 1u << 2,
    VertexFragment = Vertex | Fragment,
    All = Vertex | Fragment | Compute,
};

template <>
struct EnableBitmaskOperators<ShaderStage> : std::true_type {};

/**
 * @enum ColorWriteMask
 * @brief Per-channel render target color write mask.
 */
enum class ColorWriteMask : uint8_t {
    None = 0,
    Red = 1u << 0,
    Green = 1u << 1,
    Blue = 1u << 2,
    Alpha = 1u << 3,
    All = Red | Green | Blue | Alpha,
};

template <>
struct EnableBitmaskOperators<ColorWriteMask> : std::true_type {};

/** @brief Texture resource dimensionality (`1D`, `2D`, or `3D`). */
enum class TextureDimension : uint8_t { Tex1D = 0, Tex2D = 1, Tex3D = 2 };

/** @brief Texture view dimensionality used for shader binding and attachments. */
enum class TextureViewDimension : uint8_t {
    Undefined = 0,
    View1D,
    View2D,
    View2DArray,
    ViewCube,
    ViewCubeArray,
    View3D,
};

/** @brief Selects which subresource aspect of a texture a view or transfer targets. */
enum class TextureAspect : uint8_t { All = 0, DepthOnly = 1, StencilOnly = 2 };

/** @brief Sampler coordinate wrapping behavior outside `[0, 1]`. */
enum class AddressMode : uint8_t { ClampToEdge = 0, Repeat = 1, MirrorRepeat = 2 };

/** @brief Texture sampling interpolation filter mode. */
enum class FilterMode : uint8_t { Nearest = 0, Linear = 1 };

/** @brief Depth or comparison sampler predicate function. */
enum class CompareOp : uint8_t {
    Undefined = 0,
    Never,
    Less,
    Equal,
    LessEqual,
    Greater,
    NotEqual,
    GreaterEqual,
    Always,
};

/** @brief Attachment action executed at the start of a render pass. */
enum class LoadOp : uint8_t { Clear = 0, Load = 1 };

/** @brief Attachment action executed at the end of a render pass. */
enum class StoreOp : uint8_t { Store = 0, Discard = 1 };

/** @brief Source or destination color/alpha blend factor. */
enum class BlendFactor : uint8_t {
    Zero = 0,
    One,
    Src,
    OneMinusSrc,
    SrcAlpha,
    OneMinusSrcAlpha,
    Dst,
    OneMinusDst,
    DstAlpha,
    OneMinusDstAlpha,
};

/** @brief Blending arithmetic operation combining source and destination components. */
enum class BlendOp : uint8_t { Add = 0, Subtract, ReverseSubtract, Min, Max };

/** @brief Input assembly primitive topology for draw calls. */
enum class Topology : uint8_t { PointList = 0, LineList, LineStrip, TriangleList, TriangleStrip };

/** @brief Backface/frontface rasterization culling mode. */
enum class CullMode : uint8_t { None = 0, Front = 1, Back = 2 };

/** @brief Polygon winding order defining front-facing triangles. */
enum class FrontFace : uint8_t { CCW = 0, CW = 1 };

/** @brief Index buffer element integer width. */
enum class IndexFormat : uint8_t { Uint16 = 0, Uint32 = 1 };

/** @brief Frequency at which a vertex buffer advances (`Vertex` or `Instance`). */
enum class VertexStepMode : uint8_t { Vertex = 0, Instance = 1 };

/** @brief Vertex attribute component layout format. */
enum class VertexFormat : uint8_t {
    Float32 = 0,
    Float32x2,
    Float32x3,
    Float32x4,
    Uint32,
    Uint32x2,
    Uint32x3,
    Uint32x4,
    Sint32x4,
    Unorm8x4,
};

/** @brief Shader buffer descriptor binding kind. */
enum class BufferBindingType : uint8_t { Undefined = 0, Uniform, Storage, ReadOnlyStorage };

/** @brief Shader sampler descriptor binding capability class. */
enum class SamplerBindingType : uint8_t { Undefined = 0, Filtering, NonFiltering, Comparison };

/** @brief Shader sampled texture numeric return interpretation. */
enum class TextureSampleType : uint8_t { Undefined = 0, Float, UnfilterableFloat, Depth, Sint, Uint };

/** @brief Storage image read/write access mode in compute or fragment shaders. */
enum class StorageTextureAccess : uint8_t { Undefined = 0, WriteOnly, ReadOnly, ReadWrite };

/** @brief GPU hardware query type. */
enum class QueryType : uint8_t { Timestamp = 0 };

/** @brief 3D texel coordinate offset for texture writes and copies. */
struct Origin3D {
    uint32_t x{0}; ///< X texel offset.
    uint32_t y{0}; ///< Y texel offset.
    uint32_t z{0}; ///< Z texel or array slice offset.
};

/** @brief 3D texture dimensions (`width`, `height`, `depthOrArrayLayers`). */
struct Extent3D {
    uint32_t width{1};              ///< Width in texels.
    uint32_t height{1};             ///< Height in texels.
    uint32_t depthOrArrayLayers{1}; ///< 3D depth slices or 2D array layers.
};

/** @brief Linear RGBA clear color specification. */
struct Color {
    double r{0.0}; ///< Red channel clear value.
    double g{0.0}; ///< Green channel clear value.
    double b{0.0}; ///< Blue channel clear value.
    double a{1.0}; ///< Alpha channel clear value.
};

} // namespace bgl::rhi

#endif // BGL_RHI_TYPES_HPP
