/**
 * @file CommandList.hpp
 * @brief Zero-virtual-overhead PMR command stream for RenderPass, ComputePass, and Transfer recording.
 */
#ifndef BGL_RHI_COMMANDLIST_HPP
#define BGL_RHI_COMMANDLIST_HPP

#include "rhi/Descriptors.hpp"
#include "rhi/Handles.hpp"
#include "rhi/Types.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <memory_resource>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace bgl::rhi {

class CommandEncoder;

/**
 * @namespace cmd
 * @brief Compact value-type command records stored inside `CommandEncoder`'s per-frame PMR arena.
 */
namespace cmd {

/**
 * @struct Overloaded
 * @brief C++20/23 visitor helper combining multiple callable lambdas for exhaustive `std::visit` dispatch.
 */
template <typename... Ts>
struct Overloaded : Ts... {
    using Ts::operator()...;
};

/** @brief Binds a graphics pipeline inside a render pass. */
struct SetRenderPipeline {
    RenderPipelineHandle pipeline{};
};

/** @brief Binds a descriptor set (`@group(index)`) with up to 4 dynamic uniform/storage offsets. */
struct SetBindGroup {
    uint32_t index{0};
    BindGroupHandle group{};
    std::array<uint32_t, 4> dynamicOffsets{};
    uint8_t dynamicOffsetCount{0};
};

/** @brief Constructs a `SetBindGroup` command copying up to 4 dynamic buffer offsets. */
[[nodiscard]] inline SetBindGroup MakeSetBindGroup(uint32_t index, BindGroupHandle group,
                                                   std::span<const uint32_t> dynamicOffsets) noexcept {
    SetBindGroup cmd{.index = index, .group = group};
    const size_t n{std::min(dynamicOffsets.size(), cmd.dynamicOffsets.size())};
    cmd.dynamicOffsetCount = static_cast<uint8_t>(n);
    std::ranges::copy_n(dynamicOffsets.begin(), static_cast<std::ptrdiff_t>(n), cmd.dynamicOffsets.begin());
    return cmd;
}

/** @brief Binds a vertex buffer slice to `slot`. */
struct SetVertexBuffer {
    uint32_t slot{0};
    BufferHandle buffer{};
    uint64_t offset{0};
    uint64_t size{kWholeSize};
};

/** @brief Binds an index buffer slice (`Uint16` or `Uint32`). */
struct SetIndexBuffer {
    BufferHandle buffer{};
    IndexFormat format{IndexFormat::Uint32};
    uint64_t offset{0};
    uint64_t size{kWholeSize};
};

/** @brief Updates the active scissor rectangle inside a render pass. */
struct SetScissorRect {
    uint32_t x{0};
    uint32_t y{0};
    uint32_t width{0};
    uint32_t height{0};
};

/** @brief Non-indexed draw command. */
struct Draw {
    uint32_t vertexCount{0};
    uint32_t instanceCount{1};
    uint32_t firstVertex{0};
    uint32_t firstInstance{0};
};

/** @brief Indexed draw command. */
struct DrawIndexed {
    uint32_t indexCount{0};
    uint32_t instanceCount{1};
    uint32_t firstIndex{0};
    int32_t baseVertex{0};
    uint32_t firstInstance{0};
};

/** @brief Sets the active viewport rectangle and depth range inside a render pass. */
struct SetViewport {
    float x{0.0f};
    float y{0.0f};
    float width{0.0f};
    float height{0.0f};
    float minDepth{0.0f};
    float maxDepth{1.0f};
};

/** @brief Sets the constant blend color used by `BlendFactor::Constant`. */
struct SetBlendConstant {
    std::array<float, 4> color{0.0f, 0.0f, 0.0f, 0.0f};
};

/** @brief Sets the stencil reference value for stencil comparison/operations. */
struct SetStencilReference {
    uint32_t reference{0};
};

/** @brief Indirect non-indexed draw command reading `DrawIndirectArgs` from a GPU buffer. */
struct DrawIndirect {
    BufferHandle indirectBuffer{};
    uint64_t indirectOffset{0};
};

/** @brief Indirect indexed draw command reading `DrawIndexedIndirectArgs` from a GPU buffer. */
struct DrawIndexedIndirect {
    BufferHandle indirectBuffer{};
    uint64_t indirectOffset{0};
};

/** @brief Variant of all commands valid inside a `RenderPassRecord`. */
using RenderCmd = std::variant<SetRenderPipeline, SetBindGroup, SetVertexBuffer, SetIndexBuffer, SetScissorRect,
                               SetViewport, SetBlendConstant, SetStencilReference, Draw, DrawIndexed, DrawIndirect,
                               DrawIndexedIndirect>;

/** @brief Binds a compute pipeline inside a compute pass. */
struct SetComputePipeline {
    ComputePipelineHandle pipeline{};
};

/** @brief Compute shader workgroup dispatch command. */
struct Dispatch {
    uint32_t x{1};
    uint32_t y{1};
    uint32_t z{1};
};

/** @brief Indirect compute dispatch reading `{x, y, z}` workgroup counts from a GPU buffer. */
struct DispatchIndirect {
    BufferHandle indirectBuffer{};
    uint64_t indirectOffset{0};
};

/** @brief Variant of all commands valid inside a `ComputePassRecord`. */
using ComputeCmd = std::variant<SetComputePipeline, SetBindGroup, Dispatch, DispatchIndirect>;

/** @brief Recorded graphics pass attachments and command stream in PMR memory. */
struct RenderPassRecord {
    std::pmr::string label;
    std::pmr::vector<RenderPassColorAttachment> colorAttachments;
    std::optional<RenderPassDepthAttachment> depthAttachment{};
    std::optional<PassTimestampWrites> timestampWrites{};
    std::pmr::vector<RenderCmd> commands;

    explicit RenderPassRecord(std::pmr::memory_resource* mr) : label{mr}, colorAttachments{mr}, commands{mr} {}
};

/** @brief Recorded compute pass metadata and command stream in PMR memory. */
struct ComputePassRecord {
    std::pmr::string label;
    std::optional<PassTimestampWrites> timestampWrites{};
    std::pmr::vector<ComputeCmd> commands;

    explicit ComputePassRecord(std::pmr::memory_resource* mr) : label{mr}, commands{mr} {}
};

/** @brief Buffer-to-buffer GPU copy command. */
struct CopyBufferToBuffer {
    BufferHandle src{};
    uint64_t srcOffset{0};
    BufferHandle dst{};
    uint64_t dstOffset{0};
    uint64_t size{0};
};

/** @brief Texture-to-texture GPU subresource copy command. */
struct CopyTextureToTexture {
    TextureCopyLocation src{};
    TextureCopyLocation dst{};
    Extent3D copySize{};
};

/** @brief Texture-to-buffer readback copy command. */
struct CopyTextureToBuffer {
    TextureCopyLocation src{};
    BufferCopyLocation dst{};
    Extent3D copySize{};
};

/** @brief Resolves hardware timestamp/occlusion queries into a destination buffer. */
struct ResolveQuerySet {
    QuerySetHandle querySet{};
    uint32_t firstQuery{0};
    uint32_t queryCount{0};
    BufferHandle destination{};
    uint64_t destinationOffset{0};
};

/** @brief Fills a GPU buffer range with zeroes. */
struct ClearBuffer {
    BufferHandle buffer{};
    uint64_t offset{0};
    uint64_t size{0};
};

/** @brief Variant of all top-level commands submitted to `IDeviceBackend::Submit()`. */
using EncoderCommand = std::variant<RenderPassRecord, ComputePassRecord, CopyBufferToBuffer, CopyTextureToTexture,
                                    CopyTextureToBuffer, ResolveQuerySet, ClearBuffer>;

} // namespace cmd

/**
 * @class RenderPassEncoder
 * @brief Lightweight, move-only inline recorder for draw commands inside a render pass.
 *        Zero virtual calls per draw; automatically finalizes the pass on scope exit or `.End()`.
 */
class RenderPassEncoder {
public:
    RenderPassEncoder() noexcept = default;
    explicit RenderPassEncoder(cmd::RenderPassRecord* record) noexcept : record_{record} {}

    ~RenderPassEncoder() noexcept { End(); }

    RenderPassEncoder(const RenderPassEncoder&) = delete;
    RenderPassEncoder& operator=(const RenderPassEncoder&) = delete;

    RenderPassEncoder(RenderPassEncoder&& other) noexcept
        : record_{std::exchange(other.record_, nullptr)},
          lastPipeline_{std::exchange(other.lastPipeline_, RenderPipelineHandle{})} {}

    RenderPassEncoder& operator=(RenderPassEncoder&& other) noexcept {
        if (this != &other) {
            End();
            record_ = std::exchange(other.record_, nullptr);
            lastPipeline_ = std::exchange(other.lastPipeline_, RenderPipelineHandle{});
        }
        return *this;
    }

    [[nodiscard]] explicit operator bool() const noexcept { return record_ != nullptr; }

    void SetPipeline(RenderPipelineHandle pipeline) {
        if (!record_ || !pipeline.IsValid() || pipeline == lastPipeline_) {
            return;
        }
        lastPipeline_ = pipeline;
        record_->commands.emplace_back(cmd::SetRenderPipeline{.pipeline = pipeline});
    }

    /** @brief Binds `group` at set `index` with optional dynamic buffer offsets. */
    void SetBindGroup(uint32_t index, BindGroupHandle group, std::span<const uint32_t> dynamicOffsets = {}) {
        if (!record_ || !group.IsValid()) {
            return;
        }
        record_->commands.emplace_back(cmd::MakeSetBindGroup(index, group, dynamicOffsets));
    }

    void SetVertexBuffer(uint32_t slot, BufferHandle buffer, uint64_t offset = 0, uint64_t size = kWholeSize) {
        if (!record_ || !buffer.IsValid()) {
            return;
        }
        record_->commands.emplace_back(
            cmd::SetVertexBuffer{.slot = slot, .buffer = buffer, .offset = offset, .size = size});
    }

    void SetIndexBuffer(BufferHandle buffer, IndexFormat format, uint64_t offset = 0, uint64_t size = kWholeSize) {
        if (!record_ || !buffer.IsValid()) {
            return;
        }
        record_->commands.emplace_back(
            cmd::SetIndexBuffer{.buffer = buffer, .format = format, .offset = offset, .size = size});
    }

    void SetScissorRect(uint32_t x, uint32_t y, uint32_t width, uint32_t height) {
        if (!record_) {
            return;
        }
        record_->commands.emplace_back(cmd::SetScissorRect{.x = x, .y = y, .width = width, .height = height});
    }

    void Draw(uint32_t vertexCount, uint32_t instanceCount = 1, uint32_t firstVertex = 0, uint32_t firstInstance = 0) {
        if (!record_ || vertexCount == 0 || instanceCount == 0) {
            return;
        }
        record_->commands.emplace_back(cmd::Draw{
            .vertexCount = vertexCount,
            .instanceCount = instanceCount,
            .firstVertex = firstVertex,
            .firstInstance = firstInstance,
        });
    }

    void DrawIndexed(uint32_t indexCount, uint32_t instanceCount = 1, uint32_t firstIndex = 0, int32_t baseVertex = 0,
                     uint32_t firstInstance = 0) {
        if (!record_ || indexCount == 0 || instanceCount == 0) {
            return;
        }
        record_->commands.emplace_back(cmd::DrawIndexed{
            .indexCount = indexCount,
            .instanceCount = instanceCount,
            .firstIndex = firstIndex,
            .baseVertex = baseVertex,
            .firstInstance = firstInstance,
        });
    }

    void SetViewport(float x, float y, float width, float height, float minDepth = 0.0f, float maxDepth = 1.0f) {
        if (!record_ || width <= 0.0f || height <= 0.0f) {
            return;
        }
        record_->commands.emplace_back(cmd::SetViewport{
            .x = x,
            .y = y,
            .width = width,
            .height = height,
            .minDepth = minDepth,
            .maxDepth = maxDepth,
        });
    }

    void SetBlendConstant(const std::array<float, 4>& color) {
        if (record_) {
            record_->commands.emplace_back(cmd::SetBlendConstant{.color = color});
        }
    }

    void SetStencilReference(uint32_t reference) {
        if (record_) {
            record_->commands.emplace_back(cmd::SetStencilReference{.reference = reference});
        }
    }

    void DrawIndirect(BufferHandle indirectBuffer, uint64_t indirectOffset = 0) {
        if (record_ && indirectBuffer.IsValid()) {
            record_->commands.emplace_back(
                cmd::DrawIndirect{.indirectBuffer = indirectBuffer, .indirectOffset = indirectOffset});
        }
    }

    void DrawIndexedIndirect(BufferHandle indirectBuffer, uint64_t indirectOffset = 0) {
        if (record_ && indirectBuffer.IsValid()) {
            record_->commands.emplace_back(
                cmd::DrawIndexedIndirect{.indirectBuffer = indirectBuffer, .indirectOffset = indirectOffset});
        }
    }

    void End() noexcept {
        record_ = nullptr;
        lastPipeline_ = RenderPipelineHandle{};
    }

private:
    cmd::RenderPassRecord* record_{nullptr};
    RenderPipelineHandle lastPipeline_{};
};

/**
 * @class ComputePassEncoder
 * @brief Lightweight, move-only inline recorder for compute dispatches.
 */
class ComputePassEncoder {
public:
    ComputePassEncoder() noexcept = default;
    explicit ComputePassEncoder(cmd::ComputePassRecord* record) noexcept : record_{record} {}

    ~ComputePassEncoder() noexcept { End(); }

    ComputePassEncoder(const ComputePassEncoder&) = delete;
    ComputePassEncoder& operator=(const ComputePassEncoder&) = delete;

    ComputePassEncoder(ComputePassEncoder&& other) noexcept
        : record_{std::exchange(other.record_, nullptr)},
          lastPipeline_{std::exchange(other.lastPipeline_, ComputePipelineHandle{})} {}

    ComputePassEncoder& operator=(ComputePassEncoder&& other) noexcept {
        if (this != &other) {
            End();
            record_ = std::exchange(other.record_, nullptr);
            lastPipeline_ = std::exchange(other.lastPipeline_, ComputePipelineHandle{});
        }
        return *this;
    }

    [[nodiscard]] explicit operator bool() const noexcept { return record_ != nullptr; }

    void SetPipeline(ComputePipelineHandle pipeline) {
        if (!record_ || !pipeline.IsValid() || pipeline == lastPipeline_) {
            return;
        }
        lastPipeline_ = pipeline;
        record_->commands.emplace_back(cmd::SetComputePipeline{.pipeline = pipeline});
    }

    /** @brief Binds `group` at set `index` with optional dynamic buffer offsets. */
    void SetBindGroup(uint32_t index, BindGroupHandle group, std::span<const uint32_t> dynamicOffsets = {}) {
        if (!record_ || !group.IsValid()) {
            return;
        }
        record_->commands.emplace_back(cmd::MakeSetBindGroup(index, group, dynamicOffsets));
    }

    void Dispatch(uint32_t workgroupsX, uint32_t workgroupsY = 1, uint32_t workgroupsZ = 1) {
        if (!record_ || workgroupsX == 0 || workgroupsY == 0 || workgroupsZ == 0) {
            return;
        }
        record_->commands.emplace_back(cmd::Dispatch{.x = workgroupsX, .y = workgroupsY, .z = workgroupsZ});
    }

    void DispatchIndirect(BufferHandle indirectBuffer, uint64_t indirectOffset = 0) {
        if (record_ && indirectBuffer.IsValid()) {
            record_->commands.emplace_back(
                cmd::DispatchIndirect{.indirectBuffer = indirectBuffer, .indirectOffset = indirectOffset});
        }
    }

    void End() noexcept {
        record_ = nullptr;
        lastPipeline_ = ComputePipelineHandle{};
    }

private:
    cmd::ComputePassRecord* record_{nullptr};
    ComputePipelineHandle lastPipeline_{};
};

/**
 * @class CommandEncoder
 * @brief Reusable PMR-backed command stream recording render passes, compute passes, copies, and query resolves.
 */
class CommandEncoder {
public:
    static constexpr size_t kDefaultArenaBytes{64u * 1024u};

    explicit CommandEncoder(std::string_view label = {}, size_t arenaBytes = kDefaultArenaBytes)
        : backingBuffer_(arenaBytes), arena_{backingBuffer_.data(), backingBuffer_.size()}, label_{label} {
        commands_.reserve(16);
    }

    CommandEncoder(const CommandEncoder&) = delete;
    CommandEncoder& operator=(const CommandEncoder&) = delete;

    CommandEncoder(CommandEncoder&&) = delete;
    CommandEncoder& operator=(CommandEncoder&&) = delete;

    void Reset(std::string_view label = {}) {
        commands_.clear();
        arena_.release();
        commands_.reserve(16);
        label_ = std::string{label};
    }

    [[nodiscard]] RenderPassEncoder BeginRenderPass(const RenderPassDesc& desc) {
        cmd::RenderPassRecord rec{&arena_};
        rec.label.assign(desc.label.data(), desc.label.size());
        rec.colorAttachments.assign(desc.colorAttachments.begin(), desc.colorAttachments.end());
        rec.depthAttachment = desc.depthAttachment;
        rec.timestampWrites = desc.timestampWrites;
        rec.commands.reserve(64);
        auto& emplaced{std::get<cmd::RenderPassRecord>(commands_.emplace_back(std::move(rec)))};
        return RenderPassEncoder{&emplaced};
    }

    [[nodiscard]] ComputePassEncoder BeginComputePass(const ComputePassDesc& desc = {}) {
        cmd::ComputePassRecord rec{&arena_};
        rec.label.assign(desc.label.data(), desc.label.size());
        rec.timestampWrites = desc.timestampWrites;
        rec.commands.reserve(16);
        auto& emplaced{std::get<cmd::ComputePassRecord>(commands_.emplace_back(std::move(rec)))};
        return ComputePassEncoder{&emplaced};
    }

    void CopyBufferToBuffer(BufferHandle src, uint64_t srcOffset, BufferHandle dst, uint64_t dstOffset, uint64_t size) {
        if (!src.IsValid() || !dst.IsValid() || size == 0) {
            return;
        }
        commands_.emplace_back(cmd::CopyBufferToBuffer{
            .src = src,
            .srcOffset = srcOffset,
            .dst = dst,
            .dstOffset = dstOffset,
            .size = size,
        });
    }

    void CopyTextureToTexture(const TextureCopyLocation& src, const TextureCopyLocation& dst,
                              const Extent3D& copySize) {
        if (!src.texture.IsValid() || !dst.texture.IsValid() || copySize.width == 0 || copySize.height == 0 ||
            copySize.depthOrArrayLayers == 0) {
            return;
        }
        commands_.emplace_back(cmd::CopyTextureToTexture{.src = src, .dst = dst, .copySize = copySize});
    }

    void CopyTextureToBuffer(const TextureCopyLocation& src, const BufferCopyLocation& dst, const Extent3D& copySize) {
        if (!src.texture.IsValid() || !dst.buffer.IsValid() || copySize.width == 0 || copySize.height == 0 ||
            copySize.depthOrArrayLayers == 0) {
            return;
        }
        commands_.emplace_back(cmd::CopyTextureToBuffer{.src = src, .dst = dst, .copySize = copySize});
    }

    void ResolveQuerySet(QuerySetHandle querySet, uint32_t firstQuery, uint32_t queryCount, BufferHandle destination,
                         uint64_t destinationOffset = 0) {
        if (!querySet.IsValid() || !destination.IsValid() || queryCount == 0) {
            return;
        }
        commands_.emplace_back(cmd::ResolveQuerySet{
            .querySet = querySet,
            .firstQuery = firstQuery,
            .queryCount = queryCount,
            .destination = destination,
            .destinationOffset = destinationOffset,
        });
    }

    void ClearBuffer(BufferHandle buffer, uint64_t offset = 0, uint64_t size = kWholeSize) {
        if (buffer.IsValid() && size > 0) {
            commands_.emplace_back(cmd::ClearBuffer{.buffer = buffer, .offset = offset, .size = size});
        }
    }

    [[nodiscard]] std::string_view GetLabel() const noexcept { return label_; }
    [[nodiscard]] std::span<const cmd::EncoderCommand> Commands() const noexcept { return commands_; }
    [[nodiscard]] bool Empty() const noexcept { return commands_.empty(); }

private:
    std::vector<std::byte> backingBuffer_{};
    std::pmr::monotonic_buffer_resource arena_;
    std::vector<cmd::EncoderCommand> commands_{};
    std::string label_{};
};

} // namespace bgl::rhi

#endif // BGL_RHI_COMMANDLIST_HPP
