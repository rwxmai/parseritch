#pragma once

#include "itch/memory.hpp"
#include "itch/platform.hpp"
#include "itch/simd/group.hpp"

#include <bit>
#include <cassert>
#include <cstdint>
#include <cstring>

namespace itch {

struct Order {
    uint64_t ref;
    uint32_t price;  // price in ten thousandths
    uint32_t shares;
    uint16_t locate;
    uint8_t  side;
    uint8_t  pad_[5];
};
static_assert(sizeof(Order) == 24);

// refs are unique across symbols for the day so we can keep one map for the whole feed
template <class Group>
class BasicOrderMap {
    static constexpr uint32_t W = Group::kWidth;

public:
    struct Stats {
        uint64_t rehashes = 0;
        uint64_t grows    = 0;
    };

    explicit BasicOrderMap(std::size_t expected_orders = 1u << 20) {
        allocate(groups_for(expected_orders));
    }

    BasicOrderMap(const BasicOrderMap&)            = delete;
    BasicOrderMap& operator=(const BasicOrderMap&) = delete;

    [[nodiscard]] ITCH_ALWAYS_INLINE Order* find(uint64_t ref) noexcept {
        const uint64_t h  = hash(ref);
        const uint8_t  h2 = tag(h);
        std::size_t g = group_index(h);
        for (std::size_t step = 1;; ++step) {
            const Group grp(ctrl_ + g * W);
            // a tag match still needs the full ref check
            for (uint32_t i : grp.match(h2)) {
                Order* s = slots_ + g * W + i;
                if (ITCH_LIKELY(s->ref == ref)) return s;
            }
            if (ITCH_LIKELY(grp.match_empty().any())) return nullptr;
            g = (g + step) & group_mask_;
        }
    }

    [[nodiscard]] const Order* find(uint64_t ref) const noexcept {
        return const_cast<BasicOrderMap*>(this)->find(ref);
    }

    // insert assumes a new ref and leaves the other fields to the caller
    [[nodiscard]] ITCH_ALWAYS_INLINE Order* insert(uint64_t ref) noexcept {
        assert(find(ref) == nullptr && "duplicate order reference");
        if (ITCH_UNLIKELY(growth_left_ == 0)) rehash_for_insert();

        const uint64_t h = hash(ref);
        std::size_t g = group_index(h);
        for (std::size_t step = 1;; ++step) {
            const Group grp(ctrl_ + g * W);
            const auto free = grp.match_empty_or_deleted();
            if (ITCH_LIKELY(free.any())) {
                const std::size_t idx = g * W + free.lowest();
                if (ctrl_[idx] == simd::kCtrlEmpty) --growth_left_;
                else                                --tombstones_;
                ctrl_[idx] = tag(h);
                ++size_;
                Order* s = slots_ + idx;
                s->ref = ref;
                return s;
            }
            g = (g + step) & group_mask_;
        }
    }

    ITCH_ALWAYS_INLINE void erase(Order* s) noexcept {
        const auto idx = static_cast<std::size_t>(s - slots_);
        assert(idx < capacity_ && ctrl_[idx] < 0x80 && "erase of a non-full slot");
        const Group grp(ctrl_ + (idx / W) * W);
        // we can leave a slot empty if the group already stops the probe
        if (grp.match_empty().any()) {
            ctrl_[idx] = simd::kCtrlEmpty;
            ++growth_left_;
        } else {
            ctrl_[idx] = simd::kCtrlDeleted;
            ++tombstones_;
        }
        --size_;
    }

    ITCH_ALWAYS_INLINE void prefetch(uint64_t ref) const noexcept {
        const std::size_t g = group_index(hash(ref));
        __builtin_prefetch(ctrl_ + g * W);
        __builtin_prefetch(slots_ + g * W);
    }

    [[nodiscard]] std::size_t size() const noexcept { return size_; }
    [[nodiscard]] std::size_t capacity() const noexcept { return capacity_; }
    [[nodiscard]] std::size_t tombstones() const noexcept { return tombstones_; }
    [[nodiscard]] const Stats& stats() const noexcept { return stats_; }

    void clear() noexcept {
        std::memset(ctrl_, simd::kCtrlEmpty, capacity_);
        size_ = 0;
        tombstones_ = 0;
        growth_left_ = max_load(capacity_);
    }

    template <class F>
    void for_each(F&& f) const {
        for (std::size_t i = 0; i < capacity_; ++i)
            if (ctrl_[i] < 0x80) f(slots_[i]);
    }

private:
    // take the group and the 7 tag bits from the high end since low ref bits repeat
    static ITCH_ALWAYS_INLINE uint64_t hash(uint64_t ref) noexcept {
        return ref * 0x9E37'79B9'7F4A'7C15ULL;
    }
    ITCH_ALWAYS_INLINE std::size_t group_index(uint64_t h) const noexcept {
        return static_cast<std::size_t>(h >> group_shift_);
    }
    ITCH_ALWAYS_INLINE uint8_t tag(uint64_t h) const noexcept {
        return static_cast<uint8_t>((h >> (group_shift_ - 7)) & 0x7F);
    }

    static constexpr std::size_t max_load(std::size_t cap) noexcept { return cap - cap / 8; }

    static std::size_t groups_for(std::size_t orders) noexcept {
        const std::size_t slots = orders + orders / 7 + 1;
        std::size_t groups = std::bit_ceil((slots + W - 1) / W);
        // need 2 groups so we never shift by 64
        return groups < 2 ? 2 : groups;
    }

    void allocate(std::size_t groups) {
        capacity_    = groups * W;
        group_mask_  = groups - 1;
        group_shift_ = 64u - static_cast<unsigned>(std::countr_zero(groups));
        ctrl_buf_    = LargeBuffer(capacity_);
        slot_buf_    = LargeBuffer(capacity_ * sizeof(Order));
        ctrl_        = ctrl_buf_.as<uint8_t>();
        slots_       = slot_buf_.as<Order>();
        clear();
    }

    // if tombstones took up most of the space a fresh table of the same size is enough
    ITCH_COLD void rehash_for_insert() {
        const std::size_t groups = capacity_ / W;
        const bool grow = size_ * 2 > max_load(capacity_);
        LargeBuffer old_ctrl  = std::move(ctrl_buf_);
        LargeBuffer old_slots = std::move(slot_buf_);
        const std::size_t old_cap = capacity_;
        allocate(grow ? groups * 2 : groups);
        const auto* oc = old_ctrl.as<const uint8_t>();
        const auto* os = old_slots.as<const Order>();
        for (std::size_t i = 0; i < old_cap; ++i) {
            if (oc[i] < 0x80) *insert(os[i].ref) = os[i];
        }
        ++stats_.rehashes;
        if (grow) ++stats_.grows;
    }

    LargeBuffer ctrl_buf_;
    LargeBuffer slot_buf_;
    uint8_t*    ctrl_  = nullptr;
    Order*      slots_ = nullptr;
    std::size_t capacity_    = 0;
    std::size_t group_mask_  = 0;
    unsigned    group_shift_ = 64;
    std::size_t size_        = 0;
    std::size_t tombstones_  = 0;
    std::size_t growth_left_ = 0;
    Stats       stats_{};
};

using OrderMap = BasicOrderMap<simd::GroupBest>;

}
