// The handler of memory faults on a stack of its own, with real faults: registers, fibers that change while a fault is being dealt with, stacks that are used up. From the project folder, with O a folder for the results:
// L=/opt/homebrew/opt/llvm@18/bin; for f in port/pe/except_x64.S port/pe/signals_x64.S host/core/fiber_x64.S; do sed -e 's/\.hidden/.private_extern/' -e 's/vp_pe_/_vp_pe_/g' -e '/note.GNU-stack/d' $f > $O/a.s; $L/clang -arch x86_64 -c $([ ${f##*/} = fiber_x64.S ] && echo $f || echo $O/a.s) -o $O/$(basename $f).o || exit 1; done; xcrun clang++ -arch x86_64 -std=c++17 -O1 -g -fshort-wchar -fdeclspec -Wall -Wextra -Wl,-undefined,dynamic_lookup -Iport/win32 -Iport/pe -Iport/rt -Ihost/core -Itests tests/signal_test.cpp port/pe/guard.cpp port/pe/image.cpp port/pe/stacks.cpp $O/*.o -o $O/signal_test && perl -e 'alarm 50; exec @ARGV' $O/signal_test
#include <pthread.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

#include <string>

#include "../port/pe/signals.cpp"
#include "mac_signals.h"

__asm__(".data\n.p2align 4\n.globl _g_head\n_g_head: .space 8192\n.globl ___text_end\n___text_end: .space 4096\n.text\n");
extern "C" {
VpGuard vp_guard;
void vp_fiber_switch(void** save_sp, void* new_sp);
}
static std::string* g_logged;
static uint64_t g_ms;
using Handler = bool (*)(uint32_t code, uint64_t address, vp::pe::FaultRegs* r);
static Handler g_handler;
namespace vp {
uint64_t thread_base() { return reinterpret_cast<uint64_t>(pthread_self()); }
uint64_t pc_base() { return 0x70000000; }
uint64_t pc_size() { return 0x1000; }
bool pc_page_runs(uint64_t) { return false; }
void host_memory_gone(uint64_t, uint64_t) {}
void host_memory_touch(int (*)(void*, const void*, uint64_t)) {}
namespace pe {
uint64_t real_us() { return g_ms += 1000; }
uint64_t thread_entered_us() { return g_ms; }
bool fault_handle(uint32_t code, uint64_t address, bool, FaultRegs* r) { return g_handler(code, address, r); }
const PcRow* pc_row_open() { return nullptr; }
void logf(const char* format, ...) {
    char line[1024];
    va_list args;
    va_start(args, format), vsnprintf(line, sizeof line, format, args), va_end(args);
    *g_logged += line, *g_logged += '\n';
}
}
}
using namespace vp;
using namespace vp::pe;

static int g_checks, g_bad;
#define CHECK(what) (g_checks++, (what) ? void() : void((g_bad++, fprintf(stderr, "line %d: %s\n", __LINE__, #what))))
static bool logged(const char* part) { return g_logged->find(part) != std::string::npos; }

// ---- a fiber of the test's own
struct TestFiber { void* sp; uint8_t* stack; };
static void* g_main_sp;
static TestFiber g_fiber[2];
static constexpr size_t kSize = 512 * 1024;
static void fiber_make(TestFiber* f, void (*body)()) {
    f->stack = stack_new(kSize);
    uint64_t* sp = reinterpret_cast<uint64_t*>(stack_end(reinterpret_cast<uint64_t>(f->stack)) & ~uint64_t{15});
    *--sp = 0, *--sp = reinterpret_cast<uint64_t>(body);
    for (int i = 0; i < 6; i++) *--sp = 0;
    f->sp = sp;
}
static bool on(const TestFiber& f, const void* at) { return reinterpret_cast<const uint8_t*>(at) - f.stack < static_cast<ptrdiff_t>(kSize) && at >= f.stack; }

// ---- a fault with every register known, on whatever stack this runs on: what the handler sees and what comes back
static FaultRegs random_regs() {
    FaultRegs r;
    uint64_t* const all = reinterpret_cast<uint64_t*>(&r);
    for (size_t i = 0; i < sizeof r / 8; i++) all[i] = (static_cast<uint64_t>(arc4random()) << 32 | arc4random()) & 0x7fffffffffffffff;
    return r;
}
struct Fault { FaultRegs in, want, out; uint64_t sp; int seen; };
static Fault g_fault[2];
static int g_who; // the fiber that runs
static bool same(const FaultRegs& a, const FaultRegs& b) {
    for (int i = 0; i < 16; i++) if ((i != kRsp && a.reg[i] != b.reg[i]) || memcmp(&a.xmm[i], &b.xmm[i], 16)) return false;
    return true;
}
static void one_fault(int who) {
    Fault& f = g_fault[who];
    f.in = random_regs(), f.want = random_regs(), f.seen = 0;
    vp_pe_probe(&f.in, &f.out, &f.sp);
    CHECK(f.seen == 1 && same(f.out, f.want));
}
static bool g_change; // in the middle of dealing with the first one's fault the second fiber has its turn, and a fault of its own
static bool g_leave_out_reset;
static bool deal(uint32_t code, uint64_t address, FaultRegs* r) {
    char here;
    const int who = g_who;
    Fault& f = g_fault[who];
    CHECK(code == kAccessViolation && address == 0x10 && r->rip == reinterpret_cast<uint64_t>(vp_pe_probe_fault) && same(*r, f.in) && r->reg[kRsp] == f.sp);
    CHECK(!on_signal_stack() && (!g_change || on(g_fiber[who], &here))); // on the stack of the faulting code
    if (!g_leave_out_reset) left_signal_stack(); // (the console sees that by itself)
    if (g_change && who == 0) g_who = 1, vp_fiber_switch(&g_fiber[0].sp, g_fiber[1].sp), g_who = 0;
    const uint64_t sp = r->reg[kRsp];
    *r = f.want, r->reg[kRsp] = sp, r->rip = reinterpret_cast<uint64_t>(vp_pe_probe_back), f.seen++;
    return true;
}
static void first_body() { for (;;) one_fault(0), vp_fiber_switch(&g_fiber[0].sp, g_main_sp); }
static void second_body() { for (;;) one_fault(1), one_fault(1), vp_fiber_switch(&g_fiber[1].sp, g_fiber[0].sp); }

// ---- a stack that is used up
static uint8_t* g_mod_from; // "the mod": the page or two that the next function lies in
__attribute__((noinline, aligned(0x4000))) static int deeper(volatile int n) { volatile char some[200]; some[n % 200] = 1; return n < 0 ? 0 : deeper(n + 1) + some[0] + 1; }
__attribute__((noinline, aligned(0x4000))) static void mod_ends() { __asm__ volatile(""); }
static jmp_buf g_back_in_main;
static int g_overflows, g_crashes;
static void* g_landing[5];
static bool caught(uint32_t code, uint64_t address, FaultRegs*) { // the mod has a handler for that: it goes on behind the recursion
    CHECK(code == kStackOverflow && on_signal_stack() && address - reinterpret_cast<uint64_t>(g_fiber[0].stack) < kStackGuard);
    g_overflows++, left_signal_stack(), __builtin_longjmp(g_landing, 1);
}
static bool nobody(uint32_t code, uint64_t, FaultRegs*) { return CHECK(code == kStackOverflow && on_signal_stack()), false; }
static void crashed(int, siginfo_t*, void*) { g_crashes++, left_signal_stack(), _longjmp(g_back_in_main, 1); }
static void deep_body() {
    static volatile int rounds;
    for (rounds = 0; rounds < 3; rounds++) if (!__builtin_setjmp(g_landing)) deeper(0), CHECK(!"it has an end");
    g_handler = nobody, vp_guard.now = vp_guard.last = 1 | VP_DOES_SCRIPT << 8, vp_guard.thread = thread_base();
    deeper(0), CHECK(!"it has an end");
}
static void* use_taken(void*) { vp_guard.crash = VP_CRASH_TAKEN; return nullptr; }

static void again() { g_state = State::Off, g_at = {}, g_stack_count = 0, g_ran_there = false, g_sigstack = nullptr, memset(g_stacks, 0, sizeof g_stacks), g_logged->clear(), g_flags = ~0; const stack_t none = {g_stack_room[0], kOwnStack, SS_DISABLE}; left_signal_stack(), CHECK(!sigaltstack(&none, nullptr)); }
static uint64_t own_stack(size_t* size) { stack_t now = {}; sigaltstack(nullptr, &now); *size = now.ss_flags & SS_DISABLE ? 0 : now.ss_size; return reinterpret_cast<uint64_t>(now.ss_sp); }
static volatile int g_ends;
static int g_arrived;
static void* thread_with(void* has) {
    size_t size = 0, want = reinterpret_cast<size_t>(has);
    void* const mine = want ? malloc(want) : nullptr;
    const stack_t own = {mine, want, 0};
    if (want) CHECK(!sigaltstack(&own, nullptr));
    signals_thread(), signals_thread();
    const uint64_t at = own_stack(&size), room = at - reinterpret_cast<uint64_t>(g_stack_room);
    CHECK(want >= kLeastStack ? at == reinterpret_cast<uint64_t>(mine) : size == kOwnStack && room % kOwnStack == 0 && room / kOwnStack < kOwnStacks);
    __atomic_add_fetch(&g_arrived, 1, __ATOMIC_ACQ_REL);
    while (!g_ends) usleep(1000); // all of them at once, as in the game
    return nullptr;
}
static void* thread_too_many(void*) { size_t size; signals_thread(), own_stack(&size), CHECK(!size); return nullptr; }

int main() {
    g_logged = new std::string;
    stacks_install([](const void* at, size_t size, int rights) { return mprotect(const_cast<void*>(at), size, rights); });
    g_head.game_from = 0x400000, g_head.game_to = 0x936c000;

    // a console that cannot do it, or does not: all as before, and the log says so
    for (int how = 0; how < 3; how++) {
        again(), g_flags = how == 2 ? ~0x1 : ~0;
        CHECK(signals_install(&install, how == 0 ? nullptr : how == 1 ? [](const SigStack*, SigStack*) { return -1; } : &signal_stack));
        CHECK(logged("memory faults: handled") && logged("closes the game without a note") && g_state == State::On && !on_signal_stack());
        g_handler = deal, g_leave_out_reset = true, one_fault(0), g_leave_out_reset = false;
    }
    again();
    CHECK(signals_install(&install, &signal_stack) && logged("also when the stack is used up") && g_stacks[0].size == kOwnStack);

    // registers, on the main stack and on fibers, with a second fault while the first one is dealt with
    for (int i = 0; i < 200; i++) one_fault(0);
    fiber_make(&g_fiber[0], first_body), fiber_make(&g_fiber[1], second_body);
    CHECK(logged("a closed page lies below every stack"));
    g_change = true;
    for (int i = 0; i < 300; i++) vp_fiber_switch(&g_main_sp, g_fiber[0].sp);
    g_change = false;

    // endless recursion: caught by the mod three times, then by nobody. The note names the mod, and nothing below the stack was touched
    g_mod_from = reinterpret_cast<uint8_t*>(&deeper);
    static const FunctionRow kRows[] = {{0, 0x4000, 0}};
    Image image{};
    image.base = g_mod_from, image.size = static_cast<uint32_t>(reinterpret_cast<uint8_t*>(&mod_ends) - g_mod_from), image.functions = kRows, image.function_count = 1;
    guard_image(guard_add("mods/deep.asi"), image);
    fiber_make(&g_fiber[0], deep_body), g_handler = caught, g_logged->clear();
    pthread_t loader; // it takes the note after a while
    pthread_create(&loader, nullptr, [](void*) -> void* { while (__atomic_load_n(&vp_guard.crash, __ATOMIC_ACQUIRE) != VP_CRASH_NOTED) usleep(1000); return use_taken(nullptr); }, nullptr);
    if (!_setjmp(g_back_in_main)) vp_fiber_switch(&g_main_sp, g_fiber[0].sp);
    pthread_join(loader, nullptr);
    CHECK(g_overflows == 3 && g_crashes == 1 && vp_guard.culprit == 1);
    CHECK(strstr(vp_guard.note, " at deep.asi+0x") && strstr(vp_guard.note, ": the stack is used up"));
    if (getenv("SHOW")) fputs(g_logged->c_str(), stderr);
    int named = 0;
    for (size_t at = 0; (at = g_logged->find(" deep.asi+0x", at)) != std::string::npos; at++) named++;
    CHECK(logged("crash 1: frames 0 deep.asi+0x") && named > 25); // (a word that a function has left on its stack may look like code of the game)

    // every thread of the game that runs mods gets one, four in all; a large one of its own stays, a small one does not do
    pthread_t t[4];
    static const size_t kHas[] = {0, 64 << 10, 32 << 10};
    for (int i = 0; i < 3; i++) {
        pthread_create(&t[i], nullptr, &thread_with, reinterpret_cast<void*>(kHas[i]));
        while (__atomic_load_n(&g_arrived, __ATOMIC_ACQUIRE) <= i) usleep(1000);
    }
    pthread_create(&t[3], nullptr, &thread_too_many, nullptr), g_ends = 1;
    for (pthread_t one : t) pthread_join(one, nullptr);

    // stacks are kept and used again
    uint8_t* const one = stack_new(100000);
    stack_done(one);
    CHECK(stack_new(90000) == one && stack_new(90000) != one && stack_open(reinterpret_cast<uint64_t>(one) + 5) == reinterpret_cast<uint64_t>(one) + kStackGuard && !host_region(reinterpret_cast<uint64_t>(one)).readable);
    size_t used = 0; // how much of the stack for signals was ever needed
    while (used < kOwnStack && !g_stack_room[0][used]) used++;
    printf("signal_test: %d checks, %d wrong; %zu of %zu KB were used\n", g_checks, g_bad, (kOwnStack - used) >> 10, kOwnStack >> 10);
    return g_bad != 0;
}
