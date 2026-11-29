/**
 * @file WebGpuCommand.cpp
 * @brief Command stream replay (`RenderPassRecord`, `ComputePassRecord`, copies, query resolves)
 *        and device polling for the WebGPU RHI backend.
 */
#include "rhi/webgpu/WebGpuCommon.hpp"

#if defined(BGL_PLATFORM_NATIVE)

#include <variant>

namespace bgl::rhi::wgpu_backend {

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
                    if (s && d && s->buffer && d->buffer) {
                        wgpuCommandEncoderCopyBufferToBuffer(enc.Get(), s->buffer.Get(), cmdItem.srcOffset,
                                                             d->buffer.Get(), cmdItem.dstOffset, cmdItem.size);
                    }
                },
                [&](const cmd::CopyTextureToTexture& cmdItem) {
                    const auto* s{textures_.Get(cmdItem.src.texture)};
                    const auto* d{textures_.Get(cmdItem.dst.texture)};
                    if (s && d && s->texture && d->texture) {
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
                    if (s && d && s->texture && d->buffer) {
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
    if (device_) {
        wgpuDevicePoll(device_.Get(), wait ? WGPU_TRUE : WGPU_FALSE, nullptr);
    }
}

void WebGpuBackend::ReplayRenderPass(WGPUCommandEncoder enc, const cmd::RenderPassRecord& rec) {
    std::vector<WGPURenderPassColorAttachment> colors(rec.colorAttachments.size());
    for (size_t i{0}; i < rec.colorAttachments.size(); ++i) {
        const auto& src{rec.colorAttachments[i]};
        const auto* tv{textureViews_.Get(src.view)};
        if (!tv || !(*tv)) {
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
            return;
        }
        depthAtt.view = dv->Get();
        depthAtt.depthLoadOp = (d.depthLoadOp == LoadOp::Load) ? WGPULoadOp_Load : WGPULoadOp_Clear;
        depthAtt.depthStoreOp = (d.depthStoreOp == StoreOp::Discard) ? WGPUStoreOp_Discard : WGPUStoreOp_Store;
        depthAtt.depthClearValue = d.depthClearValue;
        depthAtt.depthReadOnly = d.depthReadOnly ? WGPU_TRUE : WGPU_FALSE;
    }

    WGPUPassTimestampWrites tsWrites{WGPU_PASS_TIMESTAMP_WRITES_INIT};
    bool hasTs{false};
    if (rec.timestampWrites.has_value() && caps_.supportsTimestampQueries) {
        if (const auto* qs{querySets_.Get(rec.timestampWrites->querySet)}; qs && *qs) {
            tsWrites.querySet = qs->Get();
            tsWrites.beginningOfPassWriteIndex =
                (rec.timestampWrites->beginningOfPassWriteIndex == kQueryIndexUndefined)
                    ? WGPU_QUERY_SET_INDEX_UNDEFINED
                    : rec.timestampWrites->beginningOfPassWriteIndex;
            tsWrites.endOfPassWriteIndex = (rec.timestampWrites->endOfPassWriteIndex == kQueryIndexUndefined)
                                               ? WGPU_QUERY_SET_INDEX_UNDEFINED
                                               : rec.timestampWrites->endOfPassWriteIndex;
            hasTs = true;
        }
    }

    WGPURenderPassDescriptor rpDesc{WGPU_RENDER_PASS_DESCRIPTOR_INIT};
    rpDesc.label = ToWgpuStr(rec.label);
    rpDesc.colorAttachmentCount = colors.size();
    rpDesc.colorAttachments = colors.empty() ? nullptr : colors.data();
    rpDesc.depthStencilAttachment = hasDepth ? &depthAtt : nullptr;
    rpDesc.timestampWrites = hasTs ? &tsWrites : nullptr;

    WGPURenderPassEncoder pass{wgpuCommandEncoderBeginRenderPass(enc, &rpDesc)};
    if (!pass) {
        return;
    }

    for (const auto& c : rec.commands) {
        std::visit(cmd::Overloaded{
                       [&](const cmd::SetRenderPipeline& item) {
                           if (const auto* rp{renderPipelines_.Get(item.pipeline)}; rp && *rp) {
                               wgpuRenderPassEncoderSetPipeline(pass, rp->Get());
                           }
                       },
                       [&](const cmd::SetBindGroup& item) {
                           if (const auto* bg{bindGroups_.Get(item.group)}; bg && *bg) {
                               wgpuRenderPassEncoderSetBindGroup(
                                   pass, item.index, bg->Get(), item.dynamicOffsetCount,
                                   item.dynamicOffsetCount > 0 ? item.dynamicOffsets.data() : nullptr);
                           }
                       },
                       [&](const cmd::SetVertexBuffer& item) {
                           if (const auto* buf{buffers_.Get(item.buffer)}; buf && buf->buffer) {
                               const uint64_t sz{(item.size == kWholeSize) ? (buf->size - item.offset) : item.size};
                               wgpuRenderPassEncoderSetVertexBuffer(pass, item.slot, buf->buffer.Get(), item.offset,
                                                                    sz);
                           }
                       },
                       [&](const cmd::SetIndexBuffer& item) {
                           if (const auto* buf{buffers_.Get(item.buffer)}; buf && buf->buffer) {
                               const uint64_t sz{(item.size == kWholeSize) ? (buf->size - item.offset) : item.size};
                               const WGPUIndexFormat fmt{(item.format == IndexFormat::Uint16) ? WGPUIndexFormat_Uint16
                                                                                              : WGPUIndexFormat_Uint32};
                               wgpuRenderPassEncoderSetIndexBuffer(pass, buf->buffer.Get(), fmt, item.offset, sz);
                           }
                       },
                       [&](const cmd::SetScissorRect& item) {
                           wgpuRenderPassEncoderSetScissorRect(pass, item.x, item.y, item.width, item.height);
                       },
                       [&](const cmd::Draw& item) {
                           wgpuRenderPassEncoderDraw(pass, item.vertexCount, item.instanceCount, item.firstVertex,
                                                     item.firstInstance);
                       },
                       [&](const cmd::DrawIndexed& item) {
                           wgpuRenderPassEncoderDrawIndexed(pass, item.indexCount, item.instanceCount, item.firstIndex,
                                                            item.baseVertex, item.firstInstance);
                       },
                   },
                   c);
    }

    wgpuRenderPassEncoderEnd(pass);
    wgpuRenderPassEncoderRelease(pass);
}

void WebGpuBackend::ReplayComputePass(WGPUCommandEncoder enc, const cmd::ComputePassRecord& rec) {
    WGPUPassTimestampWrites tsWrites{WGPU_PASS_TIMESTAMP_WRITES_INIT};
    bool hasTs{false};
    if (rec.timestampWrites.has_value() && caps_.supportsTimestampQueries) {
        if (const auto* qs{querySets_.Get(rec.timestampWrites->querySet)}; qs && *qs) {
            tsWrites.querySet = qs->Get();
            tsWrites.beginningOfPassWriteIndex =
                (rec.timestampWrites->beginningOfPassWriteIndex == kQueryIndexUndefined)
                    ? WGPU_QUERY_SET_INDEX_UNDEFINED
                    : rec.timestampWrites->beginningOfPassWriteIndex;
            tsWrites.endOfPassWriteIndex = (rec.timestampWrites->endOfPassWriteIndex == kQueryIndexUndefined)
                                               ? WGPU_QUERY_SET_INDEX_UNDEFINED
                                               : rec.timestampWrites->endOfPassWriteIndex;
            hasTs = true;
        }
    }

    WGPUComputePassDescriptor cpDesc{WGPU_COMPUTE_PASS_DESCRIPTOR_INIT};
    cpDesc.label = ToWgpuStr(rec.label);
    cpDesc.timestampWrites = hasTs ? &tsWrites : nullptr;

    WGPUComputePassEncoder pass{wgpuCommandEncoderBeginComputePass(enc, &cpDesc)};
    if (!pass) {
        return;
    }

    for (const auto& c : rec.commands) {
        std::visit(cmd::Overloaded{
                       [&](const cmd::SetComputePipeline& item) {
                           if (const auto* cp{computePipelines_.Get(item.pipeline)}; cp && *cp) {
                               wgpuComputePassEncoderSetPipeline(pass, cp->Get());
                           }
                       },
                       [&](const cmd::SetBindGroup& item) {
                           if (const auto* bg{bindGroups_.Get(item.group)}; bg && *bg) {
                               wgpuComputePassEncoderSetBindGroup(
                                   pass, item.index, bg->Get(), item.dynamicOffsetCount,
                                   item.dynamicOffsetCount > 0 ? item.dynamicOffsets.data() : nullptr);
                           }
                       },
                       [&](const cmd::Dispatch& item) {
                           wgpuComputePassEncoderDispatchWorkgroups(pass, item.x, item.y, item.z);
                       },
                   },
                   c);
    }

    wgpuComputePassEncoderEnd(pass);
    wgpuComputePassEncoderRelease(pass);
}

} // namespace bgl::rhi::wgpu_backend

#endif // BGL_PLATFORM_NATIVE
