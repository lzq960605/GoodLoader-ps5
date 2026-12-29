#pragma once
#include <stddef.h>
#include <stdint.h>

namespace vp {

constexpr int32_t kElectFrames = 60;
constexpr int32_t kLostFrames = 90;
constexpr size_t kSeenCap = 32;

struct ClockNatives {
    uint64_t frame_count;
    uint64_t system_time;
    uint64_t this_thread;
    uint64_t thread_active;
    uint64_t runner_table;
};
struct ClockStats { uint32_t turns, missed, stood, able; }; // able: with the program there that names what cars and people are made with

bool clock_install(const ClockNatives& n);

uint32_t clock_ms();
bool clock_gate(); // a script asks for PLAYER_PED_ID: is it the mods' turn?
// Nearly every script of the game runs in the loop of one common base, which asks IS_THREAD_EXIT_REQUESTED twice in every frame. Most of a script's own work comes only after that (seen on the
// console, 29 Dec 2026), so from the mods' own script it says no more than that it runs in this frame; the script that comes next knows by it that ours is done.
constexpr uint64_t kExitAsked = 0x1cf8044161b109ea;
bool clock_asked(); // a script asks that: is it the mods' turn, because the script that they go with has run without asking for the player?
bool clock_new_frame();
int32_t clock_thread();
bool clock_stands_in(); // another script runs: its function's program does not have the types that things are made with, so whoever makes some waits for a turn inside the right one
// Reserve the next frame for the selected script.
void clock_keep_next();
void clock_turn_over();
ClockStats clock_stats();

void clock_reset();

}
