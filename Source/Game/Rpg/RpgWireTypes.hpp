#pragma once
// The two co-op message payloads, free of game types so Client.hpp can name them.
#include <cstdint>

namespace oz {
namespace rpg {

struct WireRequest {
    uint32_t seq;
    uint8_t  op, index;
    uint16_t qty;
    char     npc[40];
    char     arg[40];
};
struct WireReply {
    uint32_t revision;                         // ledger snapshot number
    uint32_t seq;                              // request answered; 0: unprompted
    uint16_t part, parts, length;
    char     data[960];
};

} // namespace rpg
} // namespace oz
