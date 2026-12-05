/**
 * @file SlotPool.hpp
 * @brief Contiguous O(1) generational slot pool backing RHI handles inside backend implementations.
 */
#ifndef BGL_RHI_SLOTPOOL_HPP
#define BGL_RHI_SLOTPOOL_HPP

#include "rhi/Handles.hpp"
#include <concepts>
#include <cstdint>
#include <functional>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

namespace bgl::rhi {

/**
 * @class SlotPool
 * @brief Stores backend resource payloads in a contiguous vector with generational ABA protection.
 */
template <typename T, typename Tag>
class SlotPool {
public:
    using HandleType = Handle<Tag>;

    SlotPool() = default;

    template <typename... Args>
        requires std::constructible_from<T, Args...>
    [[nodiscard]] HandleType Emplace(Args&&... args) {
        if (!freeIndices_.empty()) {
            const uint32_t idx{freeIndices_.back()};
            freeIndices_.pop_back();
            Slot& slot{slots_[idx]};
            slot.payload.emplace(std::forward<Args>(args)...);
            ++activeCount_;
            return HandleType{idx, slot.generation};
        }
        const uint32_t idx{static_cast<uint32_t>(slots_.size())};
        Slot newSlot{};
        newSlot.payload.emplace(std::forward<Args>(args)...);
        newSlot.generation = 1u;
        slots_.push_back(std::move(newSlot));
        ++activeCount_;
        return HandleType{idx, 1u};
    }

    [[nodiscard]] HandleType Insert(T&& value) { return Emplace(std::move(value)); }

    /**
     * @brief C++23 deducing-`this` accessor returning `T*` or `const T*` depending on pool constness.
     */
    template <typename Self>
    [[nodiscard]] auto* Get(this Self&& self, HandleType handle) noexcept {
        using PtrType = std::conditional_t<std::is_const_v<std::remove_reference_t<Self>>, const T*, T*>;
        if (!handle.IsValid() || handle.index >= self.slots_.size()) {
            return PtrType{nullptr};
        }
        auto& slot{self.slots_[handle.index]};
        if (!slot.payload.has_value() || slot.generation != handle.generation) {
            return PtrType{nullptr};
        }
        return &(*slot.payload);
    }

    [[nodiscard]] std::optional<T> Remove(HandleType handle) noexcept {
        if (!handle.IsValid() || handle.index >= slots_.size()) {
            return std::nullopt;
        }
        Slot& slot{slots_[handle.index]};
        if (!slot.payload.has_value() || slot.generation != handle.generation) {
            return std::nullopt;
        }
        std::optional<T> out{std::move(slot.payload)};
        slot.payload.reset();
        // Advance generation (skipping 0 on wrap-around so 0 always means invalid)
        ++slot.generation;
        if (slot.generation == 0u) {
            slot.generation = 1u;
        }
        freeIndices_.push_back(handle.index);
        --activeCount_;
        return out;
    }

    template <std::invocable<T&> Fn>
    void ForEachActive(Fn&& fn) {
        for (auto& slot : slots_) {
            if (slot.payload.has_value()) {
                std::invoke(fn, *slot.payload);
            }
        }
    }

    void Clear() noexcept {
        slots_.clear();
        freeIndices_.clear();
        activeCount_ = 0;
    }

    [[nodiscard]] size_t ActiveCount() const noexcept { return activeCount_; }

private:
    struct Slot {
        std::optional<T> payload{};
        uint32_t generation{1u};
    };

    std::vector<Slot> slots_{};
    std::vector<uint32_t> freeIndices_{};
    size_t activeCount_{0};
};

} // namespace bgl::rhi

#endif // BGL_RHI_SLOTPOOL_HPP
