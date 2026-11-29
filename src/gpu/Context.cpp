/**
 * @file Context.cpp
 * @brief Backend-agnostic GPU Context managing `rhi::Device`, swapchain/headless presentation, and 4x MSAA HDR targets.
 */
#include "gpu/Context.hpp"
#include "core/Log.hpp"
#include "scene/TextureDecoder.hpp"
#include <algorithm>
#include <array>
#include <string_view>
#include <utility>

namespace bgl::gpu {

namespace {

void CreateRenderTarget(rhi::Device& device, uint32_t width, uint32_t height, rhi::Format format,
                        rhi::TextureUsage usage, uint32_t sampleCount, std::string_view label,
                        TextureHandle& outTexture, TextureViewHandle& outView) {
    outView.Reset();
    outTexture.Reset();
    auto texRes{device.CreateTexture({
        .label = label,
        .size = {width, height, 1},
        .mipLevelCount = 1,
        .sampleCount = sampleCount,
        .dimension = rhi::TextureDimension::Tex2D,
        .format = format,
        .usage = usage,
    })};
    if (!texRes) {
        return;
    }
    outTexture = std::move(*texRes);
    if (auto viewRes{device.CreateTextureView(outTexture.Get(), {.label = label})}; viewRes) {
        outView = std::move(*viewRes);
    }
}

[[nodiscard]] bool IsHdrPassTargetCompatible(uint32_t sampleCount, rhi::TextureViewHandle msaaView,
                                             rhi::TextureViewHandle hdrResolveView,
                                             rhi::TextureViewHandle depthView) noexcept {
    if (!depthView || !hdrResolveView) {
        return false;
    }
    return sampleCount <= 1u || static_cast<bool>(msaaView);
}

[[nodiscard]] rhi::RenderPassColorAttachment BuildHdrColorAttachment(uint32_t sampleCount,
                                                                     rhi::TextureViewHandle msaaView,
                                                                     rhi::TextureViewHandle hdrResolveView,
                                                                     rhi::LoadOp loadOp, bool preserveMsaa) noexcept {
    rhi::RenderPassColorAttachment attachment{};
    if (sampleCount > 1u && msaaView && hdrResolveView) {
        attachment.view = msaaView;
        attachment.resolveTarget = hdrResolveView;
        attachment.storeOp = preserveMsaa ? rhi::StoreOp::Store : rhi::StoreOp::Discard;
    } else {
        attachment.view = hdrResolveView;
        attachment.resolveTarget = nullptr;
        attachment.storeOp = rhi::StoreOp::Store;
    }
    attachment.loadOp = loadOp;
    return attachment;
}

} // namespace

Context::Context() = default;

Context::~Context() {
    Shutdown();
}

void Context::Shutdown() noexcept {
    if (!initialized_ && !device_.IsValid()) {
        return;
    }
    AbortFrame();
    headlessSurfaceView_.Reset();
    headlessSurfaceTexture_.Reset();
    hdrResolveView_.Reset();
    hdrResolveTexture_.Reset();
    msaaColorView_.Reset();
    msaaColorTexture_.Reset();
    depthReadView_.Reset();
    depthView_.Reset();
    depthTexture_.Reset();
    device_.Shutdown();
    nativeWindow_ = nullptr;
    initialized_ = false;
    BGL_LOG_INFO("RHI GPU Context cleanly shut down.");
}

bool Context::CreateRenderBuffers() {
    headlessSurfaceView_.Reset();
    headlessSurfaceTexture_.Reset();
    hdrResolveView_.Reset();
    hdrResolveTexture_.Reset();
    msaaColorView_.Reset();
    msaaColorTexture_.Reset();
    depthReadView_.Reset();
    depthView_.Reset();
    depthTexture_.Reset();

    if (!device_.IsValid()) {
        return false;
    }

    if (sampleCount_ > 1u) {
        CreateRenderTarget(device_, width_, height_, rhi::Format::RGBA16Float, rhi::TextureUsage::RenderAttachment,
                           sampleCount_, "HDR_MSAAColorTexture_RGBA16F", msaaColorTexture_, msaaColorView_);
        if (!msaaColorTexture_ || !msaaColorView_) {
            BGL_LOG_ERROR("Failed to create {}x MSAA HDR color render target ({}x{})", sampleCount_, width_, height_);
            return false;
        }
    }

    CreateRenderTarget(device_, width_, height_, rhi::Format::RGBA16Float,
                       rhi::TextureUsage::RenderAttachment | rhi::TextureUsage::TextureBinding |
                           rhi::TextureUsage::CopySrc,
                       1u, "HDR_ResolveTexture_RGBA16F", hdrResolveTexture_, hdrResolveView_);
    if (!hdrResolveTexture_ || !hdrResolveView_) {
        BGL_LOG_ERROR("Failed to create HDR resolve render target ({}x{})", width_, height_);
        return false;
    }

    CreateRenderTarget(device_, width_, height_, rhi::Format::Depth24Plus,
                       rhi::TextureUsage::RenderAttachment | rhi::TextureUsage::TextureBinding, sampleCount_,
                       "DepthBuffer", depthTexture_, depthView_);
    if (!depthTexture_ || !depthView_) {
        BGL_LOG_ERROR("Failed to create Depth24Plus render target ({}x{})", width_, height_);
        return false;
    }

    auto readViewRes{device_.CreateTextureView(depthTexture_.Get(), {
                                                                        .label = "DepthBuffer_ReadOnlyView",
                                                                        .format = rhi::Format::Depth24Plus,
                                                                        .dimension = rhi::TextureViewDimension::View2D,
                                                                        .baseMipLevel = 0,
                                                                        .mipLevelCount = 1,
                                                                        .baseArrayLayer = 0,
                                                                        .arrayLayerCount = 1,
                                                                        .aspect = rhi::TextureAspect::DepthOnly,
                                                                    })};
    if (!readViewRes) {
        BGL_LOG_ERROR("Failed to create read-only depth view ({}x{}): {}", width_, height_, readViewRes.error());
        return false;
    }
    depthReadView_ = std::move(*readViewRes);

    if (nativeWindow_ == nullptr) {
        CreateRenderTarget(device_, width_, height_, format_,
                           rhi::TextureUsage::RenderAttachment | rhi::TextureUsage::TextureBinding |
                               rhi::TextureUsage::CopySrc,
                           1u, "HeadlessSwapchainSurface", headlessSurfaceTexture_, headlessSurfaceView_);
        if (!headlessSurfaceTexture_ || !headlessSurfaceView_) {
            BGL_LOG_ERROR("Failed to create headless presentation target ({}x{})", width_, height_);
            return false;
        }
    }

    BGL_LOG_INFO("RHI HDR Render Buffers created ({}x{}, Color: RGBA16Float, Depth: Depth24Plus, MSAA: {}x)", width_,
                 height_, sampleCount_);
    return true;
}

core::Result<void> Context::Initialize(const ContextConfig& config) {
    Shutdown();
    width_ = std::max(1u, config.width);
    height_ = std::max(1u, config.height);
    sampleCount_ = std::max(1u, config.sampleCount);
    nativeWindow_ = config.nativeWindowHandle;

    BGL_LOG_INFO("Initializing RHI GPU Context (requested backend: {}, MSAA: {}x, headless: {})...",
                 core::GetBackendTypeName(config.backend), sampleCount_, nativeWindow_ == nullptr ? "YES" : "NO");

    auto devRes{rhi::Device::Create({
        .preferredBackend = config.backend,
        .width = width_,
        .height = height_,
        .nativeWindowHandle = nativeWindow_,
        .enableValidation = config.enableValidation,
    })};
    if (!devRes) {
        return std::unexpected(devRes.error());
    }
    device_ = std::move(*devRes);

    const auto& caps{device_.Capabilities()};
    format_ = caps.preferredSurfaceFormat;

    if (caps.supportsBC) {
        scene::TextureDecoder::SetDefaultKtxTarget(scene::KtxTranscodeTarget::Bc7);
    } else if (caps.supportsASTC) {
        scene::TextureDecoder::SetDefaultKtxTarget(scene::KtxTranscodeTarget::Astc4x4);
    } else if (caps.supportsETC2) {
        scene::TextureDecoder::SetDefaultKtxTarget(scene::KtxTranscodeTarget::Etc2Rgba);
    } else {
        scene::TextureDecoder::SetDefaultKtxTarget(scene::KtxTranscodeTarget::Rgba32);
    }

    BGL_LOG_INFO("Active RHI Backend: {} | Adapter: {}", core::GetBackendTypeName(device_.GetBackendType()),
                 device_.GetAdapterName());
    BGL_LOG_INFO("GPU Compression: BC7={} | ASTC_4x4={} | ETC2={} -> KTX2 Target: {}", caps.supportsBC ? "YES" : "NO",
                 caps.supportsASTC ? "YES" : "NO", caps.supportsETC2 ? "YES" : "NO",
                 scene::TextureDecoder::GetKtxTargetName(scene::TextureDecoder::GetDefaultKtxTarget()));
    BGL_LOG_INFO("Desktop RayTracing Capabilities: ComputeBVH={} (StorageSlots={}) | BindlessTextures={} ({} slots) "
                 "| Subgroups={} | TimestampQuery={}",
                 caps.supportsDesktopRayTracing ? "YES" : "NO", caps.maxStorageBuffersPerShaderStage,
                 caps.supportsBindlessTextures ? "YES" : "NO", caps.maxBindingArrayElements,
                 caps.supportsSubgroups ? "YES" : "NO", caps.supportsTimestampQueries ? "YES" : "NO");

    if (!CreateRenderBuffers()) {
        Shutdown();
        return std::unexpected("Failed to allocate RHI HDR/Depth render targets");
    }

    initialized_ = true;
    return {};
}

void Context::Resize(uint32_t width, uint32_t height) {
    if (width == 0 || height == 0) {
        return;
    }
    AbortFrame();
    width_ = width;
    height_ = height;
    if (device_.IsValid() && nativeWindow_ != nullptr) {
        device_.ResizeSurface(width_, height_);
        format_ = device_.Capabilities().preferredSurfaceFormat;
    }
    (void)CreateRenderBuffers();
    BGL_LOG_INFO("RHI Surface resized to {}x{}", width, height);
}

bool Context::PrepareFrame() {
    if (frameActive_) {
        return true;
    }
    if (!initialized_ || !device_.IsValid()) {
        return false;
    }

    if (nativeWindow_ != nullptr) {
        currentView_ = device_.AcquireNextSurfaceView();
    } else {
        currentView_ = headlessSurfaceView_.Get();
    }
    if (!currentView_) {
        return false;
    }

    encoder_.Reset("FrameCommandEncoder");
    frameActive_ = true;
    return true;
}

rhi::RenderPassEncoder Context::BeginFrame() {
    if (!frameActive_ && !PrepareFrame()) {
        return {};
    }
    if (!IsHdrPassTargetCompatible(sampleCount_, msaaColorView_.Get(), hdrResolveView_.Get(), depthView_.Get())) {
        AbortFrame();
        return {};
    }

    rhi::RenderPassColorAttachment colorAttachment{BuildHdrColorAttachment(
        sampleCount_, msaaColorView_.Get(), hdrResolveView_.Get(), rhi::LoadOp::Clear, /*preserveMsaa=*/true)};
    colorAttachment.clearValue = {0.04, 0.06, 0.09, 1.0};

    const std::array<rhi::RenderPassColorAttachment, 1> colorAtts{colorAttachment};
    return encoder_.BeginRenderPass({
        .label = "HDR_SceneRenderPass",
        .colorAttachments = colorAtts,
        .depthAttachment =
            rhi::RenderPassDepthAttachment{
                .view = depthView_.Get(),
                .depthLoadOp = rhi::LoadOp::Clear,
                .depthStoreOp = rhi::StoreOp::Store,
                .depthClearValue = 1.0f,
                .depthReadOnly = false,
            },
    });
}

void Context::SnapshotOpaqueToCopy(rhi::RenderPassEncoder& opaquePass, rhi::TextureHandle opaqueCopyDst, uint32_t copyW,
                                   uint32_t copyH) {
    opaquePass.End();
    if (!frameActive_) {
        return;
    }

    if (hdrResolveTexture_ && opaqueCopyDst && copyW > 0 && copyH > 0) {
        const uint32_t copyWidth{std::min(width_, copyW)};
        const uint32_t copyHeight{std::min(height_, copyH)};
        if (copyWidth > 0 && copyHeight > 0) {
            encoder_.CopyTextureToTexture({.texture = hdrResolveTexture_.Get(), .mipLevel = 0},
                                          {.texture = opaqueCopyDst, .mipLevel = 0}, {copyWidth, copyHeight, 1});
        }
    }
}

rhi::RenderPassEncoder Context::OpenTransparentPass() {
    if (!frameActive_ ||
        !IsHdrPassTargetCompatible(sampleCount_, msaaColorView_.Get(), hdrResolveView_.Get(), depthView_.Get())) {
        return {};
    }

    const rhi::RenderPassColorAttachment colorAttachment{BuildHdrColorAttachment(
        sampleCount_, msaaColorView_.Get(), hdrResolveView_.Get(), rhi::LoadOp::Load, /*preserveMsaa=*/false)};
    const std::array<rhi::RenderPassColorAttachment, 1> colorAtts{colorAttachment};

    return encoder_.BeginRenderPass({
        .label = "HDR_TransparentRenderPass",
        .colorAttachments = colorAtts,
        .depthAttachment =
            rhi::RenderPassDepthAttachment{
                .view = depthView_.Get(),
                .depthLoadOp = rhi::LoadOp::Load,
                .depthStoreOp = rhi::StoreOp::Store,
                .depthReadOnly = false,
            },
    });
}

rhi::RenderPassEncoder Context::BeginTransparentPass(rhi::RenderPassEncoder& opaquePass,
                                                     rhi::TextureHandle opaqueCopyDst, uint32_t copyW, uint32_t copyH) {
    SnapshotOpaqueToCopy(opaquePass, opaqueCopyDst, copyW, copyH);
    return OpenTransparentPass();
}

void Context::FinishHdrPass(rhi::RenderPassEncoder& hdrPass) {
    hdrPass.End();
}

rhi::RenderPassEncoder Context::BeginSwapchainPass() {
    if (!frameActive_ || !currentView_) {
        return {};
    }

    const std::array<rhi::RenderPassColorAttachment, 1> colorAtts{{
        {
            .view = currentView_,
            .resolveTarget = nullptr,
            .loadOp = rhi::LoadOp::Clear,
            .storeOp = rhi::StoreOp::Store,
            .clearValue = {0.05, 0.07, 0.11, 1.0},
        },
    }};
    return encoder_.BeginRenderPass({
        .label = "SwapchainTonemapAndHudPass",
        .colorAttachments = colorAtts,
    });
}

rhi::RenderPassEncoder Context::BeginPostProcessPass(rhi::RenderPassEncoder& hdrPass) {
    FinishHdrPass(hdrPass);
    return BeginSwapchainPass();
}

void Context::AbortFrame() noexcept {
    encoder_.Reset();
    currentView_ = {};
    frameActive_ = false;
    if (device_.IsValid()) {
        device_.DiscardActiveSurfaceView();
    }
}

void Context::EndFrame(rhi::RenderPassEncoder& pass) {
    pass.End();
    if (!frameActive_) {
        return;
    }

    device_.Submit(encoder_);
    if (nativeWindow_ != nullptr) {
        device_.PresentSurface();
    }
    currentView_ = {};
    frameActive_ = false;
}

} // namespace bgl::gpu
