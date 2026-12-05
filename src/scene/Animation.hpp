/**
 * @file Animation.hpp
 * @brief glTF 2.0 Animation, Skeletal Skinning, and Morph Target data structures and evaluators.
 */
#ifndef BGL_SCENE_ANIMATION_HPP
#define BGL_SCENE_ANIMATION_HPP

#include "core/Types.hpp"
#include "rhi/Handles.hpp"
#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace bgl::rhi {
class Device;
} // namespace bgl::rhi

namespace bgl::scene {

class SceneNode;

/**
 * @enum AnimationInterpolation
 * @brief glTF 2.0 animation sampler interpolation modes.
 */
enum class AnimationInterpolation : uint8_t { Linear = 0, Step = 1, CubicSpline = 2 };

/**
 * @enum AnimationPath
 * @brief Target node property driven by an animation channel.
 */
enum class AnimationPath : uint8_t { Translation = 0, Rotation = 1, Scale = 2, Weights = 3 };

/**
 * @struct AnimationSampler
 * @brief Keyframe sequence with input timestamps and output values.
 */
struct AnimationSampler {
    std::vector<float> timestamps{};
    std::vector<float> keyframeValues{};
    AnimationInterpolation interpolation{AnimationInterpolation::Linear};

    [[nodiscard]] constexpr float GetStartTime() const noexcept {
        return timestamps.empty() ? 0.0f : timestamps.front();
    }

    [[nodiscard]] constexpr float GetEndTime() const noexcept { return timestamps.empty() ? 0.0f : timestamps.back(); }

    /**
     * @brief Evaluates interpolated values at time t.
     * @param t Target animation timestamp.
     * @param stride Component count per value (3 for VEC3, 4 for VEC4/Quat, M for Weights).
     * @param path Target property path.
     * @param outValues Destination buffer for the interpolated floats.
     */
    void Sample(float t, size_t stride, AnimationPath path, std::span<float> outValues) const;
};

/**
 * @struct AnimationChannel
 * @brief Binds a sampler to a target node property.
 */
struct AnimationChannel {
    size_t samplerIndex{0};
    int targetNodeIndex{-1};
    AnimationPath path{AnimationPath::Translation};
};

/**
 * @struct Animation
 * @brief Named collection of animation channels and samplers.
 */
struct Animation {
    std::string name{};
    std::vector<AnimationChannel> channels{};
    std::vector<AnimationSampler> samplers{};
    float duration{0.0f};

    constexpr void CalculateDuration() noexcept {
        duration = 0.0f;
        for (const auto& sampler : samplers) {
            duration = std::max(duration, sampler.GetEndTime());
        }
    }
};

/**
 * @struct Skin
 * @brief Skeletal skin binding joints and inverse bind matrices.
 */
struct Skin {
    struct NodeGpuBinding {
        rhi::UniqueBuffer jointBuffer{};
        uint64_t jointBufferSize{0};
        rhi::UniqueBindGroup bindGroup{};
        uint64_t uploadedFrameId{0};
    };

    std::string name{};
    std::vector<glm::mat4> inverseBindMatrices{};
    int skeletonRootNodeIndex{-1};
    std::vector<int> joints{};
    rhi::UniqueBuffer gpuJointBuffer{};
    uint64_t gpuJointBufferSize{0};
    rhi::UniqueBindGroup gpuBindGroup{};
    mutable std::vector<glm::mat4> cachedJointMatrices{};
    mutable uint64_t cachedFrameId{0};
    mutable uint64_t cachedUploadedFrameId{0};
    mutable const SceneNode* cachedMeshNode{nullptr};
    mutable uint32_t cachedJointCount{0};
    mutable const SceneNode* primaryGpuNode{nullptr};
    mutable std::unordered_map<const SceneNode*, NodeGpuBinding> extraNodeGpuBindings_{};
    rhi::Device* gpuDevice_{nullptr};
    rhi::BindGroupLayoutHandle gpuBindGroupLayout_{};

    Skin() = default;
    Skin(const Skin& other);
    Skin& operator=(const Skin& other);
    Skin(Skin&& other) noexcept;
    Skin& operator=(Skin&& other) noexcept;
    ~Skin();

    void ReleaseGpu() noexcept;

    void SetGpuContext(rhi::Device* device, rhi::BindGroupLayoutHandle skinBgl) noexcept {
        gpuDevice_ = device;
        gpuBindGroupLayout_ = skinBgl;
    }

    void ResolveNodeGpuBinding(const SceneNode* meshNode, uint64_t frameId, rhi::BufferHandle& outBuffer,
                               rhi::BindGroupHandle& outBindGroup, bool& outNeedsUpload) const noexcept;
    void MarkNodeGpuUploaded(uint64_t frameId, const SceneNode* meshNode) const noexcept;

    [[nodiscard]] bool NeedsGpuUpload(uint64_t frameId, const SceneNode* meshNode) const noexcept {
        return frameId == 0 || cachedUploadedFrameId != frameId || cachedMeshNode != meshNode;
    }

    void MarkGpuUploaded(uint64_t frameId, const SceneNode* meshNode) const noexcept {
        cachedUploadedFrameId = frameId;
        cachedMeshNode = meshNode;
    }

    /**
     * @brief Computes skinning joint matrices for a mesh instance:
     *        jointMatrix[i] = inverse(meshNodeWorldTransform) * jointNodeWorldTransform[i] * inverseBindMatrix[i]
     * @param meshNodeWorldTransform World transform matrix of the node referencing this skin.
     * @param allNodes Global scene node list to lookup joint node transforms.
     * @param outJointMatrices Destination span of matrices (typically 128 elements).
     * @return Number of joint matrices written.
     */
    [[nodiscard]] uint32_t ComputeJointMatrices(const glm::mat4& meshNodeWorldTransform,
                                                std::span<const std::shared_ptr<SceneNode>> allNodes,
                                                std::span<glm::mat4> outJointMatrices) const noexcept;

    /**
     * @brief Returns per-frame cached joint matrices for (frameId, meshNode), computing on miss.
     */
    [[nodiscard]] std::span<const glm::mat4>
    GetOrComputeJointMatrices(uint64_t frameId, const SceneNode* meshNode, const glm::mat4& meshNodeWorldTransform,
                              std::span<const std::shared_ptr<SceneNode>> allNodes) const noexcept;
};

/**
 * @struct MorphTarget
 * @brief Delta attributes for morph target blending.
 */
struct MorphTarget {
    std::vector<glm::vec3> positionDeltas{};
    std::vector<glm::vec3> normalDeltas{};
    std::vector<glm::vec3> tangentDeltas{};
};

} // namespace bgl::scene

#endif // BGL_SCENE_ANIMATION_HPP
