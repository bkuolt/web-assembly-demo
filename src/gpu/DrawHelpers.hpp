/**
 * @file DrawHelpers.hpp
 * @brief Shared helpers for populating per-draw uniforms, GPU skinning SSBOs, and morph weights across passes.
 */
#ifndef BGL_GPU_DRAWHELPERS_HPP
#define BGL_GPU_DRAWHELPERS_HPP

#include "core/MemoryTracker.hpp"
#include "core/Types.hpp"
#include "gpu/Handle.hpp"
#include "gpu/Uniforms.hpp"
#include "rhi/Device.hpp"
#include "scene/Scene.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <glm/glm.hpp>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace bgl::gpu {

struct PreparedDrawBindings {
    PerDrawUniforms uniforms{};
    rhi::BindGroupHandle skinBindGroup{};
};

/**
 * @brief Populates per-draw transform/skinning/morph uniforms and uploads cached skin matrices when needed.
 */
inline void PopulatePerDrawMorphAndSkin(rhi::Device* device, const scene::MeshPrimitive& prim,
                                        const scene::SceneNode* node, const glm::mat4& worldMat,
                                        const glm::mat4& viewProj, const glm::mat4& lightViewProj,
                                        uint32_t baseDrawFlags, float lodTransition, std::span<const scene::Skin> skins,
                                        std::span<const std::shared_ptr<scene::SceneNode>> allNodes,
                                        uint64_t skinFrameId, rhi::BindGroupHandle dummySkinBg,
                                        PreparedDrawBindings& out) noexcept {
    out.uniforms = PerDrawUniforms{};
    out.uniforms.viewProj = viewProj;
    out.uniforms.model = worldMat;
    out.uniforms.lightViewProj = lightViewProj;
    out.uniforms.drawParams = glm::vec4{lodTransition, 0.035f, 0.0f, 0.0f};
    uint32_t flags{baseDrawFlags};

    if (device && device->IsValid() && prim.morphDirty && !prim.gpuMorphDeltaBuffer && prim.gpuVertexBuffer &&
        !prim.vertices.empty()) {
        device->WriteBuffer(prim.gpuVertexBuffer.Get(),
                            std::span<const core::Vertex>{prim.vertices.data(), prim.vertices.size()}, 0);
        prim.morphDirty = false;
    }

    if (node && prim.gpuMorphDeltaBuffer && prim.gpuMorphTargetCount > 0 && !node->morphWeights.empty()) {
        const uint32_t count{
            std::min<uint32_t>({static_cast<uint32_t>(node->morphWeights.size()), prim.gpuMorphTargetCount, 8u})};
        bool hasActiveMorph{false};
        for (uint32_t m{0}; m < count; ++m) {
            const float w{node->morphWeights[m]};
            if (m < 4u) {
                out.uniforms.morphWeights0[static_cast<glm::length_t>(m)] = w;
            } else {
                out.uniforms.morphWeights1[static_cast<glm::length_t>(m - 4u)] = w;
            }
            if (std::abs(w) > 1e-6f) {
                hasActiveMorph = true;
            }
        }
        if (hasActiveMorph) {
            out.uniforms.morphTargetCount = count;
            out.uniforms.vertexCount = prim.gpuMorphVertexCount;
            flags |= MaterialFlags::HasMorphTargets;
        }
    }

    out.skinBindGroup = dummySkinBg;
    if (node && node->skinIndex >= 0 && static_cast<size_t>(node->skinIndex) < skins.size()) {
        const auto& skin{skins[static_cast<size_t>(node->skinIndex)]};
        rhi::BufferHandle jointBuf{};
        rhi::BindGroupHandle skinBg{};
        bool needsUpload{false};
        skin.ResolveNodeGpuBinding(node, skinFrameId, jointBuf, skinBg, needsUpload);
        if (jointBuf && skinBg) {
            const auto jointsSpan{skin.GetOrComputeJointMatrices(skinFrameId, node, worldMat, allNodes)};
            if (!jointsSpan.empty()) {
                if (needsUpload && device && device->IsValid()) {
                    device->WriteBuffer(jointBuf, jointsSpan, 0);
                    skin.MarkNodeGpuUploaded(skinFrameId, node);
                }
                out.uniforms.jointCount = static_cast<uint32_t>(jointsSpan.size());
                out.skinBindGroup = skinBg;
                flags |= MaterialFlags::HasSkinning;
            }
        }
    }

    out.uniforms.drawFlags = flags;
}

/**
 * @struct VertexAndInstanceLayoutStorage
 * @brief Non-movable storage backing the 2-slot vertex + instance buffer layout (locations 0..9).
 */
struct VertexAndInstanceLayoutStorage {
    std::array<rhi::VertexAttribute, 6> vertexAttributes{};
    std::array<rhi::VertexAttribute, 4> instanceAttributes{};
    std::array<rhi::VertexBufferLayout, 2> layouts{};

    VertexAndInstanceLayoutStorage() = default;
    ~VertexAndInstanceLayoutStorage() = default;
    VertexAndInstanceLayoutStorage(const VertexAndInstanceLayoutStorage&) = delete;
    VertexAndInstanceLayoutStorage& operator=(const VertexAndInstanceLayoutStorage&) = delete;
    VertexAndInstanceLayoutStorage(VertexAndInstanceLayoutStorage&&) = delete;
    VertexAndInstanceLayoutStorage& operator=(VertexAndInstanceLayoutStorage&&) = delete;
};

/**
 * @brief Populates Slot 0 (per-vertex core::Vertex, `@location` 0..5) and Slot 1 (per-instance mat4, `@location` 6..9).
 */
inline void FillVertexAndInstanceLayouts(VertexAndInstanceLayoutStorage& storage) noexcept {
    storage.vertexAttributes[0] = {rhi::VertexFormat::Float32x3, offsetof(core::Vertex, position), 0};
    storage.vertexAttributes[1] = {rhi::VertexFormat::Float32x3, offsetof(core::Vertex, normal), 1};
    storage.vertexAttributes[2] = {rhi::VertexFormat::Float32x4, offsetof(core::Vertex, tangent), 2};
    storage.vertexAttributes[3] = {rhi::VertexFormat::Float32x2, offsetof(core::Vertex, uv), 3};
    storage.vertexAttributes[4] = {rhi::VertexFormat::Uint32x4, offsetof(core::Vertex, joints), 4};
    storage.vertexAttributes[5] = {rhi::VertexFormat::Float32x4, offsetof(core::Vertex, weights), 5};

    storage.layouts[0] = rhi::VertexBufferLayout{
        .arrayStride = sizeof(core::Vertex),
        .stepMode = rhi::VertexStepMode::Vertex,
        .attributes = storage.vertexAttributes,
    };

    for (uint32_t col{0}; col < 4; ++col) {
        storage.instanceAttributes[col] = {
            rhi::VertexFormat::Float32x4,
            static_cast<uint64_t>(col) * sizeof(glm::vec4),
            6u + col,
        };
    }

    storage.layouts[1] = rhi::VertexBufferLayout{
        .arrayStride = sizeof(glm::mat4),
        .stepMode = rhi::VertexStepMode::Instance,
        .attributes = storage.instanceAttributes,
    };
}

/**
 * @class DynamicInstanceBuffer
 * @brief Dynamic RHI slot-1 instance matrix vertex buffer keeping an identity matrix permanently at index 0.
 */
class DynamicInstanceBuffer {
public:
    DynamicInstanceBuffer() = default;
    ~DynamicInstanceBuffer() { Shutdown(); }

    DynamicInstanceBuffer(const DynamicInstanceBuffer&) = delete;
    DynamicInstanceBuffer& operator=(const DynamicInstanceBuffer&) = delete;

    DynamicInstanceBuffer(DynamicInstanceBuffer&& other) noexcept { MoveFrom(other); }

    DynamicInstanceBuffer& operator=(DynamicInstanceBuffer&& other) noexcept {
        if (this != &other) {
            Shutdown();
            MoveFrom(other);
        }
        return *this;
    }

    [[nodiscard]] core::Result<void> Initialize(rhi::Device* device, size_t initialInstanceCapacity = 256,
                                                std::string_view label = "DynamicInstanceBuffer") {
        if (!device || !device->IsValid()) {
            return std::unexpected("Cannot initialize DynamicInstanceBuffer with invalid device");
        }
        device_ = device;
        label_ = std::string(label);
        const size_t minCapacity{std::max<size_t>(initialInstanceCapacity, 1)};
        return EnsureCapacityBytes(minCapacity * sizeof(glm::mat4));
    }

    void Shutdown() noexcept {
        ReleaseBuffer();
        device_ = nullptr;
        capacityBytes_ = 0;
        identityWritten_ = false;
    }

    void Upload(std::span<const glm::mat4> instances) {
        if (!device_ || !device_->IsValid()) {
            return;
        }
        constexpr size_t kMaxSize{std::numeric_limits<size_t>::max()};
        if (instances.size() > (kMaxSize / sizeof(glm::mat4)) - 1u) {
            return;
        }
        const size_t requiredBytes{(1u + instances.size()) * sizeof(glm::mat4)};
        const bool resized{!buffer_ || requiredBytes > capacityBytes_};
        if (resized) {
            size_t nextBytes = std::max<size_t>(sizeof(glm::mat4) * 64u, capacityBytes_ == 0 ? 16384u : capacityBytes_);
            while (nextBytes < requiredBytes) {
                if (nextBytes > kMaxSize / 2u) {
                    nextBytes = requiredBytes;
                    break;
                }
                nextBytes *= 2u;
            }
            if (!EnsureCapacityBytes(nextBytes)) {
                return;
            }
        } else if (!identityWritten_) {
            const glm::mat4 identity{1.0f};
            device_->WriteBufferValue(buffer_.Get(), identity, 0);
            identityWritten_ = true;
        }

        if (!instances.empty() && buffer_) {
            device_->WriteBuffer(buffer_.Get(), instances, sizeof(glm::mat4));
        }
    }

    [[nodiscard]] rhi::BufferHandle GetBuffer() const noexcept { return buffer_.Get(); }
    [[nodiscard]] size_t GetCapacityBytes() const noexcept { return capacityBytes_; }

    [[nodiscard]] static constexpr uint64_t GetByteOffset(uint32_t instanceStartIndex) noexcept {
        return static_cast<uint64_t>(instanceStartIndex) * sizeof(glm::mat4);
    }

    [[nodiscard]] static constexpr uint64_t GetSliceSize(uint32_t instanceCount) noexcept {
        return static_cast<uint64_t>(std::max(1u, instanceCount)) * sizeof(glm::mat4);
    }

private:
    void MoveFrom(DynamicInstanceBuffer& other) noexcept {
        device_ = std::exchange(other.device_, nullptr);
        buffer_ = std::move(other.buffer_);
        capacityBytes_ = std::exchange(other.capacityBytes_, 0);
        identityWritten_ = std::exchange(other.identityWritten_, false);
        label_ = std::move(other.label_);
    }

    void ReleaseBuffer() noexcept {
        if (buffer_) {
            if (capacityBytes_ > 0) {
                core::MemoryTracker::Instance().TrackBufferFree(capacityBytes_);
            }
            buffer_.Reset();
        }
        capacityBytes_ = 0;
        identityWritten_ = false;
    }

    [[nodiscard]] core::Result<void> EnsureCapacityBytes(size_t newCapacityBytes) {
        ReleaseBuffer();
        const glm::mat4 identity{1.0f};
        auto nextBufRes = device_->CreateBuffer({
            .label = label_,
            .size = newCapacityBytes,
            .usage = rhi::BufferUsage::Vertex | rhi::BufferUsage::CopyDst | rhi::BufferUsage::CpuRing,
            .initialData = std::as_bytes(std::span<const glm::mat4, 1>{&identity, 1}),
        });
        if (!nextBufRes) {
            return std::unexpected(nextBufRes.error());
        }

        core::MemoryTracker::Instance().TrackBufferAlloc(newCapacityBytes);
        buffer_ = std::move(*nextBufRes);
        capacityBytes_ = newCapacityBytes;
        identityWritten_ = true;
        return {};
    }

    rhi::Device* device_{nullptr};
    BufferHandle buffer_{};
    size_t capacityBytes_{0};
    bool identityWritten_{false};
    std::string label_{"DynamicInstanceBuffer"};
};

struct InstanceSlice {
    uint32_t start{0};
    uint32_t count{1};
};

/**
 * @brief Appends a node's hardware-instanced transforms to `outTransforms` (caching per-node slice offsets when
 *        `nodeCache` is provided) and returns `{instanceStart, instanceCount}` for vertex-stream indexing.
 */
template <typename CacheMap>
[[nodiscard]] inline InstanceSlice CollectNodeInstanceTransforms(const scene::SceneNode* node,
                                                                 std::vector<glm::mat4>& outTransforms,
                                                                 CacheMap* nodeCache) {
    if (!node || node->instanceTransforms.empty()) {
        return {};
    }
    if (nodeCache) {
        const auto [it, inserted] = nodeCache->try_emplace(node, static_cast<uint32_t>(1u + outTransforms.size()));
        if (inserted) {
            outTransforms.insert(outTransforms.end(), node->instanceTransforms.begin(), node->instanceTransforms.end());
        }
        return InstanceSlice{it->second, static_cast<uint32_t>(node->instanceTransforms.size())};
    }
    const uint32_t start{static_cast<uint32_t>(1u + outTransforms.size())};
    outTransforms.insert(outTransforms.end(), node->instanceTransforms.begin(), node->instanceTransforms.end());
    return InstanceSlice{start, static_cast<uint32_t>(node->instanceTransforms.size())};
}

[[nodiscard]] inline InstanceSlice CollectNodeInstanceTransforms(const scene::SceneNode* node,
                                                                 std::vector<glm::mat4>& outTransforms) {
    return CollectNodeInstanceTransforms<std::unordered_map<const scene::SceneNode*, uint32_t>>(node, outTransforms,
                                                                                                nullptr);
}

} // namespace bgl::gpu

#endif // BGL_GPU_DRAWHELPERS_HPP
