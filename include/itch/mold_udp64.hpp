#pragma once

#include "itch/bytes.hpp"
#include "itch/messages.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace itch {

inline constexpr std::size_t kMoldHeaderLength = 20;
inline constexpr uint16_t    kMoldHeartbeat    = 0;
inline constexpr uint16_t    kMoldEndOfSession = 0xFFFF;

struct MoldHeader {
    Alpha<10> session{};
    uint64_t  sequence = 0;
    uint16_t  count    = 0;
};

[[nodiscard]] inline bool parse_mold_header(const uint8_t* pkt, std::size_t len,
                                            MoldHeader& out) noexcept {
    if (len < kMoldHeaderLength) return false;
    std::memcpy(out.session.data(), pkt, 10);
    out.sequence = load_be64(pkt + 10);
    out.count    = load_be16(pkt + 18);
    return true;
}

class MoldSequencer {
public:
    struct Result {
        uint64_t delivered = 0;
        uint64_t gap_first = 0;
        uint64_t gap_count = 0;
        bool     malformed = false;
        bool     end_of_session = false;
        bool     session_changed = false;
    };

    template <class Deliver>
    Result on_packet(const uint8_t* pkt, std::size_t len, Deliver&& deliver) {
        Result r;
        MoldHeader h;
        if (!parse_mold_header(pkt, len, h)) { r.malformed = true; return r; }
        if (h.count == kMoldEndOfSession) { r.end_of_session = true; return r; }
        // sequence numbers start over when the session changes
        if (next_ == 0 || h.session != session_) {
            r.session_changed = next_ != 0;
            session_ = h.session;
            next_ = h.sequence;
        }
        // a heartbeat advertises the next seq so it can tell us we missed the last packet
        if (h.count == kMoldHeartbeat) {
            if (h.sequence > next_) { r.gap_first = next_; r.gap_count = h.sequence - next_; next_ = h.sequence; }
            return r;
        }
        if (h.sequence > next_) {
            r.gap_first = next_;
            r.gap_count = h.sequence - next_;
            next_ = h.sequence;
        }
        std::size_t off = kMoldHeaderLength;
        for (uint64_t i = 0; i < h.count; ++i) {
            if (off + 2 > len) { r.malformed = true; return r; }
            const std::size_t n = load_be16(pkt + off);
            if (off + 2 + n > len) { r.malformed = true; return r; }
            const uint64_t seq = h.sequence + i;
            // the other line may have delivered just the first few msgs in this packet
            if (seq == next_) {
                deliver(pkt + off + 2, n, seq);
                ++next_;
                ++r.delivered;
            }
            off += 2 + n;
        }
        return r;
    }

    [[nodiscard]] uint64_t next_expected() const noexcept { return next_; }

    [[nodiscard]] const Alpha<10>& session() const noexcept { return session_; }

private:
    Alpha<10> session_{};
    uint64_t  next_ = 0;
};

}
