/**
 * @file VulkanTypes.cpp
 * @brief Conversion helpers mapping backend-agnostic `bgl::rhi` enums and usage flags
 *        to native Vulkan 1.3 types.
 */
#include "rhi/vulkan/VulkanCommon.hpp"

#if defined(BGL_PLATFORM_NATIVE)

namespace bgl::rhi::vk_backend {

vk::Format ToVkFormat(Format fmt) noexcept {
    switch (fmt) {
    case Format::R8Unorm:
        return vk::Format::eR8Unorm;
    case Format::RG8Unorm:
        return vk::Format::eR8G8Unorm;
    case Format::RGBA8Unorm:
        return vk::Format::eR8G8B8A8Unorm;
    case Format::RGBA8UnormSrgb:
        return vk::Format::eR8G8B8A8Srgb;
    case Format::BGRA8Unorm:
        return vk::Format::eB8G8R8A8Unorm;
    case Format::BGRA8UnormSrgb:
        return vk::Format::eB8G8R8A8Srgb;
    case Format::R16Float:
        return vk::Format::eR16Sfloat;
    case Format::RG16Float:
        return vk::Format::eR16G16Sfloat;
    case Format::RGBA16Float:
        return vk::Format::eR16G16B16A16Sfloat;
    case Format::R32Float:
        return vk::Format::eR32Sfloat;
    case Format::R32Uint:
        return vk::Format::eR32Uint;
    case Format::RG32Float:
        return vk::Format::eR32G32Sfloat;
    case Format::RGBA32Float:
        return vk::Format::eR32G32B32A32Sfloat;
    case Format::Depth24Plus:
    case Format::Depth32Float:
        return vk::Format::eD32Sfloat;
    case Format::BC7RGBAUnorm:
        return vk::Format::eBc7UnormBlock;
    case Format::BC7RGBAUnormSrgb:
        return vk::Format::eBc7SrgbBlock;
    case Format::ASTC4x4Unorm:
        return vk::Format::eAstc4x4UnormBlock;
    case Format::ASTC4x4UnormSrgb:
        return vk::Format::eAstc4x4SrgbBlock;
    case Format::ETC2RGBA8Unorm:
        return vk::Format::eEtc2R8G8B8A8UnormBlock;
    case Format::ETC2RGBA8UnormSrgb:
        return vk::Format::eEtc2R8G8B8A8SrgbBlock;
    case Format::Undefined:
    default:
        return vk::Format::eUndefined;
    }
}

vk::ImageAspectFlags ToVkAspectMask(Format fmt, TextureAspect aspect) noexcept {
    if (aspect == TextureAspect::DepthOnly || IsDepthFormat(fmt)) {
        return vk::ImageAspectFlagBits::eDepth;
    }
    return vk::ImageAspectFlagBits::eColor;
}

vk::ImageViewType ToVkImageViewType(TextureViewDimension dim, TextureDimension texDim, uint32_t layerCount) noexcept {
    switch (dim) {
    case TextureViewDimension::View1D:
        return vk::ImageViewType::e1D;
    case TextureViewDimension::View2D:
        return vk::ImageViewType::e2D;
    case TextureViewDimension::View2DArray:
        return vk::ImageViewType::e2DArray;
    case TextureViewDimension::ViewCube:
        return vk::ImageViewType::eCube;
    case TextureViewDimension::ViewCubeArray:
        return vk::ImageViewType::eCubeArray;
    case TextureViewDimension::View3D:
        return vk::ImageViewType::e3D;
    case TextureViewDimension::Undefined:
    default:
        if (texDim == TextureDimension::Tex3D) {
            return vk::ImageViewType::e3D;
        }
        return (layerCount > 1u) ? vk::ImageViewType::e2DArray : vk::ImageViewType::e2D;
    }
}

vk::BufferUsageFlags ToVkBufferUsage(BufferUsage usage, bool hasInitialData) noexcept {
    vk::BufferUsageFlags vkUsage{};
    if (HasFlag(usage, BufferUsage::Vertex)) {
        vkUsage |= vk::BufferUsageFlagBits::eVertexBuffer;
    }
    if (HasFlag(usage, BufferUsage::Index)) {
        vkUsage |= vk::BufferUsageFlagBits::eIndexBuffer;
    }
    if (HasFlag(usage, BufferUsage::Uniform)) {
        vkUsage |= vk::BufferUsageFlagBits::eUniformBuffer;
    }
    if (HasFlag(usage, BufferUsage::Storage)) {
        vkUsage |= vk::BufferUsageFlagBits::eStorageBuffer;
    }
    if (HasFlag(usage, BufferUsage::Indirect)) {
        vkUsage |= vk::BufferUsageFlagBits::eIndirectBuffer;
    }
    if (HasFlag(usage, BufferUsage::CopySrc)) {
        vkUsage |= vk::BufferUsageFlagBits::eTransferSrc;
    }
    if (HasFlag(usage, BufferUsage::CopyDst) || HasFlag(usage, BufferUsage::QueryResolve) || hasInitialData) {
        vkUsage |= vk::BufferUsageFlagBits::eTransferDst;
    }
    if (vkUsage == vk::BufferUsageFlags{}) {
        vkUsage = vk::BufferUsageFlagBits::eTransferSrc | vk::BufferUsageFlagBits::eTransferDst;
    }
    return vkUsage;
}

vk::ImageUsageFlags ToVkImageUsage(TextureUsage usage, Format format) noexcept {
    vk::ImageUsageFlags vkUsage{};
    if (HasFlag(usage, TextureUsage::CopySrc)) {
        vkUsage |= vk::ImageUsageFlagBits::eTransferSrc;
    }
    if (HasFlag(usage, TextureUsage::CopyDst)) {
        vkUsage |= vk::ImageUsageFlagBits::eTransferDst;
    }
    if (HasFlag(usage, TextureUsage::TextureBinding)) {
        vkUsage |= vk::ImageUsageFlagBits::eSampled;
    }
    if (HasFlag(usage, TextureUsage::StorageBinding)) {
        vkUsage |= vk::ImageUsageFlagBits::eStorage;
    }
    if (HasFlag(usage, TextureUsage::RenderAttachment)) {
        vkUsage |= IsDepthFormat(format) ? vk::ImageUsageFlagBits::eDepthStencilAttachment
                                         : vk::ImageUsageFlagBits::eColorAttachment;
    }
    return vkUsage;
}

vk::ShaderStageFlags ToVkShaderStages(ShaderStage stage) noexcept {
    vk::ShaderStageFlags out{};
    if (HasFlag(stage, ShaderStage::Vertex)) {
        out |= vk::ShaderStageFlagBits::eVertex;
    }
    if (HasFlag(stage, ShaderStage::Fragment)) {
        out |= vk::ShaderStageFlagBits::eFragment;
    }
    if (HasFlag(stage, ShaderStage::Compute)) {
        out |= vk::ShaderStageFlagBits::eCompute;
    }
    return out;
}

vk::Filter ToVkFilter(FilterMode mode) noexcept {
    return (mode == FilterMode::Nearest) ? vk::Filter::eNearest : vk::Filter::eLinear;
}

vk::SamplerMipmapMode ToVkMipmapMode(FilterMode mode) noexcept {
    return (mode == FilterMode::Nearest) ? vk::SamplerMipmapMode::eNearest : vk::SamplerMipmapMode::eLinear;
}

vk::SamplerAddressMode ToVkAddressMode(AddressMode mode) noexcept {
    switch (mode) {
    case AddressMode::Repeat:
        return vk::SamplerAddressMode::eRepeat;
    case AddressMode::MirrorRepeat:
        return vk::SamplerAddressMode::eMirroredRepeat;
    case AddressMode::ClampToEdge:
    default:
        return vk::SamplerAddressMode::eClampToEdge;
    }
}

vk::CompareOp ToVkCompareOp(CompareOp op) noexcept {
    switch (op) {
    case CompareOp::Never:
        return vk::CompareOp::eNever;
    case CompareOp::Less:
        return vk::CompareOp::eLess;
    case CompareOp::Equal:
        return vk::CompareOp::eEqual;
    case CompareOp::LessEqual:
        return vk::CompareOp::eLessOrEqual;
    case CompareOp::Greater:
        return vk::CompareOp::eGreater;
    case CompareOp::NotEqual:
        return vk::CompareOp::eNotEqual;
    case CompareOp::GreaterEqual:
        return vk::CompareOp::eGreaterOrEqual;
    case CompareOp::Always:
    default:
        return vk::CompareOp::eAlways;
    }
}

vk::BlendFactor ToVkBlendFactor(BlendFactor f) noexcept {
    switch (f) {
    case BlendFactor::Zero:
        return vk::BlendFactor::eZero;
    case BlendFactor::One:
        return vk::BlendFactor::eOne;
    case BlendFactor::Src:
        return vk::BlendFactor::eSrcColor;
    case BlendFactor::OneMinusSrc:
        return vk::BlendFactor::eOneMinusSrcColor;
    case BlendFactor::SrcAlpha:
        return vk::BlendFactor::eSrcAlpha;
    case BlendFactor::OneMinusSrcAlpha:
        return vk::BlendFactor::eOneMinusSrcAlpha;
    case BlendFactor::Dst:
        return vk::BlendFactor::eDstColor;
    case BlendFactor::OneMinusDst:
        return vk::BlendFactor::eOneMinusDstColor;
    case BlendFactor::DstAlpha:
        return vk::BlendFactor::eDstAlpha;
    case BlendFactor::OneMinusDstAlpha:
        return vk::BlendFactor::eOneMinusDstAlpha;
    default:
        return vk::BlendFactor::eOne;
    }
}

vk::BlendOp ToVkBlendOp(BlendOp op) noexcept {
    switch (op) {
    case BlendOp::Subtract:
        return vk::BlendOp::eSubtract;
    case BlendOp::ReverseSubtract:
        return vk::BlendOp::eReverseSubtract;
    case BlendOp::Min:
        return vk::BlendOp::eMin;
    case BlendOp::Max:
        return vk::BlendOp::eMax;
    case BlendOp::Add:
    default:
        return vk::BlendOp::eAdd;
    }
}

vk::PrimitiveTopology ToVkTopology(Topology t) noexcept {
    switch (t) {
    case Topology::LineList:
        return vk::PrimitiveTopology::eLineList;
    case Topology::LineStrip:
        return vk::PrimitiveTopology::eLineStrip;
    case Topology::PointList:
        return vk::PrimitiveTopology::ePointList;
    case Topology::TriangleStrip:
        return vk::PrimitiveTopology::eTriangleStrip;
    case Topology::TriangleList:
    default:
        return vk::PrimitiveTopology::eTriangleList;
    }
}

vk::CullModeFlags ToVkCullMode(CullMode c) noexcept {
    switch (c) {
    case CullMode::Front:
        return vk::CullModeFlagBits::eFront;
    case CullMode::Back:
        return vk::CullModeFlagBits::eBack;
    case CullMode::None:
    default:
        return vk::CullModeFlagBits::eNone;
    }
}

vk::FrontFace ToVkFrontFace(FrontFace ff) noexcept {
    return (ff == FrontFace::CW) ? vk::FrontFace::eClockwise : vk::FrontFace::eCounterClockwise;
}

vk::Format ToVkVertexFormat(VertexFormat vf) noexcept {
    switch (vf) {
    case VertexFormat::Float32:
        return vk::Format::eR32Sfloat;
    case VertexFormat::Float32x2:
        return vk::Format::eR32G32Sfloat;
    case VertexFormat::Float32x3:
        return vk::Format::eR32G32B32Sfloat;
    case VertexFormat::Float32x4:
        return vk::Format::eR32G32B32A32Sfloat;
    case VertexFormat::Uint32:
        return vk::Format::eR32Uint;
    case VertexFormat::Uint32x2:
        return vk::Format::eR32G32Uint;
    case VertexFormat::Uint32x3:
        return vk::Format::eR32G32B32Uint;
    case VertexFormat::Uint32x4:
        return vk::Format::eR32G32B32A32Uint;
    case VertexFormat::Sint32x4:
        return vk::Format::eR32G32B32A32Sint;
    case VertexFormat::Unorm8x4:
        return vk::Format::eR8G8B8A8Unorm;
    default:
        return vk::Format::eR32G32B32A32Sfloat;
    }
}

vk::SampleCountFlagBits ToVkSampleCount(uint32_t samples) noexcept {
    switch (samples) {
    case 8:
        return vk::SampleCountFlagBits::e8;
    case 4:
        return vk::SampleCountFlagBits::e4;
    case 2:
        return vk::SampleCountFlagBits::e2;
    case 1:
    default:
        return vk::SampleCountFlagBits::e1;
    }
}

vk::ImageLayout ResolveDescriptorImageLayout(bool isStorage, Format fmt) noexcept {
    if (isStorage) {
        return vk::ImageLayout::eGeneral;
    }
    return IsDepthFormat(fmt) ? vk::ImageLayout::eDepthStencilReadOnlyOptimal : vk::ImageLayout::eShaderReadOnlyOptimal;
}

} // namespace bgl::rhi::vk_backend

#endif // BGL_PLATFORM_NATIVE
