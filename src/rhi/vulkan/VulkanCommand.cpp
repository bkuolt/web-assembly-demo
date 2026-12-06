/**
 * @file VulkanCommand.cpp
 * @brief Command stream replay, automatic per-subresource Synchronization2 barrier insertion,
 *        and Dynamic Rendering pass execution for the native Vulkan 1.3 RHI backend.
 */
#include "core/Log.hpp"
#include "rhi/vulkan/VulkanCommon.hpp"

#if defined(BGL_PLATFORM_NATIVE)

namespace bgl::rhi::vk_backend {

namespace {

/// Tracks staged bind groups per pass and flushes only descriptor sets compatible with the active pipeline layout.
struct StagedBindGroupState {
    vk::PipelineLayout activeLayout{};
    const std::vector<BindGroupLayoutHandle>* activeSetLayouts{nullptr};
    std::array<cmd::SetBindGroup, 4> staged{};
    std::array<bool, 4> hasStaged{false, false, false, false};
    std::array<bool, 4> dirty{false, false, false, false};

    void SetPipeline(vk::PipelineLayout layout, const std::vector<BindGroupLayoutHandle>& setLayouts) {
        if (activeLayout != layout) {
            activeLayout = layout;
            for (size_t i{0}; i < dirty.size(); ++i) {
                if (hasStaged[i]) {
                    dirty[i] = true;
                }
            }
        }
        activeSetLayouts = &setLayouts;
    }

    void Stage(const cmd::SetBindGroup& item) {
        if (item.index < staged.size()) {
            staged[item.index] = item;
            hasStaged[item.index] = true;
            dirty[item.index] = true;
        }
    }

    void Flush(vk::CommandBuffer cb, vk::PipelineBindPoint bindPoint,
               const SlotPool<VkBindGroupRecord, BindGroupTag>& bindGroups) {
        if (!activeLayout || !activeSetLayouts) {
            return;
        }
        const size_t limit{std::min(staged.size(), activeSetLayouts->size())};
        for (size_t i{0}; i < limit; ++i) {
            if (!dirty[i] || !hasStaged[i]) {
                continue;
            }
            if (const auto* bgRec{bindGroups.Get(staged[i].group)};
                bgRec && bgRec->set && bgRec->layout == (*activeSetLayouts)[i]) {
                cb.bindDescriptorSets(bindPoint, activeLayout, staged[i].index, 1, &bgRec->set,
                                      staged[i].dynamicOffsetCount,
                                      staged[i].dynamicOffsetCount > 0 ? staged[i].dynamicOffsets.data() : nullptr);
                dirty[i] = false;
            }
        }
    }
};

void WriteTimestampAtStage(vk::CommandBuffer cb, const VkQuerySetRecord* poolRec, uint32_t queryIdx,
                           vk::PipelineStageFlags2 stage) {
    if (poolRec && poolRec->pool && queryIdx != kQueryIndexUndefined && queryIdx < poolRec->count) {
        cb.resetQueryPool(poolRec->pool, queryIdx, 1);
        cb.writeTimestamp2(stage, poolRec->pool, queryIdx);
    }
}

} // namespace

void VulkanBackend::TransitionImageSubresources(vk::CommandBuffer cmd, VkTextureRecord& texRec,
                                                vk::ImageAspectFlags aspectMask, uint32_t baseMip, uint32_t mipCount,
                                                uint32_t baseLayer, uint32_t layerCount, vk::ImageLayout newLayout) {
    if (!texRec.image || mipCount == 0 || layerCount == 0) {
        return;
    }
    const uint32_t maxMip{std::min(texRec.mipLevels, baseMip + mipCount)};
    const uint32_t maxLayer{std::min(texRec.arrayLayers, baseLayer + layerCount)};

    std::vector<vk::ImageMemoryBarrier2> barriers{};
    for (uint32_t layer{baseLayer}; layer < maxLayer; ++layer) {
        for (uint32_t mip{baseMip}; mip < maxMip; ++mip) {
            const vk::ImageLayout oldLayout{texRec.GetLayout(mip, layer)};
            const bool writeToWrite{oldLayout == newLayout &&
                                    (newLayout == vk::ImageLayout::eGeneral ||
                                     newLayout == vk::ImageLayout::eColorAttachmentOptimal ||
                                     newLayout == vk::ImageLayout::eDepthStencilAttachmentOptimal)};
            if (oldLayout == newLayout && !writeToWrite) {
                continue;
            }

            barriers.push_back(vk::ImageMemoryBarrier2{
                .srcStageMask = vk::PipelineStageFlagBits2::eAllCommands,
                .srcAccessMask = vk::AccessFlagBits2::eMemoryWrite | vk::AccessFlagBits2::eMemoryRead,
                .dstStageMask = vk::PipelineStageFlagBits2::eAllCommands,
                .dstAccessMask = vk::AccessFlagBits2::eMemoryRead | vk::AccessFlagBits2::eMemoryWrite,
                .oldLayout = oldLayout,
                .newLayout = newLayout,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = texRec.image,
                .subresourceRange =
                    {
                        .aspectMask = aspectMask,
                        .baseMipLevel = mip,
                        .levelCount = 1,
                        .baseArrayLayer = layer,
                        .layerCount = 1,
                    },
            });
            texRec.SetLayout(mip, layer, newLayout);
        }
    }

    if (!barriers.empty()) {
        const vk::DependencyInfo depInfo{
            .imageMemoryBarrierCount = static_cast<uint32_t>(barriers.size()),
            .pImageMemoryBarriers = barriers.data(),
        };
        cmd.pipelineBarrier2(&depInfo);
    }
}

void VulkanBackend::TransitionTextureView(vk::CommandBuffer cmd, TextureViewHandle viewHandle,
                                          vk::ImageLayout newLayout) {
    const auto* tvRec{textureViews_.Get(viewHandle)};
    if (!tvRec || !tvRec->view) {
        return;
    }
    auto* texRec{textures_.Get(tvRec->texture)};
    if (!texRec || !texRec->image) {
        return;
    }
    TransitionImageSubresources(cmd, *texRec, tvRec->aspectMask, tvRec->baseMipLevel, tvRec->mipLevelCount,
                                tvRec->baseArrayLayer, tvRec->arrayLayerCount, newLayout);
}

void VulkanBackend::ReplayRenderPass(vk::CommandBuffer cmd, const cmd::RenderPassRecord& rec) {
    // 1. Pre-pass barrier: transition all sampled/storage textures referenced by bound descriptor sets
    for (const auto& c : rec.commands) {
        if (const auto* sbg{std::get_if<cmd::SetBindGroup>(&c)}) {
            if (const auto* bgRec{bindGroups_.Get(sbg->group)}) {
                for (const auto& tr : bgRec->textureTransitions) {
                    TransitionTextureView(cmd, tr.view, tr.requiredLayout);
                }
            }
        }
    }

    // 2. Transition color, resolve, and depth attachments, and determine render area extent
    uint32_t renderWidth{width_};
    uint32_t renderHeight{height_};
    bool extentSet{false};

    auto updateExtentFromView = [&](const VkTextureViewRecord& tvRec) {
        if (extentSet) {
            return;
        }
        if (const auto* texRec{textures_.Get(tvRec.texture)}) {
            renderWidth = std::max(1u, texRec->size.width >> tvRec.baseMipLevel);
            renderHeight = std::max(1u, texRec->size.height >> tvRec.baseMipLevel);
            extentSet = true;
        }
    };

    std::vector<vk::RenderingAttachmentInfo> colorAttachments{};
    colorAttachments.reserve(rec.colorAttachments.size());
    for (const auto& src : rec.colorAttachments) {
        const auto* tvRec{textureViews_.Get(src.view)};
        if (!tvRec || !tvRec->view) {
            return;
        }
        updateExtentFromView(*tvRec);
        TransitionTextureView(cmd, src.view, vk::ImageLayout::eColorAttachmentOptimal);

        vk::RenderingAttachmentInfo attInfo{
            .imageView = tvRec->view,
            .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
            .loadOp = (src.loadOp == LoadOp::Load) ? vk::AttachmentLoadOp::eLoad : vk::AttachmentLoadOp::eClear,
            .storeOp =
                (src.storeOp == StoreOp::Discard) ? vk::AttachmentStoreOp::eDontCare : vk::AttachmentStoreOp::eStore,
            .clearValue = vk::ClearValue{vk::ClearColorValue{std::array<float, 4>{
                static_cast<float>(src.clearValue.r),
                static_cast<float>(src.clearValue.g),
                static_cast<float>(src.clearValue.b),
                static_cast<float>(src.clearValue.a),
            }}},
        };

        if (src.resolveTarget.IsValid()) {
            if (const auto* rtvRec{textureViews_.Get(src.resolveTarget)}; rtvRec && rtvRec->view) {
                TransitionTextureView(cmd, src.resolveTarget, vk::ImageLayout::eColorAttachmentOptimal);
                attInfo.resolveMode = vk::ResolveModeFlagBits::eAverage;
                attInfo.resolveImageView = rtvRec->view;
                attInfo.resolveImageLayout = vk::ImageLayout::eColorAttachmentOptimal;
            }
        }
        colorAttachments.push_back(attInfo);
    }

    vk::RenderingAttachmentInfo depthAttachment{};
    const bool hasDepth{rec.depthAttachment.has_value()};
    if (hasDepth) {
        const auto& d{*rec.depthAttachment};
        const auto* dvRec{textureViews_.Get(d.view)};
        if (!dvRec || !dvRec->view) {
            return;
        }
        updateExtentFromView(*dvRec);
        const vk::ImageLayout depthLayout{d.depthReadOnly ? vk::ImageLayout::eDepthStencilReadOnlyOptimal
                                                          : vk::ImageLayout::eDepthStencilAttachmentOptimal};
        TransitionTextureView(cmd, d.view, depthLayout);

        depthAttachment = vk::RenderingAttachmentInfo{
            .imageView = dvRec->view,
            .imageLayout = depthLayout,
            .loadOp = (d.depthLoadOp == LoadOp::Load) ? vk::AttachmentLoadOp::eLoad : vk::AttachmentLoadOp::eClear,
            .storeOp =
                (d.depthStoreOp == StoreOp::Discard) ? vk::AttachmentStoreOp::eDontCare : vk::AttachmentStoreOp::eStore,
            .clearValue = vk::ClearValue{.depthStencil = vk::ClearDepthStencilValue{d.depthClearValue, 0u}},
        };
    }

    const vk::MemoryBarrier2 memBarrier{
        .srcStageMask = vk::PipelineStageFlagBits2::eAllCommands,
        .srcAccessMask = vk::AccessFlagBits2::eMemoryWrite,
        .dstStageMask = vk::PipelineStageFlagBits2::eAllCommands,
        .dstAccessMask = vk::AccessFlagBits2::eMemoryRead | vk::AccessFlagBits2::eMemoryWrite,
    };
    const vk::DependencyInfo memDep{.memoryBarrierCount = 1, .pMemoryBarriers = &memBarrier};
    cmd.pipelineBarrier2(&memDep);

    const VkQuerySetRecord* tsPoolRec{nullptr};
    if (rec.timestampWrites.has_value() && caps_.supportsTimestampQueries) {
        tsPoolRec = querySets_.Get(rec.timestampWrites->querySet);
        WriteTimestampAtStage(cmd, tsPoolRec, rec.timestampWrites->beginningOfPassWriteIndex,
                              vk::PipelineStageFlagBits2::eTopOfPipe);
    }

    const vk::RenderingInfo renderingInfo{
        .renderArea = {.offset = {0, 0}, .extent = {renderWidth, renderHeight}},
        .layerCount = 1,
        .colorAttachmentCount = static_cast<uint32_t>(colorAttachments.size()),
        .pColorAttachments = colorAttachments.empty() ? nullptr : colorAttachments.data(),
        .pDepthAttachment = hasDepth ? &depthAttachment : nullptr,
    };
    cmd.beginRendering(&renderingInfo);

    const vk::Viewport viewport{
        .x = 0.0f,
        .y = 0.0f,
        .width = static_cast<float>(renderWidth),
        .height = static_cast<float>(renderHeight),
        .minDepth = 0.0f,
        .maxDepth = 1.0f,
    };
    const vk::Rect2D defaultScissor{
        .offset = {0, 0},
        .extent = {renderWidth, renderHeight},
    };
    cmd.setViewport(0, 1, &viewport);
    cmd.setScissor(0, 1, &defaultScissor);

    StagedBindGroupState bgState{};

    for (const auto& c : rec.commands) {
        std::visit(cmd::Overloaded{
                       [&](const cmd::SetRenderPipeline& item) {
                           if (const auto* rpRec{renderPipelines_.Get(item.pipeline)}; rpRec && rpRec->pipeline) {
                               cmd.bindPipeline(vk::PipelineBindPoint::eGraphics, rpRec->pipeline);
                               bgState.SetPipeline(rpRec->pipelineLayout, rpRec->setLayouts);
                           }
                       },
                       [&](const cmd::SetBindGroup& item) { bgState.Stage(item); },
                       [&](const cmd::SetVertexBuffer& item) {
                           if (const auto* bufRec{buffers_.Get(item.buffer)};
                               bufRec && bufRec->buffer && item.offset <= bufRec->size) {
                               const vk::DeviceSize offset{item.offset};
                               cmd.bindVertexBuffers(item.slot, 1, &bufRec->buffer, &offset);
                           }
                       },
                       [&](const cmd::SetIndexBuffer& item) {
                           if (const auto* bufRec{buffers_.Get(item.buffer)};
                               bufRec && bufRec->buffer && item.offset <= bufRec->size) {
                               const vk::IndexType idxType{(item.format == IndexFormat::Uint16)
                                                               ? vk::IndexType::eUint16
                                                               : vk::IndexType::eUint32};
                               cmd.bindIndexBuffer(bufRec->buffer, item.offset, idxType);
                           }
                       },
                       [&](const cmd::SetScissorRect& item) {
                           const vk::Rect2D sc{
                               .offset = {static_cast<int32_t>(item.x), static_cast<int32_t>(item.y)},
                               .extent = {item.width, item.height},
                           };
                           cmd.setScissor(0, 1, &sc);
                       },
                       [&](const cmd::Draw& item) {
                           bgState.Flush(cmd, vk::PipelineBindPoint::eGraphics, bindGroups_);
                           cmd.draw(item.vertexCount, item.instanceCount, item.firstVertex, item.firstInstance);
                       },
                       [&](const cmd::DrawIndexed& item) {
                           bgState.Flush(cmd, vk::PipelineBindPoint::eGraphics, bindGroups_);
                           cmd.drawIndexed(item.indexCount, item.instanceCount, item.firstIndex, item.baseVertex,
                                           item.firstInstance);
                       },
                       [&](const cmd::SetViewport& item) {
                           const vk::Viewport vp{item.x, item.y, item.width, item.height, item.minDepth, item.maxDepth};
                           cmd.setViewport(0, 1, &vp);
                       },
                       [&](const cmd::SetBlendConstant&) {
                           // Dynamic blend constants are not enabled in VulkanPipelines; no-op to satisfy spec.
                       },
                       [&](const cmd::SetStencilReference&) {
                           // Dynamic stencil reference is not enabled in VulkanPipelines; no-op to satisfy spec.
                       },
                       [&](const cmd::DrawIndirect& item) {
                           if (const auto* buf{buffers_.Get(item.indirectBuffer)}; buf && buf->buffer) {
                               bgState.Flush(cmd, vk::PipelineBindPoint::eGraphics, bindGroups_);
                               cmd.drawIndirect(buf->buffer, item.indirectOffset, 1, 0);
                           }
                       },
                       [&](const cmd::DrawIndexedIndirect& item) {
                           if (const auto* buf{buffers_.Get(item.indirectBuffer)}; buf && buf->buffer) {
                               bgState.Flush(cmd, vk::PipelineBindPoint::eGraphics, bindGroups_);
                               cmd.drawIndexedIndirect(buf->buffer, item.indirectOffset, 1, 0);
                           }
                       },
                   },
                   c);
    }

    cmd.endRendering();

    if (rec.timestampWrites.has_value()) {
        WriteTimestampAtStage(cmd, tsPoolRec, rec.timestampWrites->endOfPassWriteIndex,
                              vk::PipelineStageFlagBits2::eBottomOfPipe);
    }
}

void VulkanBackend::ReplayComputePass(vk::CommandBuffer cmd, const cmd::ComputePassRecord& rec) {
    for (const auto& c : rec.commands) {
        if (const auto* sbg{std::get_if<cmd::SetBindGroup>(&c)}) {
            if (const auto* bgRec{bindGroups_.Get(sbg->group)}) {
                for (const auto& tr : bgRec->textureTransitions) {
                    TransitionTextureView(cmd, tr.view, tr.requiredLayout);
                }
            }
        }
    }

    const vk::MemoryBarrier2 memBarrier{
        .srcStageMask = vk::PipelineStageFlagBits2::eAllCommands,
        .srcAccessMask = vk::AccessFlagBits2::eMemoryWrite,
        .dstStageMask = vk::PipelineStageFlagBits2::eComputeShader,
        .dstAccessMask = vk::AccessFlagBits2::eMemoryRead | vk::AccessFlagBits2::eMemoryWrite,
    };
    const vk::DependencyInfo memDep{.memoryBarrierCount = 1, .pMemoryBarriers = &memBarrier};
    cmd.pipelineBarrier2(&memDep);

    const VkQuerySetRecord* tsPoolRec{nullptr};
    if (rec.timestampWrites.has_value() && caps_.supportsTimestampQueries) {
        tsPoolRec = querySets_.Get(rec.timestampWrites->querySet);
        WriteTimestampAtStage(cmd, tsPoolRec, rec.timestampWrites->beginningOfPassWriteIndex,
                              vk::PipelineStageFlagBits2::eTopOfPipe);
    }

    StagedBindGroupState bgState{};

    for (const auto& c : rec.commands) {
        std::visit(cmd::Overloaded{
                       [&](const cmd::SetComputePipeline& item) {
                           if (const auto* cpRec{computePipelines_.Get(item.pipeline)}; cpRec && cpRec->pipeline) {
                               cmd.bindPipeline(vk::PipelineBindPoint::eCompute, cpRec->pipeline);
                               bgState.SetPipeline(cpRec->pipelineLayout, cpRec->setLayouts);
                           }
                       },
                       [&](const cmd::SetBindGroup& item) { bgState.Stage(item); },
                       [&](const cmd::Dispatch& item) {
                           bgState.Flush(cmd, vk::PipelineBindPoint::eCompute, bindGroups_);
                           cmd.dispatch(item.x, item.y, item.z);
                           cmd.pipelineBarrier2(&memDep);
                       },
                       [&](const cmd::DispatchIndirect& item) {
                           if (const auto* buf{buffers_.Get(item.indirectBuffer)}; buf && buf->buffer) {
                               bgState.Flush(cmd, vk::PipelineBindPoint::eCompute, bindGroups_);
                               cmd.dispatchIndirect(buf->buffer, item.indirectOffset);
                               cmd.pipelineBarrier2(&memDep);
                           }
                       },
                   },
                   c);
    }

    if (rec.timestampWrites.has_value()) {
        WriteTimestampAtStage(cmd, tsPoolRec, rec.timestampWrites->endOfPassWriteIndex,
                              vk::PipelineStageFlagBits2::eBottomOfPipe);
    }
}

vk::CommandBuffer VulkanBackend::BeginOneTimeCommands() noexcept {
    if (!device_ || !commandPool_) {
        return vk::CommandBuffer{};
    }
    const vk::CommandBufferAllocateInfo allocInfo{
        .commandPool = commandPool_,
        .level = vk::CommandBufferLevel::ePrimary,
        .commandBufferCount = 1,
    };
    vk::CommandBuffer cmd{};
    if (device_.allocateCommandBuffers(&allocInfo, &cmd) != vk::Result::eSuccess || !cmd) {
        return vk::CommandBuffer{};
    }
    const vk::CommandBufferBeginInfo beginInfo{.flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit};
    if (cmd.begin(&beginInfo) != vk::Result::eSuccess) {
        device_.freeCommandBuffers(commandPool_, 1, &cmd);
        return vk::CommandBuffer{};
    }
    return cmd;
}

void VulkanBackend::EndAndSubmitOneTimeCommands(vk::CommandBuffer cmd, vk::Fence fence, vk::Semaphore waitSem,
                                                vk::PipelineStageFlags2 waitStage, vk::Semaphore signalSem,
                                                vk::PipelineStageFlags2 signalStage) noexcept {
    if (!cmd || !device_) {
        return;
    }
    (void)cmd.end();
    const vk::Fence targetFence{fence ? fence : submitFence_};
    (void)device_.resetFences(1, &targetFence);

    vk::SemaphoreSubmitInfo waitSemInfo{.semaphore = waitSem, .stageMask = waitStage};
    vk::SemaphoreSubmitInfo sigSemInfo{.semaphore = signalSem, .stageMask = signalStage};
    vk::CommandBufferSubmitInfo cmdInfo{.commandBuffer = cmd};
    const vk::SubmitInfo2 subInfo{
        .waitSemaphoreInfoCount = waitSem ? 1u : 0u,
        .pWaitSemaphoreInfos = waitSem ? &waitSemInfo : nullptr,
        .commandBufferInfoCount = 1u,
        .pCommandBufferInfos = &cmdInfo,
        .signalSemaphoreInfoCount = signalSem ? 1u : 0u,
        .pSignalSemaphoreInfos = signalSem ? &sigSemInfo : nullptr,
    };
    (void)graphicsQueue_.submit2(1, &subInfo, targetFence);
    (void)device_.waitForFences(1, &targetFence, VK_TRUE, UINT64_MAX);
    device_.freeCommandBuffers(commandPool_, 1, &cmd);
}

void VulkanBackend::Submit(std::span<const cmd::EncoderCommand> commands, std::string_view label) {
    (void)label;
    if (commands.empty() || !device_ || !commandPool_) {
        return;
    }

    const vk::CommandBuffer cmd{BeginOneTimeCommands()};
    if (!cmd) {
        return;
    }

    for (const auto& entry : commands) {
        std::visit(
            cmd::Overloaded{
                [&](const cmd::RenderPassRecord& cmdItem) { ReplayRenderPass(cmd, cmdItem); },
                [&](const cmd::ComputePassRecord& cmdItem) { ReplayComputePass(cmd, cmdItem); },
                [&](const cmd::CopyBufferToBuffer& cmdItem) {
                    const auto* s{buffers_.Get(cmdItem.src)};
                    const auto* d{buffers_.Get(cmdItem.dst)};
                    if (s && d && s->buffer && d->buffer && cmdItem.size > 0 && cmdItem.srcOffset <= s->size &&
                        cmdItem.dstOffset <= d->size && cmdItem.size <= (s->size - cmdItem.srcOffset) &&
                        cmdItem.size <= (d->size - cmdItem.dstOffset)) {
                        const vk::MemoryBarrier2 memBarrier{
                            .srcStageMask = vk::PipelineStageFlagBits2::eAllCommands,
                            .srcAccessMask = vk::AccessFlagBits2::eMemoryWrite,
                            .dstStageMask = vk::PipelineStageFlagBits2::eTransfer,
                            .dstAccessMask = vk::AccessFlagBits2::eTransferRead | vk::AccessFlagBits2::eTransferWrite,
                        };
                        const vk::DependencyInfo dep{.memoryBarrierCount = 1, .pMemoryBarriers = &memBarrier};
                        cmd.pipelineBarrier2(&dep);

                        const vk::BufferCopy copyRegion{
                            .srcOffset = cmdItem.srcOffset,
                            .dstOffset = cmdItem.dstOffset,
                            .size = cmdItem.size,
                        };
                        cmd.copyBuffer(s->buffer, d->buffer, 1, &copyRegion);
                    }
                },
                [&](const cmd::CopyTextureToTexture& cmdItem) {
                    auto* s{textures_.Get(cmdItem.src.texture)};
                    auto* d{textures_.Get(cmdItem.dst.texture)};
                    if (s && d && s->image && d->image) {
                        const vk::ImageAspectFlags srcAspect{ToVkAspectMask(s->format, cmdItem.src.aspect)};
                        const vk::ImageAspectFlags dstAspect{ToVkAspectMask(d->format, cmdItem.dst.aspect)};
                        const uint32_t srcBaseLayer{(s->dimension == TextureDimension::Tex3D) ? 0u
                                                                                              : cmdItem.src.origin.z};
                        const uint32_t dstBaseLayer{(d->dimension == TextureDimension::Tex3D) ? 0u
                                                                                              : cmdItem.dst.origin.z};
                        const uint32_t layerCount{std::max(1u, cmdItem.copySize.depthOrArrayLayers)};

                        TransitionImageSubresources(cmd, *s, srcAspect, cmdItem.src.mipLevel, 1u, srcBaseLayer,
                                                    layerCount, vk::ImageLayout::eTransferSrcOptimal);
                        TransitionImageSubresources(cmd, *d, dstAspect, cmdItem.dst.mipLevel, 1u, dstBaseLayer,
                                                    layerCount, vk::ImageLayout::eTransferDstOptimal);

                        const vk::ImageCopy copyRegion{
                            .srcSubresource =
                                {
                                    .aspectMask = srcAspect,
                                    .mipLevel = cmdItem.src.mipLevel,
                                    .baseArrayLayer = srcBaseLayer,
                                    .layerCount = layerCount,
                                },
                            .srcOffset = {static_cast<int32_t>(cmdItem.src.origin.x),
                                          static_cast<int32_t>(cmdItem.src.origin.y), 0},
                            .dstSubresource =
                                {
                                    .aspectMask = dstAspect,
                                    .mipLevel = cmdItem.dst.mipLevel,
                                    .baseArrayLayer = dstBaseLayer,
                                    .layerCount = layerCount,
                                },
                            .dstOffset = {static_cast<int32_t>(cmdItem.dst.origin.x),
                                          static_cast<int32_t>(cmdItem.dst.origin.y), 0},
                            .extent = {cmdItem.copySize.width, cmdItem.copySize.height,
                                       (d->dimension == TextureDimension::Tex3D)
                                           ? std::max(1u, cmdItem.copySize.depthOrArrayLayers)
                                           : 1u},
                        };
                        cmd.copyImage(s->image, vk::ImageLayout::eTransferSrcOptimal, d->image,
                                      vk::ImageLayout::eTransferDstOptimal, 1, &copyRegion);
                    }
                },
                [&](const cmd::CopyTextureToBuffer& cmdItem) {
                    auto* s{textures_.Get(cmdItem.src.texture)};
                    const auto* d{buffers_.Get(cmdItem.dst.buffer)};
                    if (s && d && s->image && d->buffer) {
                        const vk::ImageAspectFlags srcAspect{ToVkAspectMask(s->format, cmdItem.src.aspect)};
                        const uint32_t srcBaseLayer{(s->dimension == TextureDimension::Tex3D) ? 0u
                                                                                              : cmdItem.src.origin.z};
                        const uint32_t layerCount{std::max(1u, cmdItem.copySize.depthOrArrayLayers)};

                        TransitionImageSubresources(cmd, *s, srcAspect, cmdItem.src.mipLevel, 1u, srcBaseLayer,
                                                    layerCount, vk::ImageLayout::eTransferSrcOptimal);

                        const uint32_t bpp{FormatBytesPerBlock(s->format)};
                        uint32_t rowLen{0};
                        if (cmdItem.dst.layout.bytesPerRow > 0 && bpp > 0) {
                            rowLen = IsCompressedFormat(s->format) ? ((cmdItem.dst.layout.bytesPerRow / bpp) * 4u)
                                                                   : (cmdItem.dst.layout.bytesPerRow / bpp);
                        }

                        const vk::BufferImageCopy region{
                            .bufferOffset = cmdItem.dst.layout.offset,
                            .bufferRowLength = (rowLen == cmdItem.copySize.width) ? 0u : rowLen,
                            .bufferImageHeight = (cmdItem.dst.layout.rowsPerImage == cmdItem.copySize.height)
                                                     ? 0u
                                                     : cmdItem.dst.layout.rowsPerImage,
                            .imageSubresource =
                                {
                                    .aspectMask = srcAspect,
                                    .mipLevel = cmdItem.src.mipLevel,
                                    .baseArrayLayer = srcBaseLayer,
                                    .layerCount = layerCount,
                                },
                            .imageOffset = {static_cast<int32_t>(cmdItem.src.origin.x),
                                            static_cast<int32_t>(cmdItem.src.origin.y), 0},
                            .imageExtent = {cmdItem.copySize.width, cmdItem.copySize.height,
                                            (s->dimension == TextureDimension::Tex3D)
                                                ? std::max(1u, cmdItem.copySize.depthOrArrayLayers)
                                                : 1u},
                        };
                        cmd.copyImageToBuffer(s->image, vk::ImageLayout::eTransferSrcOptimal, d->buffer, 1, &region);
                    }
                },
                [&](const cmd::ResolveQuerySet& cmdItem) {
                    const auto* qs{querySets_.Get(cmdItem.querySet)};
                    const auto* dst{buffers_.Get(cmdItem.destination)};
                    if (qs && qs->pool && dst && dst->buffer && cmdItem.queryCount > 0) {
                        cmd.copyQueryPoolResults(qs->pool, cmdItem.firstQuery, cmdItem.queryCount, dst->buffer,
                                                 cmdItem.destinationOffset, sizeof(uint64_t),
                                                 vk::QueryResultFlagBits::e64 | vk::QueryResultFlagBits::eWait);
                    }
                },
                [&](const cmd::ClearBuffer& cmdItem) {
                    if (const auto* dst{buffers_.Get(cmdItem.buffer)};
                        dst && dst->buffer && cmdItem.offset < dst->size) {
                        const uint64_t sz{(cmdItem.size == kWholeSize) ? VK_WHOLE_SIZE : cmdItem.size};
                        cmd.fillBuffer(dst->buffer, cmdItem.offset, sz, 0u);
                    }
                },
            },
            entry);
    }

    const vk::MemoryBarrier2 hostBarrier{
        .srcStageMask = vk::PipelineStageFlagBits2::eAllCommands,
        .srcAccessMask = vk::AccessFlagBits2::eMemoryWrite,
        .dstStageMask = vk::PipelineStageFlagBits2::eHost | vk::PipelineStageFlagBits2::eAllCommands,
        .dstAccessMask = vk::AccessFlagBits2::eHostRead | vk::AccessFlagBits2::eMemoryRead,
    };
    const vk::DependencyInfo hostDep{.memoryBarrierCount = 1, .pMemoryBarriers = &hostBarrier};
    cmd.pipelineBarrier2(&hostDep);

    vk::Semaphore waitSem{};
    if (imageAcquired_ && needWaitImageAvailable_) {
        waitSem = imageAvailableSemaphores_[frameIndex_];
        needWaitImageAvailable_ = false;
    }
    EndAndSubmitOneTimeCommands(cmd, {}, waitSem, vk::PipelineStageFlagBits2::eColorAttachmentOutput);
}

void VulkanBackend::Poll(bool wait) noexcept {
    if (wait && device_) {
        (void)device_.waitIdle();
    }
}

} // namespace bgl::rhi::vk_backend

#endif // BGL_PLATFORM_NATIVE
