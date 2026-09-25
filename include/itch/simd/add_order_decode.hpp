#pragma once

#include "itch/bytes.hpp"
#include "itch/platform.hpp"

#include <array>
#include <cstdint>
#include <cstring>

namespace itch::simd {

struct alignas(32) AddOrderFields {
    uint64_t ref;
    uint64_t timestamp;
    uint32_t shares;
    uint32_t price;
    uint16_t locate;
    uint16_t tracking;
    char     side;
    uint8_t  zero_[3];

    friend bool operator==(const AddOrderFields&, const AddOrderFields&) = default;
};
static_assert(sizeof(AddOrderFields) == 32);

// the last 16 byte load ends at byte 47 so use scalar if only the 36 byte add is readable
inline constexpr std::size_t kAddOrderOverread = 48;

namespace detail {

// list the wire offsets in little endian output order and use -1 for padding
inline constexpr std::array<int, 32> kAddOrderSrc = {
    18, 17, 16, 15, 14, 13, 12, 11,
    10,  9,  8,  7,  6,  5, -1, -1,
    23, 22, 21, 20,
    35, 34, 33, 32,
     2,  1,
     4,  3,
    19,
    -1, -1, -1};

// set the high bit on bytes from other chunks so the shuffle zeroes them
consteval std::array<int8_t, 16> shuffle_mask(int chunk, int out_base) {
    std::array<int8_t, 16> m{};
    for (int k = 0; k < 16; ++k) {
        const int src = kAddOrderSrc[static_cast<std::size_t>(out_base + k)];
        m[static_cast<std::size_t>(k)] =
            (src >= 0 && src / 16 == chunk) ? static_cast<int8_t>(src % 16) : static_cast<int8_t>(-128);
    }
    return m;
}

template <int Chunk, int OutBase>
inline constexpr std::array<int8_t, 16> kMask = shuffle_mask(Chunk, OutBase);

template <int Chunk>
inline constexpr std::array<int8_t, 32> kMask256 = [] {
    std::array<int8_t, 32> m{};
    for (std::size_t k = 0; k < 16; ++k) {
        m[k]      = kMask<Chunk, 0>[k];
        m[16 + k] = kMask<Chunk, 16>[k];
    }
    return m;
}();

}

namespace scalar {

inline AddOrderFields decode_add_order(const uint8_t* msg) noexcept {
    AddOrderFields f{};
    f.ref       = load_be64(msg + 11);
    f.timestamp = load_be48_overread(msg + 5);
    f.shares    = load_be32(msg + 20);
    f.price     = load_be32(msg + 32);
    f.locate    = load_be16(msg + 1);
    f.tracking  = load_be16(msg + 3);
    f.side      = static_cast<char>(msg[19]);
    return f;
}

}

#if defined(ITCH_HAVE_SSSE3)
namespace ssse3 {

inline AddOrderFields decode_add_order(const uint8_t* msg) noexcept {
    using detail::kMask;
    const auto ld = [](const auto& m) { return _mm_loadu_si128(reinterpret_cast<const __m128i*>(m.data())); };
    const __m128i c0 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(msg));
    const __m128i c1 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(msg + 16));
    const __m128i c2 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(msg + 32));
    const __m128i lo = _mm_or_si128(_mm_shuffle_epi8(c0, ld(kMask<0, 0>)),
                                    _mm_shuffle_epi8(c1, ld(kMask<1, 0>)));
    const __m128i hi = _mm_or_si128(_mm_or_si128(_mm_shuffle_epi8(c0, ld(kMask<0, 16>)),
                                                 _mm_shuffle_epi8(c1, ld(kMask<1, 16>))),
                                    _mm_shuffle_epi8(c2, ld(kMask<2, 16>)));
    AddOrderFields f;
    _mm_store_si128(reinterpret_cast<__m128i*>(&f), lo);
    _mm_store_si128(reinterpret_cast<__m128i*>(&f) + 1, hi);
    return f;
}

}
#endif

#if defined(ITCH_HAVE_AVX2)
namespace avx2 {

inline AddOrderFields decode_add_order(const uint8_t* msg) noexcept {
    using detail::kMask256;
    const auto ld = [](const auto& m) { return _mm256_loadu_si256(reinterpret_cast<const __m256i*>(m.data())); };
    // vpshufb can't cross lanes so give both halves the same 16 input bytes
    const __m256i c0 = _mm256_broadcastsi128_si256(_mm_loadu_si128(reinterpret_cast<const __m128i*>(msg)));
    const __m256i c1 = _mm256_broadcastsi128_si256(_mm_loadu_si128(reinterpret_cast<const __m128i*>(msg + 16)));
    const __m256i c2 = _mm256_broadcastsi128_si256(_mm_loadu_si128(reinterpret_cast<const __m128i*>(msg + 32)));
    const __m256i out = _mm256_or_si256(_mm256_or_si256(_mm256_shuffle_epi8(c0, ld(kMask256<0>)),
                                                        _mm256_shuffle_epi8(c1, ld(kMask256<1>))),
                                        _mm256_shuffle_epi8(c2, ld(kMask256<2>)));
    AddOrderFields f;
    _mm256_store_si256(reinterpret_cast<__m256i*>(&f), out);
    return f;
}

}
#endif

}
