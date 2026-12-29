#include "game_clock.h"

#include <string.h>

#include "native_call.h"
#include "spawn.h"
#include "tick.h"

namespace vp {
namespace {

constexpr int32_t kNone = -1;
constexpr size_t kRetCells = 4;

struct Seen {
    int32_t id;
    int32_t frames, counted; // in how many it has asked for the player, and the last of those
    int32_t last;
    int32_t behind;
};

constexpr int64_t kTlsRunner = -0x180;
constexpr uint64_t kRunnerProgram = 0x08, kRunnerFromProgram = 0x18;
constexpr int32_t kTrusted = 8;

ClockNatives g_natives{};
ClockStats g_stats{};
uint64_t g_chosen_program;
uint64_t g_lent;
uint64_t g_was_program, g_was_from[2];
bool g_refused;
int32_t g_ran = kNone; // the last frame in which the chosen one has run
int32_t g_last_frame = kNone;
int32_t g_kept = kNone; // in this frame nobody stands in: something is made, and that waits for a turn inside the chosen one
int32_t g_last_paint = kNone;
int32_t g_elect_start = kNone;
int32_t g_chosen = kNone;
int32_t g_chosen_seen = 0;
Seen g_seen[kSeenCap];
size_t g_seen_count = 0;

int32_t call_int(uint64_t handler_va, uint32_t argc = 0, uint64_t arg = 0) {
    uint64_t args[2] = {arg, 0};
    uint64_t ret[kRetCells] = {};
    NativeCtx ctx{};
    ctx.args = args;
    ctx.ret = ret;
    ctx.argc = argc;
    ctx.slot = kCtxSlot;
    vp_invoke_aligned(handler_va, &ctx);
    return static_cast<int32_t>(ret[0]);
}

void note_seen(int32_t thread, int32_t frame) {
    for (size_t i = 0; i < g_seen_count; i++) {
        if (g_seen[i].id != thread) continue;
        if (g_seen[i].counted != frame) g_seen[i].frames++;
        g_seen[i].counted = frame;
        return;
    }
    if (g_seen_count < kSeenCap) g_seen[g_seen_count++] = Seen{thread, 1, frame, kNone, 0};
}

int32_t busiest(int32_t frame) {
    const Seen* best = nullptr;
    for (size_t i = 0; i < g_seen_count; i++) {
        const Seen& s = g_seen[i];
        if (frame - s.counted > kElectFrames / 2) continue; // it asks no more. Its count stays, and the others may need long to ask more often (console, 29 Dec 2026: the mods began after 45 s)
        if (!best || s.frames > best->frames || (s.frames == best->frames && s.id < best->id)) best = &s;
    }
    return best ? best->id : kNone;
}

bool elected(int32_t frame, int32_t thread) {
    if (g_chosen != kNone && thread == g_chosen) {
        g_chosen_seen = frame;
        g_elect_start = kNone;
        return true;
    }
    if (g_chosen != kNone && frame - g_chosen_seen < kLostFrames) return false;
    if (g_elect_start == kNone) { // until there is another one the old one goes on, should it still run
        g_elect_start = frame;
        g_seen_count = 0;
    }
    note_seen(thread, frame);
    if (frame - g_elect_start < kElectFrames || busiest(frame) != thread) return false; // it begins when it comes: no frame is without one
    g_chosen = thread;
    g_chosen_seen = frame;
    g_elect_start = kNone;
    return true;
}

template <class T> T at(uint64_t p) { T v; memcpy(&v, reinterpret_cast<const void*>(p), sizeof v); return v; }
template <class T> void put(uint64_t p, T v) { memcpy(reinterpret_cast<void*>(p), &v, sizeof v); }

uint64_t runner_now() {
    const uint64_t runner = at<uint64_t>(thread_base() + static_cast<uint64_t>(kTlsRunner));
    return runner && at<uint64_t>(runner) == g_natives.runner_table ? runner : 0;
}
void give_back() {
    if (!g_lent) return;
    put(g_lent + kRunnerProgram, g_was_program), put(g_lent + kRunnerFromProgram, g_was_from[0]), put(g_lent + kRunnerFromProgram + 8, g_was_from[1]);
    g_lent = 0;
}
bool lend() {
    const uint64_t runner = g_refused || !g_chosen_program ? 0 : runner_now();
    if (!runner || !(call_int(g_natives.thread_active, 2, static_cast<uint32_t>(g_chosen)) & 0xFF)) return false;
    g_was_program = at<uint64_t>(runner + kRunnerProgram), g_was_from[0] = at<uint64_t>(runner + kRunnerFromProgram), g_was_from[1] = at<uint64_t>(runner + kRunnerFromProgram + 8);
    put(runner + kRunnerProgram, g_chosen_program);
    g_lent = runner;
    if (call_int(g_natives.this_thread) == g_chosen) return true;
    give_back();
    g_refused = true;
    return false;
}
Seen* place_for_another(int32_t frame) {
    if (g_seen_count < kSeenCap) return &g_seen[g_seen_count++];
    Seen* oldest = &g_seen[0];
    for (Seen& s : g_seen) if (s.last < oldest->last) oldest = &s;
    return frame - oldest->last >= kLostFrames ? oldest : nullptr; // scripts come and go
}
// The scripts run one after the other. May this one stand in for the chosen one? When that has run in this frame it is done, and when this one is known to come later that does not run at all.
// shortcut: is the chosen one the last of all, nobody can, and a frame in which it does not ask has no turn; choose one with others behind it if the log ever shows lost frames.
bool order(int32_t frame, int32_t thread) {
    if (!g_natives.thread_active || !g_natives.runner_table || g_chosen == kNone) return false;
    if (thread == g_chosen) {
        for (size_t i = 0; i < g_seen_count && g_ran != frame; i++)
            if (g_seen[i].last == frame) g_seen[i].behind = 0;
        return g_ran = frame, false;
    }
    Seen* s = nullptr;
    for (size_t i = 0; i < g_seen_count; i++)
        if (g_seen[i].id == thread) s = &g_seen[i];
    if (!s) {
        if (g_ran != frame || !(s = place_for_another(frame))) return g_ran == frame; // a stranger that comes before ours is nobody to remember
        *s = Seen{thread, 0, kNone, kNone, 0};
    }
    if (s->last != frame) s->last = frame, s->behind += g_ran == frame;
    return g_ran == frame || s->behind >= kTrusted;
}
void count(int32_t frame, bool stood) {
    if (g_last_frame != kNone && frame - g_last_frame > 1 && frame - g_last_frame < kLostFrames) g_stats.missed += static_cast<uint32_t>(frame - g_last_frame - 1);
    g_stats.turns++, g_stats.stood += stood, g_stats.able += !stood && script_can_make();
    g_last_frame = frame;
}

}

bool clock_install(const ClockNatives& n) {
    if (n.frame_count == 0 || n.system_time == 0 || n.this_thread == 0) return false;
    clock_reset();
    g_natives = n;
    tick_set_clock(&clock_ms);
    tick_set_gate(&clock_gate, &clock_turn_over);
    return true;
}

uint32_t clock_ms() { return static_cast<uint32_t>(call_int(g_natives.system_time)); }

bool clock_gate() {
    const int32_t frame = call_int(g_natives.frame_count);
    if (frame == g_last_frame && !g_natives.thread_active) return false;
    const int32_t thread = call_int(g_natives.this_thread);
    if (thread <= 0) return false;
    const bool may = order(frame, thread);
    if (elected(frame, thread)) {
        const uint64_t runner = g_natives.runner_table ? runner_now() : 0;
        g_chosen_program = runner ? at<uint64_t>(runner + kRunnerProgram) : 0; // also without a turn: a new one may be stood in for before it has had its first
        if (frame == g_last_frame) return false;
        return count(frame, false), true;
    }
    if (!may || frame == g_kept || frame == g_last_frame || !lend()) return false;
    return count(frame, true), true;
}
bool clock_asked() {
    const int32_t frame = call_int(g_natives.frame_count), thread = call_int(g_natives.this_thread);
    if (thread <= 0 || !order(frame, thread) || frame == g_kept || frame == g_last_frame || !lend()) return false;
    return count(frame, true), true;
}
bool clock_stands_in() { return g_lent != 0; }
void clock_keep_next() { g_kept = g_last_frame + 1; }
void clock_turn_over() { give_back(); }
ClockStats clock_stats() { return g_stats; }

bool clock_new_frame() {
    const int32_t frame = call_int(g_natives.frame_count);
    if (frame == g_last_paint) return false;
    g_last_paint = frame;
    return true;
}

int32_t clock_thread() { return g_chosen; }

void clock_reset() {
    g_natives = ClockNatives{};
    g_stats = ClockStats{};
    g_chosen_program = g_lent = 0;
    g_refused = false;
    g_ran = g_last_frame = g_kept = kNone;
    g_last_paint = kNone;
    g_elect_start = kNone;
    g_chosen = kNone;
    g_chosen_seen = 0;
    g_seen_count = 0;
}

}
