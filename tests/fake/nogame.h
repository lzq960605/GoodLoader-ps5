#pragma once
/* "The game" of a host test is the test itself: its memory is ours, and it is gone when the test says so. */
#define mem_read console_mem_read
#define mem_write console_mem_write
#define game_alive console_game_alive
#include "../../payload/gamemem.h"
#undef mem_read
#undef mem_write
#undef game_alive
static int g_gone, g_zeros_after = -1; /* so many reads from now on the game closes: its memory reads as zeros, and the read says "good" */
static int g_record_late; /* .. and the kernel's record of the process still calls it alive */
static int game_alive(int pid) { return (void)pid, !g_gone && (g_zeros_after || g_record_late); }
static int mem_read(int pid, uint64_t at, void* to, size_t n) {
    (void)pid;
    if (g_gone) return -1;
    if (!g_zeros_after) return memset(to, 0, n), 0;
    if (g_zeros_after > 0) g_zeros_after--;
    return memcpy(to, (const void*)(uintptr_t)at, n), 0;
}
static int mem_write(int pid, uint64_t at, const void* from, size_t n) { return (void)pid, g_gone ? -1 : (memcpy((void*)(uintptr_t)at, from, n), 0); }
