#pragma once

#include "itch/platform.hpp"

#include <bit>
#include <cstdint>
#include <cstring>

namespace itch::simd {

inline constexpr uint8_t kCtrlEmpty   = 0xFF;
inline constexpr uint8_t kCtrlDeleted = 0x80;

// swar flags bit 7 of each matching byte so divide the bit index by 8 to get the slot
template <int Shift>
class BitMask {
public:
    constexpr explicit BitMask(uint64_t bits) noexcept : bits_(bits) {}

    [[nodiscard]] constexpr bool any() const noexcept { return bits_ != 0; }
    [[nodiscard]] constexpr uint32_t lowest() const noexcept {
        return static_cast<uint32_t>(std::countr_zero(bits_)) >> Shift;
    }
    constexpr void clear_lowest() noexcept { bits_ &= bits_ - 1; }

    struct Iter {
        uint64_t bits;
        constexpr uint32_t operator*() const noexcept {
            return static_cast<uint32_t>(std::countr_zero(bits)) >> Shift;
        }
        constexpr Iter& operator++() noexcept { bits &= bits - 1; return *this; }
        constexpr bool operator!=(const Iter& o) const noexcept { return bits != o.bits; }
    };
    [[nodiscard]] constexpr Iter begin() const noexcept { return {bits_}; }
    [[nodiscard]] constexpr Iter end() const noexcept { return {0}; }

private:
    uint64_t bits_;
};

struct GroupSwar {
    static constexpr uint32_t kWidth = 8;
    using Mask = BitMask<3>;
    static constexpr uint64_t kLsbs = 0x0101'0101'0101'0101ULL;
    static constexpr uint64_t kMsbs = 0x8080'8080'8080'8080ULL;

    uint64_t ctrl;

    ITCH_ALWAYS_INLINE explicit GroupSwar(const uint8_t* p) noexcept { std::memcpy(&ctrl, p, 8); }

    // a borrow can flag an extra byte but the full ref check catches it
    [[nodiscard]] ITCH_ALWAYS_INLINE Mask match(uint8_t h2) const noexcept {
        const uint64_t x = ctrl ^ (kLsbs * h2);
        return Mask((x - kLsbs) & ~x & kMsbs);
    }
    // a false empty ends the probe early so check both high bits here
    [[nodiscard]] ITCH_ALWAYS_INLINE Mask match_empty() const noexcept {
        return Mask(ctrl & (ctrl << 1) & kMsbs);
    }
    [[nodiscard]] ITCH_ALWAYS_INLINE Mask match_empty_or_deleted() const noexcept {
        return Mask(ctrl & kMsbs);
    }
};

#if defined(ITCH_HAVE_SSE2)
struct GroupSse2 {
    static constexpr uint32_t kWidth = 16;
    using Mask = BitMask<0>;

    __m128i ctrl;

    ITCH_ALWAYS_INLINE explicit GroupSse2(const uint8_t* p) noexcept
        : ctrl(_mm_load_si128(reinterpret_cast<const __m128i*>(p))) {}

    [[nodiscard]] ITCH_ALWAYS_INLINE Mask match(uint8_t h2) const noexcept {
        const __m128i eq = _mm_cmpeq_epi8(ctrl, _mm_set1_epi8(static_cast<char>(h2)));
        return Mask(static_cast<uint32_t>(_mm_movemask_epi8(eq)));
    }
    [[nodiscard]] ITCH_ALWAYS_INLINE Mask match_empty() const noexcept {
        const __m128i eq = _mm_cmpeq_epi8(ctrl, _mm_set1_epi8(static_cast<char>(kCtrlEmpty)));
        return Mask(static_cast<uint32_t>(_mm_movemask_epi8(eq)));
    }
    [[nodiscard]] ITCH_ALWAYS_INLINE Mask match_empty_or_deleted() const noexcept {
        return Mask(static_cast<uint32_t>(_mm_movemask_epi8(ctrl)));
    }
};
#endif

#if defined(ITCH_HAVE_AVX2)
struct GroupAvx2 {
    static constexpr uint32_t kWidth = 32;
    using Mask = BitMask<0>;

    __m256i ctrl;

    ITCH_ALWAYS_INLINE explicit GroupAvx2(const uint8_t* p) noexcept
        : ctrl(_mm256_load_si256(reinterpret_cast<const __m256i*>(p))) {}

    [[nodiscard]] ITCH_ALWAYS_INLINE Mask match(uint8_t h2) const noexcept {
        const __m256i eq = _mm256_cmpeq_epi8(ctrl, _mm256_set1_epi8(static_cast<char>(h2)));
        return Mask(static_cast<uint32_t>(_mm256_movemask_epi8(eq)));
    }
    [[nodiscard]] ITCH_ALWAYS_INLINE Mask match_empty() const noexcept {
        const __m256i eq = _mm256_cmpeq_epi8(ctrl, _mm256_set1_epi8(static_cast<char>(kCtrlEmpty)));
        return Mask(static_cast<uint32_t>(_mm256_movemask_epi8(eq)));
    }
    [[nodiscard]] ITCH_ALWAYS_INLINE Mask match_empty_or_deleted() const noexcept {
        return Mask(static_cast<uint32_t>(_mm256_movemask_epi8(ctrl)));
    }
};
#endif

#if defined(ITCH_FORCE_SCALAR)
using GroupBest = GroupSwar;
#elif defined(ITCH_HAVE_AVX2)
using GroupBest = GroupAvx2;
#elif defined(ITCH_HAVE_SSE2)
using GroupBest = GroupSse2;
#else
using GroupBest = GroupSwar;
#endif

}
