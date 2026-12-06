/**
 * @file WebGpuCommand.cpp
 * @brief Command stream replay (`RenderPassRecord`, `ComputePassRecord`, copies, query resolves)
 *        and device polling for the WebGPU RHI backend.
 */
#include "core/Log.hpp"
#include "rhi/webgpu/WebGpuCommon.hpp"

#if defined(BGL_PLATFORM_NATIVE) || defined(BGL_PLATFORM_WASM)

#include <variant>

namespace bgl::rhi::wgpu_backend {

namespace {

bool FillTimestampWrites(const std::optional<PassTimestampWrites>& tw,
                         const SlotPool<WgpuQuerySet, QuerySetTag>& querySets, bool supported,
                         WGPUPassTimestampWrites& out) noexcept {
    if (!tw.has_value() || !supported) {
        return false;
    }
    const auto* qs{querySets.Get(tw->querySet)};
    if (!qs || !(*qs)) {
        return false;
    }
    out = WGPU_PASS_TIMESTAMP_WRITES_INIT;
    out.querySet = qs->Get();
    out.beginningOfPassWriteIndex = (tw->beginningOfPassWriteIndex == kQueryIndexUndefined)
                                        ? WGPU_QUERY_SET_INDEX_UNDEFINED
                                        : tw->beginningOfPassWriteIndex;
    out.endOfPassWriteIndex =
        (tw->endOfPassWriteIndex == kQueryIndexUndefined) ? WGPU_QUERY_SET_INDEX_UNDEFINED : tw->endOfPassWriteIndex;
    return true;
}

} // namespace

void WebGpuBackend::Submit(std::span<const cmd::EncoderCommand> commands, std::string_view label) {
    if (commands.empty() || !device_ || !queue_) {
        return;
    }
    WGPUCommandEncoderDescriptor encDesc{WGPU_COMMAND_ENCODER_DESCRIPTOR_INIT};
    encDesc.label = ToWgpuStr(label);
    WgpuCommandEncoder enc{wgpuDeviceCreateCommandEncoder(device_.Get(), &encDesc)};
    if (!enc) {
        return;
    }

    for (const auto& entry : commands) {
        std::visit(
            cmd::Overloaded{
                [&](const cmd::RenderPassRecord& cmdItem) { ReplayRenderPass(enc.Get(), cmdItem); },
                [&](const cmd::ComputePassRecord& cmdItem) { ReplayComputePass(enc.Get(), cmdItem); },
                [&](const cmd::CopyBufferToBuffer& cmdItem) {
                    const auto* s{buffers_.Get(cmdItem.src)};
                    const auto* d{buffers_.Get(cmdItem.dst)};
                    if (s && d && s->buffer && d->buffer && cmdItem.size > 0 && cmdItem.srcOffset <= s->size &&
                        cmdItem.dstOffset <= d->size && cmdItem.size <= (s->size - cmdItem.srcOffset) &&
                        cmdItem.size <= (d->size - cmdItem.dstOffset)) {
                        wgpuCommandEncoderCopyBufferToBuffer(enc.Get(), s->buffer.Get(), cmdItem.srcOffset,
                                                             d->buffer.Get(), cmdItem.dstOffset, cmdItem.size);
                    }
                },
                [&](const cmd::CopyTextureToTexture& cmdItem) {
                    const auto* s{textures_.Get(cmdItem.src.texture)};
                    const auto* d{textures_.Get(cmdItem.dst.texture)};
                    if (!s || !d || !s->texture || !d->texture) {
                        BGL_LOG_ERROR("WebGpuBackend::CopyTextureToTexture invalid texture handle");
                    } else {
                        WGPUTexelCopyTextureInfo si{WGPU_TEXEL_COPY_TEXTURE_INFO_INIT};
                        si.texture = s->texture.Get();
                        si.mipLevel = cmdItem.src.mipLevel;
                        si.origin = WGPUOrigin3D{cmdItem.src.origin.x, cmdItem.src.origin.y, cmdItem.src.origin.z};
                        si.aspect = ToWgpuAspect(cmdItem.src.aspect);

                        WGPUTexelCopyTextureInfo di{WGPU_TEXEL_COPY_TEXTURE_INFO_INIT};
                        di.texture = d->texture.Get();
                        di.mipLevel = cmdItem.dst.mipLevel;
                        di.origin = WGPUOrigin3D{cmdItem.dst.origin.x, cmdItem.dst.origin.y, cmdItem.dst.origin.z};
                        di.aspect = ToWgpuAspect(cmdItem.dst.aspect);

                        const WGPUExtent3D ext{cmdItem.copySize.width, cmdItem.copySize.height,
                                               cmdItem.copySize.depthOrArrayLayers};
                        wgpuCommandEncoderCopyTextureToTexture(enc.Get(), &si, &di, &ext);
                    }
                },
                [&](const cmd::CopyTextureToBuffer& cmdItem) {
                    const auto* s{textures_.Get(cmdItem.src.texture)};
                    const auto* d{buffers_.Get(cmdItem.dst.buffer)};
                    if (!s || !d || !s->texture || !d->buffer) {
                        BGL_LOG_ERROR("WebGpuBackend::CopyTextureToBuffer invalid handle");
                    } else if ((cmdItem.dst.layout.offset % 4ull) != 0ull ||
                               ((cmdItem.copySize.height > 1u || cmdItem.copySize.depthOrArrayLayers > 1u) &&
                                (cmdItem.dst.layout.bytesPerRow % 256u) != 0u)) {
                        BGL_LOG_ERROR(
                            "WebGpuBackend::CopyTextureToBuffer invalid alignment (offset={}, bytesPerRow={})",
                            cmdItem.dst.layout.offset, cmdItem.dst.layout.bytesPerRow);
                    } else {
                        WGPUTexelCopyTextureInfo si{WGPU_TEXEL_COPY_TEXTURE_INFO_INIT};
                        si.texture = s->texture.Get();
                        si.mipLevel = cmdItem.src.mipLevel;
                        si.origin = WGPUOrigin3D{cmdItem.src.origin.x, cmdItem.src.origin.y, cmdItem.src.origin.z};
                        si.aspect = ToWgpuAspect(cmdItem.src.aspect);

                        WGPUTexelCopyBufferInfo di{WGPU_TEXEL_COPY_BUFFER_INFO_INIT};
                        di.buffer = d->buffer.Get();
                        di.layout.offset = cmdItem.dst.layout.offset;
                        di.layout.bytesPerRow = cmdItem.dst.layout.bytesPerRow;
                        di.layout.rowsPerImage = cmdItem.dst.layout.rowsPerImage;

                        const WGPUExtent3D ext{cmdItem.copySize.width, cmdItem.copySize.height,
                                               cmdItem.copySize.depthOrArrayLayers};
                        wgpuCommandEncoderCopyTextureToBuffer(enc.Get(), &si, &di, &ext);
                    }
                },
                [&](const cmd::ResolveQuerySet& cmdItem) {
                    const auto* qs{querySets_.Get(cmdItem.querySet)};
                    const auto* dst{buffers_.Get(cmdItem.destination)};
                    if (qs && *qs && dst && dst->buffer) {
                        wgpuCommandEncoderResolveQuerySet(enc.Get(), qs->Get(), cmdItem.firstQuery, cmdItem.queryCount,
                                                          dst->buffer.Get(), cmdItem.destinationOffset);
                    }
                },
                [&](const cmd::ClearBuffer& cmdItem) {
                    const auto* dst{buffers_.Get(cmdItem.buffer)};
                    if (!dst || !dst->buffer || cmdItem.offset >= dst->size || (cmdItem.offset % 4ull) != 0ull) {
                        BGL_LOG_ERROR("WebGpuBackend::ClearBuffer invalid buffer or offset");
                        return;
                    }
                    const uint64_t avail{dst->size - cmdItem.offset};
                    const uint64_t sz{(cmdItem.size == kWholeSize) ? avail : std::min(cmdItem.size, avail)};
                    const uint64_t alignedSz{sz & ~uint64_t{3}};
                    if (alignedSz > 0) {
                        wgpuCommandEncoderClearBuffer(enc.Get(), dst->buffer.Get(), cmdItem.offset, alignedSz);
                    }
                },
            },
            entry);
    }

    WgpuCommandBuffer cmdBuf{wgpuCommandEncoderFinish(enc.Get(), nullptr)};
    if (cmdBuf) {
        WGPUCommandBuffer raw{cmdBuf.Get()};
        wgpuQueueSubmit(queue_.Get(), 1, &raw);
    }
}

void WebGpuBackend::Poll(bool wait) noexcept {
#if defined(BGL_PLATFORM_NATIVE)
    if (device_) {
        wgpuDevicePoll(device_.Get(), wait ? WGPU_TRUE : WGPU_FALSE, nullptr);
    }
#else
    (void)wait;
    if (instance_) {
        wgpuInstanceProcessEvents(instance_.Get());
    }
#endif
}

void WebGpuBackend::ReplayRenderPass(WGPUCommandEncoder enc, const cmd::RenderPassRecord& rec) {
    if (rec.colorAttachments.size() > 8u) {
        BGL_LOG_ERROR("WebGpuBackend::ReplayRenderPass exceeded 8 color attachments");
        return;
    }
    std::array<WGPURenderPassColorAttachment, 8> colors{};
    const size_t colorCount{rec.colorAttachments.size()};
    for (size_t i{0}; i < colorCount; ++i) {
        const auto& src{rec.colorAttachments[i]};
        const auto* tv{textureViews_.Get(src.view)};
        if (!tv || !(*tv)) {
            BGL_LOG_ERROR("WebGpuBackend::ReplayRenderPass invalid color attachment view at index {}", i);
            return;
        }
        colors[i] = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
        colors[i].view = tv->Get();
        if (src.resolveTarget.IsValid()) {
            if (const auto* rtv{textureViews_.Get(src.resolveTarget)}; rtv && *rtv) {
                colors[i].resolveTarget = rtv->Get();
            }
        }
        colors[i].depthSlice = WGPU_DEPTH_SLICE_UNDEFINED;
        colors[i].loadOp = (src.loadOp == LoadOp::Load) ? WGPULoadOp_Load : WGPULoadOp_Clear;
        colors[i].storeOp = (src.storeOp == StoreOp::Discard) ? WGPUStoreOp_Discard : WGPUStoreOp_Store;
        colors[i].clearValue = WGPUColor{src.clearValue.r, src.clearValue.g, src.clearValue.b, src.clearValue.a};
    }

    WGPURenderPassDepthStencilAttachment depthAtt{WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT};
    const bool hasDepth{rec.depthAttachment.has_value()};
    if (hasDepth) {
        const auto& d{*rec.depthAttachment};
        const auto* dv{textureViews_.Get(d.view)};
        if (!dv || !(*dv)) {
            BGL_LOG_ERROR("WebGpuBackend::ReplayRenderPass invalid depth attachment view");
            return;
        }
        depthAtt.view = dv->Get();
        depthAtt.depthLoadOp = (d.depthLoadOp == LoadOp::Load) ? WGPULoadOp_Load : WGPULoadOp_Clear;
        depthAtt.depthStoreOp = (d.depthStoreOp == StoreOp::Discard) ? WGPUStoreOp_Discard : WGPUStoreOp_Store;
        depthAtt.depthClearValue = d.depthClearValue;
        depthAtt.depthReadOnly = d.depthReadOnly ? WGPU_TRUE : WGPU_FALSE;
    }

    WGPUPassTimestampWrites tsWrites{WGPU_PASS_TIMESTAMP_WRITES_INIT};
    const bool hasTs{FillTimestampWrites(rec.timestampWrites, querySets_, caps_.supportsTimestampQueries, tsWrites)};

    WGPURenderPassDescriptor rpDesc{WGPU_RENDER_PASS_DESCRIPTOR_INIT};
    rpDesc.label = ToWgpuStr(rec.label);
    rpDesc.colorAttachmentCount = colorCount;
    rpDesc.colorAttachments = (colorCount == 0u) ? nullptr : colors.data();
    rpDesc.depthStencilAttachment = hasDepth ? &depthAtt : nullptr;
    rpDesc.timestampWrites = hasTs ? &tsWrites : nullptr;

    WGPURenderPassEncoder pass{wgpuCommandEncoderBeginRenderPass(enc, &rpDesc)};
    if (!pass) {
        return;
    }

    bool pipelineValid{false};
    for (const auto& c : rec.commands) {
        std::visit(
            cmd::Overloaded{
                [&](const cmd::SetRenderPipeline& item) {
                    if (const auto* rp{renderPipelines_.Get(item.pipeline)}; rp && *rp) {
                        wgpuRenderPassEncoderSetPipeline(pass, rp->Get());
                        pipelineValid = true;
                    } else {
                        pipelineValid = false;
                        BGL_LOG_ERROR("WebGpuBackend::ReplayRenderPass invalid RenderPipelineHandle");
                    }
                },
                [&](const cmd::SetBindGroup& item) {
                    if (const auto* bg{bindGroups_.Get(item.group)}; bg && *bg) {
                        wgpuRenderPassEncoderSetBindGroup(pass, item.index, bg->Get(), item.dynamicOffsetCount,
                                                          item.dynamicOffsetCount > 0 ? item.dynamicOffsets.data()
                                                                                      : nullptr);
                    }
                },
                [&](const cmd::SetVertexBuffer& item) {
                    if (const auto* buf{buffers_.Get(item.buffer)}; buf && buf->buffer && item.offset <= buf->size) {
                        const uint64_t avail{buf->size - item.offset};
                        const uint64_t sz{(item.size == kWholeSize) ? avail : std::min(item.size, avail)};
                        wgpuRenderPassEncoderSetVertexBuffer(pass, item.slot, buf->buffer.Get(), item.offset, sz);
                    }
                },
                [&](const cmd::SetIndexBuffer& item) {
                    if (const auto* buf{buffers_.Get(item.buffer)}; buf && buf->buffer && item.offset <= buf->size) {
                        const uint64_t avail{buf->size - item.offset};
                        const uint64_t sz{(item.size == kWholeSize) ? avail : std::min(item.size, avail)};
                        const WGPUIndexFormat fmt{(item.format == IndexFormat::Uint16) ? WGPUIndexFormat_Uint16
                                                                                       : WGPUIndexFormat_Uint32};
                        wgpuRenderPassEncoderSetIndexBuffer(pass, buf->buffer.Get(), fmt, item.offset, sz);
                    }
                },
                [&](const cmd::SetScissorRect& item) {
                    wgpuRenderPassEncoderSetScissorRect(pass, item.x, item.y, item.width, item.height);
                },
                [&](const cmd::Draw& item) {
                    if (!pipelineValid) {
                        return;
                    }
                    wgpuRenderPassEncoderDraw(pass, item.vertexCount, item.instanceCount, item.firstVertex,
                                              item.firstInstance);
                },
                [&](const cmd::DrawIndexed& item) {
                    if (!pipelineValid) {
                        return;
                    }
                    wgpuRenderPassEncoderDrawIndexed(pass, item.indexCount, item.instanceCount, item.firstIndex,
                                                     item.baseVertex, item.firstInstance);
                },
                [&](const cmd::SetViewport& item) {
                    wgpuRenderPassEncoderSetViewport(pass, item.x, item.y, item.width, item.height, item.minDepth,
                                                     item.maxDepth);
                },
                [&](const cmd::SetBlendConstant& item) {
                    const WGPUColor c{item.color[0], item.color[1], item.color[2], item.color[3]};
                    wgpuRenderPassEncoderSetBlendConstant(pass, &c);
                },
                [&](const cmd::SetStencilReference& item) {
                    wgpuRenderPassEncoderSetStencilReference(pass, item.reference);
                },
                [&](const cmd::DrawIndirect& item) {
                    if (!pipelineValid) {
                        return;
                    }
                    if (const auto* buf{buffers_.Get(item.indirectBuffer)}; buf && buf->buffer &&
                                                                            (item.indirectOffset % 4ull) == 0ull &&
                                                                            item.indirectOffset + 16ull <= buf->size) {
                        wgpuRenderPassEncoderDrawIndirect(pass, buf->buffer.Get(), item.indirectOffset);
                    }
                },
                [&](const cmd::DrawIndexedIndirect& item) {
                    if (!pipelineValid) {
                        return;
                    }
                    if (const auto* buf{buffers_.Get(item.indirectBuffer)}; buf && buf->buffer &&
                                                                            (item.indirectOffset % 4ull) == 0ull &&
                                                                            item.indirectOffset + 20ull <= buf->size) {
                        wgpuRenderPassEncoderDrawIndexedIndirect(pass, buf->buffer.Get(), item.indirectOffset);
                    }
                },
            },
            c);
    }

    wgpuRenderPassEncoderEnd(pass);
    wgpuRenderPassEncoderRelease(pass);
}

void WebGpuBackend::ReplayComputePass(WGPUCommandEncoder enc, const cmd::ComputePassRecord& rec) {
    WGPUPassTimestampWrites tsWrites{WGPU_PASS_TIMESTAMP_WRITES_INIT};
    const bool hasTs{FillTimestampWrites(rec.timestampWrites, querySets_, caps_.supportsTimestampQueries, tsWrites)};

    WGPUComputePassDescriptor cpDesc{WGPU_COMPUTE_PASS_DESCRIPTOR_INIT};
    cpDesc.label = ToWgpuStr(rec.label);
    cpDesc.timestampWrites = hasTs ? &tsWrites : nullptr;

    WGPUComputePassEncoder pass{wgpuCommandEncoderBeginComputePass(enc, &cpDesc)};
    if (!pass) {
        return;
    }

    for (const auto& c : rec.commands) {
        std::visit(
            cmd::Overloaded{
                [&](const cmd::SetComputePipeline& item) {
                    if (const auto* cp{computePipelines_.Get(item.pipeline)}; cp && *cp) {
                        wgpuComputePassEncoderSetPipeline(pass, cp->Get());
                    }
                },
                [&](const cmd::SetBindGroup& item) {
                    if (const auto* bg{bindGroups_.Get(item.group)}; bg && *bg) {
                        wgpuComputePassEncoderSetBindGroup(pass, item.index, bg->Get(), item.dynamicOffsetCount,
                                                           item.dynamicOffsetCount > 0 ? item.dynamicOffsets.data()
                                                                                       : nullptr);
                    }
                },
                [&](const cmd::Dispatch& item) {
                    wgpuComputePassEncoderDispatchWorkgroups(pass, item.x, item.y, item.z);
                },
                [&](const cmd::DispatchIndirect& item) {
                    if (const auto* buf{buffers_.Get(item.indirectBuffer)}; buf && buf->buffer &&
                                                                            (item.indirectOffset % 4ull) == 0ull &&
                                                                            item.indirectOffset + 12ull <= buf->size) {
                        wgpuComputePassEncoderDispatchWorkgroupsIndirect(pass, buf->buffer.Get(), item.indirectOffset);
                    }
                },
            },
            c);
    }

    wgpuComputePassEncoderEnd(pass);
    wgpuComputePassEncoderRelease(pass);
}

} // namespace bgl::rhi::wgpu_backend

#endif // BGL_PLATFORM_NATIVE || BGL_PLATFORM_WASM
