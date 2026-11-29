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

/**
 * @brief Trait opting an enum class into strongly-typed constexpr bitwise operators.
 */
template <typename E>
struct EnableBitmaskOperators : std::false_type {};

template <typename E>
concept BitmaskEnum = std::is_enum_v<E> && EnableBitmaskOperators<E>::value;

template <BitmaskEnum E>
[[nodiscard]] constexpr E operator|(E lhs, E rhs) noexcept {
    return static_cast<E>(std::to_underlying(lhs) | std::to_underlying(rhs));
}

template <BitmaskEnum E>
[[nodiscard]] constexpr E operator&(E lhs, E rhs) noexcept {
    return static_cast<E>(std::to_underlying(lhs) & std::to_underlying(rhs));
}

template <BitmaskEnum E>
[[nodiscard]] constexpr E operator^(E lhs, E rhs) noexcept {
    return static_cast<E>(std::to_underlying(lhs) ^ std::to_underlying(rhs));
}

template <BitmaskEnum E>
[[nodiscard]] constexpr E operator~(E val) noexcept {
    return static_cast<E>(~std::to_underlying(val));
}

template <BitmaskEnum E>
constexpr E& operator|=(E& lhs, E rhs) noexcept {
    lhs = lhs | rhs;
    return lhs;
}

template <BitmaskEnum E>
constexpr E& operator&=(E& lhs, E rhs) noexcept {
    lhs = lhs & rhs;
    return lhs;
}

template <BitmaskEnum E>
[[nodiscard]] constexpr bool HasFlag(E mask, E bit) noexcept {
    return (std::to_underlying(mask) & std::to_underlying(bit)) != 0;
}

inline constexpr uint64_t kWholeSize{std::numeric_limits<uint64_t>::max()};
inline constexpr uint32_t kRemainingMipLevels{std::numeric_limits<uint32_t>::max()};
inline constexpr uint32_t kRemainingArrayLayers{std::numeric_limits<uint32_t>::max()};
inline constexpr uint32_t kQueryIndexUndefined{std::numeric_limits<uint32_t>::max()};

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

[[nodiscard]] constexpr bool IsDepthFormat(Format fmt) noexcept {
    return fmt == Format::Depth24Plus || fmt == Format::Depth32Float;
}

[[nodiscard]] constexpr bool IsSrgbFormat(Format fmt) noexcept {
    return fmt == Format::RGBA8UnormSrgb || fmt == Format::BGRA8UnormSrgb || fmt == Format::BC7RGBAUnormSrgb ||
           fmt == Format::ASTC4x4UnormSrgb || fmt == Format::ETC2RGBA8UnormSrgb;
}

[[nodiscard]] constexpr bool IsCompressedFormat(Format fmt) noexcept {
    return fmt == Format::BC7RGBAUnorm || fmt == Format::BC7RGBAUnormSrgb || fmt == Format::ASTC4x4Unorm ||
           fmt == Format::ASTC4x4UnormSrgb || fmt == Format::ETC2RGBA8Unorm || fmt == Format::ETC2RGBA8UnormSrgb;
}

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

enum class TextureDimension : uint8_t { Tex1D = 0, Tex2D = 1, Tex3D = 2 };

enum class TextureViewDimension : uint8_t {
    Undefined = 0,
    View1D,
    View2D,
    View2DArray,
    ViewCube,
    ViewCubeArray,
    View3D,
};

enum class TextureAspect : uint8_t { All = 0, DepthOnly = 1, StencilOnly = 2 };

enum class AddressMode : uint8_t { ClampToEdge = 0, Repeat = 1, MirrorRepeat = 2 };

enum class FilterMode : uint8_t { Nearest = 0, Linear = 1 };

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

enum class LoadOp : uint8_t { Clear = 0, Load = 1 };

enum class StoreOp : uint8_t { Store = 0, Discard = 1 };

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

enum class BlendOp : uint8_t { Add = 0, Subtract, ReverseSubtract, Min, Max };

enum class Topology : uint8_t { PointList = 0, LineList, LineStrip, TriangleList, TriangleStrip };

enum class CullMode : uint8_t { None = 0, Front = 1, Back = 2 };

enum class FrontFace : uint8_t { CCW = 0, CW = 1 };

enum class IndexFormat : uint8_t { Uint16 = 0, Uint32 = 1 };

enum class VertexStepMode : uint8_t { Vertex = 0, Instance = 1 };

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

enum class BufferBindingType : uint8_t { Undefined = 0, Uniform, Storage, ReadOnlyStorage };

enum class SamplerBindingType : uint8_t { Undefined = 0, Filtering, NonFiltering, Comparison };

enum class TextureSampleType : uint8_t { Undefined = 0, Float, UnfilterableFloat, Depth, Sint, Uint };

enum class StorageTextureAccess : uint8_t { Undefined = 0, WriteOnly, ReadOnly, ReadWrite };

enum class QueryType : uint8_t { Timestamp = 0 };

struct Origin3D {
    uint32_t x{0};
    uint32_t y{0};
    uint32_t z{0};
};

struct Extent3D {
    uint32_t width{1};
    uint32_t height{1};
    uint32_t depthOrArrayLayers{1};
};

struct Color {
    double r{0.0};
    double g{0.0};
    double b{0.0};
    double a{1.0};
};

} // namespace bgl::rhi

#endif // BGL_RHI_TYPES_HPP
