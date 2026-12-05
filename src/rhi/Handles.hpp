/**
 * @file Handles.hpp
 * @brief Generational 64-bit GPU resource handles, C++23 concepts, and lifetime-safe move-only RAII wrappers.
 */
#ifndef BGL_RHI_HANDLES_HPP
#define BGL_RHI_HANDLES_HPP

#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <type_traits>
#include <utility>

namespace bgl::rhi {

/**
 * @struct Handle
 * @brief Lightweight, trivially-copyable 64-bit generational resource identifier.
 * @tparam Tag Phantom tag type distinguishing resource kinds at compile time.
 */
template <typename Tag>
struct Handle {
    using TagType = Tag;

    uint32_t index{0};
    uint32_t generation{0};

    constexpr Handle() noexcept = default;
    constexpr Handle(std::nullptr_t) noexcept {}
    constexpr Handle(uint32_t idx, uint32_t gen) noexcept : index{idx}, generation{gen} {}

    [[nodiscard]] static constexpr Handle FromParts(uint32_t idx, uint32_t gen) noexcept { return Handle{idx, gen}; }

    [[nodiscard]] static constexpr Handle Unpack(uint64_t packed) noexcept {
        return Handle{static_cast<uint32_t>(packed & 0xFFFFFFFFULL), static_cast<uint32_t>(packed >> 32u)};
    }

    constexpr Handle& operator=(std::nullptr_t) noexcept {
        index = 0;
        generation = 0;
        return *this;
    }

    [[nodiscard]] constexpr bool IsValid() const noexcept { return generation != 0; }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return IsValid(); }
    [[nodiscard]] constexpr uint64_t Pack() const noexcept {
        return (static_cast<uint64_t>(generation) << 32u) | static_cast<uint64_t>(index);
    }

    [[nodiscard]] constexpr bool operator==(const Handle&) const noexcept = default;
    [[nodiscard]] constexpr auto operator<=>(const Handle&) const noexcept = default;
    [[nodiscard]] constexpr bool operator==(std::nullptr_t) const noexcept { return !IsValid(); }
};

/**
 * @concept ResourceHandle
 * @brief Constrains types to instantiations of `bgl::rhi::Handle<Tag>`.
 */
template <typename H>
concept ResourceHandle = requires(const H h) {
    typename H::TagType;
    requires std::same_as<H, Handle<typename H::TagType>>;
    requires std::is_trivially_copyable_v<H>;
    requires(sizeof(H) == sizeof(uint64_t));
    { h.IsValid() } noexcept -> std::same_as<bool>;
    { h.Pack() } noexcept -> std::same_as<uint64_t>;
};

using BufferHandle = Handle<struct BufferTag>;
using TextureHandle = Handle<struct TextureTag>;
using TextureViewHandle = Handle<struct TextureViewTag>;
using SamplerHandle = Handle<struct SamplerTag>;
using ShaderHandle = Handle<struct ShaderTag>;
using BindGroupLayoutHandle = Handle<struct BindGroupLayoutTag>;
using PipelineLayoutHandle = Handle<struct PipelineLayoutTag>;
using BindGroupHandle = Handle<struct BindGroupTag>;
using RenderPipelineHandle = Handle<struct RenderPipelineTag>;
using ComputePipelineHandle = Handle<struct ComputePipelineTag>;
using QuerySetHandle = Handle<struct QuerySetTag>;

static_assert(ResourceHandle<BufferHandle>);
static_assert(ResourceHandle<TextureHandle>);
static_assert(ResourceHandle<RenderPipelineHandle>);

/**
 * @class IDeviceDeleter
 * @brief Internal destruction sink implemented by RHI backends and referenced weakly by `Unique<H>`.
 */
class IDeviceDeleter {
public:
    virtual ~IDeviceDeleter() = default;
    virtual void DestroyBuffer(BufferHandle handle) noexcept = 0;
    virtual void DestroyTexture(TextureHandle handle) noexcept = 0;
    virtual void DestroyTextureView(TextureViewHandle handle) noexcept = 0;
    virtual void DestroySampler(SamplerHandle handle) noexcept = 0;
    virtual void DestroyShader(ShaderHandle handle) noexcept = 0;
    virtual void DestroyBindGroupLayout(BindGroupLayoutHandle handle) noexcept = 0;
    virtual void DestroyPipelineLayout(PipelineLayoutHandle handle) noexcept = 0;
    virtual void DestroyBindGroup(BindGroupHandle handle) noexcept = 0;
    virtual void DestroyRenderPipeline(RenderPipelineHandle handle) noexcept = 0;
    virtual void DestroyComputePipeline(ComputePipelineHandle handle) noexcept = 0;
    virtual void DestroyQuerySet(QuerySetHandle handle) noexcept = 0;
};

namespace detail {

template <ResourceHandle H>
constexpr void DispatchDestroy(IDeviceDeleter& deleter, H handle) noexcept {
    if constexpr (std::same_as<H, BufferHandle>) {
        deleter.DestroyBuffer(handle);
    } else if constexpr (std::same_as<H, TextureHandle>) {
        deleter.DestroyTexture(handle);
    } else if constexpr (std::same_as<H, TextureViewHandle>) {
        deleter.DestroyTextureView(handle);
    } else if constexpr (std::same_as<H, SamplerHandle>) {
        deleter.DestroySampler(handle);
    } else if constexpr (std::same_as<H, ShaderHandle>) {
        deleter.DestroyShader(handle);
    } else if constexpr (std::same_as<H, BindGroupLayoutHandle>) {
        deleter.DestroyBindGroupLayout(handle);
    } else if constexpr (std::same_as<H, PipelineLayoutHandle>) {
        deleter.DestroyPipelineLayout(handle);
    } else if constexpr (std::same_as<H, BindGroupHandle>) {
        deleter.DestroyBindGroup(handle);
    } else if constexpr (std::same_as<H, RenderPipelineHandle>) {
        deleter.DestroyRenderPipeline(handle);
    } else if constexpr (std::same_as<H, ComputePipelineHandle>) {
        deleter.DestroyComputePipeline(handle);
    } else if constexpr (std::same_as<H, QuerySetHandle>) {
        deleter.DestroyQuerySet(handle);
    } else {
        static_assert(sizeof(H) == 0, "Unsupported RHI ResourceHandle type in DispatchDestroy");
    }
}

} // namespace detail

/**
 * @class Unique
 * @brief Move-only RAII owner for an RHI `Handle<Tag>`.
 *        Holds a weak reference to the originating backend so out-of-order teardown never dereferences a dead device.
 */
template <ResourceHandle H>
class Unique {
public:
    using HandleType = H;

    Unique() noexcept = default;
    Unique(std::nullptr_t) noexcept {}
    Unique(std::weak_ptr<IDeviceDeleter> deleter, H handle) noexcept : deleter_{std::move(deleter)}, handle_{handle} {}

    ~Unique() noexcept { Reset(); }

    Unique(const Unique&) = delete;
    Unique& operator=(const Unique&) = delete;

    Unique(Unique&& other) noexcept : deleter_{std::move(other.deleter_)}, handle_{std::exchange(other.handle_, H{})} {}

    Unique& operator=(Unique&& other) noexcept {
        if (this != &other) {
            Reset();
            deleter_ = std::move(other.deleter_);
            handle_ = std::exchange(other.handle_, H{});
        }
        return *this;
    }

    Unique& operator=(std::nullptr_t) noexcept {
        Reset();
        return *this;
    }

    void Reset() noexcept {
        if (handle_.IsValid()) {
            if (auto locked{deleter_.lock()}) {
                detail::DispatchDestroy(*locked, handle_);
            }
            handle_ = H{};
        }
        deleter_.reset();
    }

    [[nodiscard]] H Release() noexcept {
        deleter_.reset();
        return std::exchange(handle_, H{});
    }

    void Swap(Unique& other) noexcept {
        std::swap(deleter_, other.deleter_);
        std::swap(handle_, other.handle_);
    }

    friend void swap(Unique& lhs, Unique& rhs) noexcept { lhs.Swap(rhs); }

    [[nodiscard]] constexpr H Get() const noexcept { return handle_; }
    [[nodiscard]] constexpr operator H() const noexcept { return handle_; }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return handle_.IsValid(); }
    [[nodiscard]] constexpr bool operator==(std::nullptr_t) const noexcept { return !handle_.IsValid(); }
    [[nodiscard]] constexpr bool operator==(H other) const noexcept { return handle_ == other; }

private:
    std::weak_ptr<IDeviceDeleter> deleter_{};
    H handle_{};
};

using UniqueBuffer = Unique<BufferHandle>;
using UniqueTexture = Unique<TextureHandle>;
using UniqueTextureView = Unique<TextureViewHandle>;
using UniqueSampler = Unique<SamplerHandle>;
using UniqueShader = Unique<ShaderHandle>;
using UniqueBindGroupLayout = Unique<BindGroupLayoutHandle>;
using UniquePipelineLayout = Unique<PipelineLayoutHandle>;
using UniqueBindGroup = Unique<BindGroupHandle>;
using UniqueRenderPipeline = Unique<RenderPipelineHandle>;
using UniqueComputePipeline = Unique<ComputePipelineHandle>;
using UniqueQuerySet = Unique<QuerySetHandle>;

} // namespace bgl::rhi

template <typename Tag>
struct std::hash<bgl::rhi::Handle<Tag>> {
    [[nodiscard]] constexpr size_t operator()(bgl::rhi::Handle<Tag> h) const noexcept {
        return std::hash<uint64_t>{}(h.Pack());
    }
};

#endif // BGL_RHI_HANDLES_HPP
