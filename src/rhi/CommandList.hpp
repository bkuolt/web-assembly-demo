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

struct SetRenderPipeline {
    RenderPipelineHandle pipeline{};
};

struct SetBindGroup {
    uint32_t index{0};
    BindGroupHandle group{};
    std::array<uint32_t, 4> dynamicOffsets{};
    uint8_t dynamicOffsetCount{0};
};

struct SetVertexBuffer {
    uint32_t slot{0};
    BufferHandle buffer{};
    uint64_t offset{0};
    uint64_t size{kWholeSize};
};

struct SetIndexBuffer {
    BufferHandle buffer{};
    IndexFormat format{IndexFormat::Uint32};
    uint64_t offset{0};
    uint64_t size{kWholeSize};
};

struct SetScissorRect {
    uint32_t x{0};
    uint32_t y{0};
    uint32_t width{0};
    uint32_t height{0};
};

struct Draw {
    uint32_t vertexCount{0};
    uint32_t instanceCount{1};
    uint32_t firstVertex{0};
    uint32_t firstInstance{0};
};

struct DrawIndexed {
    uint32_t indexCount{0};
    uint32_t instanceCount{1};
    uint32_t firstIndex{0};
    int32_t baseVertex{0};
    uint32_t firstInstance{0};
};

using RenderCmd =
    std::variant<SetRenderPipeline, SetBindGroup, SetVertexBuffer, SetIndexBuffer, SetScissorRect, Draw, DrawIndexed>;

struct SetComputePipeline {
    ComputePipelineHandle pipeline{};
};

struct Dispatch {
    uint32_t x{1};
    uint32_t y{1};
    uint32_t z{1};
};

using ComputeCmd = std::variant<SetComputePipeline, SetBindGroup, Dispatch>;

struct RenderPassRecord {
    std::pmr::string label;
    std::pmr::vector<RenderPassColorAttachment> colorAttachments;
    std::optional<RenderPassDepthAttachment> depthAttachment{};
    std::optional<PassTimestampWrites> timestampWrites{};
    std::pmr::vector<RenderCmd> commands;

    explicit RenderPassRecord(std::pmr::memory_resource* mr) : label{mr}, colorAttachments{mr}, commands{mr} {}
};

struct ComputePassRecord {
    std::pmr::string label;
    std::optional<PassTimestampWrites> timestampWrites{};
    std::pmr::vector<ComputeCmd> commands;

    explicit ComputePassRecord(std::pmr::memory_resource* mr) : label{mr}, commands{mr} {}
};

struct CopyBufferToBuffer {
    BufferHandle src{};
    uint64_t srcOffset{0};
    BufferHandle dst{};
    uint64_t dstOffset{0};
    uint64_t size{0};
};

struct CopyTextureToTexture {
    TextureCopyLocation src{};
    TextureCopyLocation dst{};
    Extent3D copySize{};
};

struct CopyTextureToBuffer {
    TextureCopyLocation src{};
    BufferCopyLocation dst{};
    Extent3D copySize{};
};

struct ResolveQuerySet {
    QuerySetHandle querySet{};
    uint32_t firstQuery{0};
    uint32_t queryCount{0};
    BufferHandle destination{};
    uint64_t destinationOffset{0};
};

using EncoderCommand = std::variant<RenderPassRecord, ComputePassRecord, CopyBufferToBuffer, CopyTextureToTexture,
                                    CopyTextureToBuffer, ResolveQuerySet>;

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

    void SetBindGroup(uint32_t index, BindGroupHandle group, std::span<const uint32_t> dynamicOffsets = {}) {
        if (!record_ || !group.IsValid()) {
            return;
        }
        cmd::SetBindGroup c{.index = index, .group = group};
        const size_t n{std::min(dynamicOffsets.size(), c.dynamicOffsets.size())};
        c.dynamicOffsetCount = static_cast<uint8_t>(n);
        std::ranges::copy_n(dynamicOffsets.begin(), static_cast<std::ptrdiff_t>(n), c.dynamicOffsets.begin());
        record_->commands.emplace_back(c);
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

    void SetBindGroup(uint32_t index, BindGroupHandle group, std::span<const uint32_t> dynamicOffsets = {}) {
        if (!record_ || !group.IsValid()) {
            return;
        }
        cmd::SetBindGroup c{.index = index, .group = group};
        const size_t n{std::min(dynamicOffsets.size(), c.dynamicOffsets.size())};
        c.dynamicOffsetCount = static_cast<uint8_t>(n);
        std::ranges::copy_n(dynamicOffsets.begin(), static_cast<std::ptrdiff_t>(n), c.dynamicOffsets.begin());
        record_->commands.emplace_back(c);
    }

    void Dispatch(uint32_t workgroupsX, uint32_t workgroupsY = 1, uint32_t workgroupsZ = 1) {
        if (!record_ || workgroupsX == 0 || workgroupsY == 0 || workgroupsZ == 0) {
            return;
        }
        record_->commands.emplace_back(cmd::Dispatch{.x = workgroupsX, .y = workgroupsY, .z = workgroupsZ});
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
