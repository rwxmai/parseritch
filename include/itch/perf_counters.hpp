#pragma once

#include <cstdint>
#include <string>

namespace itch {

class PerfCounters {
public:
    struct Sample {
        uint64_t cycles       = 0;
        uint64_t ref_cycles   = 0;
        uint64_t instructions = 0;

        [[nodiscard]] double ipc() const noexcept {
            return cycles ? static_cast<double>(instructions) / static_cast<double>(cycles) : 0.0;
        }
        [[nodiscard]] double frequency_ratio() const noexcept {
            return ref_cycles ? static_cast<double>(cycles) / static_cast<double>(ref_cycles) : 0.0;
        }
        Sample operator-(const Sample& o) const noexcept {
            return {cycles - o.cycles, ref_cycles - o.ref_cycles, instructions - o.instructions};
        }
    };

    PerfCounters();
    ~PerfCounters();
    PerfCounters(const PerfCounters&)            = delete;
    PerfCounters& operator=(const PerfCounters&) = delete;

    [[nodiscard]] bool available() const noexcept { return leader_ >= 0; }
    [[nodiscard]] const std::string& error() const noexcept { return error_; }

    [[nodiscard]] Sample read() const noexcept;

private:
    void close_all() noexcept;

    int leader_ = -1;
    int ref_    = -1;
    int instr_  = -1;
    std::string error_;
};

}
