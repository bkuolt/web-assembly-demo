/**
 * @file Device.cpp
 * @brief Runtime RHI backend selection (`Auto`, `Vulkan`, `WebGpu`) and RAII resource factory methods.
 */
#include "rhi/Device.hpp"
#include "core/Log.hpp"
#include <cstdlib>
#include <format>

namespace bgl::rhi {

namespace {

[[nodiscard]] BackendType ResolveRequestedBackend(BackendType preferred) noexcept {
    if (preferred != BackendType::Auto) {
        return preferred;
    }
    if (const char* envVal{std::getenv("BGL_BACKEND")}; envVal != nullptr && *envVal != '\0') {
        if (const auto parsed{core::ParseBackendType(envVal)}; parsed.has_value()) {
            return *parsed;
        }
        BGL_LOG_WARN("Ignoring unrecognized BGL_BACKEND='{}' (expected 'auto', 'vulkan', or 'webgpu')", envVal);
    }
    return BackendType::Auto;
}

template <ResourceHandle H>
[[nodiscard]] core::Result<Unique<H>> WrapHandle(const std::shared_ptr<IDeviceBackend>& backend,
                                                 core::Result<H>&& raw) {
    return std::move(raw).transform(
        [&](H handle) noexcept { return Unique<H>{std::weak_ptr<IDeviceDeleter>{backend}, handle}; });
}

} // namespace

core::Result<Device> Device::Create(const DeviceConfig& config) {
    const BackendType target{ResolveRequestedBackend(config.preferredBackend)};
    DeviceConfig resolvedCfg{config};
    resolvedCfg.preferredBackend = target;

#if defined(BGL_PLATFORM_WASM)
    if (target == BackendType::Vulkan) {
        return std::unexpected("Vulkan backend is not supported on WebAssembly builds");
    }
    auto wgpuRes{CreateWebGpuBackend(resolvedCfg)};
    if (!wgpuRes) {
        return std::unexpected(wgpuRes.error());
    }
    return Device{std::move(*wgpuRes)};
#else
    if (target == BackendType::Vulkan) {
        auto vkRes{CreateVulkanBackend(resolvedCfg)};
        if (!vkRes) {
            return std::unexpected(vkRes.error());
        }
        return Device{std::move(*vkRes)};
    }

    if (target == BackendType::WebGpu) {
        auto wgpuRes{CreateWebGpuBackend(resolvedCfg)};
        if (!wgpuRes) {
            return std::unexpected(wgpuRes.error());
        }
        return Device{std::move(*wgpuRes)};
    }

    // BackendType::Auto: prefer native Vulkan 1.3 on desktop when available, gracefully falling back to WebGPU.
    if (auto vkRes{CreateVulkanBackend(resolvedCfg)}; vkRes.has_value()) {
        BGL_LOG_INFO("RHI selected native Vulkan 1.3 backend ('{}').", (*vkRes)->GetAdapterName());
        return Device{std::move(*vkRes)};
    } else {
        BGL_LOG_INFO("RHI Auto-Selection: Vulkan unavailable ({}), falling back to WebGPU backend.", vkRes.error());
    }

    auto wgpuRes{CreateWebGpuBackend(resolvedCfg)};
    if (!wgpuRes) {
        return std::unexpected(
            std::format("Failed to initialize any RHI graphics backend (WebGPU error: {})", wgpuRes.error()));
    }
    BGL_LOG_INFO("RHI selected WebGPU backend ('{}').", (*wgpuRes)->GetAdapterName());
    return Device{std::move(*wgpuRes)};
#endif
}

const DeviceCapabilities& Device::Capabilities() const noexcept {
    static constexpr DeviceCapabilities kEmptyCaps{};
    return backend_ ? backend_->GetCapabilities() : kEmptyCaps;
}

core::Result<UniqueBuffer> Device::CreateBuffer(const BufferDesc& desc) {
    if (!backend_) {
        return std::unexpected("RHI Device is not initialized");
    }
    return WrapHandle(backend_, backend_->CreateBuffer(desc));
}

core::Result<UniqueTexture> Device::CreateTexture(const TextureDesc& desc) {
    if (!backend_) {
        return std::unexpected("RHI Device is not initialized");
    }
    return WrapHandle(backend_, backend_->CreateTexture(desc));
}

core::Result<UniqueTextureView> Device::CreateTextureView(TextureHandle texture, const TextureViewDesc& desc) {
    if (!backend_) {
        return std::unexpected("RHI Device is not initialized");
    }
    return WrapHandle(backend_, backend_->CreateTextureView(texture, desc));
}

core::Result<UniqueSampler> Device::CreateSampler(const SamplerDesc& desc) {
    if (!backend_) {
        return std::unexpected("RHI Device is not initialized");
    }
    return WrapHandle(backend_, backend_->CreateSampler(desc));
}

core::Result<UniqueShader> Device::CreateShader(const ShaderDesc& desc) {
    if (!backend_) {
        return std::unexpected("RHI Device is not initialized");
    }
    return WrapHandle(backend_, backend_->CreateShader(desc));
}

core::Result<UniqueBindGroupLayout> Device::CreateBindGroupLayout(const BindGroupLayoutDesc& desc) {
    if (!backend_) {
        return std::unexpected("RHI Device is not initialized");
    }
    return WrapHandle(backend_, backend_->CreateBindGroupLayout(desc));
}

core::Result<UniquePipelineLayout> Device::CreatePipelineLayout(const PipelineLayoutDesc& desc) {
    if (!backend_) {
        return std::unexpected("RHI Device is not initialized");
    }
    return WrapHandle(backend_, backend_->CreatePipelineLayout(desc));
}

core::Result<UniqueBindGroup> Device::CreateBindGroup(const BindGroupDesc& desc) {
    if (!backend_) {
        return std::unexpected("RHI Device is not initialized");
    }
    return WrapHandle(backend_, backend_->CreateBindGroup(desc));
}

core::Result<UniqueRenderPipeline> Device::CreateRenderPipeline(const RenderPipelineDesc& desc) {
    if (!backend_) {
        return std::unexpected("RHI Device is not initialized");
    }
    return WrapHandle(backend_, backend_->CreateRenderPipeline(desc));
}

core::Result<UniqueComputePipeline> Device::CreateComputePipeline(const ComputePipelineDesc& desc) {
    if (!backend_) {
        return std::unexpected("RHI Device is not initialized");
    }
    return WrapHandle(backend_, backend_->CreateComputePipeline(desc));
}

core::Result<UniqueQuerySet> Device::CreateQuerySet(const QuerySetDesc& desc) {
    if (!backend_) {
        return std::unexpected("RHI Device is not initialized");
    }
    return WrapHandle(backend_, backend_->CreateQuerySet(desc));
}

} // namespace bgl::rhi
