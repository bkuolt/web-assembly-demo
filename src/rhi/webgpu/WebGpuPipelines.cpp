/**
 * @file WebGpuPipelines.cpp
 * @brief Bind group layouts, pipeline layouts, bind groups (including bindless arrays),
 *        and render/compute pipeline creation for the WebGPU RHI backend.
 */
#include "rhi/webgpu/WebGpuCommon.hpp"

#if defined(BGL_PLATFORM_NATIVE) || defined(BGL_PLATFORM_WASM)

#include <format>

namespace bgl::rhi::wgpu_backend {

core::Result<BindGroupLayoutHandle> WebGpuBackend::CreateBindGroupLayout(const BindGroupLayoutDesc& desc) {
    std::vector<WGPUBindGroupLayoutEntry> entries(desc.entries.size());
#if defined(BGL_PLATFORM_NATIVE)
    std::vector<WGPUBindGroupLayoutEntryExtras> arrayExtras(desc.entries.size());
#endif

    for (size_t i{0}; i < desc.entries.size(); ++i) {
        const auto& src{desc.entries[i]};
        auto& dst{entries[i]};
        dst = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
        dst.binding = src.binding;
        dst.visibility = ToWgpuShaderStage(src.visibility);

        if (src.bufferType != BufferBindingType::Undefined) {
            switch (src.bufferType) {
            case BufferBindingType::Uniform:
                dst.buffer.type = WGPUBufferBindingType_Uniform;
                break;
            case BufferBindingType::Storage:
                dst.buffer.type = WGPUBufferBindingType_Storage;
                break;
            case BufferBindingType::ReadOnlyStorage:
                dst.buffer.type = WGPUBufferBindingType_ReadOnlyStorage;
                break;
            default:
                break;
            }
            dst.buffer.hasDynamicOffset = src.hasDynamicOffset ? WGPU_TRUE : WGPU_FALSE;
            dst.buffer.minBindingSize = src.minBufferBindingSize;
        } else if (src.samplerType != SamplerBindingType::Undefined) {
            switch (src.samplerType) {
            case SamplerBindingType::Filtering:
                dst.sampler.type = WGPUSamplerBindingType_Filtering;
                break;
            case SamplerBindingType::NonFiltering:
                dst.sampler.type = WGPUSamplerBindingType_NonFiltering;
                break;
            case SamplerBindingType::Comparison:
                dst.sampler.type = WGPUSamplerBindingType_Comparison;
                break;
            default:
                break;
            }
        } else if (src.textureSampleType != TextureSampleType::Undefined) {
            switch (src.textureSampleType) {
            case TextureSampleType::Float:
                dst.texture.sampleType = WGPUTextureSampleType_Float;
                break;
            case TextureSampleType::UnfilterableFloat:
                dst.texture.sampleType = WGPUTextureSampleType_UnfilterableFloat;
                break;
            case TextureSampleType::Depth:
                dst.texture.sampleType = WGPUTextureSampleType_Depth;
                break;
            case TextureSampleType::Sint:
                dst.texture.sampleType = WGPUTextureSampleType_Sint;
                break;
            case TextureSampleType::Uint:
                dst.texture.sampleType = WGPUTextureSampleType_Uint;
                break;
            default:
                break;
            }
            dst.texture.viewDimension = ToWgpuViewDim(src.viewDimension);
            dst.texture.multisampled = src.multisampled ? WGPU_TRUE : WGPU_FALSE;
            if (src.descriptorCount > 1u) {
#if defined(BGL_PLATFORM_NATIVE)
                arrayExtras[i] = WGPUBindGroupLayoutEntryExtras{};
                arrayExtras[i].chain.sType = static_cast<WGPUSType>(WGPUSType_BindGroupLayoutEntryExtras);
                arrayExtras[i].count = src.descriptorCount;
                dst.nextInChain = &arrayExtras[i].chain;
                dst.bindingArraySize = src.descriptorCount;
#else
                return std::unexpected("Bindless texture arrays are only supported on native WebGPU");
#endif
            }
        } else if (src.storageTextureAccess != StorageTextureAccess::Undefined) {
            switch (src.storageTextureAccess) {
            case StorageTextureAccess::WriteOnly:
                dst.storageTexture.access = WGPUStorageTextureAccess_WriteOnly;
                break;
            case StorageTextureAccess::ReadOnly:
                dst.storageTexture.access = WGPUStorageTextureAccess_ReadOnly;
                break;
            case StorageTextureAccess::ReadWrite:
                dst.storageTexture.access = WGPUStorageTextureAccess_ReadWrite;
                break;
            default:
                break;
            }
            dst.storageTexture.format = ToWgpuFormat(src.storageTextureFormat);
            dst.storageTexture.viewDimension = ToWgpuViewDim(src.viewDimension);
        }
    }

    WGPUBindGroupLayoutDescriptor bglDesc{WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT};
    bglDesc.label = ToWgpuStr(desc.label);
    bglDesc.entryCount = entries.size();
    bglDesc.entries = entries.empty() ? nullptr : entries.data();

    WgpuBindGroupLayout bgl{wgpuDeviceCreateBindGroupLayout(device_.Get(), &bglDesc)};
    if (!bgl) {
        return std::unexpected(std::format("WebGPU CreateBindGroupLayout failed for '{}'", desc.label));
    }
    return bindGroupLayouts_.Insert(std::move(bgl));
}

core::Result<PipelineLayoutHandle> WebGpuBackend::CreatePipelineLayout(const PipelineLayoutDesc& desc) {
    std::vector<WGPUBindGroupLayout> layouts{};
    layouts.reserve(desc.bindGroupLayouts.size());
    for (const auto& h : desc.bindGroupLayouts) {
        const auto* bgl{bindGroupLayouts_.Get(h)};
        if (!bgl || !(*bgl)) {
            return std::unexpected("Invalid BindGroupLayoutHandle in PipelineLayoutDesc");
        }
        layouts.push_back(bgl->Get());
    }

    WGPUPipelineLayoutDescriptor plDesc{WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT};
    plDesc.label = ToWgpuStr(desc.label);
    plDesc.bindGroupLayoutCount = layouts.size();
    plDesc.bindGroupLayouts = layouts.empty() ? nullptr : layouts.data();

    WgpuPipelineLayout pl{wgpuDeviceCreatePipelineLayout(device_.Get(), &plDesc)};
    if (!pl) {
        return std::unexpected(std::format("WebGPU CreatePipelineLayout failed for '{}'", desc.label));
    }
    return pipelineLayouts_.Insert(std::move(pl));
}

core::Result<BindGroupHandle> WebGpuBackend::CreateBindGroup(const BindGroupDesc& desc) {
    const auto* bgl{bindGroupLayouts_.Get(desc.layout)};
    if (!bgl || !(*bgl)) {
        return std::unexpected("Invalid BindGroupLayoutHandle in BindGroupDesc");
    }

    std::vector<WGPUBindGroupEntry> entries(desc.entries.size());
#if defined(BGL_PLATFORM_NATIVE)
    std::vector<WGPUBindGroupEntryExtras> arrayExtras(desc.entries.size());
    std::vector<std::vector<WGPUTextureView>> viewArrays(desc.entries.size());
#endif

    for (size_t i{0}; i < desc.entries.size(); ++i) {
        const auto& src{desc.entries[i]};
        auto& dst{entries[i]};
        dst = WGPU_BIND_GROUP_ENTRY_INIT;
        dst.binding = src.binding;

        if (src.buffer.IsValid()) {
            const auto* buf{buffers_.Get(src.buffer)};
            if (!buf || !buf->buffer || src.offset >= buf->size) {
                return std::unexpected("Invalid BufferHandle or offset in BindGroupEntry");
            }
            const uint64_t avail{buf->size - src.offset};
            dst.buffer = buf->buffer.Get();
            dst.offset = src.offset;
            dst.size = (src.size == kWholeSize) ? avail : std::min(src.size, avail);
        } else if (src.sampler.IsValid()) {
            const auto* samp{samplers_.Get(src.sampler)};
            if (!samp || !(*samp)) {
                return std::unexpected("Invalid SamplerHandle in BindGroupEntry");
            }
            dst.sampler = samp->Get();
        } else if (src.textureView.IsValid()) {
            const auto* tv{textureViews_.Get(src.textureView)};
            if (!tv || !(*tv)) {
                return std::unexpected("Invalid TextureViewHandle in BindGroupEntry");
            }
            dst.textureView = tv->Get();
        } else if (!src.textureViewArray.empty()) {
#if defined(BGL_PLATFORM_NATIVE)
            viewArrays[i].reserve(src.textureViewArray.size());
            for (const auto& vh : src.textureViewArray) {
                const auto* tv{textureViews_.Get(vh)};
                if (!tv || !(*tv)) {
                    return std::unexpected("Invalid TextureViewHandle inside bindless textureViewArray");
                }
                viewArrays[i].push_back(tv->Get());
            }
            arrayExtras[i] = WGPUBindGroupEntryExtras{};
            arrayExtras[i].chain.sType = static_cast<WGPUSType>(WGPUSType_BindGroupEntryExtras);
            arrayExtras[i].textureViews = viewArrays[i].data();
            arrayExtras[i].textureViewCount = viewArrays[i].size();
            dst.nextInChain = &arrayExtras[i].chain;
#else
            return std::unexpected("Bindless texture arrays are only supported on native WebGPU");
#endif
        }
    }

    WGPUBindGroupDescriptor bgDesc{WGPU_BIND_GROUP_DESCRIPTOR_INIT};
    bgDesc.label = ToWgpuStr(desc.label);
    bgDesc.layout = bgl->Get();
    bgDesc.entryCount = entries.size();
    bgDesc.entries = entries.empty() ? nullptr : entries.data();

    if (enableValidation_) {
        wgpuDevicePushErrorScope(device_.Get(), WGPUErrorFilter_Validation);
    }
    WgpuBindGroup bg{wgpuDeviceCreateBindGroup(device_.Get(), &bgDesc)};
    if (enableValidation_) {
        const ScopedErrorResult scopeRes{PopValidationScopeBlocking(instance_.Get(), device_.Get())};
        if (!scopeRes.ok) {
            return std::unexpected(
                std::format("WebGPU CreateBindGroup validation error for '{}': {}", desc.label, scopeRes.message));
        }
    }
    if (!bg) {
        return std::unexpected(std::format("WebGPU CreateBindGroup failed for '{}'", desc.label));
    }
    return bindGroups_.Insert(std::move(bg));
}

core::Result<RenderPipelineHandle> WebGpuBackend::CreateRenderPipeline(const RenderPipelineDesc& desc) {
    const auto* vsMod{shaders_.Get(desc.vertexShader)};
    if (!vsMod || !(*vsMod)) {
        return std::unexpected("Invalid vertex ShaderHandle in RenderPipelineDesc");
    }

    WGPUPipelineLayout rawLayout{nullptr};
    if (desc.layout.IsValid()) {
        const auto* pl{pipelineLayouts_.Get(desc.layout)};
        if (!pl || !(*pl)) {
            return std::unexpected("Invalid PipelineLayoutHandle in RenderPipelineDesc");
        }
        rawLayout = pl->Get();
    }

    std::vector<std::vector<WGPUVertexAttribute>> attrStorage(desc.vertexBuffers.size());
    std::vector<WGPUVertexBufferLayout> vbLayouts(desc.vertexBuffers.size());
    for (size_t i{0}; i < desc.vertexBuffers.size(); ++i) {
        const auto& srcVb{desc.vertexBuffers[i]};
        attrStorage[i].resize(srcVb.attributes.size());
        for (size_t a{0}; a < srcVb.attributes.size(); ++a) {
            attrStorage[i][a] = WGPUVertexAttribute{
                .nextInChain = nullptr,
                .format = ToWgpuVertexFormat(srcVb.attributes[a].format),
                .offset = srcVb.attributes[a].offset,
                .shaderLocation = srcVb.attributes[a].shaderLocation,
            };
        }
        vbLayouts[i] = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
        vbLayouts[i].arrayStride = srcVb.arrayStride;
        vbLayouts[i].stepMode =
            (srcVb.stepMode == VertexStepMode::Instance) ? WGPUVertexStepMode_Instance : WGPUVertexStepMode_Vertex;
        vbLayouts[i].attributeCount = attrStorage[i].size();
        vbLayouts[i].attributes = attrStorage[i].empty() ? nullptr : attrStorage[i].data();
    }

    std::vector<WGPUConstantEntry> vsConstants;
    vsConstants.reserve(desc.vertexConstants.size());
    for (const auto& c : desc.vertexConstants) {
        WGPUConstantEntry ce{WGPU_CONSTANT_ENTRY_INIT};
        ce.key = ToWgpuStr(c.key);
        ce.value = c.value;
        vsConstants.push_back(ce);
    }

    WGPURenderPipelineDescriptor rpDesc{WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT};
    rpDesc.label = ToWgpuStr(desc.label);
    rpDesc.layout = rawLayout;
    rpDesc.vertex.module = vsMod->Get();
    rpDesc.vertex.entryPoint = ToWgpuStr(desc.vertexEntry);
    rpDesc.vertex.bufferCount = vbLayouts.size();
    rpDesc.vertex.buffers = vbLayouts.empty() ? nullptr : vbLayouts.data();
    rpDesc.vertex.constantCount = vsConstants.size();
    rpDesc.vertex.constants = vsConstants.empty() ? nullptr : vsConstants.data();

    rpDesc.primitive.topology = ToWgpuTopology(desc.topology);
    if (desc.topology == Topology::TriangleStrip || desc.topology == Topology::LineStrip) {
        rpDesc.primitive.stripIndexFormat =
            (desc.stripIndexFormat == IndexFormat::Uint16) ? WGPUIndexFormat_Uint16 : WGPUIndexFormat_Uint32;
    }
    rpDesc.primitive.frontFace = (desc.frontFace == FrontFace::CW) ? WGPUFrontFace_CW : WGPUFrontFace_CCW;
    rpDesc.primitive.cullMode = ToWgpuCullMode(desc.cullMode);
    rpDesc.primitive.unclippedDepth = (desc.unclippedDepth && supportsDepthClipControl_) ? WGPU_TRUE : WGPU_FALSE;

    rpDesc.multisample.count = std::max(1u, desc.sampleCount);
    rpDesc.multisample.mask = ~uint32_t{0};
    rpDesc.multisample.alphaToCoverageEnabled = desc.alphaToCoverageEnabled ? WGPU_TRUE : WGPU_FALSE;

    std::vector<WGPUConstantEntry> fsConstants;

    WGPUDepthStencilState dsState{WGPU_DEPTH_STENCIL_STATE_INIT};
    if (desc.depthStencil.has_value()) {
        const auto& ds{*desc.depthStencil};
        dsState.format = ToWgpuFormat(ds.format);
        dsState.depthWriteEnabled = ds.depthWriteEnabled ? WGPUOptionalBool_True : WGPUOptionalBool_False;
        dsState.depthCompare = ToWgpuCompare(ds.depthCompare);
        dsState.depthBias = ds.depthBias;
        dsState.depthBiasSlopeScale = ds.depthBiasSlopeScale;
        dsState.depthBiasClamp = ds.depthBiasClamp;
        rpDesc.depthStencil = &dsState;
    }

    WGPUFragmentState fragState{WGPU_FRAGMENT_STATE_INIT};
    std::vector<WGPUColorTargetState> colorTargets(desc.colorTargets.size());
    std::vector<WGPUBlendState> blendStates(desc.colorTargets.size());
    if (!desc.fragmentEntry.empty()) {
        const ShaderHandle fsHandle{desc.fragmentShader.IsValid() ? desc.fragmentShader : desc.vertexShader};
        const auto* fsMod{shaders_.Get(fsHandle)};
        if (!fsMod || !(*fsMod)) {
            return std::unexpected("Invalid fragment ShaderHandle in RenderPipelineDesc");
        }
        for (size_t i{0}; i < desc.colorTargets.size(); ++i) {
            const auto& ct{desc.colorTargets[i]};
            colorTargets[i] = WGPU_COLOR_TARGET_STATE_INIT;
            colorTargets[i].format = ToWgpuFormat(ct.format);
            WGPUColorWriteMask mask{WGPUColorWriteMask_None};
            if (HasFlag(ct.writeMask, ColorWriteMask::Red)) {
                mask |= WGPUColorWriteMask_Red;
            }
            if (HasFlag(ct.writeMask, ColorWriteMask::Green)) {
                mask |= WGPUColorWriteMask_Green;
            }
            if (HasFlag(ct.writeMask, ColorWriteMask::Blue)) {
                mask |= WGPUColorWriteMask_Blue;
            }
            if (HasFlag(ct.writeMask, ColorWriteMask::Alpha)) {
                mask |= WGPUColorWriteMask_Alpha;
            }
            colorTargets[i].writeMask = mask;

            if (ct.blend.has_value()) {
                blendStates[i] = WGPU_BLEND_STATE_INIT;
                blendStates[i].color.operation = ToWgpuBlendOp(ct.blend->color.operation);
                blendStates[i].color.srcFactor = ToWgpuBlendFactor(ct.blend->color.srcFactor);
                blendStates[i].color.dstFactor = ToWgpuBlendFactor(ct.blend->color.dstFactor);
                blendStates[i].alpha.operation = ToWgpuBlendOp(ct.blend->alpha.operation);
                blendStates[i].alpha.srcFactor = ToWgpuBlendFactor(ct.blend->alpha.srcFactor);
                blendStates[i].alpha.dstFactor = ToWgpuBlendFactor(ct.blend->alpha.dstFactor);
                colorTargets[i].blend = &blendStates[i];
            }
        }
        fsConstants.reserve(desc.fragmentConstants.size());
        for (const auto& c : desc.fragmentConstants) {
            WGPUConstantEntry ce{WGPU_CONSTANT_ENTRY_INIT};
            ce.key = ToWgpuStr(c.key);
            ce.value = c.value;
            fsConstants.push_back(ce);
        }
        fragState.module = fsMod->Get();
        fragState.entryPoint = ToWgpuStr(desc.fragmentEntry);
        fragState.targetCount = colorTargets.size();
        fragState.targets = colorTargets.empty() ? nullptr : colorTargets.data();
        fragState.constantCount = fsConstants.size();
        fragState.constants = fsConstants.empty() ? nullptr : fsConstants.data();
        rpDesc.fragment = &fragState;
    }

    if (enableValidation_) {
        wgpuDevicePushErrorScope(device_.Get(), WGPUErrorFilter_Validation);
    }
    WgpuRenderPipeline rp{wgpuDeviceCreateRenderPipeline(device_.Get(), &rpDesc)};
    if (enableValidation_) {
        const ScopedErrorResult scopeRes{PopValidationScopeBlocking(instance_.Get(), device_.Get())};
        if (!scopeRes.ok) {
            return std::unexpected(
                std::format("WebGPU CreateRenderPipeline validation error for '{}': {}", desc.label, scopeRes.message));
        }
    }
    if (!rp) {
        return std::unexpected(std::format("WebGPU CreateRenderPipeline failed for '{}'", desc.label));
    }
    return renderPipelines_.Insert(std::move(rp));
}

core::Result<ComputePipelineHandle> WebGpuBackend::CreateComputePipeline(const ComputePipelineDesc& desc) {
    const auto* sm{shaders_.Get(desc.shader)};
    if (!sm || !(*sm)) {
        return std::unexpected("Invalid ShaderHandle in ComputePipelineDesc");
    }
    WGPUPipelineLayout rawLayout{nullptr};
    if (desc.layout.IsValid()) {
        const auto* pl{pipelineLayouts_.Get(desc.layout)};
        if (!pl || !(*pl)) {
            return std::unexpected("Invalid PipelineLayoutHandle in ComputePipelineDesc");
        }
        rawLayout = pl->Get();
    }

    std::vector<WGPUConstantEntry> csConstants;
    csConstants.reserve(desc.computeConstants.size());
    for (const auto& c : desc.computeConstants) {
        WGPUConstantEntry ce{WGPU_CONSTANT_ENTRY_INIT};
        ce.key = ToWgpuStr(c.key);
        ce.value = c.value;
        csConstants.push_back(ce);
    }

    WGPUComputePipelineDescriptor cpDesc{WGPU_COMPUTE_PIPELINE_DESCRIPTOR_INIT};
    cpDesc.label = ToWgpuStr(desc.label);
    cpDesc.layout = rawLayout;
    cpDesc.compute.module = sm->Get();
    cpDesc.compute.entryPoint = ToWgpuStr(desc.entryPoint);
    cpDesc.compute.constantCount = csConstants.size();
    cpDesc.compute.constants = csConstants.empty() ? nullptr : csConstants.data();

    if (enableValidation_) {
        wgpuDevicePushErrorScope(device_.Get(), WGPUErrorFilter_Validation);
    }
    WgpuComputePipeline cp{wgpuDeviceCreateComputePipeline(device_.Get(), &cpDesc)};
    if (enableValidation_) {
        const ScopedErrorResult scopeRes{PopValidationScopeBlocking(instance_.Get(), device_.Get())};
        if (!scopeRes.ok) {
            return std::unexpected(std::format("WebGPU CreateComputePipeline validation error for '{}': {}", desc.label,
                                               scopeRes.message));
        }
    }
    if (!cp) {
        return std::unexpected(std::format("WebGPU CreateComputePipeline failed for '{}'", desc.label));
    }
    return computePipelines_.Insert(std::move(cp));
}

} // namespace bgl::rhi::wgpu_backend

#endif // BGL_PLATFORM_NATIVE || BGL_PLATFORM_WASM
