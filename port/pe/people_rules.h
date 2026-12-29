#pragma once
#include <stdint.h>

namespace vp {
namespace pe {

// Rounds to hand over: WANTED (below 0: as many as fit) of an ammunition a person holds HAVE of and may hold MOST of (below 0: no limit, then "as many as fit" is none, as the game has it).
constexpr int ammo_that_fits(int most, int have, int wanted) {
    if (most < 0) return wanted > 0 ? wanted : 0;
    const int room = most > have ? most - have : 0;
    return wanted < 0 || wanted > room ? room : wanted;
}

// Whether an item that should be in the wheel is to be given again: gone for GONE_MS without a break, and AGAIN_MS since the last try.
inline bool wheel_again(uint32_t& gone, uint32_t& tried, bool here, uint32_t now, uint32_t gone_ms, uint32_t again_ms) {
    if (here) return gone = 0, false;
    if (!gone) gone = now ? now : 1;
    if (now - gone < gone_ms || (tried && now - tried < again_ms)) return false;
    return tried = now ? now : 1, true;
}

}
}
