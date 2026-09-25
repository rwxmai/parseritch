#pragma once

#include "itch/bytes.hpp"
#include "itch/messages.hpp"
#include "itch/platform.hpp"

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>

namespace itch {

template <class Handler, class M>
concept HandlesMessage = requires(Handler& h, const M& m) { h.on(m); };

template <class Handler>
concept Filtering = requires(const Handler& h, uint8_t type, uint16_t locate) {
    { h.wants(type, locate) } -> std::convertible_to<bool>;
};

template <class Handler>
concept Prefetching = requires(const Handler& h, const uint8_t* p, std::size_t n) { h.prefetch(p, n); };

template <class Handler>
class Parser {
public:
    struct Stats {
        uint64_t messages     = 0;
        uint64_t unknown_type = 0;
        uint64_t bad_length   = 0;
        uint64_t empty        = 0;
        uint64_t filtered     = 0;
        std::array<uint64_t, 256> by_type{};
    };

    explicit Parser(Handler& handler) noexcept : handler_(handler) {}

    ITCH_ALWAYS_INLINE void parse(const uint8_t* msg, std::size_t len) noexcept {
        if (ITCH_UNLIKELY(len == 0)) { ++stats_.empty; return; }
        const uint8_t type = msg[0];
        const uint16_t expected = kMessageLength[type];
        if (ITCH_UNLIKELY(expected != len)) {
            if (expected == 0) ++stats_.unknown_type;
            else               ++stats_.bad_length;
            return;
        }
        ++stats_.messages;
        ++stats_.by_type[type];
        if constexpr (Filtering<Handler>) {
            if (!handler_.wants(type, load_be16(msg + 1))) { ++stats_.filtered; return; }
        }
        static constexpr auto kTable = make_dispatch_table();
        kTable[type](handler_, msg);
    }

    // leave a partial record at its length prefix so the next read can pick it up
    std::size_t parse_stream(const uint8_t* buf, std::size_t len) noexcept {
        std::size_t off = 0;
        while (off + 2 <= len) {
            const std::size_t n = load_be16(buf + off);
            if (ITCH_UNLIKELY(off + 2 + n > len)) break;
            parse(buf + off + 2, n);
            off += 2 + n;
        }
        return off;
    }

    // walk the lengths ahead of the parser so the cache has time to fetch each order
    template <std::size_t Distance>
    std::size_t parse_stream_prefetch(const uint8_t* buf, std::size_t len) noexcept {
        if constexpr (Distance == 0 || !Prefetching<Handler>) {
            return parse_stream(buf, len);
        } else {
            std::size_t ahead = 0;
            const auto prefetch_next = [&]() noexcept {
                if (ahead + 2 > len) return;
                const std::size_t n = load_be16(buf + ahead);
                if (ahead + 2 + n > len) return;
                handler_.prefetch(buf + ahead + 2, n);
                ahead += 2 + n;
            };
            for (std::size_t i = 0; i < Distance; ++i) prefetch_next();
            std::size_t off = 0;
            while (off + 2 <= len) {
                const std::size_t n = load_be16(buf + off);
                if (ITCH_UNLIKELY(off + 2 + n > len)) break;
                parse(buf + off + 2, n);
                off += 2 + n;
                prefetch_next();
            }
            return off;
        }
    }

    [[nodiscard]] const Stats& stats() const noexcept { return stats_; }
    [[nodiscard]] Handler& handler() noexcept { return handler_; }

private:
    using DispatchFn = void (*)(Handler&, const uint8_t*);

    static void ignore(Handler&, const uint8_t*) noexcept {}

    template <class M>
    static void dispatch(Handler& h, const uint8_t* msg) noexcept {
        h.on(decode<M>(msg));
    }

    template <class M>
    static constexpr DispatchFn entry() noexcept {
        if constexpr (HandlesMessage<Handler, M>) return &dispatch<M>;
        else                                      return &ignore;
    }

    static constexpr std::array<DispatchFn, 256> make_dispatch_table() noexcept {
        std::array<DispatchFn, 256> t{};
        t.fill(&ignore);
        [&]<class... Ms>(TypeList<Ms...>) {
            ((t[static_cast<uint8_t>(Ms::kType)] = entry<Ms>()), ...);
        }(AllMessages{});
        return t;
    }

    Handler& handler_;
    Stats    stats_{};
};

struct Frame {
    const uint8_t* data;
    std::size_t    len;

    [[nodiscard]] ITCH_ALWAYS_INLINE uint8_t  type() const noexcept { return data[0]; }
    [[nodiscard]] ITCH_ALWAYS_INLINE uint16_t locate() const noexcept { return load_be16(data + 1); }
    [[nodiscard]] ITCH_ALWAYS_INLINE uint16_t tracking() const noexcept { return load_be16(data + 3); }
    [[nodiscard]] ITCH_ALWAYS_INLINE uint64_t timestamp() const noexcept { return load_be48_overread(data + 5); }
};

struct FrameScan {
    std::size_t consumed  = 0;
    uint64_t    frames    = 0;
    uint64_t    malformed = 0;
    uint64_t    empty     = 0;
};

// skip dispatch when all we need is the header
template <class F>
FrameScan for_each_frame(const uint8_t* buf, std::size_t len, F&& f) {
    FrameScan r;
    std::size_t off = 0;
    while (off + 2 <= len) {
        const std::size_t n = load_be16(buf + off);
        if (ITCH_UNLIKELY(off + 2 + n > len)) break;
        const uint8_t* msg = buf + off + 2;
        off += 2 + n;
        if (ITCH_UNLIKELY(n == 0)) { ++r.empty; continue; }
        if (ITCH_UNLIKELY(kMessageLength[msg[0]] != n)) { ++r.malformed; continue; }
        ++r.frames;
        f(Frame{msg, n});
    }
    r.consumed = off;
    return r;
}

}
