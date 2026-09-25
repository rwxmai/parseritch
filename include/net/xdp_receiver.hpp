#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace net {

class XdpReceiver {
public:
    static constexpr std::size_t kBatch = 64;

    struct Options {
        std::string ifname;
        uint32_t    queue = 0;
        uint16_t    dst_port = 0;
        std::string group;
        std::string bpf_object;
        bool        native_mode = false;
        bool        zero_copy   = false;
        uint32_t    frames      = 4096;
        uint32_t    frame_size  = 2048;
    };

    struct Packet {
        const uint8_t* data = nullptr;
        std::size_t    len  = 0;
        uint64_t       rx_tsc = 0;
    };

    struct Stats {
        uint64_t frames      = 0;
        uint64_t not_udp     = 0;
        uint64_t fill_starve = 0;
    };

    XdpReceiver();
    ~XdpReceiver();
    XdpReceiver(const XdpReceiver&)            = delete;
    XdpReceiver& operator=(const XdpReceiver&) = delete;

    [[nodiscard]] std::string open(const Options& opt);

    // the next poll returns these frames to the kernel so don't keep the payload pointers
    std::size_t poll() noexcept;
    [[nodiscard]] const Packet& packet(std::size_t i) const noexcept;
    [[nodiscard]] const Stats& stats() const noexcept;

    void close() noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
