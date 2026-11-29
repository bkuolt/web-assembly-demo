/**
 * @file Skybox.cpp
 * @brief Implementation of HDR Environment Cubemap & Procedural Atmospheric Skybox with 4x MSAA RHI pipeline.
 */
#include "gpu/Skybox.hpp"
#include "core/Log.hpp"
#include "gpu/ShaderManager.hpp"
#include <array>
#include <cmath>
#include <cstring>
#include <glm/gtc/matrix_transform.hpp>
#include <span>
#include <utility>

namespace bgl::gpu {

Skybox::~Skybox() {
    Shutdown();
}

void Skybox::Shutdown() noexcept {
    bindGroup_.Reset();
    fallbackSampler_.Reset();
    fallbackCubeView_.Reset();
    fallbackCubeTexture_.Reset();
    uniformBuffer_.Reset();
    pipeline_.Reset();
    pipelineLayout_.Reset();
    bindGroupLayout_.Reset();
    device_ = nullptr;
    initialized_ = false;
    hasCustomCubemap_ = false;
}

core::Result<void> Skybox::CreateRenderPipeline(rhi::ShaderHandle shaderModule) {
    if (!device_ || !device_->IsValid() || !shaderModule || !pipelineLayout_) {
        return std::unexpected("Cannot create Skybox render pipeline with invalid state");
    }

    const std::array<rhi::ColorTargetState, 1> colorTargets{{
        {
            .format = hdrFormat_,
            .writeMask = rhi::ColorWriteMask::All,
        },
    }};

    const rhi::DepthStencilState depthStencil{
        .format = rhi::Format::Depth24Plus,
        .depthWriteEnabled = false,
        .depthCompare = rhi::CompareOp::LessEqual,
    };

    auto pipeRes = device_->CreateRenderPipeline({
        .label = "SkyboxRenderPipeline",
        .layout = pipelineLayout_.Get(),
        .vertexShader = shaderModule,
        .vertexEntry = "vs_sky",
        .fragmentShader = shaderModule,
        .fragmentEntry = "fs_sky",
        .colorTargets = colorTargets,
        .depthStencil = depthStencil,
        .topology = rhi::Topology::TriangleList,
        .cullMode = rhi::CullMode::None,
        .sampleCount = sampleCount_,
    });
    if (!pipeRes) {
        return std::unexpected(pipeRes.error());
    }
    pipeline_ = std::move(*pipeRes);
    return {};
}

core::Result<void> Skybox::ReloadShader() {
    if (!initialized_ || !device_ || !device_->IsValid() || !pipelineLayout_) {
        return std::unexpected("Skybox not initialized");
    }
    auto modRes{ShaderManager::Instance().LoadAndCompile(device_, "skybox.wgsl", "Skybox_WGSL", true)};
    if (!modRes) {
        return std::unexpected(modRes.error());
    }
    return CreateRenderPipeline(modRes->Get());
}

core::Result<void> Skybox::Initialize(rhi::Device* device, rhi::Format hdrFormat, uint32_t sampleCount) {
    if (!device || !device->IsValid()) {
        return std::unexpected("Cannot initialize Skybox without a valid RHI Device");
    }
    Shutdown();
    device_ = device;
    hdrFormat_ = hdrFormat;
    sampleCount_ = sampleCount;

    auto modRes{ShaderManager::Instance().LoadAndCompile(device_, "skybox.wgsl", "Skybox_WGSL")};
    if (!modRes) {
        Shutdown();
        return std::unexpected(modRes.error());
    }
    ShaderModuleHandle shaderModule{std::move(*modRes)};

    const std::array<rhi::BindGroupLayoutEntry, 3> bglEntries{{
        rhi::BindGroupLayoutEntry::UniformBuffer(0, rhi::ShaderStage::VertexFragment, false, sizeof(SkyboxUniforms)),
        rhi::BindGroupLayoutEntry::Sampler(1, rhi::ShaderStage::Fragment, rhi::SamplerBindingType::Filtering),
        rhi::BindGroupLayoutEntry::Texture(2, rhi::ShaderStage::Fragment, rhi::TextureSampleType::Float,
                                           rhi::TextureViewDimension::ViewCube, false),
    }};
    auto bglRes = device_->CreateBindGroupLayout({
        .label = "SkyboxBindGroupLayout",
        .entries = bglEntries,
    });
    if (!bglRes) {
        Shutdown();
        return std::unexpected(bglRes.error());
    }
    bindGroupLayout_ = std::move(*bglRes);

    const std::array<rhi::BindGroupLayoutHandle, 1> bgls{bindGroupLayout_.Get()};
    auto plRes = device_->CreatePipelineLayout({
        .label = "SkyboxPipelineLayout",
        .bindGroupLayouts = bgls,
    });
    if (!plRes) {
        Shutdown();
        return std::unexpected(plRes.error());
    }
    pipelineLayout_ = std::move(*plRes);

    if (auto pipeRes{CreateRenderPipeline(shaderModule.Get())}; !pipeRes) {
        Shutdown();
        return std::unexpected(pipeRes.error());
    }

    auto ubRes = device_->CreateBuffer({
        .label = "SkyboxUniformBuffer",
        .size = sizeof(SkyboxUniforms),
        .usage = rhi::BufferUsage::Uniform | rhi::BufferUsage::CopyDst | rhi::BufferUsage::CpuRing,
    });
    if (!ubRes) {
        Shutdown();
        return std::unexpected(ubRes.error());
    }
    uniformBuffer_ = std::move(*ubRes);

    auto cubeRes = device_->CreateTexture({
        .label = "SkyboxFallbackCubemap",
        .size = {1, 1, 6},
        .mipLevelCount = 1,
        .sampleCount = 1,
        .dimension = rhi::TextureDimension::Tex2D,
        .format = rhi::Format::RGBA8Unorm,
        .usage = rhi::TextureUsage::TextureBinding | rhi::TextureUsage::CopyDst,
    });
    if (!cubeRes) {
        Shutdown();
        return std::unexpected(cubeRes.error());
    }
    fallbackCubeTexture_ = std::move(*cubeRes);

    std::array<uint8_t, 24> fallbackPixels{};
    for (size_t face{0}; face < 6; ++face) {
        fallbackPixels[face * 4 + 3] = 255u;
    }
    device_->WriteTexture({.texture = fallbackCubeTexture_.Get()}, std::as_bytes(std::span{fallbackPixels}),
                          {.offset = 0, .bytesPerRow = 4, .rowsPerImage = 1}, {1, 1, 6});

    auto cubeViewRes =
        device_->CreateTextureView(fallbackCubeTexture_.Get(), {
                                                                   .label = "SkyboxFallbackCubemapView",
                                                                   .format = rhi::Format::RGBA8Unorm,
                                                                   .dimension = rhi::TextureViewDimension::ViewCube,
                                                                   .baseMipLevel = 0,
                                                                   .mipLevelCount = 1,
                                                                   .baseArrayLayer = 0,
                                                                   .arrayLayerCount = 6,
                                                               });
    if (!cubeViewRes) {
        Shutdown();
        return std::unexpected(cubeViewRes.error());
    }
    fallbackCubeView_ = std::move(*cubeViewRes);

    auto sampRes = device_->CreateSampler({
        .label = "SkyboxFallbackSampler",
        .addressModeU = rhi::AddressMode::ClampToEdge,
        .addressModeV = rhi::AddressMode::ClampToEdge,
        .addressModeW = rhi::AddressMode::ClampToEdge,
        .magFilter = rhi::FilterMode::Linear,
        .minFilter = rhi::FilterMode::Linear,
        .mipmapFilter = rhi::FilterMode::Linear,
        .lodMinClamp = 0.0f,
        .lodMaxClamp = 16.0f,
        .maxAnisotropy = 1,
    });
    if (!sampRes) {
        Shutdown();
        return std::unexpected(sampRes.error());
    }
    fallbackSampler_ = std::move(*sampRes);

    hasCustomCubemap_ = false;
    RebuildBindGroup(fallbackCubeView_.Get(), fallbackSampler_.Get());

    initialized_ = static_cast<bool>(pipeline_) && static_cast<bool>(uniformBuffer_) && static_cast<bool>(bindGroup_);
    if (!initialized_) {
        Shutdown();
        return std::unexpected("Failed to finalize Skybox resources");
    }
    BGL_LOG_INFO("HDR Skybox pipeline initialized successfully (RGBA16Float, 4x MSAA, Sharp/Blurred/Hidden modes)!");
    return {};
}

void Skybox::RebuildBindGroup(rhi::TextureViewHandle cubemapView, rhi::SamplerHandle sampler) {
    if (!device_ || !device_->IsValid() || !bindGroupLayout_ || !uniformBuffer_) {
        return;
    }

    const std::array<rhi::BindGroupEntry, 3> entries{{
        rhi::BindGroupEntry::Buffer(0, uniformBuffer_.Get(), 0, sizeof(SkyboxUniforms)),
        rhi::BindGroupEntry::Sampler(1, sampler ? sampler : fallbackSampler_.Get()),
        rhi::BindGroupEntry::TextureView(2, cubemapView ? cubemapView : fallbackCubeView_.Get()),
    }};

    if (auto bgRes = device_->CreateBindGroup({
            .label = "SkyboxBindGroup",
            .layout = bindGroupLayout_.Get(),
            .entries = entries,
        });
        bgRes) {
        bindGroup_ = std::move(*bgRes);
    }
}

void Skybox::SetEnvironmentCubemap(rhi::TextureViewHandle cubemapView, rhi::SamplerHandle sampler) {
    hasCustomCubemap_ = cubemapView.IsValid();
    RebuildBindGroup(cubemapView, sampler);
}

void Skybox::Render(rhi::RenderPassEncoder& pass, const glm::mat4& viewProj, const glm::vec3& cameraPos,
                    const glm::vec3& sunDir, float solarElevation, uint32_t weatherMode, float weatherIntensity) {
    if (!pass || !device_ || !device_->IsValid() || !initialized_ || !enabled_ || mode_ == SkyboxMode::Hidden) {
        return;
    }

    SkyboxUniforms uniforms{};
    const float det{glm::determinant(viewProj)};
    uniforms.invViewProj = (std::isfinite(det) && std::abs(det) > 1e-12f) ? glm::inverse(viewProj) : glm::mat4{1.0f};
    const float sunLen{glm::length(sunDir)};
    const glm::vec3 safeSun =
        (std::isfinite(sunLen) && sunLen > 1e-4f) ? (sunDir / sunLen) : glm::normalize(glm::vec3{0.35f, 1.0f, 0.25f});
    uniforms.sunDir = glm::vec4{safeSun, std::isfinite(solarElevation) ? solarElevation : 0.5f};
    uniforms.cameraPos = glm::vec4{
        (std::isfinite(cameraPos.x) && std::isfinite(cameraPos.y) && std::isfinite(cameraPos.z)) ? cameraPos
                                                                                                 : glm::vec3{0.0f},
        static_cast<float>(weatherMode)};
    const float blurLod{(mode_ == SkyboxMode::Blurred) ? (blurRoughness_ * 5.0f) : 0.0f};
    uniforms.params = glm::vec4{rotation_, blurLod, hasCustomCubemap_ ? 1.0f : 0.0f,
                                std::isfinite(weatherIntensity) ? weatherIntensity : 0.0f};

    device_->WriteBufferValue(uniformBuffer_.Get(), uniforms, 0);

    pass.SetPipeline(pipeline_.Get());
    pass.SetBindGroup(0, bindGroup_.Get());
    pass.Draw(3, 1, 0, 0);
}

} // namespace bgl::gpu
