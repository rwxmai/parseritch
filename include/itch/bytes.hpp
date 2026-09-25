#pragma once

#include "itch/platform.hpp"

#include <cstdint>
#include <cstring>

namespace itch {

ITCH_ALWAYS_INLINE uint16_t load_be16(const uint8_t* p) noexcept {
    uint16_t v;
    std::memcpy(&v, p, sizeof v);
    return __builtin_bswap16(v);
}

ITCH_ALWAYS_INLINE uint32_t load_be32(const uint8_t* p) noexcept {
    uint32_t v;
    std::memcpy(&v, p, sizeof v);
    return __builtin_bswap32(v);
}

ITCH_ALWAYS_INLINE uint64_t load_be64(const uint8_t* p) noexcept {
    uint64_t v;
    std::memcpy(&v, p, sizeof v);
    return __builtin_bswap64(v);
}

// the previous 2 bytes hold the tracking number so load all 8 and mask those 2 off
ITCH_ALWAYS_INLINE uint64_t load_be48_overread(const uint8_t* p) noexcept {
    return load_be64(p - 2) & 0x0000'FFFF'FFFF'FFFFULL;
}

// use this one if we only have the 6 timestamp bytes
ITCH_ALWAYS_INLINE uint64_t load_be48(const uint8_t* p) noexcept {
    return (static_cast<uint64_t>(load_be16(p)) << 32) | load_be32(p + 2);
}

ITCH_ALWAYS_INLINE void store_be16(uint8_t* p, uint16_t v) noexcept {
    v = __builtin_bswap16(v);
    std::memcpy(p, &v, sizeof v);
}

ITCH_ALWAYS_INLINE void store_be32(uint8_t* p, uint32_t v) noexcept {
    v = __builtin_bswap32(v);
    std::memcpy(p, &v, sizeof v);
}

ITCH_ALWAYS_INLINE void store_be64(uint8_t* p, uint64_t v) noexcept {
    v = __builtin_bswap64(v);
    std::memcpy(p, &v, sizeof v);
}

ITCH_ALWAYS_INLINE void store_be48(uint8_t* p, uint64_t v) noexcept {
    store_be16(p, static_cast<uint16_t>(v >> 32));
    store_be32(p + 2, static_cast<uint32_t>(v));
}

}
