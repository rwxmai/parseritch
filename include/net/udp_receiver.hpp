#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace net {

class UdpReceiver {
public:
    static constexpr std::size_t kBatch     = 64;
    static constexpr std::size_t kMaxPacket = 2048;

    struct Options {
        std::string group;
        uint16_t    port = 0;
        std::string interface_ip;
        int         busy_poll_us = 50;
        int         rcvbuf_bytes = 32 << 20;
        bool        timestamps   = true;
    };

    struct Packet {
        const uint8_t* data = nullptr;
        std::size_t    len  = 0;
        uint64_t       rx_ns = 0;  // realtime ns, zero if the socket gave us no timestamp
        bool           hw_timestamp = false;
    };

    UdpReceiver();
    ~UdpReceiver();
    UdpReceiver(const UdpReceiver&)            = delete;
    UdpReceiver& operator=(const UdpReceiver&) = delete;

    [[nodiscard]] std::string open(const Options& opt);

    // finish reading the batch before the next poll reuses its buffers
    std::size_t poll() noexcept;

    [[nodiscard]] const Packet& packet(std::size_t i) const noexcept;

    [[nodiscard]] uint16_t bound_port() const noexcept { return bound_port_; }

    void close() noexcept;

private:
    std::string configure(const Options& opt);

    struct Impl;
    std::unique_ptr<Impl> impl_;
    int      fd_ = -1;
    uint16_t bound_port_ = 0;
};

}
