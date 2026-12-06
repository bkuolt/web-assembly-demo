/**
 * @file WasmAllocator.hpp
 * @brief Freestanding 16-byte aligned free-list heap allocator over imported WebAssembly linear memory.
 */
#ifndef BGL_WASM_ALLOCATOR_HPP
#define BGL_WASM_ALLOCATOR_HPP

#include <cstddef>
#include <cstdint>
#include <limits>

extern "C" {
extern unsigned char __heap_base; // NOLINT(bugprone-reserved-identifier)
}

namespace bgl::wasm_detail {

inline constexpr uint32_t kBlockMagic = 0x42474C48u;
inline constexpr size_t kPageSizeBytes = 65536u;

/** @brief Header preceding each allocated or free block in the WASM heap. */
struct alignas(16) BlockHeader {
    size_t size{0};
    BlockHeader* prev{nullptr};
    BlockHeader* next{nullptr};
    uint32_t magic{kBlockMagic};
    uint8_t free{0};
};

static_assert(sizeof(BlockHeader) % 16 == 0, "BlockHeader must keep 16-byte alignment");

inline BlockHeader* gHeapHead = nullptr;
inline BlockHeader* gHeapTail = nullptr;
inline unsigned char* gHeapTop = nullptr;

/** @brief Rounds `value` up to the nearest multiple of power-of-two `alignment`. */
[[nodiscard]] inline size_t AlignUp(size_t value, size_t alignment) noexcept {
    return (value + (alignment - 1u)) & ~(alignment - 1u);
}

/** @brief Returns the current byte capacity of WASM linear memory zero. */
[[nodiscard]] inline uintptr_t CurrentMemoryEndBytes() noexcept {
#if defined(__wasm__)
    return static_cast<uintptr_t>(__builtin_wasm_memory_size(0)) * kPageSizeBytes;
#else
    return 0u;
#endif
}

/** @brief Returns true when `[ptr, ptr + len)` lies inside valid linear memory. */
[[nodiscard]] inline bool IsRangeInWasmMemory(const void* ptr, size_t len) noexcept {
    if (!ptr) {
        return false;
    }
    const uintptr_t curEnd = CurrentMemoryEndBytes();
    if (curEnd == 0u) {
        return true; // Non-WASM host static analysis / unit builds skip linear-memory end check
    }
    const uintptr_t addr = reinterpret_cast<uintptr_t>(ptr);
    return addr <= curEnd && len <= (curEnd - addr);
}

/** @brief Grows WASM linear memory when needed to reach `requiredEndByte`. */
[[nodiscard]] inline bool EnsureHeapCapacity(uintptr_t requiredEndByte) noexcept {
    const uintptr_t curEnd = CurrentMemoryEndBytes();
    if (requiredEndByte <= curEnd) {
        return true;
    }
    const size_t delta = requiredEndByte - curEnd;
    const size_t pagesNeeded = (delta / kPageSizeBytes) + ((delta % kPageSizeBytes) != 0u ? 1u : 0u);
    if (pagesNeeded > static_cast<size_t>(std::numeric_limits<int>::max())) {
        return false;
    }
#if defined(__wasm__)
    const int prevPages = __builtin_wasm_memory_grow(0, static_cast<int>(pagesNeeded));
    return prevPages != -1;
#else
    return false;
#endif
}

/** @brief Splits a free block when the remainder fits a new header plus payload. */
inline void SplitFreeBlock(BlockHeader* cur, size_t alignedSize) noexcept {
    auto* curBytes = reinterpret_cast<unsigned char*>(cur);
    if ((cur->size - alignedSize) < (sizeof(BlockHeader) + 32u)) {
        return;
    }
    auto* split = reinterpret_cast<BlockHeader*>(curBytes + sizeof(BlockHeader) + alignedSize);
    split->size = cur->size - alignedSize - sizeof(BlockHeader);
    split->prev = cur;
    split->next = cur->next;
    split->magic = kBlockMagic;
    split->free = 1u;
    if (split->next) {
        split->next->prev = split;
    } else {
        gHeapTail = split;
    }
    cur->size = alignedSize;
    cur->next = split;
}

/** @brief Coalesces neighboring free blocks and reclaims trailing heap-top blocks. */
inline void CoalesceAndReclaim(BlockHeader* block) noexcept {
    if (block->next && block->next->magic == kBlockMagic && block->next->free != 0u) {
        BlockHeader* nextBlk = block->next;
        block->size += sizeof(BlockHeader) + nextBlk->size;
        block->next = nextBlk->next;
        if (block->next) {
            block->next->prev = block;
        } else {
            gHeapTail = block;
        }
        nextBlk->magic = 0u;
    }
    if (block->prev && block->prev->magic == kBlockMagic && block->prev->free != 0u) {
        BlockHeader* prevBlk = block->prev;
        prevBlk->size += sizeof(BlockHeader) + block->size;
        prevBlk->next = block->next;
        if (prevBlk->next) {
            prevBlk->next->prev = prevBlk;
        } else {
            gHeapTail = prevBlk;
        }
        block->magic = 0u;
        block = prevBlk;
    }

    if (block == gHeapTail && gHeapTop == reinterpret_cast<unsigned char*>(block) + sizeof(BlockHeader) + block->size) {
        gHeapTop = reinterpret_cast<unsigned char*>(block);
        gHeapTail = block->prev;
        if (gHeapTail) {
            gHeapTail->next = nullptr;
        } else {
            gHeapHead = nullptr;
        }
        block->magic = 0u;
    }
}

/** @brief Allocates at least `requestedBytes` aligned to 16 bytes from the WASM heap. */
[[nodiscard]] inline void* WasmMalloc(size_t requestedBytes) noexcept {
    if (requestedBytes == 0u) {
        requestedBytes = 16u;
    }
    if (requestedBytes > std::numeric_limits<size_t>::max() - 15u) {
        return nullptr;
    }
    const size_t alignedSize = AlignUp(requestedBytes, 16u);
    if (alignedSize > std::numeric_limits<size_t>::max() - sizeof(BlockHeader)) {
        return nullptr;
    }

    if (gHeapTop == nullptr) {
        const uintptr_t baseAddr = reinterpret_cast<uintptr_t>(&__heap_base);
        const size_t misalignment = AlignUp(baseAddr, 16u) - baseAddr;
        gHeapTop = &__heap_base + misalignment;
    }

    for (BlockHeader* cur = gHeapHead; cur != nullptr; cur = cur->next) {
        if (cur->magic == kBlockMagic && cur->free != 0u && cur->size >= alignedSize) {
            SplitFreeBlock(cur, alignedSize);
            cur->free = 0u;
            return reinterpret_cast<unsigned char*>(cur) + sizeof(BlockHeader);
        }
    }

    unsigned char* const blockBytes = gHeapTop;
    const size_t totalBytes = sizeof(BlockHeader) + alignedSize;
    const uintptr_t blockAddr = reinterpret_cast<uintptr_t>(blockBytes);
    if (totalBytes > std::numeric_limits<uintptr_t>::max() - blockAddr) {
        return nullptr;
    }
    if (!EnsureHeapCapacity(blockAddr + totalBytes)) {
        return nullptr;
    }

    auto* block = reinterpret_cast<BlockHeader*>(blockBytes);
    block->size = alignedSize;
    block->prev = gHeapTail;
    block->next = nullptr;
    block->magic = kBlockMagic;
    block->free = 0u;
    if (gHeapTail) {
        gHeapTail->next = block;
    } else {
        gHeapHead = block;
    }
    gHeapTail = block;
    gHeapTop = blockBytes + totalBytes;
    return blockBytes + sizeof(BlockHeader);
}

/** @brief Frees a previously allocated pointer, ignoring invalid, interior, or duplicate pointers. */
inline void WasmFree(void* ptr) noexcept {
    if (!ptr) {
        return;
    }
    auto* const bytePtr = static_cast<unsigned char*>(ptr);
    const uintptr_t addr = reinterpret_cast<uintptr_t>(bytePtr);
    if ((addr % 16u) != 0u || addr < sizeof(BlockHeader) || addr < reinterpret_cast<uintptr_t>(&__heap_base)) {
        return;
    }
    auto* block = reinterpret_cast<BlockHeader*>(bytePtr - sizeof(BlockHeader));
    if (!IsRangeInWasmMemory(block, sizeof(BlockHeader))) {
        return;
    }
    bool linked = false;
    for (BlockHeader* cur = gHeapHead; cur != nullptr; cur = cur->next) {
        if (cur == block) {
            linked = true;
            break;
        }
    }
    if (!linked || block->magic != kBlockMagic || block->free != 0u) {
        return;
    }
    block->free = 1u;
    CoalesceAndReclaim(block);
}

} // namespace bgl::wasm_detail

#endif // BGL_WASM_ALLOCATOR_HPP
