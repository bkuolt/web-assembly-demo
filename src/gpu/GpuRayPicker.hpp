/**
 * @file GpuRayPicker.hpp
 * @brief Compute-shader-driven parallel Ray-Bounding & Geometry Picking via `bgl::rhi`.
 */
#ifndef BGL_GPU_GPURAYPICKER_HPP
#define BGL_GPU_GPURAYPICKER_HPP

#include "core/Types.hpp"
#include "gpu/Handle.hpp"
#include "rhi/CommandList.hpp"
#include "rhi/Device.hpp"
#include "scene/Scene.hpp"
#include <glm/glm.hpp>
#include <optional>

namespace bgl::gpu {

struct alignas(16) GpuRayPickUniforms {
    glm::vec4 rayOrigin{0.0f};    // xyz = origin, w = maxDistance
    glm::vec4 rayDirection{0.0f}; // xyz = direction, w = unused
    uint32_t primitiveCount{0};
    uint32_t pad0{0};
    uint32_t pad1{0};
    uint32_t pad2{0};
};

static_assert(sizeof(GpuRayPickUniforms) == 48, "GpuRayPickUniforms must be 48 bytes");

struct alignas(16) GpuRayPickResult {
    uint32_t hitNodeIndex{0xFFFFFFFF};
    uint32_t hitPrimitiveIndex{0xFFFFFFFF};
    uint32_t hitDistanceBits{0x7F7FFFFF}; // float stored as bits for atomic min
    uint32_t hitFound{0};
};

static_assert(sizeof(GpuRayPickResult) == 16, "GpuRayPickResult must be 16 bytes");

/**
 * @class GpuRayPicker
 * @brief Evaluates ray-bounding intersections across all scene primitives on the GPU in parallel.
 */
class GpuRayPicker {
public:
    GpuRayPicker() = default;
    ~GpuRayPicker();

    GpuRayPicker(const GpuRayPicker&) = delete;
    GpuRayPicker& operator=(const GpuRayPicker&) = delete;
    GpuRayPicker(GpuRayPicker&& other) noexcept;
    GpuRayPicker& operator=(GpuRayPicker&& other) noexcept;

    core::Result<void> Initialize(rhi::Device* device);
    core::Result<void> ReloadShader();
    void Shutdown() noexcept;

    /**
     * @brief Dispatches parallel GPU ray intersection test.
     */
    void Dispatch(rhi::CommandEncoder& encoder, rhi::BufferHandle boundsBuffer, uint32_t primitiveCount,
                  const core::Ray& ray, uint64_t boundsGeneration = 0);

    /** @brief Clears cached bind-group references to prevent pointer-reuse ABA hazards across buffer reallocations. */
    void InvalidateBindGroup() noexcept {
        bindGroup_.Reset();
        cachedBoundsBuffer_ = nullptr;
        cachedPrimitiveCount_ = 0;
        cachedBoundsGeneration_ = 0;
    }

    [[nodiscard]] bool IsInitialized() const noexcept {
        return static_cast<bool>(computePipeline_) && static_cast<bool>(resolvePipeline_);
    }

private:
    void MoveFrom(GpuRayPicker& other) noexcept;
    core::Result<void> CreateComputePipelines(rhi::ShaderHandle shaderModule);

    rhi::Device* device_{nullptr};

    ComputePipelineHandle computePipeline_{};
    ComputePipelineHandle resolvePipeline_{};
    PipelineLayoutHandle pipelineLayout_{};
    BindGroupLayoutHandle bindGroupLayout_{};
    BindGroupHandle bindGroup_{};

    BufferHandle uniformBuffer_{};
    BufferHandle resultBuffer_{};
    rhi::BufferHandle cachedBoundsBuffer_{};
    uint32_t cachedPrimitiveCount_{0};
    uint64_t cachedBoundsGeneration_{0};
};

} // namespace bgl::gpu

#endif // BGL_GPU_GPURAYPICKER_HPP
