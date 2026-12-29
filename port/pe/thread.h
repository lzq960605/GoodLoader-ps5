#pragma once
#include <stddef.h>
#include <stdint.h>

#include "abi.h"
#include "image.h"
#include "turn.h"

namespace vp {
namespace pe {

constexpr int kThreads = 32, kFlsSlots = 128, kTlsModules = 16;
constexpr int kTlsSlots = 17;
constexpr uint32_t kForever = 0xffffffffu;

struct Teb {
    uint64_t seh, stack_base, stack_limit, sub_system, fiber, user, self;
    uint64_t environment, process_id, thread_id, rpc;
    void* tls;
    struct Peb* peb;
    uint8_t rest[0x1a00 - 0x68];
};
static_assert(offsetof(Teb, peb) == 0x60, "Windows x64");
static_assert(offsetof(Teb, self) == 0x30 && offsetof(Teb, thread_id) == 0x48 && offsetof(Teb, tls) == 0x58, "Windows x64");

struct Thread {
    Teb teb;
    void* tls[kTlsSlots];
    void* fls[kFlsSlots];
    uint32_t id, last_error, exit_code;
    int32_t priority, held; // held: how often SuspendThread stopped it
    bool used, done, closed, ends; // ends: TerminateThread
    uint32_t polls; // calls a loop makes, since the thread's turn began
    bool waits;
    bool limited;
    uint32_t until;
    Nap nap;
    MsFn<uint32_t, void*> start;
    void* arg;
    uint32_t mod;
};

using Sysarch = int (*)(int what, void* arg);
void threads_install(Sysarch sysarch);

bool threads_add_image(const Image* image);

Thread* thread_now();
Thread* thread_game();
Thread* thread_number(int i); // all there ever were, null behind the last
bool thread_enter(Thread* t);
Thread* thread_create(MsFn<uint32_t, void*> start, void* arg, bool held = false);

constexpr uint32_t kSkipMost = 10 * 60 * 1000;
uint32_t clock_ms();
uint64_t real_us();
uint64_t thread_entered_us(); // when a mod got its turn last
uint32_t clock_skipped_ms();
uint64_t clock_fine_us();

[[noreturn]] void thread_exit(uint32_t code);
bool thread_yield(uint32_t ms);
void thread_breathe();
void thread_polls(); // from the calls a loop without Sleep makes (keys, clocks, messages)
uint32_t thread_turn_us();
bool thread_pause(bool (*ready)(void*), void* user, uint32_t ms);
bool thread_visit(uint32_t wait_ms, void (*work)(void*), void* user);
bool thread_wait(bool (*ready)(void*), void* user, uint32_t ms);
void threads_clear_slot(uint32_t slot);
void fls_thread_ends(Thread* t); // win_fiber.cpp

}
}
