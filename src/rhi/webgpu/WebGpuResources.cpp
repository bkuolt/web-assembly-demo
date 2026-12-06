/**
 * @file WebGpuResources.cpp
 * @brief Buffer, texture, view, sampler, WGSL/SPIR-V shader, and query set allocation,
 *        queue uploads, and readback for the WebGPU RHI backend.
 */
#include "core/Log.hpp"
#include "rhi/webgpu/WebGpuCommon.hpp"

#if defined(BGL_PLATFORM_NATIVE) || defined(BGL_PLATFORM_WASM)

#include <atomic>
#include <cstring>
#include <format>
#include <memory>

namespace bgl::rhi::wgpu_backend {

core::Result<BufferHandle> WebGpuBackend::CreateBuffer(const BufferDesc& desc) {
    const uint64_t rawSize{std::max<uint64_t>(desc.size, desc.initialData.size())};
    const uint64_t alignedSize{std::max<uint64_t>(4ull, (rawSize + 3ull) & ~uint64_t{3})};

    WGPUBufferDescriptor bd{WGPU_BUFFER_DESCRIPTOR_INIT};
    bd.size = alignedSize;
    bd.usage = ToWgpuBufferUsage(desc.usage);
    bd.label = ToWgpuStr(desc.label);
    bd.mappedAtCreation = (!desc.initialData.empty()) ? 1u : 0u;

    WgpuBuffer buf{wgpuDeviceCreateBuffer(device_.Get(), &bd)};
    if (!buf) {
        return std::unexpected(std::format("WebGPU CreateBuffer failed for '{}'", desc.label));
    }
    if (bd.mappedAtCreation) {
        if (void* dst{wgpuBufferGetMappedRange(buf.Get(), 0, alignedSize)}) {
            std::memset(dst, 0, alignedSize);
            std::memcpy(dst, desc.initialData.data(), desc.initialData.size());
        }
        wgpuBufferUnmap(buf.Get());
    }
    return buffers_.Insert(
        BufferRecord{.buffer = std::move(buf), .size = rawSize, .gpuSize = alignedSize, .usage = desc.usage});
}

core::Result<TextureHandle> WebGpuBackend::CreateTexture(const TextureDesc& desc) {
    WGPUTextureDescriptor td{WGPU_TEXTURE_DESCRIPTOR_INIT};
    td.label = ToWgpuStr(desc.label);
    td.usage = ToWgpuTextureUsage(desc.usage);
    td.dimension = ToWgpuTexDim(desc.dimension);
    td.size = WGPUExtent3D{
        std::max(1u, desc.size.width),
        std::max(1u, desc.size.height),
        std::max(1u, desc.size.depthOrArrayLayers),
    };
    td.format = ToWgpuFormat(desc.format);
    td.mipLevelCount = std::max(1u, desc.mipLevelCount);
    td.sampleCount = std::max(1u, desc.sampleCount);

    WgpuTexture tex{wgpuDeviceCreateTexture(device_.Get(), &td)};
    if (!tex) {
        return std::unexpected(std::format("WebGPU CreateTexture failed for '{}'", desc.label));
    }
    return textures_.Insert(TextureRecord{.texture = std::move(tex), .format = desc.format});
}

core::Result<TextureViewHandle> WebGpuBackend::CreateTextureView(TextureHandle texture, const TextureViewDesc& desc) {
    const auto* texRec{textures_.Get(texture)};
    if (!texRec || !texRec->texture) {
        return std::unexpected("WebGPU CreateTextureView called with invalid TextureHandle");
    }
    const bool isDefault{desc.format == Format::Undefined && desc.dimension == TextureViewDimension::Undefined &&
                         desc.baseMipLevel == 0 && desc.mipLevelCount == kRemainingMipLevels &&
                         desc.baseArrayLayer == 0 && desc.arrayLayerCount == kRemainingArrayLayers &&
                         desc.aspect == TextureAspect::All && desc.label.empty()};
    WgpuTextureView view{};
    if (isDefault) {
        view = WgpuTextureView{wgpuTextureCreateView(texRec->texture.Get(), nullptr)};
    } else {
        WGPUTextureViewDescriptor vd{WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT};
        vd.label = ToWgpuStr(desc.label);
        vd.format = ToWgpuFormat(desc.format == Format::Undefined ? texRec->format : desc.format);
        vd.dimension = ToWgpuViewDim(desc.dimension);
        vd.baseMipLevel = desc.baseMipLevel;
        vd.mipLevelCount =
            (desc.mipLevelCount == kRemainingMipLevels) ? WGPU_MIP_LEVEL_COUNT_UNDEFINED : desc.mipLevelCount;
        vd.baseArrayLayer = desc.baseArrayLayer;
        vd.arrayLayerCount =
            (desc.arrayLayerCount == kRemainingArrayLayers) ? WGPU_ARRAY_LAYER_COUNT_UNDEFINED : desc.arrayLayerCount;
        vd.aspect = ToWgpuAspect(desc.aspect);
        view = WgpuTextureView{wgpuTextureCreateView(texRec->texture.Get(), &vd)};
    }
    if (!view) {
        return std::unexpected("WebGPU wgpuTextureCreateView failed");
    }
    return textureViews_.Insert(std::move(view));
}

core::Result<SamplerHandle> WebGpuBackend::CreateSampler(const SamplerDesc& desc) {
    WGPUSamplerDescriptor sd{WGPU_SAMPLER_DESCRIPTOR_INIT};
    sd.label = ToWgpuStr(desc.label);
    sd.addressModeU = ToWgpuAddress(desc.addressModeU);
    sd.addressModeV = ToWgpuAddress(desc.addressModeV);
    sd.addressModeW = ToWgpuAddress(desc.addressModeW);
    sd.magFilter = ToWgpuFilter(desc.magFilter);
    sd.minFilter = ToWgpuFilter(desc.minFilter);
    sd.mipmapFilter = ToWgpuMipFilter(desc.mipmapFilter);
    sd.lodMinClamp = desc.lodMinClamp;
    sd.lodMaxClamp = desc.lodMaxClamp;
    sd.compare = ToWgpuCompare(desc.compare);
    sd.maxAnisotropy = std::max<uint16_t>(1u, desc.maxAnisotropy);

    WgpuSampler samp{wgpuDeviceCreateSampler(device_.Get(), &sd)};
    if (!samp) {
        return std::unexpected("WebGPU wgpuDeviceCreateSampler failed");
    }
    return samplers_.Insert(std::move(samp));
}

core::Result<ShaderHandle> WebGpuBackend::CreateShader(const ShaderDesc& desc) {
    if (desc.wgsl.empty() && desc.spirv.empty()) {
        return std::unexpected(std::format("Empty shader source for '{}'", desc.label));
    }

    if (desc.validate) {
        wgpuDevicePushErrorScope(device_.Get(), WGPUErrorFilter_Validation);
    }

    WGPUShaderModuleDescriptor smDesc{WGPU_SHADER_MODULE_DESCRIPTOR_INIT};
    smDesc.label = ToWgpuStr(desc.label);

    WGPUShaderSourceWGSL wgslDesc{WGPU_SHADER_SOURCE_WGSL_INIT};
#if defined(BGL_PLATFORM_NATIVE)
    WGPUShaderSourceSPIRV spvDesc{WGPU_SHADER_SOURCE_SPIRV_INIT};
#endif
    if (!desc.wgsl.empty()) {
        wgslDesc.chain.sType = WGPUSType_ShaderSourceWGSL;
        wgslDesc.code = ToWgpuStr(desc.wgsl);
        smDesc.nextInChain = &wgslDesc.chain;
    } else {
#if defined(BGL_PLATFORM_NATIVE)
        spvDesc.chain.sType = WGPUSType_ShaderSourceSPIRV;
        spvDesc.codeSize = static_cast<uint32_t>(desc.spirv.size());
        spvDesc.code = desc.spirv.data();
        smDesc.nextInChain = &spvDesc.chain;
#else
        return std::unexpected(
            std::format("SPIR-V shaders are unsupported in browser WebGPU for '{}'; provide WGSL", desc.label));
#endif
    }

    WgpuShaderModule mod{wgpuDeviceCreateShaderModule(device_.Get(), &smDesc)};

    if (desc.validate) {
        const ScopedErrorResult scopeRes{PopValidationScopeBlocking(instance_.Get(), device_.Get())};
        if (!scopeRes.ok) {
            return std::unexpected(
                std::format("WGSL/SPIR-V validation error in '{}': {}", desc.label, scopeRes.message));
        }
    }

    if (!mod) {
        return std::unexpected(std::format("WebGPU CreateShaderModule failed for '{}'", desc.label));
    }
    return shaders_.Insert(std::move(mod));
}

core::Result<QuerySetHandle> WebGpuBackend::CreateQuerySet(const QuerySetDesc& desc) {
    WGPUQuerySetDescriptor qd{WGPU_QUERY_SET_DESCRIPTOR_INIT};
    qd.label = ToWgpuStr(desc.label);
    qd.type = WGPUQueryType_Timestamp;
    qd.count = std::max(1u, desc.count);

    WgpuQuerySet qs{wgpuDeviceCreateQuerySet(device_.Get(), &qd)};
    if (!qs) {
        return std::unexpected("WebGPU CreateQuerySet failed");
    }
    return querySets_.Insert(std::move(qs));
}

ScopedErrorResult PopValidationScopeBlocking(WGPUInstance instance, WGPUDevice device, uint32_t maxPolls) {
    struct PopScopeState {
        std::atomic<bool> done{false};
        WGPUErrorType errorType{WGPUErrorType_NoError};
        std::string message{};
    };
    auto state{std::make_shared<PopScopeState>()};
    auto* holder{new std::shared_ptr<PopScopeState>(state)};
    WGPUPopErrorScopeCallbackInfo popInfo{};
#if defined(BGL_PLATFORM_NATIVE)
    popInfo.mode = WGPUCallbackMode_AllowProcessEvents;
#else
    popInfo.mode = WGPUCallbackMode_WaitAnyOnly;
#endif
    popInfo.userdata1 = holder;
    popInfo.callback = [](WGPUPopErrorScopeStatus status, WGPUErrorType type, WGPUStringView msg, void* ud1, void*) {
        std::unique_ptr<std::shared_ptr<PopScopeState>> owned{static_cast<std::shared_ptr<PopScopeState>*>(ud1)};
        const auto& st{*owned};
        if (status == WGPUPopErrorScopeStatus_Success && type != WGPUErrorType_NoError) {
            st->errorType = type;
            st->message.assign(FromWgpuStr(msg));
        }
        st->done.store(true, std::memory_order_release);
    };
#if defined(BGL_PLATFORM_NATIVE)
    wgpuDevicePopErrorScope(device, popInfo);
    for (uint32_t i{0}; !state->done.load(std::memory_order_acquire) && i < maxPolls; ++i) {
        (void)instance;
        wgpuDevicePoll(device, WGPU_TRUE, nullptr);
    }
#else
    (void)maxPolls;
    WGPUFutureWaitInfo popWait{};
    popWait.future = wgpuDevicePopErrorScope(device, popInfo);
    (void)wgpuInstanceWaitAny(instance, 1u, &popWait, 5'000'000'000ull);
#endif
    if (!state->done.load(std::memory_order_acquire)) {
        return {.ok = false, .message = "PopErrorScope timed out"};
    }
    if (state->errorType != WGPUErrorType_NoError) {
        return {.ok = false, .message = state->message};
    }
    return {.ok = true, .message = {}};
}

void WebGpuBackend::WriteBuffer(BufferHandle dst, uint64_t offset, std::span<const std::byte> data) noexcept {
    const auto* rec{buffers_.Get(dst)};
    if (!rec || !rec->buffer || data.empty() || !queue_) {
        return;
    }
    if ((offset % 4ull) != 0ull) {
        BGL_LOG_ERROR("WebGpuBackend::WriteBuffer rejected unaligned offset={} (size={})", offset, data.size());
        return;
    }
    if (offset + data.size() > rec->size) {
        BGL_LOG_ERROR("WebGpuBackend::WriteBuffer out-of-bounds: offset={} + size={} > bufferSize={}", offset,
                      data.size(), rec->size);
        return;
    }
    const uint64_t alignedLen{data.size() & ~uint64_t{3}};
    if (alignedLen > 0) {
        wgpuQueueWriteBuffer(queue_.Get(), rec->buffer.Get(), offset, data.data(), alignedLen);
    }
    const size_t tail{static_cast<size_t>(data.size() - alignedLen)};
    if (tail > 0) {
        if (offset + data.size() != rec->size || offset + alignedLen + 4ull > rec->gpuSize) {
            BGL_LOG_ERROR("WebGpuBackend::WriteBuffer rejected unaligned mid-buffer tail (offset={}, size={}, buf={})",
                          offset, data.size(), rec->size);
            return;
        }
        std::array<std::byte, 4> pad{};
        std::memcpy(pad.data(), data.data() + alignedLen, tail);
        wgpuQueueWriteBuffer(queue_.Get(), rec->buffer.Get(), offset + alignedLen, pad.data(), 4ull);
    }
}

namespace {

struct BlockInfo {
    uint32_t width{1};
    uint32_t height{1};
    uint32_t bytes{4};
};

[[nodiscard]] constexpr BlockInfo GetFormatBlockInfo(Format fmt) noexcept {
    switch (fmt) {
    case Format::R8Unorm:
        return {1, 1, 1};
    case Format::RG8Unorm:
    case Format::R16Float:
        return {1, 1, 2};
    case Format::RGBA8Unorm:
    case Format::RGBA8UnormSrgb:
    case Format::BGRA8Unorm:
    case Format::BGRA8UnormSrgb:
    case Format::RG16Float:
    case Format::R32Float:
    case Format::R32Uint:
        return {1, 1, 4};
    case Format::RGBA16Float:
    case Format::RG32Float:
        return {1, 1, 8};
    case Format::RGBA32Float:
        return {1, 1, 16};
    case Format::BC7RGBAUnorm:
    case Format::BC7RGBAUnormSrgb:
    case Format::ASTC4x4Unorm:
    case Format::ASTC4x4UnormSrgb:
    case Format::ETC2RGBA8Unorm:
    case Format::ETC2RGBA8UnormSrgb:
        return {4, 4, 16};
    default:
        return {1, 1, 4};
    }
}

} // namespace

void WebGpuBackend::WriteTexture(const TextureWriteInfo& dst, std::span<const std::byte> data,
                                 const TextureDataLayout& layout, const Extent3D& writeSize) noexcept {
    const auto* rec{textures_.Get(dst.texture)};
    if (!rec || !rec->texture || data.empty() || !queue_ || writeSize.width == 0 || writeSize.height == 0 ||
        writeSize.depthOrArrayLayers == 0) {
        return;
    }
    if (layout.offset >= data.size()) {
        return;
    }
    WGPUTexelCopyTextureInfo dstInfo{WGPU_TEXEL_COPY_TEXTURE_INFO_INIT};
    dstInfo.texture = rec->texture.Get();
    dstInfo.mipLevel = dst.mipLevel;
    dstInfo.origin = WGPUOrigin3D{dst.origin.x, dst.origin.y, dst.origin.z};
    dstInfo.aspect = ToWgpuAspect(dst.aspect);

    const BlockInfo blk{GetFormatBlockInfo(rec->format)};
    const uint32_t rowBlocks{(writeSize.height + blk.height - 1u) / blk.height};
    const uint32_t minRowBytes{((writeSize.width + blk.width - 1u) / blk.width) * blk.bytes};
    const uint32_t srcRowBytes{(layout.bytesPerRow > 0u) ? layout.bytesPerRow : minRowBytes};
    const uint32_t srcRowsPerImage{(layout.rowsPerImage > 0u) ? layout.rowsPerImage : rowBlocks};

    const WGPUExtent3D extent{writeSize.width, writeSize.height, writeSize.depthOrArrayLayers};
    if ((srcRowBytes % 256u) == 0u) {
        WGPUTexelCopyBufferLayout bufLayout{WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT};
        bufLayout.offset = layout.offset;
        bufLayout.bytesPerRow = srcRowBytes;
        bufLayout.rowsPerImage = srcRowsPerImage;
        wgpuQueueWriteTexture(queue_.Get(), &dstInfo, data.data(), data.size(), &bufLayout, &extent);
        return;
    }

    const uint32_t dstRowBytes{(srcRowBytes + 255u) & ~uint32_t{255}};
    const uint32_t slices{writeSize.depthOrArrayLayers};
    const size_t totalDstBytes{static_cast<size_t>(dstRowBytes) * srcRowsPerImage * slices};
    std::vector<std::byte> staged(totalDstBytes, std::byte{0});

    const std::byte* srcBase{data.data() + layout.offset};
    const size_t availBytes{data.size() - static_cast<size_t>(layout.offset)};
    for (uint32_t z{0}; z < slices; ++z) {
        for (uint32_t y{0}; y < rowBlocks; ++y) {
            const size_t srcOff{(static_cast<size_t>(z) * srcRowsPerImage + y) * srcRowBytes};
            if (srcOff + minRowBytes > availBytes) {
                break;
            }
            const size_t dstOff{(static_cast<size_t>(z) * srcRowsPerImage + y) * dstRowBytes};
            std::memcpy(staged.data() + dstOff, srcBase + srcOff, minRowBytes);
        }
    }

    WGPUTexelCopyBufferLayout bufLayout{WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT};
    bufLayout.offset = 0;
    bufLayout.bytesPerRow = dstRowBytes;
    bufLayout.rowsPerImage = srcRowsPerImage;
    wgpuQueueWriteTexture(queue_.Get(), &dstInfo, staged.data(), staged.size(), &bufLayout, &extent);
}

void WebGpuBackend::MapReadAsync(BufferHandle buffer, uint64_t offset, uint64_t size, ReadbackCallback callback) {
    auto* rec{buffers_.Get(buffer)};
    if (!rec || !rec->buffer || offset >= rec->size || !HasFlag(rec->usage, BufferUsage::MapRead)) {
        if (callback) {
            callback(false, {});
        }
        return;
    }
    const uint64_t readSize{(size == kWholeSize) ? (rec->size - offset) : std::min(size, rec->size - offset)};
    if (readSize == 0 || (offset % 8ull) != 0ull || (readSize % 4ull) != 0ull) {
        BGL_LOG_ERROR("WebGpuBackend::MapReadAsync invalid alignment/size (offset={}, readSize={})", offset, readSize);
        if (callback) {
            callback(false, {});
        }
        return;
    }
    struct AsyncCtx {
        WGPUBuffer buf{nullptr};
        uint64_t offset{0};
        uint64_t size{0};
        ReadbackCallback cb{};
        ~AsyncCtx() {
            if (buf) {
                wgpuBufferRelease(buf);
            }
        }
    };
    wgpuBufferAddRef(rec->buffer.Get());
    auto* ctx{new AsyncCtx{.buf = rec->buffer.Get(), .offset = offset, .size = readSize, .cb = std::move(callback)}};

    WGPUBufferMapCallbackInfo cbInfo{};
#if defined(BGL_PLATFORM_NATIVE)
    cbInfo.mode = WGPUCallbackMode_AllowProcessEvents;
#else
    cbInfo.mode = WGPUCallbackMode_AllowSpontaneous;
#endif
    cbInfo.userdata1 = ctx;
    cbInfo.callback = [](WGPUMapAsyncStatus status, WGPUStringView, void* ud1, void*) {
        std::unique_ptr<AsyncCtx> owned{static_cast<AsyncCtx*>(ud1)};
        if (status == WGPUMapAsyncStatus_Success && owned->buf) {
            const auto* ptr{
                static_cast<const std::byte*>(wgpuBufferGetConstMappedRange(owned->buf, owned->offset, owned->size))};
            if (ptr && owned->cb) {
                owned->cb(true, std::span<const std::byte>{ptr, static_cast<size_t>(owned->size)});
            } else if (owned->cb) {
                owned->cb(false, {});
            }
            wgpuBufferUnmap(owned->buf);
        } else if (owned->cb) {
            owned->cb(false, {});
        }
    };
    wgpuBufferMapAsync(rec->buffer.Get(), WGPUMapMode_Read, offset, readSize, cbInfo);
}

core::Result<void> WebGpuBackend::ReadBufferSync(BufferHandle buffer, uint64_t offset, std::span<std::byte> out) {
    if (out.empty()) {
        return {};
    }
    struct SyncReadState {
        std::atomic<bool> ok{false};
        std::atomic<bool> done{false};
        std::vector<std::byte> scratch{};
    };
    auto syncSt{std::make_shared<SyncReadState>()};
    syncSt->scratch.resize(out.size());
    MapReadAsync(buffer, offset, out.size(),
                 [syncSt, sz = out.size()](bool success, std::span<const std::byte> mapped) {
                     if (success && mapped.size() >= sz) {
                         std::memcpy(syncSt->scratch.data(), mapped.data(), sz);
                         syncSt->ok.store(true, std::memory_order_release);
                     }
                     syncSt->done.store(true, std::memory_order_release);
                 });
    for (int i{0}; !syncSt->done.load(std::memory_order_acquire) && i < 2000; ++i) {
#if defined(BGL_PLATFORM_NATIVE)
        wgpuDevicePoll(device_.Get(), WGPU_TRUE, nullptr);
#else
        wgpuInstanceProcessEvents(instance_.Get());
#endif
    }
    if (!syncSt->done.load(std::memory_order_acquire) || !syncSt->ok.load(std::memory_order_acquire)) {
        return std::unexpected("WebGPU ReadBufferSync failed");
    }
    std::memcpy(out.data(), syncSt->scratch.data(), out.size());
    return {};
}

void WebGpuBackend::DestroyBuffer(BufferHandle h) noexcept {
    (void)buffers_.Remove(h);
}

void WebGpuBackend::DestroyTexture(TextureHandle h) noexcept {
    (void)textures_.Remove(h);
}

void WebGpuBackend::DestroyTextureView(TextureViewHandle h) noexcept {
    (void)textureViews_.Remove(h);
}

void WebGpuBackend::DestroySampler(SamplerHandle h) noexcept {
    (void)samplers_.Remove(h);
}

void WebGpuBackend::DestroyShader(ShaderHandle h) noexcept {
    (void)shaders_.Remove(h);
}

void WebGpuBackend::DestroyBindGroupLayout(BindGroupLayoutHandle h) noexcept {
    (void)bindGroupLayouts_.Remove(h);
}

void WebGpuBackend::DestroyPipelineLayout(PipelineLayoutHandle h) noexcept {
    (void)pipelineLayouts_.Remove(h);
}

void WebGpuBackend::DestroyBindGroup(BindGroupHandle h) noexcept {
    (void)bindGroups_.Remove(h);
}

void WebGpuBackend::DestroyRenderPipeline(RenderPipelineHandle h) noexcept {
    (void)renderPipelines_.Remove(h);
}

void WebGpuBackend::DestroyComputePipeline(ComputePipelineHandle h) noexcept {
    (void)computePipelines_.Remove(h);
}

void WebGpuBackend::DestroyQuerySet(QuerySetHandle h) noexcept {
    (void)querySets_.Remove(h);
}

} // namespace bgl::rhi::wgpu_backend

#endif // BGL_PLATFORM_NATIVE || BGL_PLATFORM_WASM
