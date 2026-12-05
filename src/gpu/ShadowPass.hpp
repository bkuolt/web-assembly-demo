/**
 * @file ShadowPass.hpp
 * @brief Directional 2048x2048 PCF shadow map depth pre-pass with alpha testing.
 */
#ifndef BGL_GPU_SHADOWPASS_HPP
#define BGL_GPU_SHADOWPASS_HPP

#include "core/Types.hpp"
#include "gpu/DrawHelpers.hpp"
#include "gpu/Handle.hpp"
#include "gpu/Uniforms.hpp"
#include "rhi/CommandList.hpp"
#include "rhi/Device.hpp"
#include "scene/Quadtree.hpp"
#include "scene/Scene.hpp"
#include <cstdint>
#include <glm/glm.hpp>
#include <limits>
#include <unordered_map>
#include <vector>

namespace bgl::gpu {

class ShadowPass {
public:
    static constexpr uint32_t kShadowMapSize{2048};

    ShadowPass() = default;
    ~ShadowPass();

    ShadowPass(const ShadowPass&) = delete;
    ShadowPass& operator=(const ShadowPass&) = delete;
    ShadowPass(ShadowPass&& other) noexcept;
    ShadowPass& operator=(ShadowPass&& other) noexcept;

    /**
     * @brief Initializes shadow depth target, PCF sampler, shared 3-group pipeline layout, and dynamic UBO ring.
     */
    core::Result<void> Initialize(rhi::Device* device, rhi::BindGroupLayoutHandle perDrawBgl,
                                  rhi::BindGroupLayoutHandle materialBgl, rhi::BindGroupLayoutHandle skinBgl,
                                  rhi::BindGroupHandle dummySkinBindGroup);
    core::Result<void> ReloadShader();
    void Shutdown() noexcept;

    /**
     * @brief Computes scene-enclosing directional light-space projection matrix.
     */
    [[nodiscard]] static glm::mat4 ComputeDirectionalLightMatrix(const core::AABB& sceneBounds,
                                                                 const glm::vec3& lightDir) noexcept;

    /**
     * @brief Marks the cached shadow map dirty so the next Render() call re-renders depth.
     */
    void MarkDirty() noexcept { dirty_ = true; }

    /**
     * @brief Clears the shadow depth map to 1.0 (unshadowed) if not already cleared.
     */
    void Clear(rhi::CommandEncoder& encoder);

    /**
     * @brief Records directional shadow map depth pre-pass (cached for static scenes).
     */
    void Render(rhi::CommandEncoder& encoder, scene::Scene& scene, const glm::vec3& lightDir,
                const scene::Quadtree* spatialIndex = nullptr, uint64_t skinFrameId = 0);

    [[nodiscard]] rhi::TextureViewHandle GetShadowMapView() const noexcept { return shadowTextureView_.Get(); }
    [[nodiscard]] rhi::SamplerHandle GetShadowSampler() const noexcept { return shadowSampler_.Get(); }
    [[nodiscard]] glm::mat4 GetLightViewProjMatrix() const noexcept { return lightViewProj_; }
    [[nodiscard]] bool IsInitialized() const noexcept {
        return static_cast<bool>(shadowPipeline_) && static_cast<bool>(instanceBuffer_.GetBuffer());
    }

private:
    struct ShadowDrawItem {
        const scene::MeshPrimitive* prim{nullptr};
        rhi::BindGroupHandle skinBindGroup{};
        uint32_t dynamicOffset{0};
        uint32_t instanceStart{0};
        uint32_t instanceCount{1};
    };

    core::Result<void> CreatePipeline(bool validateScope);
    void MoveFrom(ShadowPass& other) noexcept;

    rhi::Device* device_{nullptr};

    RenderPipelineHandle shadowPipeline_{};
    PipelineLayoutHandle pipelineLayout_{};
    TextureHandle shadowTexture_{};
    TextureViewHandle shadowTextureView_{};
    SamplerHandle shadowSampler_{};
    rhi::BindGroupHandle dummySkinBindGroup_{};

    DynamicUniformRing<PerDrawUniforms> perDrawRing_{};
    DynamicInstanceBuffer instanceBuffer_{};
    std::vector<scene::QuadtreeItem> visibleItemsScratch_{};
    std::vector<ShadowDrawItem> drawItemsScratch_{};
    std::vector<PerDrawUniforms> perDrawScratch_{};
    std::vector<glm::mat4> instanceTransformsScratch_{};
    std::unordered_map<const scene::SceneNode*, uint32_t> nodeInstanceStartScratch_{};

    glm::mat4 lightViewProj_{1.0f};
    bool dirty_{true};
    bool cleared_{false};
    const scene::Scene* lastScene_{nullptr};
    uint64_t lastTransformVersion_{std::numeric_limits<uint64_t>::max()};
    glm::vec3 lastLightDir_{0.0f};
};

} // namespace bgl::gpu

#endif // BGL_GPU_SHADOWPASS_HPP
