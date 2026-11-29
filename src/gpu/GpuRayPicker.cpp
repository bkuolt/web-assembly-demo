/**
 * @file GpuRayPicker.cpp
 * @brief Implementation of Compute-shader-driven parallel Ray-Bounding & Geometry Picking via `bgl::rhi`.
 */
#include "gpu/GpuRayPicker.hpp"
#include "core/Log.hpp"
#include "core/MemoryTracker.hpp"
#include "gpu/Handle.hpp"
#include "gpu/ShaderManager.hpp"
#include <algorithm>
#include <array>
#include <cstring>
#include <string_view>
#include <utility>

namespace bgl::gpu {

GpuRayPicker::~GpuRayPicker() {
    Shutdown();
}

GpuRayPicker::GpuRayPicker(GpuRayPicker&& other) noexcept {
    MoveFrom(other);
}

GpuRayPicker& GpuRayPicker::operator=(GpuRayPicker&& other) noexcept {
    if (this != &other) {
        Shutdown();
        MoveFrom(other);
    }
    return *this;
}

void GpuRayPicker::MoveFrom(GpuRayPicker& other) noexcept {
    device_ = std::exchange(other.device_, nullptr);
    computePipeline_ = std::move(other.computePipeline_);
    resolvePipeline_ = std::move(other.resolvePipeline_);
    pipelineLayout_ = std::move(other.pipelineLayout_);
    bindGroupLayout_ = std::move(other.bindGroupLayout_);
    bindGroup_ = std::move(other.bindGroup_);
    uniformBuffer_ = std::move(other.uniformBuffer_);
    resultBuffer_ = std::move(other.resultBuffer_);
    cachedBoundsBuffer_ = std::exchange(other.cachedBoundsBuffer_, nullptr);
    cachedPrimitiveCount_ = std::exchange(other.cachedPrimitiveCount_, 0);
    cachedBoundsGeneration_ = std::exchange(other.cachedBoundsGeneration_, 0);
}

void GpuRayPicker::Shutdown() noexcept {
    bindGroup_.Reset();
    if (resultBuffer_) {
        core::MemoryTracker::Instance().TrackBufferFree(sizeof(GpuRayPickResult));
        resultBuffer_.Reset();
    }
    if (uniformBuffer_) {
        core::MemoryTracker::Instance().TrackBufferFree(sizeof(GpuRayPickUniforms));
        uniformBuffer_.Reset();
    }
    resolvePipeline_.Reset();
    computePipeline_.Reset();
    pipelineLayout_.Reset();
    bindGroupLayout_.Reset();
    cachedBoundsBuffer_ = nullptr;
    cachedPrimitiveCount_ = 0;
    cachedBoundsGeneration_ = 0;
    device_ = nullptr;
}

core::Result<void> GpuRayPicker::CreateComputePipelines(rhi::ShaderHandle shaderModule) {
    if (!device_ || !device_->IsValid() || !shaderModule || !pipelineLayout_) {
        return std::unexpected("Cannot create GPU RayPicker compute pipelines with invalid state");
    }

    auto nextCompute = device_->CreateComputePipeline({
        .label = "GpuRayPick_ComputePipeline",
        .layout = pipelineLayout_.Get(),
        .shader = shaderModule,
        .entryPoint = "cs_pick",
    });
    auto nextResolve = device_->CreateComputePipeline({
        .label = "GpuRayPick_ResolvePipeline",
        .layout = pipelineLayout_.Get(),
        .shader = shaderModule,
        .entryPoint = "cs_resolve",
    });

    if (!nextCompute || !nextResolve) {
        return std::unexpected("Failed to create GPU RayPicker compute pipelines");
    }

    computePipeline_ = std::move(*nextCompute);
    resolvePipeline_ = std::move(*nextResolve);
    return {};
}

core::Result<void> GpuRayPicker::ReloadShader() {
    if (!device_ || !device_->IsValid() || !pipelineLayout_) {
        return std::unexpected("GpuRayPicker not initialized");
    }
    auto modRes =
        ShaderManager::Instance().LoadAndCompile(device_, "gpu_ray_pick.wgsl", "GpuRayPick_ComputeModule", true);
    if (!modRes) {
        return std::unexpected(modRes.error());
    }
    return CreateComputePipelines(modRes->Get());
}

core::Result<void> GpuRayPicker::Initialize(rhi::Device* device) {
    if (!device || !device->IsValid()) {
        return std::unexpected("Cannot initialize GpuRayPicker with null or invalid RHI device");
    }
    Shutdown();
    device_ = device;

    auto modRes{ShaderManager::Instance().LoadAndCompile(device_, "gpu_ray_pick.wgsl", "GpuRayPick_ComputeModule")};
    if (!modRes) {
        Shutdown();
        return std::unexpected(modRes.error());
    }
    ShaderModuleHandle shaderModule{std::move(*modRes)};

    const std::array<rhi::BindGroupLayoutEntry, 3> entries{{
        rhi::BindGroupLayoutEntry::UniformBuffer(0, rhi::ShaderStage::Compute, false, sizeof(GpuRayPickUniforms)),
        rhi::BindGroupLayoutEntry::StorageBuffer(1, rhi::ShaderStage::Compute, true, false, 48),
        rhi::BindGroupLayoutEntry::StorageBuffer(2, rhi::ShaderStage::Compute, false, false, sizeof(GpuRayPickResult)),
    }};
    auto bglRes = device_->CreateBindGroupLayout({
        .label = "GpuRayPick_BindGroupLayout",
        .entries = entries,
    });
    if (!bglRes) {
        Shutdown();
        return std::unexpected(bglRes.error());
    }
    bindGroupLayout_ = std::move(*bglRes);

    const std::array<rhi::BindGroupLayoutHandle, 1> bgls{bindGroupLayout_.Get()};
    auto plRes = device_->CreatePipelineLayout({
        .label = "GpuRayPick_PipelineLayout",
        .bindGroupLayouts = bgls,
    });
    if (!plRes) {
        Shutdown();
        return std::unexpected(plRes.error());
    }
    pipelineLayout_ = std::move(*plRes);

    if (auto pipeRes{CreateComputePipelines(shaderModule.Get())}; !pipeRes) {
        Shutdown();
        return std::unexpected(pipeRes.error());
    }

    auto ubRes = device_->CreateBuffer({
        .label = "GpuRayPick_Uniforms",
        .size = sizeof(GpuRayPickUniforms),
        .usage = rhi::BufferUsage::Uniform | rhi::BufferUsage::CopyDst | rhi::BufferUsage::CpuRing,
    });
    if (!ubRes) {
        Shutdown();
        return std::unexpected(ubRes.error());
    }
    uniformBuffer_ = std::move(*ubRes);
    core::MemoryTracker::Instance().TrackBufferAlloc(sizeof(GpuRayPickUniforms));

    auto resBuf = device_->CreateBuffer({
        .label = "GpuRayPick_Result",
        .size = sizeof(GpuRayPickResult),
        .usage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopyDst | rhi::BufferUsage::CopySrc,
    });
    if (!resBuf) {
        Shutdown();
        return std::unexpected(resBuf.error());
    }
    resultBuffer_ = std::move(*resBuf);
    core::MemoryTracker::Instance().TrackBufferAlloc(sizeof(GpuRayPickResult));

    BGL_LOG_INFO("GpuRayPicker initialized successfully (RHI Compute Parallel Ray Picker)");
    return {};
}

void GpuRayPicker::Dispatch(rhi::CommandEncoder& encoder, rhi::BufferHandle boundsBuffer, uint32_t primitiveCount,
                            const core::Ray& ray, uint64_t boundsGeneration) {
    if (!device_ || !device_->IsValid() || !computePipeline_ || !resolvePipeline_ || !boundsBuffer || !uniformBuffer_ ||
        !resultBuffer_ || primitiveCount == 0) {
        return;
    }

    if (cachedBoundsBuffer_ != boundsBuffer || cachedPrimitiveCount_ != primitiveCount ||
        cachedBoundsGeneration_ != boundsGeneration || !bindGroup_) {
        cachedBoundsBuffer_ = boundsBuffer;
        cachedPrimitiveCount_ = primitiveCount;
        cachedBoundsGeneration_ = boundsGeneration;
        bindGroup_.Reset();

        const std::array<rhi::BindGroupEntry, 3> bgEntries{{
            rhi::BindGroupEntry::Buffer(0, uniformBuffer_.Get(), 0, sizeof(GpuRayPickUniforms)),
            rhi::BindGroupEntry::Buffer(1, boundsBuffer, 0,
                                        static_cast<uint64_t>(primitiveCount) * sizeof(glm::vec4) * 3),
            rhi::BindGroupEntry::Buffer(2, resultBuffer_.Get(), 0, sizeof(GpuRayPickResult)),
        }};
        auto bgRes = device_->CreateBindGroup({
            .label = "GpuRayPick_BindGroup",
            .layout = bindGroupLayout_.Get(),
            .entries = bgEntries,
        });
        if (!bgRes) {
            cachedBoundsBuffer_ = nullptr;
            cachedBoundsGeneration_ = 0;
            return;
        }
        bindGroup_ = std::move(*bgRes);
    }

    GpuRayPickUniforms uniforms{};
    uniforms.rayOrigin = glm::vec4{ray.origin, 10000.0f};
    uniforms.rayDirection = glm::vec4{ray.direction, 0.0f};
    uniforms.primitiveCount = primitiveCount;
    device_->WriteBufferValue(uniformBuffer_.Get(), uniforms, 0);

    GpuRayPickResult initialResult{};
    initialResult.hitNodeIndex = 0xFFFFFFFF;
    initialResult.hitPrimitiveIndex = 0xFFFFFFFF;
    initialResult.hitDistanceBits = 0x7F7FFFFF;
    initialResult.hitFound = 0;
    device_->WriteBufferValue(resultBuffer_.Get(), initialResult, 0);

    const uint32_t workgroups = (primitiveCount / 64u) + ((primitiveCount % 64u) != 0u ? 1u : 0u);

    auto dispatchStage = [&](rhi::ComputePipelineHandle pipeline, std::string_view label) {
        auto pass{encoder.BeginComputePass({.label = label})};
        if (!pass) {
            return;
        }
        pass.SetPipeline(pipeline);
        pass.SetBindGroup(0, bindGroup_.Get());
        pass.Dispatch(workgroups, 1, 1);
        pass.End();
    };

    // Two-pass atomic resolution prevents data races on winning node/primitive indices across workgroups.
    dispatchStage(computePipeline_.Get(), "GpuRayPick_DistancePass");
    dispatchStage(resolvePipeline_.Get(), "GpuRayPick_ResolvePass");
}

} // namespace bgl::gpu
