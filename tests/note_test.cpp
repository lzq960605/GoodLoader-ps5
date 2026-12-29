// What the in-game part writes when nobody handles a fault: who is named, and that the note is whole. On a Mac, in the project's folder:
//   xcrun clang++ -arch x86_64 -std=c++17 -fshort-wchar -fdeclspec -Wall -Wextra -Iport/win32 -Iport/pe -Iport/rt -Ihost/core tests/note_test.cpp port/pe/guard.cpp port/pe/image.cpp -o /tmp/note_test && /tmp/note_test
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "../port/pe/signals.cpp"

__asm__(".data\n.p2align 4\n.globl _g_head\n_g_head: .space 8192\n.globl ___text_end\n___text_end: .space 4096\n.text\n");
extern "C" {
VpGuard vp_guard;
const uint8_t vp_pe_probe_fault[1] = {}, vp_pe_probe_back[1] = {};
void vp_pe_signal(int, void*, uint8_t*) {}
void vp_pe_probe(const vp::pe::FaultRegs*, vp::pe::FaultRegs*, uint64_t*) {}
int vp_pe_try_copy(void*, const void*, uint64_t) { return 0; }
}
static uint64_t g_thread = 1, g_own_end, g_now = 100000000, g_entered = 100000000;
static char g_logged[1 << 16];
static uint64_t g_stack[512];
static const vp::pe::PcRow* g_row;
namespace vp {
void host_memory_touch(int (*)(void*, const void*, uint64_t)) {}
uint64_t thread_base() { return g_thread; }
uint64_t pc_base() { return 0x70000000; }
uint64_t pc_size() { return 0x1000; }
bool pc_page_runs(uint64_t) { return true; }
HostRegion host_region(uint64_t at) {
    const uint64_t from = reinterpret_cast<uint64_t>(g_stack);
    return {from, from + sizeof g_stack, at - from < sizeof g_stack, true, true};
}
namespace pe {
uint64_t real_us() { return g_now += 1000; }
uint64_t thread_entered_us() { return g_entered; }
uint64_t stack_end(uint64_t) { return g_own_end; }
uint64_t stack_open(uint64_t sp) { return sp; }
bool fault_handle(uint32_t, uint64_t, bool, FaultRegs*) { return false; }
const PcRow* pc_row_open() { return g_row; }
void logf(const char* format, ...) {
    char line[1024];
    va_list args;
    va_start(args, format), vsnprintf(line, sizeof line, format, args), va_end(args);
    const VpMod* const mod = who_mod(who());
    snprintf(g_logged + strlen(g_logged), sizeof g_logged - strlen(g_logged), "[%s] %s\n", mod ? mod->file : "", line);
}
}
}
using namespace vp;
using namespace vp::pe;

static int g_checks, g_bad;
#define CHECK(what) (g_checks++, (what) ? void() : void((g_bad++, fprintf(stderr, "line %d: %s\n", __LINE__, #what))))
static bool has(const char* text, const char* part) { return strstr(text, part) != nullptr; }
static uint8_t g_mod[0x4000];
static uint8_t g_context[0x800];

static bool g_used_up;
static void crash(uint64_t rip, uint64_t address) {
    SigInfo info{};
    info.address = address;
    memset(g_context, 0, sizeof g_context);
    memcpy(g_context + g_at.rip, &rip, 8);
    const uint64_t sp = reinterpret_cast<uint64_t>(g_stack + 8);
    memcpy(g_context + g_at.reg[kRsp], &sp, 8);
    memcpy(g_context + g_at.reg[8], "\x34\x12", 2);
    g_logged[0] = 0, vp_guard.crash = VP_CRASH_NONE, vp_guard.culprit = 0, vp_guard.note[0] = 0;
    leave_note(kSegv, &info, g_context, true, g_used_up);
}

int main() {
    static const FunctionRow kRows[] = {{0x1000, 0x1080, 0}, {0x1100, 0x1200, 0}};
    Image image{};
    image.base = g_mod, image.size = sizeof g_mod, image.functions = kRows, image.function_count = 2;
    const uint64_t mod = reinterpret_cast<uint64_t>(g_mod), own = reinterpret_cast<uint64_t>(&g_head), all = reinterpret_cast<uint64_t>(g_stack) + sizeof g_stack;
    g_head.game_from = 0x400000, g_head.game_to = 0x936c000;
    guard_image(guard_add("mods/Kerosene.asi"), image);
    for (int i = 0; i < kRegs; i++) g_at.reg[i] = 0x100 + 8 * static_cast<uint32_t>(i), g_at.xmm[i] = 0x200 + 16 * static_cast<uint32_t>(i);
    g_at.rip = 0x90, g_state = State::On;

    // inside the mod
    crash(mod + 0x2345, 0x10);
    CHECK(vp_guard.crash == VP_CRASH_NOTED && vp_guard.culprit == 1 && !strcmp(vp_guard.note, "signal 11 at Kerosene.asi+0x2345, address 0x10"));
    CHECK(has(g_logged, "[mods/Kerosene.asi] crash 1: signal 11 at Kerosene.asi+0x2345") && has(g_logged, "] crash 1: r8 0x1234, r9 0") && has(g_logged, "] crash 1: frames 0 Kerosene.asi+0x2345\n") && has(g_logged, "] crash 1: game+0 is 0x400000 now"));
    // below it: the game's function that the mod called through our part; a word that is only a function's beginning is passed over
    g_own_end = all, g_stack[8] = 0x707c200, g_stack[10] = mod + 0x1100, g_stack[12] = own + 0x44, g_stack[20] = mod + 0x1010, g_stack[30] = mod + 0x1180, g_stack[40] = 0x500000;
    crash(0x707c1d0, 0);
    CHECK(vp_guard.culprit == 1 && !strcmp(vp_guard.note, "signal 11 at game+0x6c7c1d0, called from Kerosene.asi+0x1010, address 0"));
    CHECK(has(g_logged, "crash 2: frames 0 game+0x6c7c1d0, 1 game+0x6c7c200, 2 " APP_FILE "+0x44, 3 Kerosene.asi+0x1010\n") && has(g_logged, "crash 2: frames 4 Kerosene.asi+0x1180, 5 game+0x100000\n"));
    CHECK(!has(g_logged, "by itself") && !has(g_logged, "rows_off"));
    // the same inside a function of the console's that stands in for one of the PC game; and one the mod called with nothing of ours between them
    const PcRow row = {{0x707c1d0, "iHb"}, 0x2ee4c60, RowState::Sure, 2, 0};
    g_row = &row, crash(0x707c1d0, 0), g_row = nullptr;
    CHECK(has(g_logged, "inside the console's function for +0x2ee4c60 of the PC game (level 2, \"iHb\"). If it happens again, write 0x2ee4c60 into rows_off.txt"));
    g_stack[12] = 0, crash(0x707c1d0, 0), g_stack[12] = own + 0x44;
    CHECK(has(g_logged, "the mod called the game's code by itself") && !has(g_logged, "rows_off"));
    // a thread of the game's on which no mod runs: what lies there of a mod is old
    g_own_end = 0;
    crash(0x707c1d0, 0);
    CHECK(vp_guard.crash == VP_CRASH_NOTED && !vp_guard.culprit && !strcmp(vp_guard.note, "signal 11 at game+0x6c7c1d0, address 0") && has(g_logged, "[] crash 5: signal 11"));
    // the same thread while a mod runs on it, and with nothing of it on the stack
    who_set(1 | VP_DOES_KEY << 8), crash(0x707c1d0, 0);
    CHECK(vp_guard.culprit == 1 && has(vp_guard.note, "called from Kerosene.asi+0x1010") && who() == (1u | VP_DOES_KEY << 8));
    memset(g_stack, 0, sizeof g_stack), crash(0x707c1d0, 0);
    CHECK(vp_guard.culprit == 1 && has(vp_guard.note, "while mods/Kerosene.asi ran"));
    // another thread, a mod has the game for a moment, then for half a minute: that is the watchdog
    g_thread = 2, g_entered = g_now, crash(0x7237930, 0);
    CHECK(!vp_guard.culprit && vp_guard.now == (1u | VP_DOES_KEY << 8) && vp_guard.thread == 1);
    g_entered = g_now - 31000000, crash(0x7237930, 0);
    CHECK(vp_guard.culprit == 1 && has(vp_guard.note, "after mods/Kerosene.asi had not given the game back for 31 s"));
    // a stack that is none
    who_set(0), crash(0x123, 0x123);
    CHECK(vp_guard.crash == VP_CRASH_NOTED && !vp_guard.culprit && has(vp_guard.note, "signal 11 at no code we know+0x123"));
    // the first note counts, the game waits until it is taken, a mod that closes the game leaves none
    vp_guard.culprit = 1, strcpy(vp_guard.note, "first");
    SigInfo info{};
    leave_note(kSegv, &info, g_context, false, false);
    CHECK(vp_guard.culprit == 1 && !strcmp(vp_guard.note, "first"));
    vp_guard.crash = VP_CRASH_TAKEN;
    const uint64_t before = g_now;
    leave_note(kSegv, &info, g_context, true, false);
    CHECK(g_now - before < 100000);
    g_logged[0] = 0, vp_guard.crash = VP_CRASH_NONE, vp_guard.culprit = 0;
    { const Inside in(1, VP_DOES_START); guard_asked(); }
    leave_note(kIll, &info, g_context, false, false);
    CHECK(vp_guard.crash == VP_CRASH_ASKED && !g_logged[0] && vp_guard.culprit == 1 && has(vp_guard.note, "ended the program by itself"));
    fprintf(stderr, "%d checks, %d wrong\n", g_checks, g_bad);
    return g_bad != 0;
}
