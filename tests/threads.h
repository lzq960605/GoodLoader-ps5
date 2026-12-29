// Threads for tests that want real ones: each has a stack of its own, and they take turns wherever one waits, as in the game (port/pe/thread.cpp). Include it instead of console.h.
#pragma once
#define TEST_THREADS
#include "console.h"

#include <sys/mman.h>
#include <unistd.h>

extern "C" void vp_fiber_switch(void** save_sp, void* new_sp); // host/core/fiber_x64.S
namespace vp {
namespace pe {
namespace {
struct Fiber { Thread t; void* sp; };
std::vector<Fiber*> g_fibers; // the first one is the program's own
size_t g_on;
void put_teb(Fiber* f) {
    uint64_t* const teb = reinterpret_cast<uint64_t*>(&f->t.teb);
    f->t.teb.self = reinterpret_cast<uint64_t>(teb), f->t.teb.stack_base = ~0ull;
    __asm__("movq %0, %%gs:0x30" : : "r"(teb)); // the one place of the block a program on the Mac may have
}
std::vector<Fiber*>& fibers() {
    if (g_fibers.empty()) g_fibers.push_back(new Fiber{}), g_fibers[0]->t.id = 0x1000, put_teb(g_fibers[0]);
    return g_fibers;
}
bool next_turn() { // to another thread that is not over and not held; false: there is none
    std::vector<Fiber*>& all = fibers();
    for (size_t k = 1; k <= all.size(); k++) {
        const size_t to = (g_on + k) % all.size();
        if (to == g_on || all[to]->t.done || all[to]->t.held) continue;
        Fiber *const from = all[g_on], *const f = all[to];
        g_on = to, put_teb(f), vp_fiber_switch(&from->sp, f->sp);
        return true;
    }
    return false;
}
[[noreturn]] void end_fiber(uint32_t code) {
    Thread* const t = &fibers()[g_on]->t;
    t->exit_code = code, fls_thread_ends(t), t->done = true;
    next_turn();
    printf("a thread that was over got a turn\n"), _Exit(6);
}
void begin_fiber() { Thread* const t = &fibers()[g_on]->t; end_fiber(t->start(t->arg)); }
}
Thread* thread_now() { return &fibers()[g_on]->t; }
Thread* thread_game() { return &fibers()[0]->t; }
Thread* thread_number(int i) { return static_cast<size_t>(i) < fibers().size() ? &fibers()[static_cast<size_t>(i)]->t : nullptr; }
Thread* thread_create(MsFn<uint32_t, void*> start, void* arg, bool held) {
    constexpr size_t kStack = 1 << 20;
    if (fibers().size() == static_cast<size_t>(kThreads)) return nullptr;
    Fiber* const f = new Fiber{};
    f->t.id = 0x1000 + 4 * static_cast<uint32_t>(fibers().size()), f->t.used = true, f->t.held = held, f->t.start = start, f->t.arg = arg;
    uint8_t* const stack = static_cast<uint8_t*>(mmap(nullptr, kStack, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0));
    uint64_t* sp = reinterpret_cast<uint64_t*>(stack + kStack - 64);
    *--sp = 0, *--sp = reinterpret_cast<uint64_t>(&begin_fiber);
    for (int i = 0; i < 6; i++) *--sp = 0;
    return f->sp = sp, fibers().push_back(f), &f->t;
}
void thread_exit(uint32_t code) { end_fiber(code); }
void threads_clear_slot(uint32_t i) { for (Fiber* f : fibers()) f->t.fls[i] = nullptr; }
bool thread_yield(uint32_t) { return next_turn(); }
bool thread_wait(bool (*ready)(void*), void* user, uint32_t ms) {
    const uint32_t from = host_ms();
    while (!ready(user)) {
        if (ms != kForever && host_ms() - from >= ms) return false;
        if (next_turn()) continue;
        if (ms == kForever) return printf("everybody waits\n"), false;
        usleep(300);
    }
    return true;
}
bool thread_pause(bool (*ready)(void*), void* user, uint32_t ms) { return thread_wait(ready, user, ms); }
}
}
