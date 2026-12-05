/**
 * @file Handle.hpp
 * @brief Backend-agnostic RAII handle aliases forwarding `bgl::rhi::Unique<H>` into `bgl::gpu`,
 *        plus a zero-overhead C++23 RAII pointer/handle wrapper template.
 */
#ifndef BGL_GPU_HANDLE_HPP
#define BGL_GPU_HANDLE_HPP

#include "rhi/Handles.hpp"
#include <concepts>
#include <cstddef>
#include <utility>

namespace bgl::gpu {

/**
 * @class Handle
 * @brief Move-only RAII wrapper parameterized by a custom release function `Deleter`.
 */
template <typename T, auto Deleter>
    requires std::invocable<decltype(Deleter), T>
class Handle {
public:
    constexpr Handle() noexcept = default;
    constexpr Handle(std::nullptr_t) noexcept {}
    constexpr explicit Handle(T value) noexcept : value_{value} {}

    ~Handle() noexcept { Reset(); }

    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;

    constexpr Handle(Handle&& other) noexcept : value_{std::exchange(other.value_, T{})} {}

    constexpr Handle& operator=(Handle&& other) noexcept {
        if (this != &other) {
            Reset();
            value_ = std::exchange(other.value_, T{});
        }
        return *this;
    }

    constexpr Handle& operator=(std::nullptr_t) noexcept {
        Reset();
        return *this;
    }

    void Reset(T next = T{}) noexcept {
        if (value_) {
            Deleter(value_);
        }
        value_ = next;
    }

    [[nodiscard]] constexpr T Release() noexcept { return std::exchange(value_, T{}); }
    [[nodiscard]] constexpr T Get() const noexcept { return value_; }
    [[nodiscard]] constexpr operator T() const noexcept { return value_; }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return static_cast<bool>(value_); }
    [[nodiscard]] constexpr bool operator==(std::nullptr_t) const noexcept { return !static_cast<bool>(value_); }
    [[nodiscard]] constexpr bool operator==(const Handle&) const noexcept = default;

private:
    T value_{};
};

/// @name Explicit owning RAII handle aliases (preferred over legacy `BufferHandle` etc. to avoid confusion with
/// `rhi::*Handle`).
/// @{
using OwnedBuffer = rhi::UniqueBuffer;
using OwnedTexture = rhi::UniqueTexture;
using OwnedTextureView = rhi::UniqueTextureView;
using OwnedSampler = rhi::UniqueSampler;
using OwnedBindGroup = rhi::UniqueBindGroup;
using OwnedBindGroupLayout = rhi::UniqueBindGroupLayout;
using OwnedPipelineLayout = rhi::UniquePipelineLayout;
using OwnedRenderPipeline = rhi::UniqueRenderPipeline;
using OwnedComputePipeline = rhi::UniqueComputePipeline;
using OwnedShader = rhi::UniqueShader;
using OwnedQuerySet = rhi::UniqueQuerySet;
/// @}

using BufferHandle = OwnedBuffer;
using TextureHandle = OwnedTexture;
using TextureViewHandle = OwnedTextureView;
using SamplerHandle = OwnedSampler;
using BindGroupHandle = OwnedBindGroup;
using BindGroupLayoutHandle = OwnedBindGroupLayout;
using PipelineLayoutHandle = OwnedPipelineLayout;
using RenderPipelineHandle = OwnedRenderPipeline;
using ComputePipelineHandle = OwnedComputePipeline;
using ShaderModuleHandle = OwnedShader;
using QuerySetHandle = OwnedQuerySet;

} // namespace bgl::gpu

#endif // BGL_GPU_HANDLE_HPP
