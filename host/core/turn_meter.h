#pragma once
#include <stdint.h>
namespace vp {
enum TurnCost { kCostText, kCostQuery, kCostFault, kTurnCosts };
struct Cost {
    uint64_t ticks;
    uint32_t calls;
};
inline Cost g_turn_costs[kTurnCosts];
inline uint64_t g_cost_ticks[kTurnCosts]; // since the start
struct Timed {
    const TurnCost cost;
    const uint64_t from = __builtin_ia32_rdtsc();
    explicit Timed(TurnCost c) : cost(c) {}
    ~Timed() {
        const uint64_t took = __builtin_ia32_rdtsc() - from;
        g_turn_costs[cost].ticks += took, g_turn_costs[cost].calls++, g_cost_ticks[cost] += took;
    }
};
}
