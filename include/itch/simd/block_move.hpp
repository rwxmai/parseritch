#pragma once

#include "itch/platform.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace itch::simd {

namespace detail {

// hide the copy pattern from the compiler so libc never picks a wider memmove here
ITCH_ALWAYS_INLINE void opaque(__m128i& v) noexcept { __asm__("" : "+x"(v)); }
template <class T>
ITCH_ALWAYS_INLINE void opaque(T& v) noexcept { __asm__("" : "+r"(v)); }

// copy from the end since shifting up would overwrite the next source element
ITCH_ALWAYS_INLINE void move_up(uint8_t* dst, const uint8_t* src, std::size_t n) noexcept {
    std::size_t i = n;
    while (i >= 16) {
        i -= 16;
        __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i));
        opaque(v);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i), v);
    }
    if (i >= 8) {
        i -= 8;
        uint64_t w;
        std::memcpy(&w, src + i, 8);
        opaque(w);
        std::memcpy(dst + i, &w, 8);
    }
    if (i >= 4) {
        uint32_t w;
        std::memcpy(&w, src, 4);
        opaque(w);
        std::memcpy(dst, &w, 4);
    }
}

// shifting down is safe in forward order
ITCH_ALWAYS_INLINE void move_down(uint8_t* dst, const uint8_t* src, std::size_t n) noexcept {
    std::size_t i = 0;
    while (i + 16 <= n) {
        __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i));
        opaque(v);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i), v);
        i += 16;
    }
    if (i + 8 <= n) {
        uint64_t w;
        std::memcpy(&w, src + i, 8);
        opaque(w);
        std::memcpy(dst + i, &w, 8);
        i += 8;
    }
    if (i + 4 <= n) {
        uint32_t w;
        std::memcpy(&w, src + i, 4);
        opaque(w);
        std::memcpy(dst + i, &w, 4);
    }
}

}

template <class T>
ITCH_ALWAYS_INLINE void shift_up(T* a, uint32_t pos, uint32_t count) noexcept {
    static_assert(sizeof(T) % 4 == 0);
    detail::move_up(reinterpret_cast<uint8_t*>(a + pos + 1),
                    reinterpret_cast<const uint8_t*>(a + pos), count * sizeof(T));
}

template <class T>
ITCH_ALWAYS_INLINE void shift_down(T* a, uint32_t pos, uint32_t count) noexcept {
    static_assert(sizeof(T) % 4 == 0);
    detail::move_down(reinterpret_cast<uint8_t*>(a + pos),
                      reinterpret_cast<const uint8_t*>(a + pos + 1), count * sizeof(T));
}

}
