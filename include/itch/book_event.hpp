#pragma once

#include <cstdint>

namespace itch {

enum class EventKind : uint8_t {
    kAdd     = 0,
    kExecute = 1,
    kCancel  = 2,
    kDelete  = 3,
    kReplace = 4,
};

struct alignas(64) BookEvent {
    uint64_t  timestamp;    // feed time in ns since midnight
    uint64_t  recv_tsc;     // local tsc ticks, zero on replay
    uint64_t  ref;          // a replace reports the new ref
    uint64_t  bid_qty;
    uint64_t  ask_qty;
    uint32_t  price;
    uint32_t  shares;
    uint32_t  bid_price;
    uint32_t  ask_price;
    uint16_t  locate;
    EventKind kind;
    uint8_t   side;
};

static_assert(sizeof(BookEvent) == 64, "BookEvent must be exactly one cache line");

}
