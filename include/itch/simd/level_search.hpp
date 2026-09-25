#pragma once

#include "itch/platform.hpp"

#include <algorithm>
#include <cstdint>

namespace itch::simd {

// even a short tail needs 8 readable keys since we mask after the load
inline constexpr uint32_t kLevelSearchPad = 8;

#if !defined(ITCH_LEVEL_LINEAR_CHUNKS)
#  define ITCH_LEVEL_LINEAR_CHUNKS 4
#endif
inline constexpr uint32_t kLinearChunks = ITCH_LEVEL_LINEAR_CHUNKS;

namespace detail {

ITCH_ALWAYS_INLINE uint32_t popcount8(uint32_t m) noexcept {
    return static_cast<uint32_t>(__builtin_popcount(m));
}

// both branches keep ceil(n/2) keys in Khuong and Morin's search
ITCH_ALWAYS_INLINE uint32_t lower_bound_branchless(const uint32_t* a, uint32_t n,
                                                   uint32_t key) noexcept {
    const uint32_t* base = a;
    while (n > 1) {
        const uint32_t half = n / 2;
        base = (base[half] < key) ? base + half : base;
        n -= half;
    }
    return static_cast<uint32_t>(base - a) + static_cast<uint32_t>(n == 1 && *base < key);
}

}

namespace scalar {

inline uint32_t lower_bound(const uint32_t* keys, uint32_t n, uint32_t key) noexcept {
    return static_cast<uint32_t>(std::lower_bound(keys, keys + n, key) - keys);
}

inline uint32_t lower_bound_branchless(const uint32_t* keys, uint32_t n,
                                       uint32_t key) noexcept {
    return detail::lower_bound_branchless(keys, n, key);
}

template <uint32_t Chunks = kLinearChunks>
inline uint32_t lower_bound_from_back(const uint32_t* keys, uint32_t n,
                                      uint32_t key) noexcept {
    uint32_t i = n;
    const uint32_t stop = (n > Chunks * kLevelSearchPad) ? n - Chunks * kLevelSearchPad : 0;
    while (i > stop && keys[i - 1] >= key) --i;
    if (i > stop || i == 0) return i;
    return detail::lower_bound_branchless(keys, i, key);
}

}

#if defined(ITCH_HAVE_SSE2)
namespace sse2 {

// flip bit 31 on both sides so a signed compare gives the unsigned order
ITCH_ALWAYS_INLINE uint32_t lt_mask8(const uint32_t* p, __m128i key_biased) noexcept {
    const __m128i bias = _mm_set1_epi32(static_cast<int>(0x8000'0000u));
    const __m128i lo = _mm_xor_si128(_mm_loadu_si128(reinterpret_cast<const __m128i*>(p)), bias);
    const __m128i hi = _mm_xor_si128(_mm_loadu_si128(reinterpret_cast<const __m128i*>(p + 4)), bias);
    const auto m_lo = static_cast<uint32_t>(_mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(key_biased, lo))));
    const auto m_hi = static_cast<uint32_t>(_mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(key_biased, hi))));
    return m_lo | (m_hi << 4);
}

template <uint32_t Chunks = kLinearChunks>
inline uint32_t lower_bound_from_back(const uint32_t* keys, uint32_t n, uint32_t key) noexcept {
    const __m128i kb = _mm_set1_epi32(static_cast<int>(key ^ 0x8000'0000u));
    uint32_t i = n;
    for (uint32_t c = 0; c < Chunks && i >= kLevelSearchPad; ++c) {
        const uint32_t lt = lt_mask8(keys + i - 8, kb);
        if (lt != 0) return i - 8 + detail::popcount8(lt);
        i -= 8;
    }
    if (i >= kLevelSearchPad) return detail::lower_bound_branchless(keys, i, key);
    const uint32_t lt = lt_mask8(keys, kb) & ((1u << i) - 1u);
    return detail::popcount8(lt);
}

}
#endif

#if defined(ITCH_HAVE_SSE41)
namespace sse41 {

// the keys at or above target form a suffix so subtract the mask popcount from the end
ITCH_ALWAYS_INLINE uint32_t ge_mask8(const uint32_t* p, __m128i k) noexcept {
    const __m128i lo = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p));
    const __m128i hi = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p + 4));
    const auto m_lo = static_cast<uint32_t>(_mm_movemask_ps(_mm_castsi128_ps(_mm_cmpeq_epi32(_mm_max_epu32(lo, k), lo))));
    const auto m_hi = static_cast<uint32_t>(_mm_movemask_ps(_mm_castsi128_ps(_mm_cmpeq_epi32(_mm_max_epu32(hi, k), hi))));
    return m_lo | (m_hi << 4);
}

template <uint32_t Chunks = kLinearChunks>
inline uint32_t lower_bound_from_back(const uint32_t* keys, uint32_t n, uint32_t key) noexcept {
    const __m128i k = _mm_set1_epi32(static_cast<int>(key));
    uint32_t i = n;
    for (uint32_t c = 0; c < Chunks && i >= kLevelSearchPad; ++c) {
        const uint32_t ge = ge_mask8(keys + i - 8, k);
        if (ge != 0xFFu) return i - detail::popcount8(ge);
        i -= 8;
    }
    if (i >= kLevelSearchPad) return detail::lower_bound_branchless(keys, i, key);
    const uint32_t ge = ge_mask8(keys, k) & ((1u << i) - 1u);
    return i - detail::popcount8(ge);
}

}
#endif

#if defined(ITCH_HAVE_AVX2)
namespace avx2 {

ITCH_ALWAYS_INLINE uint32_t ge_mask8(const uint32_t* p, __m256i k) noexcept {
    const __m256i v  = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p));
    const __m256i ge = _mm256_cmpeq_epi32(_mm256_max_epu32(v, k), v);
    return static_cast<uint32_t>(_mm256_movemask_ps(_mm256_castsi256_ps(ge)));
}

template <uint32_t Chunks = kLinearChunks>
inline uint32_t lower_bound_from_back(const uint32_t* keys, uint32_t n, uint32_t key) noexcept {
    const __m256i k = _mm256_set1_epi32(static_cast<int>(key));
    uint32_t i = n;
    for (uint32_t c = 0; c < Chunks && i >= kLevelSearchPad; ++c) {
        const uint32_t ge = ge_mask8(keys + i - 8, k);
        if (ge != 0xFFu) return i - detail::popcount8(ge);
        i -= 8;
    }
    if (i >= kLevelSearchPad) return detail::lower_bound_branchless(keys, i, key);
    const uint32_t ge = ge_mask8(keys, k) & ((1u << i) - 1u);
    return i - detail::popcount8(ge);
}

}
#endif

ITCH_ALWAYS_INLINE uint32_t lower_bound_from_back(const uint32_t* keys, uint32_t n,
                                                  uint32_t key) noexcept {
#if defined(ITCH_FORCE_SCALAR)
    return scalar::lower_bound_from_back(keys, n, key);
#elif defined(ITCH_HAVE_AVX2)
    return avx2::lower_bound_from_back(keys, n, key);
#elif defined(ITCH_HAVE_SSE41)
    return sse41::lower_bound_from_back(keys, n, key);
#elif defined(ITCH_HAVE_SSE2)
    return sse2::lower_bound_from_back(keys, n, key);
#else
    return scalar::lower_bound_from_back(keys, n, key);
#endif
}

}
