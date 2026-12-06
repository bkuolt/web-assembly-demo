/**
 * @file VulkanPipelines.cpp
 * @brief Descriptor set layouts, descriptor pools/sets (including bindless arrays), pipeline layouts,
 *        and graphics/compute pipeline creation for the native Vulkan 1.3 RHI backend.
 */
#include "core/Log.hpp"
#include "rhi/vulkan/VulkanCommon.hpp"

#if defined(BGL_PLATFORM_NATIVE)

namespace bgl::rhi::vk_backend {

core::Result<BindGroupLayoutHandle> VulkanBackend::CreateBindGroupLayout(const BindGroupLayoutDesc& desc) {
    std::vector<vk::DescriptorSetLayoutBinding> vkBindings{};
    std::vector<vk::DescriptorBindingFlags> bindingFlags{};
    vkBindings.reserve(desc.entries.size());
    bindingFlags.reserve(desc.entries.size());

    bool hasBindless{false};
    uint32_t bindlessBinding{0};
    uint32_t bindlessMaxCount{0};

    for (const auto& e : desc.entries) {
        vk::DescriptorType dType{vk::DescriptorType::eUniformBuffer};
        if (e.bufferType == BufferBindingType::Uniform) {
            dType = e.hasDynamicOffset ? vk::DescriptorType::eUniformBufferDynamic : vk::DescriptorType::eUniformBuffer;
        } else if (e.bufferType == BufferBindingType::Storage || e.bufferType == BufferBindingType::ReadOnlyStorage) {
            dType = e.hasDynamicOffset ? vk::DescriptorType::eStorageBufferDynamic : vk::DescriptorType::eStorageBuffer;
        } else if (e.samplerType != SamplerBindingType::Undefined) {
            dType = vk::DescriptorType::eSampler;
        } else if (e.storageTextureAccess != StorageTextureAccess::Undefined) {
            dType = vk::DescriptorType::eStorageImage;
        } else {
            dType = vk::DescriptorType::eSampledImage;
        }

        const uint32_t count{std::max(1u, e.descriptorCount)};
        vkBindings.push_back(vk::DescriptorSetLayoutBinding{
            .binding = e.binding,
            .descriptorType = dType,
            .descriptorCount = count,
            .stageFlags = ToVkShaderStages(e.visibility),
            .pImmutableSamplers = nullptr,
        });

        if (count > 1u) {
            hasBindless = true;
            bindlessBinding = e.binding;
            bindlessMaxCount = count;
            bindingFlags.push_back(vk::DescriptorBindingFlagBits::ePartiallyBound |
                                   vk::DescriptorBindingFlagBits::eUpdateUnusedWhilePending |
                                   vk::DescriptorBindingFlagBits::eUpdateAfterBind);
        } else {
            bindingFlags.emplace_back();
        }
    }

    const vk::DescriptorSetLayoutBindingFlagsCreateInfo flagsInfo{
        .bindingCount = static_cast<uint32_t>(bindingFlags.size()),
        .pBindingFlags = bindingFlags.empty() ? nullptr : bindingFlags.data(),
    };

    const vk::DescriptorSetLayoutCreateInfo layoutInfo{
        .pNext = hasBindless ? &flagsInfo : nullptr,
        .flags = hasBindless ? vk::DescriptorSetLayoutCreateFlagBits::eUpdateAfterBindPool
                             : vk::DescriptorSetLayoutCreateFlags{},
        .bindingCount = static_cast<uint32_t>(vkBindings.size()),
        .pBindings = vkBindings.empty() ? nullptr : vkBindings.data(),
    };

    auto [res, dsl] = device_.createDescriptorSetLayout(layoutInfo);
    if (res != vk::Result::eSuccess || !dsl) {
        return std::unexpected("vk::Device::createDescriptorSetLayout failed for '" + std::string{desc.label} + "'");
    }

    return bindGroupLayouts_.Insert(VkBindGroupLayoutRecord{
        .layout = dsl,
        .entries = std::vector<BindGroupLayoutEntry>{desc.entries.begin(), desc.entries.end()},
        .hasBindless = hasBindless,
        .bindlessBinding = bindlessBinding,
        .bindlessMaxCount = bindlessMaxCount,
    });
}

core::Result<PipelineLayoutHandle> VulkanBackend::CreatePipelineLayout(const PipelineLayoutDesc& desc) {
    std::vector<vk::DescriptorSetLayout> vkLayouts{};
    vkLayouts.reserve(desc.bindGroupLayouts.size());
    for (const auto& bglHandle : desc.bindGroupLayouts) {
        const auto* bglRec{bindGroupLayouts_.Get(bglHandle)};
        if (!bglRec || !bglRec->layout) {
            return std::unexpected("Invalid BindGroupLayoutHandle in VulkanBackend::CreatePipelineLayout");
        }
        vkLayouts.push_back(bglRec->layout);
    }

    const vk::PipelineLayoutCreateInfo plInfo{
        .setLayoutCount = static_cast<uint32_t>(vkLayouts.size()),
        .pSetLayouts = vkLayouts.empty() ? nullptr : vkLayouts.data(),
    };
    auto [res, pl] = device_.createPipelineLayout(plInfo);
    if (res != vk::Result::eSuccess || !pl) {
        return std::unexpected("vk::Device::createPipelineLayout failed for '" + std::string{desc.label} + "'");
    }
    return pipelineLayouts_.Insert(VkPipelineLayoutRecord{
        .layout = pl,
        .setLayouts = {desc.bindGroupLayouts.begin(), desc.bindGroupLayouts.end()},
    });
}

core::Result<vk::DescriptorPool> VulkanBackend::AllocateDescriptorPool() {
    static constexpr std::array<vk::DescriptorPoolSize, 7> kPoolSizes{{
        {vk::DescriptorType::eUniformBuffer, 1024},
        {vk::DescriptorType::eUniformBufferDynamic, 512},
        {vk::DescriptorType::eStorageBuffer, 1024},
        {vk::DescriptorType::eStorageBufferDynamic, 256},
        {vk::DescriptorType::eSampledImage, 4096},
        {vk::DescriptorType::eStorageImage, 512},
        {vk::DescriptorType::eSampler, 1024},
    }};

    vk::DescriptorPoolCreateFlags poolFlags{vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet};
    if (caps_.supportsBindlessTextures) {
        poolFlags |= vk::DescriptorPoolCreateFlagBits::eUpdateAfterBind;
    }

    const vk::DescriptorPoolCreateInfo poolInfo{
        .flags = poolFlags,
        .maxSets = 512,
        .poolSizeCount = static_cast<uint32_t>(kPoolSizes.size()),
        .pPoolSizes = kPoolSizes.data(),
    };

    auto [res, pool] = device_.createDescriptorPool(poolInfo);
    if (res != vk::Result::eSuccess || !pool) {
        return std::unexpected("vk::Device::createDescriptorPool failed");
    }
    descriptorPools_.push_back(pool);
    return pool;
}

core::Result<std::pair<vk::DescriptorSet, vk::DescriptorPool>>
VulkanBackend::AllocateDescriptorSet(vk::DescriptorSetLayout layout, std::string_view label) {
    if (descriptorPools_.empty()) {
        if (auto pRes{AllocateDescriptorPool()}; !pRes) {
            return std::unexpected(pRes.error());
        }
    }

    vk::DescriptorPool ownerPool{descriptorPools_.back()};
    vk::DescriptorSet vkSet{};
    const vk::DescriptorSetAllocateInfo allocInfo{
        .descriptorPool = ownerPool,
        .descriptorSetCount = 1,
        .pSetLayouts = &layout,
    };
    if (device_.allocateDescriptorSets(&allocInfo, &vkSet) == vk::Result::eSuccess && vkSet) {
        return std::pair{vkSet, ownerPool};
    }

    auto newPoolRes{AllocateDescriptorPool()};
    if (!newPoolRes) {
        return std::unexpected(newPoolRes.error());
    }
    ownerPool = *newPoolRes;
    const vk::DescriptorSetAllocateInfo retryInfo{
        .descriptorPool = ownerPool,
        .descriptorSetCount = 1,
        .pSetLayouts = &layout,
    };
    if (device_.allocateDescriptorSets(&retryInfo, &vkSet) != vk::Result::eSuccess || !vkSet) {
        return std::unexpected("Failed to allocate Vulkan descriptor set for '" + std::string{label} + "'");
    }
    return std::pair{vkSet, ownerPool};
}

core::Result<BindGroupHandle> VulkanBackend::CreateBindGroup(const BindGroupDesc& desc) {
    const auto* bglRec{bindGroupLayouts_.Get(desc.layout)};
    if (!bglRec || !bglRec->layout) {
        return std::unexpected("Invalid BindGroupLayoutHandle in VulkanBackend::CreateBindGroup");
    }

    auto allocRes{AllocateDescriptorSet(bglRec->layout, desc.label)};
    if (!allocRes) {
        return std::unexpected(allocRes.error());
    }
    const auto [vkSet, ownerPool] = *allocRes;

    auto findLayoutEntry = [&](uint32_t binding) -> const BindGroupLayoutEntry* {
        for (const auto& le : bglRec->entries) {
            if (le.binding == binding) {
                return &le;
            }
        }
        return nullptr;
    };

    std::vector<vk::DescriptorBufferInfo> bufferInfos{};
    std::vector<vk::DescriptorImageInfo> imageInfos{};
    bufferInfos.reserve(desc.entries.size());
    imageInfos.reserve(desc.entries.size() + 128u);

    struct PendingWrite {
        uint32_t binding{0};
        uint32_t count{1};
        vk::DescriptorType type{};
        bool isBuffer{false};
        size_t infoIndex{0};
    };
    std::vector<PendingWrite> pendingWrites{};
    pendingWrites.reserve(desc.entries.size());

    std::vector<VkBoundTextureTransition> transitions{};
    transitions.reserve(desc.entries.size());

    for (const auto& entry : desc.entries) {
        const auto* layoutEntry{findLayoutEntry(entry.binding)};
        if (!layoutEntry) {
            continue;
        }

        if (entry.buffer.IsValid()) {
            const auto* bufRec{buffers_.Get(entry.buffer)};
            if (!bufRec || !bufRec->buffer || entry.offset >= bufRec->size) {
                (void)device_.freeDescriptorSets(ownerPool, 1, &vkSet);
                return std::unexpected("Invalid BufferHandle or offset in VulkanBackend::CreateBindGroup");
            }
            const uint64_t avail{bufRec->size - entry.offset};
            const uint64_t range{(entry.size == 0 || entry.size == kWholeSize) ? avail : std::min(entry.size, avail)};
            vk::DescriptorType dType{vk::DescriptorType::eUniformBuffer};
            if (layoutEntry->bufferType == BufferBindingType::Storage ||
                layoutEntry->bufferType == BufferBindingType::ReadOnlyStorage) {
                dType = layoutEntry->hasDynamicOffset ? vk::DescriptorType::eStorageBufferDynamic
                                                      : vk::DescriptorType::eStorageBuffer;
            } else {
                dType = layoutEntry->hasDynamicOffset ? vk::DescriptorType::eUniformBufferDynamic
                                                      : vk::DescriptorType::eUniformBuffer;
            }
            const size_t idx{bufferInfos.size()};
            bufferInfos.push_back(vk::DescriptorBufferInfo{
                .buffer = bufRec->buffer,
                .offset = entry.offset,
                .range = range,
            });
            pendingWrites.push_back(PendingWrite{
                .binding = entry.binding,
                .count = 1,
                .type = dType,
                .isBuffer = true,
                .infoIndex = idx,
            });
        } else if (entry.sampler.IsValid()) {
            const auto* sampRec{samplers_.Get(entry.sampler)};
            if (!sampRec || !sampRec->sampler) {
                (void)device_.freeDescriptorSets(ownerPool, 1, &vkSet);
                return std::unexpected("Invalid SamplerHandle in VulkanBackend::CreateBindGroup");
            }
            const size_t idx{imageInfos.size()};
            imageInfos.push_back(vk::DescriptorImageInfo{
                .sampler = sampRec->sampler,
                .imageView = vk::ImageView{},
                .imageLayout = vk::ImageLayout::eUndefined,
            });
            pendingWrites.push_back(PendingWrite{
                .binding = entry.binding,
                .count = 1,
                .type = vk::DescriptorType::eSampler,
                .isBuffer = false,
                .infoIndex = idx,
            });
        } else if (entry.textureView.IsValid()) {
            const auto* tvRec{textureViews_.Get(entry.textureView)};
            if (!tvRec || !tvRec->view) {
                (void)device_.freeDescriptorSets(ownerPool, 1, &vkSet);
                return std::unexpected("Invalid TextureViewHandle in VulkanBackend::CreateBindGroup");
            }
            const bool isStorage{layoutEntry->storageTextureAccess != StorageTextureAccess::Undefined};
            const vk::ImageLayout reqLayout{ResolveDescriptorImageLayout(isStorage, tvRec->format)};
            const size_t idx{imageInfos.size()};
            imageInfos.push_back(vk::DescriptorImageInfo{
                .sampler = vk::Sampler{},
                .imageView = tvRec->view,
                .imageLayout = reqLayout,
            });
            pendingWrites.push_back(PendingWrite{
                .binding = entry.binding,
                .count = 1,
                .type = isStorage ? vk::DescriptorType::eStorageImage : vk::DescriptorType::eSampledImage,
                .isBuffer = false,
                .infoIndex = idx,
            });
            transitions.push_back(VkBoundTextureTransition{
                .view = entry.textureView,
                .requiredLayout = reqLayout,
            });
        } else if (!entry.textureViewArray.empty()) {
            const size_t startIdx{imageInfos.size()};
            uint32_t validCount{0};
            for (const auto& vh : entry.textureViewArray) {
                const auto* tvRec{textureViews_.Get(vh)};
                if (!tvRec || !tvRec->view) {
                    continue;
                }
                const vk::ImageLayout reqLayout{ResolveDescriptorImageLayout(false, tvRec->format)};
                imageInfos.push_back(vk::DescriptorImageInfo{
                    .sampler = vk::Sampler{},
                    .imageView = tvRec->view,
                    .imageLayout = reqLayout,
                });
                transitions.push_back(VkBoundTextureTransition{
                    .view = vh,
                    .requiredLayout = reqLayout,
                });
                ++validCount;
            }
            if (validCount > 0) {
                pendingWrites.push_back(PendingWrite{
                    .binding = entry.binding,
                    .count = validCount,
                    .type = vk::DescriptorType::eSampledImage,
                    .isBuffer = false,
                    .infoIndex = startIdx,
                });
            }
        }
    }

    std::vector<vk::WriteDescriptorSet> vkWrites{};
    vkWrites.reserve(pendingWrites.size());
    for (const auto& pw : pendingWrites) {
        vkWrites.push_back(vk::WriteDescriptorSet{
            .dstSet = vkSet,
            .dstBinding = pw.binding,
            .dstArrayElement = 0,
            .descriptorCount = pw.count,
            .descriptorType = pw.type,
            .pImageInfo = pw.isBuffer ? nullptr : &imageInfos[pw.infoIndex],
            .pBufferInfo = pw.isBuffer ? &bufferInfos[pw.infoIndex] : nullptr,
        });
    }
    if (!vkWrites.empty()) {
        device_.updateDescriptorSets(static_cast<uint32_t>(vkWrites.size()), vkWrites.data(), 0, nullptr);
    }

    return bindGroups_.Insert(VkBindGroupRecord{
        .set = vkSet,
        .ownerPool = ownerPool,
        .layout = desc.layout,
        .textureTransitions = std::move(transitions),
    });
}

core::Result<RenderPipelineHandle> VulkanBackend::CreateRenderPipeline(const RenderPipelineDesc& desc) {
    const auto* plRec{pipelineLayouts_.Get(desc.layout)};
    const auto* vsRec{shaders_.Get(desc.vertexShader)};
    if (!plRec || !plRec->layout || !vsRec || !vsRec->module) {
        return std::unexpected("Invalid layout or vertex shader in VulkanBackend::CreateRenderPipeline");
    }

    const std::string vsName{desc.vertexEntry.empty() ? "vs_main" : desc.vertexEntry};
    std::string fsName{desc.fragmentEntry};
    std::vector<vk::PipelineShaderStageCreateInfo> stages{};
    stages.push_back(vk::PipelineShaderStageCreateInfo{
        .stage = vk::ShaderStageFlagBits::eVertex,
        .module = vsRec->module,
        .pName = vsName.c_str(),
    });

    if (!desc.fragmentEntry.empty()) {
        const ShaderHandle fsHandle{desc.fragmentShader.IsValid() ? desc.fragmentShader : desc.vertexShader};
        const auto* fsRec{shaders_.Get(fsHandle)};
        if (!fsRec || !fsRec->module) {
            return std::unexpected("Invalid fragment shader in VulkanBackend::CreateRenderPipeline");
        }
        stages.push_back(vk::PipelineShaderStageCreateInfo{
            .stage = vk::ShaderStageFlagBits::eFragment,
            .module = fsRec->module,
            .pName = fsName.c_str(),
        });
    }

    std::vector<vk::VertexInputBindingDescription> bindingDescs{};
    std::vector<vk::VertexInputAttributeDescription> attrDescs{};
    for (uint32_t slot{0}; slot < static_cast<uint32_t>(desc.vertexBuffers.size()); ++slot) {
        const auto& vb{desc.vertexBuffers[slot]};
        bindingDescs.push_back(vk::VertexInputBindingDescription{
            .binding = slot,
            .stride = static_cast<uint32_t>(vb.arrayStride),
            .inputRate = (vb.stepMode == VertexStepMode::Instance) ? vk::VertexInputRate::eInstance
                                                                   : vk::VertexInputRate::eVertex,
        });
        for (const auto& attr : vb.attributes) {
            attrDescs.push_back(vk::VertexInputAttributeDescription{
                .location = attr.shaderLocation,
                .binding = slot,
                .format = ToVkVertexFormat(attr.format),
                .offset = static_cast<uint32_t>(attr.offset),
            });
        }
    }

    const vk::PipelineVertexInputStateCreateInfo vertexInput{
        .vertexBindingDescriptionCount = static_cast<uint32_t>(bindingDescs.size()),
        .pVertexBindingDescriptions = bindingDescs.empty() ? nullptr : bindingDescs.data(),
        .vertexAttributeDescriptionCount = static_cast<uint32_t>(attrDescs.size()),
        .pVertexAttributeDescriptions = attrDescs.empty() ? nullptr : attrDescs.data(),
    };

    const vk::PipelineInputAssemblyStateCreateInfo inputAssembly{
        .topology = ToVkTopology(desc.topology),
        .primitiveRestartEnable = VK_FALSE,
    };

    const vk::PipelineViewportStateCreateInfo viewportState{
        .viewportCount = 1,
        .scissorCount = 1,
    };

    const bool hasDepthBias{desc.depthStencil.has_value() &&
                            (desc.depthStencil->depthBias != 0 || desc.depthStencil->depthBiasSlopeScale != 0.0f)};
    const vk::PipelineRasterizationStateCreateInfo rasterizer{
        .depthClampEnable = VK_FALSE,
        .rasterizerDiscardEnable = VK_FALSE,
        .polygonMode = vk::PolygonMode::eFill,
        .cullMode = ToVkCullMode(desc.cullMode),
        .frontFace = ToVkFrontFace(desc.frontFace),
        .depthBiasEnable = hasDepthBias ? VK_TRUE : VK_FALSE,
        .depthBiasConstantFactor = hasDepthBias ? static_cast<float>(desc.depthStencil->depthBias) : 0.0f,
        .depthBiasClamp = hasDepthBias ? desc.depthStencil->depthBiasClamp : 0.0f,
        .depthBiasSlopeFactor = hasDepthBias ? desc.depthStencil->depthBiasSlopeScale : 0.0f,
        .lineWidth = 1.0f,
    };

    const vk::PipelineMultisampleStateCreateInfo multisampling{
        .rasterizationSamples = ToVkSampleCount(std::max(1u, desc.sampleCount)),
        .sampleShadingEnable = VK_FALSE,
    };

    vk::PipelineDepthStencilStateCreateInfo depthStencil{};
    if (desc.depthStencil.has_value()) {
        depthStencil.depthTestEnable = VK_TRUE;
        depthStencil.depthWriteEnable = desc.depthStencil->depthWriteEnabled ? VK_TRUE : VK_FALSE;
        depthStencil.depthCompareOp = ToVkCompareOp(desc.depthStencil->depthCompare);
        depthStencil.depthBoundsTestEnable = VK_FALSE;
        depthStencil.stencilTestEnable = VK_FALSE;
    }

    std::vector<vk::Format> colorFormats{};
    std::vector<vk::PipelineColorBlendAttachmentState> blendAttachments{};
    colorFormats.reserve(desc.colorTargets.size());
    blendAttachments.reserve(desc.colorTargets.size());

    for (const auto& ct : desc.colorTargets) {
        colorFormats.push_back(ToVkFormat(ct.format));
        vk::ColorComponentFlags mask{};
        if (HasFlag(ct.writeMask, ColorWriteMask::Red)) {
            mask |= vk::ColorComponentFlagBits::eR;
        }
        if (HasFlag(ct.writeMask, ColorWriteMask::Green)) {
            mask |= vk::ColorComponentFlagBits::eG;
        }
        if (HasFlag(ct.writeMask, ColorWriteMask::Blue)) {
            mask |= vk::ColorComponentFlagBits::eB;
        }
        if (HasFlag(ct.writeMask, ColorWriteMask::Alpha)) {
            mask |= vk::ColorComponentFlagBits::eA;
        }

        vk::PipelineColorBlendAttachmentState blendAtt{
            .blendEnable = ct.blend.has_value() ? VK_TRUE : VK_FALSE,
            .colorWriteMask = mask,
        };
        if (ct.blend.has_value()) {
            blendAtt.srcColorBlendFactor = ToVkBlendFactor(ct.blend->color.srcFactor);
            blendAtt.dstColorBlendFactor = ToVkBlendFactor(ct.blend->color.dstFactor);
            blendAtt.colorBlendOp = ToVkBlendOp(ct.blend->color.operation);
            blendAtt.srcAlphaBlendFactor = ToVkBlendFactor(ct.blend->alpha.srcFactor);
            blendAtt.dstAlphaBlendFactor = ToVkBlendFactor(ct.blend->alpha.dstFactor);
            blendAtt.alphaBlendOp = ToVkBlendOp(ct.blend->alpha.operation);
        }
        blendAttachments.push_back(blendAtt);
    }

    const vk::PipelineColorBlendStateCreateInfo colorBlending{
        .logicOpEnable = VK_FALSE,
        .attachmentCount = static_cast<uint32_t>(blendAttachments.size()),
        .pAttachments = blendAttachments.empty() ? nullptr : blendAttachments.data(),
    };

    static constexpr std::array<vk::DynamicState, 2> kDynamicStates{
        vk::DynamicState::eViewport,
        vk::DynamicState::eScissor,
    };
    const vk::PipelineDynamicStateCreateInfo dynamicState{
        .dynamicStateCount = static_cast<uint32_t>(kDynamicStates.size()),
        .pDynamicStates = kDynamicStates.data(),
    };

    const vk::Format depthFormat{desc.depthStencil.has_value() ? ToVkFormat(desc.depthStencil->format)
                                                               : vk::Format::eUndefined};
    const vk::PipelineRenderingCreateInfo renderingInfo{
        .colorAttachmentCount = static_cast<uint32_t>(colorFormats.size()),
        .pColorAttachmentFormats = colorFormats.empty() ? nullptr : colorFormats.data(),
        .depthAttachmentFormat = depthFormat,
    };

    const vk::GraphicsPipelineCreateInfo pipeInfo{
        .pNext = &renderingInfo,
        .stageCount = static_cast<uint32_t>(stages.size()),
        .pStages = stages.data(),
        .pVertexInputState = &vertexInput,
        .pInputAssemblyState = &inputAssembly,
        .pViewportState = &viewportState,
        .pRasterizationState = &rasterizer,
        .pMultisampleState = &multisampling,
        .pDepthStencilState = desc.depthStencil.has_value() ? &depthStencil : nullptr,
        .pColorBlendState = &colorBlending,
        .pDynamicState = &dynamicState,
        .layout = plRec->layout,
    };

    auto [res, pipe] = device_.createGraphicsPipeline(vk::PipelineCache{}, pipeInfo);
    if (res != vk::Result::eSuccess || !pipe) {
        return std::unexpected("vk::Device::createGraphicsPipeline failed for '" + std::string{desc.label} + "'");
    }

    return renderPipelines_.Insert(VkRenderPipelineRecord{
        .pipeline = pipe,
        .pipelineLayout = plRec->layout,
        .setLayouts = plRec->setLayouts,
        .colorAttachmentCount = static_cast<uint32_t>(colorFormats.size()),
    });
}

core::Result<ComputePipelineHandle> VulkanBackend::CreateComputePipeline(const ComputePipelineDesc& desc) {
    const auto* plRec{pipelineLayouts_.Get(desc.layout)};
    const auto* csRec{shaders_.Get(desc.shader)};
    if (!plRec || !plRec->layout || !csRec || !csRec->module) {
        return std::unexpected("Invalid layout or shader in VulkanBackend::CreateComputePipeline");
    }

    const std::string entryName{desc.entryPoint.empty() ? "cs_main" : desc.entryPoint};
    const vk::ComputePipelineCreateInfo pipeInfo{
        .stage =
            {
                .stage = vk::ShaderStageFlagBits::eCompute,
                .module = csRec->module,
                .pName = entryName.c_str(),
            },
        .layout = plRec->layout,
    };

    auto [res, pipe] = device_.createComputePipeline(vk::PipelineCache{}, pipeInfo);
    if (res != vk::Result::eSuccess || !pipe) {
        return std::unexpected("vk::Device::createComputePipeline failed for '" + std::string{desc.label} + "'");
    }

    return computePipelines_.Insert(VkComputePipelineRecord{
        .pipeline = pipe,
        .pipelineLayout = plRec->layout,
        .setLayouts = plRec->setLayouts,
    });
}

} // namespace bgl::rhi::vk_backend

#endif // BGL_PLATFORM_NATIVE
