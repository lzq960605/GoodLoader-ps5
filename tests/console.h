// Stand-ins for the console, for tests that link parts of the Windows layer on the Mac: one thread, one 1920x1080 screen, no game.
#pragma once
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

#include <string>
#include <vector>

#include "../host/core/who.h"
#include "host_api.h"
#include "thread.h"
#include "win.h"
#include "win_gdi.h"

inline std::vector<std::string>& said() { static std::vector<std::string> all; return all; }
inline int& failures() { static int n; return n; }
#define CHECK(...) ((__VA_ARGS__) ? void() : void((failures()++, printf("%s:%d: %s\n", __FILE__, __LINE__, #__VA_ARGS__), fflush(stdout))))
inline bool was_said(const char* what) {
    for (const std::string& s : said()) if (s.find(what) != std::string::npos) return true;
    return false;
}

VpGuard vp_guard;
namespace vp {
uint64_t thread_base() { return 1; }
bool g_outside_failed;
extern uint32_t g_test_ms;
uint32_t host_ms() { if (g_test_ms) return g_test_ms; timeval t; gettimeofday(&t, nullptr); return static_cast<uint32_t>(t.tv_sec * 1000 + t.tv_usec / 1000); }
void host_log(const char* line) { said().push_back(line); }
bool host_readable(uint64_t p, uint64_t) { return p > 0x10000; }
bool host_writable(uint64_t p, uint64_t) { return p > 0x10000; }
bool host_has_asset(const char*) { return false; }
bool host_asset_size(const char*, uint32_t*, uint32_t*) { return false; }
void host_screen(float* w, float* h) { *w = 1920, *h = 1080; }
bool host_wait(uint32_t) { return false; }
int host_key(uint32_t) { return 0; }
uint32_t g_test_key, g_test_pad, g_test_hidden, g_test_ms; // what the test holds down, what was hidden from the game, its own clock
bool host_key_held(uint32_t vk) { return vk && vk == g_test_key; }
int host_key_turned(uint32_t vk) { return (host_key_held(vk) ? 0x8000 : 0) | (vk == 0x90); }
uint32_t host_pad() { return g_test_pad; }
void host_hide_pad(uint32_t buttons) { g_test_hidden = buttons; }
void host_set_mouse(bool (*)(), void (*)(const HostMouse&)) {}
void host_set_window(bool (*)()) {}
int host_surface_open() { return -1; }
void host_surface_close(int) {}
void host_surface_raise(int) {}
void host_surface_place(int, float, float, float, float, float) {}
bool host_surface_put(int, const uint32_t*, int, int, int, void (*)()) { return true; }
bool host_surface_pending(int) { return false; }
const char* host_button_names(const char* s, char*, size_t, bool) { return s; }
uint64_t pc_base() { return 0x140000000; }
uint64_t pc_size() { return 0x20000000; }
uint64_t pc_translate(uint64_t at, uint64_t) { return at; }

namespace pe {
namespace {
Thread g_thread, *g_thread_now = &g_thread;
uint8_t g_mod;
Module g_modules[] = {{"game.exe", "game.exe", reinterpret_cast<uint8_t*>(0x140000000), 0x20000000, nullptr, nullptr, false}, {"test.asi", "mods\\test.asi", &g_mod, 1, nullptr, nullptr, false}};
}
std::vector<Module> g_more_modules; // real Windows files a test loads
bool g_threads_run;                 // a test that wants threads: each runs to its end where it is made
#ifndef TEST_THREADS // threads.h has better ones
Thread* thread_now() { return g_thread.id = 0x1000, g_thread_now; }
Thread* thread_game() { return thread_now(); }
Thread* thread_number(int i) { return i ? nullptr : &g_thread; }
Thread* thread_create(MsFn<uint32_t, void*> start, void* arg, bool) {
    static Thread all[64];
    static uint32_t count;
    if (!g_threads_run || count == 64) return nullptr;
    Thread *const t = &all[count++], *const me = g_thread_now;
    t->id = 0x1000 + 4 * count, t->used = true, g_thread_now = t;
    t->exit_code = start(arg), fls_thread_ends(t), t->done = true, g_thread_now = me;
    return t;
}
void thread_exit(uint32_t) { abort(); }
void threads_clear_slot(uint32_t i) { g_thread.fls[i] = nullptr; }
bool thread_yield(uint32_t) { return false; }
bool thread_wait(bool (*ready)(void*), void* user, uint32_t) { return ready(user); }
bool thread_pause(bool (*ready)(void*), void* user, uint32_t) { return ready(user); }
#endif
uint8_t* stack_new(size_t size) { return static_cast<uint8_t*>(malloc(size)); }
void stack_done(uint8_t* stack) { free(stack); }
uint64_t stack_end(uint64_t) { return 0; }
void guard_asked() {}
// for tests that link a part of the layer without the parts these are in
#define SPARE __attribute__((weak))
SPARE void crt_thread_ends(const Thread*) {}
SPARE void fls_thread_ends(Thread*) {}
SPARE void* console_open(int) { return nullptr; }
SPARE bool console_wait(uint32_t) { return false; }
void thread_breathe() {}
void thread_polls() {}
uint32_t thread_turn_us() { return 0; }
uint32_t clock_ms() { return host_ms(); }
uint64_t clock_fine_us() { return uint64_t{host_ms()} * 1000; }
bool module_add(const Module& m) { return g_more_modules.push_back(m), true; }
const Module* module_at(const void* p) {
    for (const Module& m : g_more_modules) if (reinterpret_cast<uint64_t>(p) - reinterpret_cast<uint64_t>(m.base) < m.size) return &m;
    return p == &g_mod ? &g_modules[1] : reinterpret_cast<uint64_t>(p) - 0x140000000 < 0x20000000 ? &g_modules[0] : nullptr;
}
void* find_row(const Table& t, const char* name) {
    for (size_t i = 0; i < t.count; i++) if (!strcmp(t.rows[i].name, name)) return t.rows[i].fn;
    return nullptr;
}
}
}
