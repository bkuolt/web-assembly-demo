/**
 * @file PipelineEffects.cpp
 * @brief GPU/CPU mipmap chain generation, opaque transmission copy mips, and 3D selection silhouette outlines via `bgl::rhi`.
 */
#include "core/Log.hpp"
#include "core/MemoryTracker.hpp"
#include "gpu/DrawHelpers.hpp"
#include "gpu/Pipeline.hpp"
#include "gpu/PipelineHelpers.hpp"
#include "gpu/ShaderManager.hpp"
#include "scene/Scene.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <span>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace bgl::gpu {
using namespace detail;

namespace {

void EncodeGpuMipChain(rhi::Device* device, rhi::BindGroupLayoutHandle mipGenBgl, rhi::CommandEncoder& encoder,
                       rhi::TextureHandle texture, uint32_t mipLevels, rhi::Format fmt,
                       rhi::RenderPipelineHandle pipeline, std::string_view passLabel) {
    if (!device || !device->IsValid() || !mipGenBgl || !pipeline || !texture || mipLevels <= 1) {
        return;
    }

    // Execute per-mip downsample passes to populate the texture mip chain.
    for (uint32_t level{1}; level < mipLevels; ++level) {
        auto srcViewRes = device->CreateTextureView(texture, {
                                                                 .label = "MipGen_SrcView",
                                                                 .format = fmt,
                                                                 .dimension = rhi::TextureViewDimension::View2D,
                                                                 .baseMipLevel = level - 1,
                                                                 .mipLevelCount = 1,
                                                                 .baseArrayLayer = 0,
                                                                 .arrayLayerCount = 1,
                                                                 .aspect = rhi::TextureAspect::All,
                                                             });
        auto dstViewRes = device->CreateTextureView(texture, {
                                                                 .label = "MipGen_DstView",
                                                                 .format = fmt,
                                                                 .dimension = rhi::TextureViewDimension::View2D,
                                                                 .baseMipLevel = level,
                                                                 .mipLevelCount = 1,
                                                                 .baseArrayLayer = 0,
                                                                 .arrayLayerCount = 1,
                                                                 .aspect = rhi::TextureAspect::All,
                                                             });
        if (!srcViewRes || !dstViewRes) {
            break;
        }

        const std::array<rhi::BindGroupEntry, 1> bgEntries{{
            rhi::BindGroupEntry::TextureView(0, srcViewRes->Get()),
        }};
        auto srcBgRes = device->CreateBindGroup({
            .label = "MipGen_SrcBg",
            .layout = mipGenBgl,
            .entries = bgEntries,
        });
        if (!srcBgRes) {
            break;
        }

        rhi::CommandEncoder stepEnc{passLabel};
        const std::array<rhi::RenderPassColorAttachment, 1> colorAtts{{
            {
                .view = dstViewRes->Get(),
                .loadOp = rhi::LoadOp::Clear,
                .storeOp = rhi::StoreOp::Store,
                .clearValue = {0.0, 0.0, 0.0, 1.0},
            },
        }};
        if (auto pass = stepEnc.BeginRenderPass({.label = passLabel, .colorAttachments = colorAtts})) {
            pass.SetPipeline(pipeline);
            pass.SetBindGroup(0, srcBgRes->Get());
            pass.Draw(3, 1, 0, 0);
            pass.End();
        }
        device->Submit(stepEnc);
    }
    (void)encoder;
}

} // namespace

uint32_t PipelineManager::CalculateMipLevels(uint32_t width, uint32_t height) noexcept {
    const uint32_t maxDim{std::max(width, height)};
    return std::max(1u, static_cast<uint32_t>(std::bit_width(maxDim)));
}

std::vector<uint8_t> PipelineManager::GenerateNextMipLevel(const uint8_t* src, uint32_t srcW, uint32_t srcH,
                                                           uint32_t dstW, uint32_t dstH, bool isNormalMap) {
    if (!src || srcW == 0 || srcH == 0) {
        return std::vector<uint8_t>(static_cast<size_t>(dstW) * dstH * 4);
    }
    return GenerateNextMipLevel(std::span<const uint8_t>{src, static_cast<size_t>(srcW) * srcH * 4}, srcW, srcH, dstW,
                                dstH, isNormalMap);
}

std::vector<uint8_t> PipelineManager::GenerateNextMipLevel(std::span<const uint8_t> src, uint32_t srcW, uint32_t srcH,
                                                           uint32_t dstW, uint32_t dstH, bool isNormalMap) {
    std::vector<uint8_t> dst(static_cast<size_t>(dstW) * dstH * 4);
    if (src.empty() || srcW == 0 || srcH == 0 || dstW == 0 || dstH == 0 ||
        src.size() < static_cast<size_t>(srcW) * srcH * 4) {
        return dst;
    }

    for (uint32_t y{0}; y < dstH; ++y) {
        for (uint32_t x{0}; x < dstW; ++x) {
            const uint32_t srcX0{std::min(x * 2, srcW - 1)};
            const uint32_t srcX1{std::min(x * 2 + 1, srcW - 1)};
            const uint32_t srcY0{std::min(y * 2, srcH - 1)};
            const uint32_t srcY1{std::min(y * 2 + 1, srcH - 1)};

            std::span<const uint8_t> p00{src.subspan((static_cast<size_t>(srcY0) * srcW + srcX0) * 4, 4)};
            std::span<const uint8_t> p10{src.subspan((static_cast<size_t>(srcY0) * srcW + srcX1) * 4, 4)};
            std::span<const uint8_t> p01{src.subspan((static_cast<size_t>(srcY1) * srcW + srcX0) * 4, 4)};
            std::span<const uint8_t> p11{src.subspan((static_cast<size_t>(srcY1) * srcW + srcX1) * 4, 4)};

            const size_t dstIdx{(static_cast<size_t>(y) * dstW + x) * 4};
            if (isNormalMap) {
                auto unpackN = [](std::span<const uint8_t> p) -> glm::vec3 {
                    return glm::vec3{(static_cast<float>(p[0]) / 255.0f) * 2.0f - 1.0f,
                                     (static_cast<float>(p[1]) / 255.0f) * 2.0f - 1.0f,
                                     (static_cast<float>(p[2]) / 255.0f) * 2.0f - 1.0f};
                };
                glm::vec3 avgN{unpackN(p00) + unpackN(p10) + unpackN(p01) + unpackN(p11)};
                const float len{glm::length(avgN)};
                avgN = (len > 1e-5f) ? (avgN / len) : glm::vec3{0.0f, 0.0f, 1.0f};
                dst[dstIdx + 0] =
                    static_cast<uint8_t>(std::clamp((avgN.x * 0.5f + 0.5f) * 255.0f + 0.5f, 0.0f, 255.0f));
                dst[dstIdx + 1] =
                    static_cast<uint8_t>(std::clamp((avgN.y * 0.5f + 0.5f) * 255.0f + 0.5f, 0.0f, 255.0f));
                dst[dstIdx + 2] =
                    static_cast<uint8_t>(std::clamp((avgN.z * 0.5f + 0.5f) * 255.0f + 0.5f, 0.0f, 255.0f));
                const uint32_t sumA{static_cast<uint32_t>(p00[3]) + p10[3] + p01[3] + p11[3]};
                dst[dstIdx + 3] = static_cast<uint8_t>((sumA + 2) / 4);
            } else {
                for (int c{0}; c < 4; ++c) {
                    const uint32_t sum{static_cast<uint32_t>(p00[c]) + static_cast<uint32_t>(p10[c]) +
                                       static_cast<uint32_t>(p01[c]) + static_cast<uint32_t>(p11[c])};
                    dst[dstIdx + c] = static_cast<uint8_t>((sum + 2) / 4);
                }
            }
        }
    }
    return dst;
}

void PipelineManager::InitMipGenPipelines() {
    if (!device_ || !device_->IsValid()) {
        return;
    }

    const std::array<rhi::BindGroupLayoutEntry, 1> bglEntries{{
        rhi::BindGroupLayoutEntry::Texture(0, rhi::ShaderStage::Fragment, rhi::TextureSampleType::Float,
                                           rhi::TextureViewDimension::View2D),
    }};
    if (auto res = device_->CreateBindGroupLayout({.label = "MipGen_BGL", .entries = bglEntries}); res) {
        mipGenBgl_ = std::move(*res);
    }
    if (!mipGenBgl_) {
        return;
    }

    const std::array<rhi::BindGroupLayoutHandle, 1> bgls{mipGenBgl_.Get()};
    if (auto plRes = device_->CreatePipelineLayout({.label = "MipGen_PL", .bindGroupLayouts = bgls}); plRes) {
        mipGenPipelineLayout_ = std::move(*plRes);
    }
    if (!mipGenPipelineLayout_) {
        return;
    }

    if (auto res = CreateMipGenPipelines(false); !res) {
        BGL_LOG_WARN("Failed to compile MipGen WGSL module ({}); uncompressed textures will skip GPU mips",
                     res.error());
    }
}

core::Result<void> PipelineManager::CreateMipGenPipelines(bool validateScope) {
    if (!device_ || !device_->IsValid() || !mipGenPipelineLayout_) {
        return std::unexpected("Cannot create MipGen pipelines without device or pipeline layout");
    }

    auto shaderModuleRes =
        ShaderManager::Instance().LoadAndCompile(device_, "mipgen.wgsl", "MipGen_WGSL", validateScope);
    if (!shaderModuleRes) {
        return std::unexpected(shaderModuleRes.error());
    }

    auto createMipPipeline = [&](rhi::Format fmt, std::string_view fsEntry,
                                 std::string_view label) -> RenderPipelineHandle {
        const std::array<rhi::ColorTargetState, 1> targets{{
            {
                .format = fmt,
                .blend = std::nullopt,
                .writeMask = rhi::ColorWriteMask::All,
            },
        }};
        auto rpRes = device_->CreateRenderPipeline({
            .label = label,
            .layout = mipGenPipelineLayout_.Get(),
            .vertexShader = shaderModuleRes->Get(),
            .vertexEntry = "vs_mip",
            .fragmentShader = shaderModuleRes->Get(),
            .fragmentEntry = fsEntry,
            .colorTargets = targets,
            .topology = rhi::Topology::TriangleList,
            .cullMode = rhi::CullMode::None,
            .sampleCount = 1,
        });
        return rpRes ? std::move(*rpRes) : RenderPipelineHandle{};
    };

    RenderPipelineHandle nextUnorm = createMipPipeline(rhi::Format::RGBA8Unorm, "fs_mip", "MipGen_RGBA8Unorm");
    RenderPipelineHandle nextSrgb = createMipPipeline(rhi::Format::RGBA8UnormSrgb, "fs_mip", "MipGen_RGBA8UnormSrgb");
    RenderPipelineHandle nextNormal = createMipPipeline(rhi::Format::RGBA8Unorm, "fs_mip_normal", "MipGen_Normal");
    RenderPipelineHandle nextHdr = createMipPipeline(rhi::Format::RGBA16Float, "fs_mip", "MipGen_RGBA16Float");

    if (!nextUnorm || !nextSrgb || !nextNormal || !nextHdr) {
        return std::unexpected("Failed to create MipGen render pipelines");
    }

    mipGenUnormPipeline_ = std::move(nextUnorm);
    mipGenSrgbPipeline_ = std::move(nextSrgb);
    mipGenNormalPipeline_ = std::move(nextNormal);
    mipGenHdrPipeline_ = std::move(nextHdr);
    return {};
}

void PipelineManager::GenerateTextureMipsGpu(rhi::CommandEncoder& encoder, rhi::TextureHandle texture, uint32_t width,
                                             uint32_t height, uint32_t mipLevels, bool isSrgb, bool isNormalMap) {
    (void)width;
    (void)height;
    if (!device_ || !device_->IsValid() || !mipGenBgl_ || !texture || mipLevels <= 1) {
        return;
    }

    rhi::RenderPipelineHandle pipeline{};
    if (isNormalMap) {
        pipeline = mipGenNormalPipeline_.Get();
    } else if (isSrgb) {
        pipeline = mipGenSrgbPipeline_.Get();
    } else {
        pipeline = mipGenUnormPipeline_.Get();
    }
    if (!pipeline) {
        return;
    }

    const rhi::Format fmt{isSrgb ? rhi::Format::RGBA8UnormSrgb : rhi::Format::RGBA8Unorm};
    EncodeGpuMipChain(device_, mipGenBgl_.Get(), encoder, texture, mipLevels, fmt, pipeline, "GpuMipGenPass");
}

void PipelineManager::EnsureOpaqueCopyTexture(uint32_t width, uint32_t height) {
    width = std::max(1u, width);
    height = std::max(1u, height);
    if (opaqueColorCopyTexture_ && opaqueCopyWidth_ == width && opaqueCopyHeight_ == height) {
        return;
    }
    opaqueCopyWidth_ = width;
    opaqueCopyHeight_ = height;
    opaqueCopyMipCount_ = std::min(5u, CalculateMipLevels(width, height));
    for (auto& bg : opaqueCopyMipBindGroups_) {
        bg.Reset();
    }
    for (auto& mv : opaqueCopyMipViews_) {
        mv.Reset();
    }
    opaqueColorCopyView_.Reset();
    opaqueColorCopyTexture_.Reset();

    if (auto texRes = device_->CreateTexture({
            .label = "OpaqueColorCopyTexture",
            .size = {opaqueCopyWidth_, opaqueCopyHeight_, 1},
            .mipLevelCount = opaqueCopyMipCount_,
            .sampleCount = 1,
            .dimension = rhi::TextureDimension::Tex2D,
            .format = rhi::Format::RGBA16Float,
            .usage =
                rhi::TextureUsage::TextureBinding | rhi::TextureUsage::CopyDst | rhi::TextureUsage::RenderAttachment,
        });
        texRes) {
        opaqueColorCopyTexture_ = std::move(*texRes);
        if (auto viewRes = device_->CreateTextureView(opaqueColorCopyTexture_.Get(), {.label = "OpaqueColorCopyView"});
            viewRes) {
            opaqueColorCopyView_ = std::move(*viewRes);
        }
        for (uint32_t mip{0}; mip < opaqueCopyMipCount_; ++mip) {
            if (auto mvRes = device_->CreateTextureView(opaqueColorCopyTexture_.Get(),
                                                        {
                                                            .label = "OpaqueColorCopyMipView",
                                                            .format = rhi::Format::RGBA16Float,
                                                            .dimension = rhi::TextureViewDimension::View2D,
                                                            .baseMipLevel = mip,
                                                            .mipLevelCount = 1,
                                                            .baseArrayLayer = 0,
                                                            .arrayLayerCount = 1,
                                                            .aspect = rhi::TextureAspect::All,
                                                        });
                mvRes) {
                opaqueCopyMipViews_[mip] = std::move(*mvRes);
            }
        }
        if (mipGenBgl_) {
            for (uint32_t level{1}; level < opaqueCopyMipCount_; ++level) {
                if (!opaqueCopyMipViews_[level - 1]) {
                    break;
                }
                const std::array<rhi::BindGroupEntry, 1> bgEntries{{
                    rhi::BindGroupEntry::TextureView(0, opaqueCopyMipViews_[level - 1].Get()),
                }};
                if (auto bgRes = device_->CreateBindGroup({
                        .label = "OpaqueCopyMip_SrcBg",
                        .layout = mipGenBgl_.Get(),
                        .entries = bgEntries,
                    });
                    bgRes) {
                    opaqueCopyMipBindGroups_[level - 1] = std::move(*bgRes);
                }
            }
        }
    }
    RebuildSceneGlobalsBindGroup();
}

void PipelineManager::GenerateOpaqueCopyMips(rhi::CommandEncoder& encoder) {
    if (!mipGenHdrPipeline_ || opaqueCopyMipCount_ <= 1) {
        return;
    }
    for (uint32_t level{1}; level < opaqueCopyMipCount_; ++level) {
        const auto& dstView = opaqueCopyMipViews_[level];
        const auto& srcBg = opaqueCopyMipBindGroups_[level - 1];
        if (!dstView || !srcBg) {
            break;
        }
        const std::array<rhi::RenderPassColorAttachment, 1> colorAtts{{
            {
                .view = dstView.Get(),
                .loadOp = rhi::LoadOp::Clear,
                .storeOp = rhi::StoreOp::Store,
                .clearValue = {0.0, 0.0, 0.0, 1.0},
            },
        }};
        if (auto pass = encoder.BeginRenderPass({
                .label = "OpaqueCopyHdrMipGenPass",
                .colorAttachments = colorAtts,
            })) {
            pass.SetPipeline(mipGenHdrPipeline_.Get());
            pass.SetBindGroup(0, srcBg.Get());
            pass.Draw(3, 1, 0, 0);
            pass.End();
        }
    }
}

core::Result<void> PipelineManager::CreateSelectionOutlinePipelines(bool validateScope) {
    if (!device_ || !device_->IsValid() || !mainPipelineLayout_) {
        return std::unexpected("Cannot create selection outline pipelines without initialized main layout");
    }

    auto maskModRes =
        ShaderManager::Instance().LoadAndCompile(device_, "outline.wgsl", "OutlineMask_WGSL", validateScope);
    auto compModRes =
        ShaderManager::Instance().LoadAndCompile(device_, "outline_comp.wgsl", "OutlineComp_WGSL", validateScope);
    if (!maskModRes || !compModRes) {
        return std::unexpected(!maskModRes ? maskModRes.error() : compModRes.error());
    }

    if (!outlineCompBgl_) {
        const std::array<rhi::BindGroupLayoutEntry, 2> entries{{
            rhi::BindGroupLayoutEntry::UniformBuffer(0, rhi::ShaderStage::Fragment, false, sizeof(glm::vec4) * 3u),
            rhi::BindGroupLayoutEntry::Texture(1, rhi::ShaderStage::Fragment,
                                               rhi::TextureSampleType::UnfilterableFloat,
                                               rhi::TextureViewDimension::View2D),
        }};
        auto bglRes = device_->CreateBindGroupLayout({.label = "OutlineComp_BGL", .entries = entries});
        if (!bglRes) {
            return std::unexpected("Failed to create OutlineComp bind group layout");
        }
        outlineCompBgl_ = std::move(*bglRes);
    }
    if (!outlineCompPl_) {
        const std::array<rhi::BindGroupLayoutHandle, 1> raw{outlineCompBgl_.Get()};
        if (auto plRes = device_->CreatePipelineLayout({.label = "OutlineComp_PL", .bindGroupLayouts = raw}); plRes) {
            outlineCompPl_ = std::move(*plRes);
        }
    }
    if (!outlineCompUniformBuffer_) {
        constexpr uint64_t kUbSize = sizeof(glm::vec4) * 3u;
        if (auto ubRes = device_->CreateBuffer({
                .label = "OutlineComp_Uniforms",
                .size = kUbSize,
                .usage = rhi::BufferUsage::Uniform | rhi::BufferUsage::CopyDst | rhi::BufferUsage::CpuRing,
            });
            ubRes) {
            outlineCompUniformBuffer_ = std::move(*ubRes);
            core::MemoryTracker::Instance().TrackBufferAlloc(kUbSize);
        }
    }

    VertexAndInstanceLayoutStorage layoutStorage;
    FillVertexAndInstanceLayouts(layoutStorage);

    const std::array<rhi::ColorTargetState, 1> maskTargets{{
        {
            .format = rhi::Format::RGBA8Unorm,
            .blend = std::nullopt,
            .writeMask = rhi::ColorWriteMask::All,
        },
    }};
    auto nextMaskRes = device_->CreateRenderPipeline({
        .label = "OutlineMask_Pipeline",
        .layout = mainPipelineLayout_.Get(),
        .vertexShader = maskModRes->Get(),
        .vertexEntry = "vs_outline_mask",
        .vertexBuffers = layoutStorage.layouts,
        .fragmentShader = maskModRes->Get(),
        .fragmentEntry = "fs_outline_mask",
        .colorTargets = maskTargets,
        .topology = rhi::Topology::TriangleList,
        .cullMode = rhi::CullMode::None,
        .sampleCount = 1,
    });

    const std::array<rhi::ColorTargetState, 1> compTargets{{
        {
            .format = hdrFormat_,
            .blend = rhi::BlendState::AlphaBlend(),
            .writeMask = rhi::ColorWriteMask::All,
        },
    }};
    auto nextCompRes = device_->CreateRenderPipeline({
        .label = "OutlineComposite_Pipeline",
        .layout = outlineCompPl_.Get(),
        .vertexShader = compModRes->Get(),
        .vertexEntry = "vs_outline_comp",
        .fragmentShader = compModRes->Get(),
        .fragmentEntry = "fs_outline_comp",
        .colorTargets = compTargets,
        .topology = rhi::Topology::TriangleList,
        .cullMode = rhi::CullMode::None,
        .sampleCount = 1,
    });

    if (!nextMaskRes || !nextCompRes || !outlineCompUniformBuffer_) {
        return std::unexpected("Failed to create selection outline RHI pipelines");
    }
    outlineMaskPipeline_ = std::move(*nextMaskRes);
    outlineCompPipeline_ = std::move(*nextCompRes);
    return {};
}

void PipelineManager::EnsureSelectionMaskTexture(uint32_t width, uint32_t height) {
    width = std::max(1u, width);
    height = std::max(1u, height);
    if (selectionMaskTexture_ && selectionMaskWidth_ == width && selectionMaskHeight_ == height) {
        return;
    }
    selectionMaskWidth_ = width;
    selectionMaskHeight_ = height;
    outlineCompBindGroup_.Reset();
    selectionMaskView_.Reset();
    selectionMaskTexture_.Reset();

    if (auto texRes = device_->CreateTexture({
            .label = "SelectionOutlineMaskTexture",
            .size = {width, height, 1},
            .mipLevelCount = 1,
            .sampleCount = 1,
            .dimension = rhi::TextureDimension::Tex2D,
            .format = rhi::Format::RGBA8Unorm,
            .usage = rhi::TextureUsage::RenderAttachment | rhi::TextureUsage::TextureBinding,
        });
        texRes) {
        selectionMaskTexture_ = std::move(*texRes);
        if (auto viewRes = device_->CreateTextureView(selectionMaskTexture_.Get(), {.label = "SelectionMaskView"});
            viewRes) {
            selectionMaskView_ = std::move(*viewRes);
        }
    }

    if (selectionMaskView_ && outlineCompBgl_ && outlineCompUniformBuffer_) {
        const std::array<rhi::BindGroupEntry, 2> bgEntries{{
            rhi::BindGroupEntry::Buffer(0, outlineCompUniformBuffer_.Get(), 0, sizeof(glm::vec4) * 3u),
            rhi::BindGroupEntry::TextureView(1, selectionMaskView_.Get()),
        }};
        if (auto bgRes = device_->CreateBindGroup({
                .label = "OutlineComp_BindGroup",
                .layout = outlineCompBgl_.Get(),
                .entries = bgEntries,
            });
            bgRes) {
            outlineCompBindGroup_ = std::move(*bgRes);
        }
    }
}

void PipelineManager::RenderSelectionOutline(rhi::CommandEncoder& encoder, scene::Scene& scene,
                                             const scene::SceneNode* selectedNode, const glm::mat4& viewProj,
                                             rhi::TextureViewHandle hdrResolveView, uint32_t width, uint32_t height) {
    if (!device_ || !device_->IsValid() || !selectedNode || !hdrResolveView || !outlineMaskPipeline_ ||
        !outlineCompPipeline_ || !sceneGlobalsBindGroup_) {
        return;
    }

    EnsureSelectionMaskTexture(width, height);
    if (!selectionMaskView_ || !outlineCompBindGroup_) {
        return;
    }

    mainPerDrawScratch_.clear();
    drawCallsScratch_.clear();
    frameInstanceTransformsScratch_.clear();

    std::unordered_set<const scene::SceneNode*> visitedNodes;
    constexpr uint32_t kMaxTraversalDepth{256u};
    auto collectNode = [&](auto& self, scene::SceneNode& node, uint32_t depth) -> void {
        if (depth >= kMaxTraversalDepth || !visitedNodes.insert(&node).second) {
            return;
        }
        auto prims = node.GetPrimitives();
        if (!prims.empty()) {
            uint32_t instStart = 0u;
            uint32_t instCount = 1u;
            if (!node.instanceTransforms.empty()) {
                instStart = static_cast<uint32_t>(1u + frameInstanceTransformsScratch_.size());
                instCount = static_cast<uint32_t>(node.instanceTransforms.size());
                frameInstanceTransformsScratch_.insert(frameInstanceTransformsScratch_.end(),
                                                       node.instanceTransforms.begin(), node.instanceTransforms.end());
            }

            for (scene::MeshPrimitive& prim : prims) {
                if (!prim.gpuVertexBuffer || !prim.gpuBindGroup) {
                    continue;
                }
                PreparedDrawBindings prepared{};
                PopulatePerDrawMorphAndSkin(device_, prim, &node, node.worldTransform, viewProj, currentLightViewProj_,
                                            0u, 0.0f, scene.skins, scene.allNodes, skinFrameId_,
                                            dummySkinBindGroup_.Get(), prepared);
                const uint32_t dynOffset = static_cast<uint32_t>(mainPerDrawScratch_.size() * sizeof(PerDrawUniforms));
                mainPerDrawScratch_.push_back(prepared.uniforms);
                drawCallsScratch_.push_back(DrawDispatchItem{
                    .prim = &prim,
                    .skinBindGroup = prepared.skinBindGroup,
                    .pipeline = outlineMaskPipeline_.Get(),
                    .dynamicOffset = dynOffset,
                    .clampedLod = 0u,
                    .instanceStart = instStart,
                    .instanceCount = instCount,
                });
            }
        }
        for (const auto& child : node.children) {
            if (child) {
                self(self, *child, depth + 1u);
            }
        }
    };
    collectNode(collectNode, *const_cast<scene::SceneNode*>(selectedNode), 0u);

    if (drawCallsScratch_.empty()) {
        return;
    }

    outlineInstanceBuffer_.Upload(frameInstanceTransformsScratch_);
    const rhi::BufferHandle instBuf = outlineInstanceBuffer_.GetBuffer();
    const rhi::BindGroupHandle perDrawBg = outlinePerDrawRing_.Upload(mainPerDrawScratch_);
    if (!instBuf || !perDrawBg) {
        return;
    }

    // 1. Render selected primitives into 1x RGBA8Unorm silhouette mask
    {
        const std::array<rhi::RenderPassColorAttachment, 1> maskAtts{{
            {
                .view = selectionMaskView_.Get(),
                .loadOp = rhi::LoadOp::Clear,
                .storeOp = rhi::StoreOp::Store,
                .clearValue = {0.0, 0.0, 0.0, 0.0},
            },
        }};

        if (auto pass = encoder.BeginRenderPass({
                .label = "Pass_SelectionOutlineMask",
                .colorAttachments = maskAtts,
            })) {
            pass.SetPipeline(outlineMaskPipeline_.Get());
            pass.SetBindGroup(0, sceneGlobalsBindGroup_.Get());
            for (const auto& dc : drawCallsScratch_) {
                scene::MeshPrimitive& prim = *dc.prim;
                pass.SetBindGroup(1, perDrawBg, std::span<const uint32_t, 1>{&dc.dynamicOffset, 1});
                pass.SetBindGroup(2, prim.gpuBindGroup.Get());
                pass.SetBindGroup(3, dc.skinBindGroup);
                pass.SetVertexBuffer(0, prim.gpuVertexBuffer.Get(), 0, prim.gpuVertexBufferSize);
                pass.SetVertexBuffer(1, instBuf, DynamicInstanceBuffer::GetByteOffset(dc.instanceStart),
                                     DynamicInstanceBuffer::GetSliceSize(dc.instanceCount));
                if (prim.gpuIndexBuffer && !prim.indices.empty()) {
                    const auto lod0 = prim.GetLodSlice(0u);
                    if (lod0.indexCount > 0u) {
                        pass.SetIndexBuffer(prim.gpuIndexBuffer.Get(), prim.indexFormat, 0, prim.gpuIndexBufferSize);
                        pass.DrawIndexed(lod0.indexCount, std::max(1u, dc.instanceCount), lod0.firstIndex, 0, 0);
                    }
                } else if (!prim.vertices.empty()) {
                    pass.Draw(static_cast<uint32_t>(prim.vertices.size()), std::max(1u, dc.instanceCount), 0, 0);
                }
            }
            pass.End();
        }
    }

    // 2. Composite crisp golden rim onto 1x HDR resolved texture before PostProcessPass
    {
        const std::array<glm::vec4, 3> compUniforms{
            glm::vec4{2.35f, 1.55f, 0.35f, 0.96f}, // HDR warm gold rim
            glm::vec4{1.0f, 0.72f, 0.22f, 0.055f}, // Soft subtle interior selection wash
            glm::vec4{2.75f, 0.0f, 0.0f, 0.0f},    // Outline width in pixels
        };
        device_->WriteBuffer(outlineCompUniformBuffer_.Get(), std::span<const glm::vec4>{compUniforms}, 0);

        const std::array<rhi::RenderPassColorAttachment, 1> compAtts{{
            {
                .view = hdrResolveView,
                .loadOp = rhi::LoadOp::Load,
                .storeOp = rhi::StoreOp::Store,
            },
        }};

        if (auto pass = encoder.BeginRenderPass({
                .label = "Pass_SelectionOutlineComposite",
                .colorAttachments = compAtts,
            })) {
            pass.SetPipeline(outlineCompPipeline_.Get());
            pass.SetBindGroup(0, outlineCompBindGroup_.Get());
            pass.Draw(3, 1, 0, 0);
            pass.End();
        }
    }
}

} // namespace bgl::gpu
