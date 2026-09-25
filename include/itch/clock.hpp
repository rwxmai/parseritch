#pragma once

#include "itch/platform.hpp"

#include <chrono>
#include <cstdint>
#include <thread>

namespace itch {

// use intel's fenced tsc reads so earlier work finishes before we start timing
class TscClock {
public:
    [[nodiscard]] static ITCH_ALWAYS_INLINE uint64_t now() noexcept { return __rdtsc(); }

    [[nodiscard]] static ITCH_ALWAYS_INLINE uint64_t start() noexcept {
        _mm_lfence();
        return __rdtsc();
    }

    [[nodiscard]] static ITCH_ALWAYS_INLINE uint64_t stop() noexcept {
        unsigned aux;
        const uint64_t t = __rdtscp(&aux);
        _mm_lfence();
        return t;
    }

    [[nodiscard]] static double calibrate_ticks_per_ns(std::chrono::milliseconds window =
                                                           std::chrono::milliseconds(100)) {
        using clk = std::chrono::steady_clock;
        const auto     t0 = clk::now();
        const uint64_t c0 = start();
        std::this_thread::sleep_for(window);
        const uint64_t c1 = stop();
        const auto     t1 = clk::now();
        const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count();
        return static_cast<double>(c1 - c0) / static_cast<double>(ns);
    }
};

}
