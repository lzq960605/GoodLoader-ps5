#pragma once
#include <stdint.h>

#include "../../payload/head.h"
#include "spawn.h"

extern "C" __attribute__((visibility("hidden"))) VpGuard vp_guard;

namespace vp {

// Which mod runs on this thread: its number | what it does << 8. 0: the game, or our own part.
inline uint32_t who() { return vp_guard.now && vp_guard.thread == thread_base() ? vp_guard.now : 0; }
// How long each mod has run so far, in ticks of the processor's clock.
inline uint64_t g_who_ran[VP_MODS], g_who_since, g_all_ran;
inline double g_ticks_a_ms; // measured while the game runs, 0 before
inline void who_set(uint32_t who) {
    const uint64_t me = thread_base(), now = __builtin_ia32_rdtsc();
    if (const uint32_t mod = vp_guard.thread == me ? vp_guard.now & 0xff : 0) g_who_ran[mod - 1] += now - g_who_since, g_all_ran += now - g_who_since;
    g_who_since = now;
    vp_guard.thread = me;
    __atomic_store_n(&vp_guard.now, who, __ATOMIC_RELEASE);
    if (who) vp_guard.last = who;
}
// While one lives the game waits for us: that time without what the mods ran in it is what our own part costs.
inline uint64_t g_ours_ran;
class Ours {
public:
    Ours() = default;
    ~Ours() {
        const int64_t took = static_cast<int64_t>(__builtin_ia32_rdtsc() - from_ - (g_all_ran - mods_));
        if (took > 0) __atomic_fetch_add(&g_ours_ran, static_cast<uint64_t>(took), __ATOMIC_RELAXED); // below 0: mods ran on another thread meanwhile
    }
    Ours(const Ours&) = delete;
    Ours& operator=(const Ours&) = delete;

private:
    const uint64_t from_ = __builtin_ia32_rdtsc(), mods_ = g_all_ran;
};
inline const VpMod* who_mod(uint32_t who) { return who & 0xff ? &vp_guard.mod[(who & 0xff) - 1] : nullptr; }

}
