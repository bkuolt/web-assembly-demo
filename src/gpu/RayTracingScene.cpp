/**
 * @file RayTracingScene.cpp
 * @brief GPU buffer uploads, material/geometry packing, and bindless bind groups for RayTracingScene.
 */
#include "gpu/RayTracingScene.hpp"
#include "core/Log.hpp"
#include "core/MemoryTracker.hpp"
#include "core/ThreadPool.hpp"
#include "gpu/Handle.hpp"
#include "gpu/Uniforms.hpp"
#include "scene/Scene.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <numeric>
#include <span>
#include <string_view>

namespace bgl::gpu {

namespace {

void UploadOrRecreateStorageBuffer(rhi::Device* device, BufferHandle& buffer, uint64_t& capacityBytes, const void* data,
                                   uint64_t dataBytes, std::string_view label) {
    if (!device || !device->IsValid()) {
        return;
    }
    const uint64_t safeBytes{std::max<uint64_t>(16u, (dataBytes + 15u) & ~uint64_t{15})};
    if (!buffer || safeBytes > capacityBytes) {
        if (buffer) {
            core::MemoryTracker::Instance().TrackBufferFree(capacityBytes);
            buffer.Reset();
            capacityBytes = 0;
        }
        auto res = device->CreateBuffer({
            .label = label,
            .size = safeBytes,
            .usage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopyDst,
        });
        if (res) {
            buffer = std::move(*res);
            capacityBytes = safeBytes;
            core::MemoryTracker::Instance().TrackBufferAlloc(capacityBytes);
        }
    }
    if (buffer && data && dataBytes > 0) {
        device->WriteBufferBytes(
            buffer.Get(), 0,
            std::span<const std::byte>{static_cast<const std::byte*>(data), static_cast<size_t>(dataBytes)});
    }
}

void FreeTrackedBuffer(BufferHandle& buffer, uint64_t& bytes) noexcept {
    if (buffer) {
        core::MemoryTracker::Instance().TrackBufferFree(bytes);
        buffer.Reset();
    }
    bytes = 0;
}

[[nodiscard]] uint32_t PackMaterialFlags(const scene::Material& mat) noexcept {
    uint32_t flags{0u};
    if (mat.baseColorTextureIndex >= 0) {
        flags |= MaterialFlags::HasBaseColorTex;
    }
    if (mat.metallicRoughnessTextureIndex >= 0) {
        flags |= MaterialFlags::HasMetallicRoughnessTex;
    }
    if (mat.normalTextureIndex >= 0) {
        flags |= MaterialFlags::HasNormalTex;
    }
    if (mat.emissiveTextureIndex >= 0) {
        flags |= MaterialFlags::HasEmissiveTex;
    }
    if (mat.occlusionTextureIndex >= 0) {
        flags |= MaterialFlags::HasOcclusionTex;
    }
    if (mat.unlit) {
        flags |= MaterialFlags::Unlit;
    }
    if (mat.doubleSided) {
        flags |= MaterialFlags::DoubleSided;
    }
    return flags;
}

} // namespace

RayTracingScene::~RayTracingScene() {
    Shutdown();
}

void RayTracingScene::ReleaseGpuBuffers() noexcept {
    bindlessBindGroup_.Reset();
    sceneBindGroup_.Reset();
    FreeTrackedBuffer(tlasNodesBuffer_, tlasBufferBytes_);
    FreeTrackedBuffer(instancesBuffer_, instancesBufferBytes_);
    FreeTrackedBuffer(blasNodesBuffer_, blasBufferBytes_);
    FreeTrackedBuffer(indicesBuffer_, indicesBufferBytes_);
    FreeTrackedBuffer(verticesBuffer_, verticesBufferBytes_);
    FreeTrackedBuffer(materialsBuffer_, materialsBufferBytes_);
}

void RayTracingScene::Shutdown() noexcept {
    ReleaseGpuBuffers();
    bindlessBgl_.Reset();
    sceneBgl_.Reset();

    vertices_.clear();
    indices_.clear();
    blasNodes_.clear();
    materials_.clear();
    instances_.clear();
    tlasNodes_.clear();
    primSliceMap_.clear();

    lastScene_ = nullptr;
    lastTransformVersion_ = ~uint64_t{0};
    hasSceneData_ = false;
    stats_ = {};
    fallbackWhiteView_ = nullptr;
    defaultSampler_ = nullptr;
    device_ = nullptr;
    supportsBindlessTextures_ = false;
    initialized_ = false;
}

core::Result<void> RayTracingScene::Initialize(rhi::Device* device, bool supportsBindlessTextures,
                                               rhi::TextureViewHandle fallbackWhiteView,
                                               rhi::SamplerHandle defaultSampler) {
    Shutdown();
    device_ = device;
    supportsBindlessTextures_ = supportsBindlessTextures;
    fallbackWhiteView_ = fallbackWhiteView;
    defaultSampler_ = defaultSampler;

    if (!device_ || !device_->IsValid()) {
        return std::unexpected("Cannot initialize RayTracingScene without a valid RHI device");
    }

    // Group 1: 6 read-only storage buffers (TLAS, Instances, BLAS, Indices, Vertices, Materials)
    const std::array<rhi::BindGroupLayoutEntry, 6> entries{{
        rhi::BindGroupLayoutEntry::StorageBuffer(0, rhi::ShaderStage::Compute, true, false, sizeof(RtBvhNode)),
        rhi::BindGroupLayoutEntry::StorageBuffer(1, rhi::ShaderStage::Compute, true, false, sizeof(RtInstance)),
        rhi::BindGroupLayoutEntry::StorageBuffer(2, rhi::ShaderStage::Compute, true, false, sizeof(RtBvhNode)),
        rhi::BindGroupLayoutEntry::StorageBuffer(3, rhi::ShaderStage::Compute, true, false, sizeof(uint32_t)),
        rhi::BindGroupLayoutEntry::StorageBuffer(4, rhi::ShaderStage::Compute, true, false, sizeof(RtVertex)),
        rhi::BindGroupLayoutEntry::StorageBuffer(5, rhi::ShaderStage::Compute, true, false, sizeof(RtMaterial)),
    }};
    auto bglRes = device_->CreateBindGroupLayout({
        .label = "RayTracingScene_BGL",
        .entries = entries,
    });
    if (!bglRes) {
        Shutdown();
        return std::unexpected("Failed to create RayTracingScene bind group layout");
    }
    sceneBgl_ = std::move(*bglRes);

    if (supportsBindlessTextures_) {
        const std::array<rhi::BindGroupLayoutEntry, 2> bindlessEntries{{
            rhi::BindGroupLayoutEntry::Sampler(0, rhi::ShaderStage::Compute, rhi::SamplerBindingType::Filtering),
            rhi::BindGroupLayoutEntry::Texture(1, rhi::ShaderStage::Compute, rhi::TextureSampleType::Float,
                                               rhi::TextureViewDimension::View2D, false, kMaxBindlessTextures),
        }};
        if (auto blRes = device_->CreateBindGroupLayout({
                .label = "RayTracingBindless_BGL",
                .entries = bindlessEntries,
            });
            blRes) {
            bindlessBgl_ = std::move(*blRes);
        } else {
            BGL_LOG_WARN("Bindless texture array BGL creation failed; falling back to factor-only hit shading");
            supportsBindlessTextures_ = false;
        }
    }

    initialized_ = true;
    return {};
}

void RayTracingScene::BuildFromScene(const scene::Scene& scene) {
    vertices_.clear();
    indices_.clear();
    blasNodes_.clear();
    materials_.clear();
    instances_.clear();
    tlasNodes_.clear();
    primSliceMap_.clear();
    hasSceneData_ = false;
    stats_ = {};

    // 1. Pack materials (index 0 = default PBR material fallback if prim.materialIndex < 0)
    const uint32_t maxTexSlot{supportsBindlessTextures_ ? (kMaxBindlessTextures - 1u) : 0u};
    auto mapTexSlot = [maxTexSlot](int texIdx) -> int32_t {
        if (texIdx < 0 || maxTexSlot == 0u) {
            return 0;
        }
        const uint32_t slot{static_cast<uint32_t>(texIdx) + 1u};
        return (slot <= maxTexSlot) ? static_cast<int32_t>(slot) : 0;
    };

    materials_.reserve(scene.materials.size() + 1u);
    materials_.push_back(RtMaterial{});
    for (const auto& mat : scene.materials) {
        RtMaterial rtMat{};
        rtMat.baseColorFactor = mat.baseColorFactor;
        rtMat.emissiveFactor = glm::vec4{mat.emissiveFactor * mat.emissiveStrength, mat.emissiveStrength};
        rtMat.pbrParams = glm::vec4{mat.metallicFactor, mat.roughnessFactor, mat.alphaCutoff, mat.ior};
        rtMat.texIndices = glm::ivec4{
            mapTexSlot(mat.baseColorTextureIndex),
            mapTexSlot(mat.metallicRoughnessTextureIndex),
            mapTexSlot(mat.normalTextureIndex),
            mapTexSlot(mat.emissiveTextureIndex),
        };
        rtMat.flagsAlpha = glm::uvec4{
            PackMaterialFlags(mat),
            static_cast<uint32_t>(mat.alphaMode),
            mat.doubleSided ? 1u : 0u,
            (mat.transmissionFactor > 0.05f) ? 1u : 0u,
        };
        materials_.push_back(rtMat);
    }

    // 2. Collect unique MeshPrimitives across shared meshes and scene nodes
    std::vector<const scene::MeshPrimitive*> uniquePrims;
    auto collectPrim = [&](const scene::MeshPrimitive* p) {
        if (!p || p->vertices.empty()) {
            return;
        }
        if (primSliceMap_.try_emplace(p, PrimitiveBlasSlice{}).second) {
            uniquePrims.push_back(p);
        }
    };

    for (const auto& mesh : scene.meshes) {
        if (!mesh) {
            continue;
        }
        for (const auto& prim : mesh->primitives) {
            collectPrim(&prim);
        }
    }
    for (const auto& node : scene.allNodes) {
        if (!node) {
            continue;
        }
        for (const auto& prim : node->GetPrimitives()) {
            collectPrim(&prim);
        }
    }

    if (uniquePrims.empty()) {
        ReleaseGpuBuffers();
        lastScene_ = nullptr;
        lastTransformVersion_ = ~uint64_t{0};
        return;
    }

    // 3. Build BLAS per unique primitive in parallel
    struct PrimBuildResult {
        std::vector<RtVertex> verts{};
        std::vector<RtBvhNode> nodes{};
        std::vector<uint32_t> triIndices{};
        core::AABB bounds{};
    };
    std::vector<PrimBuildResult> buildResults(uniquePrims.size());

    auto buildOne = [&](size_t idx) {
        const scene::MeshPrimitive& prim{*uniquePrims[idx]};
        auto& out{buildResults[idx]};

        const auto& srcVerts = (!prim.baseVertices.empty() && prim.baseVertices.size() == prim.vertices.size())
                                   ? prim.baseVertices
                                   : prim.vertices;
        out.verts.resize(srcVerts.size());
        for (size_t v{0}; v < srcVerts.size(); ++v) {
            out.verts[v].posU = glm::vec4{srcVerts[v].position, srcVerts[v].uv.x};
            out.verts[v].normV = glm::vec4{srcVerts[v].normal, srcVerts[v].uv.y};
            out.bounds.Expand(srcVerts[v].position);
        }

        std::vector<uint32_t> tempSeqIndices;
        std::span<const uint32_t> srcIndices;
        if (!prim.indices.empty()) {
            srcIndices = std::span<const uint32_t>{prim.indices.data(), prim.indices.size()};
        } else {
            tempSeqIndices.resize(srcVerts.size());
            std::iota(tempSeqIndices.begin(), tempSeqIndices.end(), 0u);
            srcIndices = tempSeqIndices;
        }

        BuildBinnedSahBlas(out.verts, srcIndices, out.nodes, out.triIndices);
    };

#if !defined(__EMSCRIPTEN__)
    if (uniquePrims.size() > 1) {
        core::ThreadPool::Instance().ParallelFor(0, uniquePrims.size(), buildOne);
    } else {
        buildOne(0);
    }
#else
    for (size_t i{0}; i < uniquePrims.size(); ++i) {
        buildOne(i);
    }
#endif

    // 4. Concatenate primitive BLASes into flat global buffers
    size_t totalVerts{0};
    size_t totalIndices{0};
    size_t totalNodes{0};
    for (const auto& br : buildResults) {
        totalVerts += br.verts.size();
        totalIndices += br.triIndices.size();
        totalNodes += br.nodes.size();
    }
    vertices_.reserve(totalVerts);
    indices_.reserve(totalIndices);
    blasNodes_.reserve(totalNodes);

    uint32_t builtBlasCount{0};
    for (size_t i{0}; i < uniquePrims.size(); ++i) {
        const auto& br{buildResults[i]};
        if (br.nodes.empty() || br.triIndices.empty()) {
            continue;
        }
        PrimitiveBlasSlice slice{};
        slice.blasRootNode = static_cast<uint32_t>(blasNodes_.size());
        slice.vertexOffset = static_cast<uint32_t>(vertices_.size());
        slice.triOffset = static_cast<uint32_t>(indices_.size() / 3u);
        slice.triCount = static_cast<uint32_t>(br.triIndices.size() / 3u);
        slice.localBounds = br.bounds;
        primSliceMap_[uniquePrims[i]] = slice;

        vertices_.insert(vertices_.end(), br.verts.begin(), br.verts.end());
        indices_.insert(indices_.end(), br.triIndices.begin(), br.triIndices.end());
        blasNodes_.insert(blasNodes_.end(), br.nodes.begin(), br.nodes.end());
        ++builtBlasCount;
    }

    stats_.blasCount = builtBlasCount;
    stats_.blasNodeCount = static_cast<uint32_t>(blasNodes_.size());
    stats_.triangleCount = static_cast<uint32_t>(indices_.size() / 3u);
    stats_.materialCount = static_cast<uint32_t>(materials_.size());

    UploadStaticGeometryBuffers();
    RebuildTlasInternal(scene, /*forceUpload=*/true);
    RebuildBindGroups(&scene);
    hasSceneData_ = !instances_.empty() && !tlasNodes_.empty();
}

void RayTracingScene::UpdateTlas(const scene::Scene& scene) {
    if (!hasSceneData_) {
        return;
    }
    if (&scene == lastScene_ && scene.transformVersion_ == lastTransformVersion_) {
        return;
    }
    RebuildTlasInternal(scene, /*forceUpload=*/false);
    RebuildBindGroups(&scene);
}

void RayTracingScene::UploadStaticGeometryBuffers() {
    if (!initialized_ || !device_ || !device_->IsValid()) {
        return;
    }
    UploadOrRecreateStorageBuffer(device_, blasNodesBuffer_, blasBufferBytes_, blasNodes_.data(),
                                  blasNodes_.size() * sizeof(RtBvhNode), "RT_BLASNodes_SSBO");
    UploadOrRecreateStorageBuffer(device_, indicesBuffer_, indicesBufferBytes_, indices_.data(),
                                  indices_.size() * sizeof(uint32_t), "RT_Indices_SSBO");
    UploadOrRecreateStorageBuffer(device_, verticesBuffer_, verticesBufferBytes_, vertices_.data(),
                                  vertices_.size() * sizeof(RtVertex), "RT_Vertices_SSBO");
    UploadOrRecreateStorageBuffer(device_, materialsBuffer_, materialsBufferBytes_, materials_.data(),
                                  materials_.size() * sizeof(RtMaterial), "RT_Materials_SSBO");
}

void RayTracingScene::UploadTlasBuffers() {
    if (!initialized_ || !device_ || !device_->IsValid()) {
        return;
    }
    UploadOrRecreateStorageBuffer(device_, tlasNodesBuffer_, tlasBufferBytes_, tlasNodes_.data(),
                                  tlasNodes_.size() * sizeof(RtBvhNode), "RT_TLASNodes_SSBO");
    UploadOrRecreateStorageBuffer(device_, instancesBuffer_, instancesBufferBytes_, instances_.data(),
                                  instances_.size() * sizeof(RtInstance), "RT_Instances_SSBO");
}

void RayTracingScene::RebuildBindGroups(const scene::Scene* scene) {
    if (!initialized_ || !device_ || !device_->IsValid() || !sceneBgl_) {
        return;
    }
    sceneBindGroup_.Reset();
    bindlessBindGroup_.Reset();

    if (!tlasNodesBuffer_ || !instancesBuffer_ || !blasNodesBuffer_ || !indicesBuffer_ || !verticesBuffer_ ||
        !materialsBuffer_ || tlasNodes_.empty() || instances_.empty()) {
        stats_.hasGpuBuffers = false;
        return;
    }

    const std::array<rhi::BindGroupEntry, 6> entries{{
        rhi::BindGroupEntry::Buffer(0, tlasNodesBuffer_.Get(), 0,
                                    std::max<uint64_t>(sizeof(RtBvhNode), tlasNodes_.size() * sizeof(RtBvhNode))),
        rhi::BindGroupEntry::Buffer(1, instancesBuffer_.Get(), 0,
                                    std::max<uint64_t>(sizeof(RtInstance), instances_.size() * sizeof(RtInstance))),
        rhi::BindGroupEntry::Buffer(2, blasNodesBuffer_.Get(), 0,
                                    std::max<uint64_t>(sizeof(RtBvhNode), blasNodes_.size() * sizeof(RtBvhNode))),
        rhi::BindGroupEntry::Buffer(3, indicesBuffer_.Get(), 0,
                                    std::max<uint64_t>(sizeof(uint32_t), indices_.size() * sizeof(uint32_t))),
        rhi::BindGroupEntry::Buffer(4, verticesBuffer_.Get(), 0,
                                    std::max<uint64_t>(sizeof(RtVertex), vertices_.size() * sizeof(RtVertex))),
        rhi::BindGroupEntry::Buffer(5, materialsBuffer_.Get(), 0,
                                    std::max<uint64_t>(sizeof(RtMaterial), materials_.size() * sizeof(RtMaterial))),
    }};

    if (auto bgRes = device_->CreateBindGroup({
            .label = "RayTracingScene_BindGroup",
            .layout = sceneBgl_.Get(),
            .entries = entries,
        });
        bgRes) {
        sceneBindGroup_ = std::move(*bgRes);
    }
    stats_.hasGpuBuffers = static_cast<bool>(sceneBindGroup_);

    if (supportsBindlessTextures_ && bindlessBgl_ && fallbackWhiteView_ && defaultSampler_) {
        std::array<rhi::TextureViewHandle, kMaxBindlessTextures> texViews{};
        texViews.fill(fallbackWhiteView_);
        uint32_t boundCount{1u}; // slot 0 = white fallback
        if (scene) {
            const size_t copyCount{std::min<size_t>(scene->gpuTextures.size(), kMaxBindlessTextures - 1u)};
            for (size_t i{0}; i < copyCount; ++i) {
                if (scene->gpuTextures[i].view) {
                    texViews[i + 1u] = scene->gpuTextures[i].view.Get();
                    ++boundCount;
                }
            }
        }
        stats_.bindlessTextureCount = boundCount;

        const std::array<rhi::BindGroupEntry, 2> blEntries{{
            rhi::BindGroupEntry::Sampler(0, defaultSampler_),
            rhi::BindGroupEntry::TextureViewArray(1, texViews),
        }};
        if (auto blBgRes = device_->CreateBindGroup({
                .label = "RayTracingBindless_BindGroup",
                .layout = bindlessBgl_.Get(),
                .entries = blEntries,
            });
            blBgRes) {
            bindlessBindGroup_ = std::move(*blBgRes);
        }
    }
}

} // namespace bgl::gpu
