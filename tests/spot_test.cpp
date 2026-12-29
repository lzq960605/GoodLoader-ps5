// The in-game side of the guard: whose code an address is, which mod runs, and the lines of the log ring. On a Mac, in the project's folder:
//   xcrun clang++ -arch x86_64 -std=c++17 -fshort-wchar -fdeclspec -Wall -Wextra -Iport/win32 -Iport/pe -Iport/rt -Ihost/core tests/spot_test.cpp port/pe/guard.cpp port/pe/image.cpp payload/blob/log_line.cpp -o /tmp/spot_test && /tmp/spot_test
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <initializer_list>

#include "../payload/name.h"
#include "guard.h"

// the in-game part of the test: 8 KB with its head in front, "code" up to __text_end
__asm__(".data\n.p2align 4\n.globl _g_head\n_g_head: .space 8192\n.globl ___text_end\n___text_end: .space 4096\n.text\n");
extern "C" {
extern VpHead g_head;
extern const uint8_t __text_end[];
VpGuard vp_guard;
char vp_log_text[VP_LOG_SIZE];
void logLine(const char* text);
}
static uint64_t g_thread = 7;
static char g_logged[1024];
namespace vp {
uint64_t thread_base() { return g_thread; }
uint64_t frame() { return 0x1f; }
constexpr uint64_t kPc = 0x70000000, kPcSize = 0x100000;
uint64_t pc_base() { return kPc; }
uint64_t pc_size() { return kPcSize; }
bool pc_page_runs(uint64_t address) { return address < kPc + 0x5000; }
namespace pe {
void logf(const char* format, ...) {
    va_list args;
    va_start(args, format), vsnprintf(g_logged, sizeof g_logged, format, args), va_end(args);
}
}
}
using namespace vp;
using namespace vp::pe;

static int g_checks, g_bad;
#define CHECK(what) (g_checks++, (what) ? void() : void((g_bad++, fprintf(stderr, "line %d: %s\n", __LINE__, #what))))
static bool is(uint64_t address, bool from_stack, const char* name, uint64_t offset, uint32_t mod) {
    Spot s{};
    return guard_spot(address, from_stack, &s) && !strcmp(s.name, name) && s.offset == offset && s.mod == mod;
}
static uint8_t g_one[0x4000], g_two[0x3000];
static const char* ring_text() {
    static char text[VP_LOG_SIZE + 1];
    memcpy(text, vp_log_text, VP_LOG_SIZE);
    return text;
}

int main() {
    static const FunctionRow kRows[] = {{0x1000, 0x1080, 0}, {0x1100, 0x1200, 0}};
    Image one{}, two{};
    one.base = g_one, one.size = sizeof g_one, one.functions = kRows, one.function_count = 2;
    two.base = g_two, two.size = sizeof g_two, two.functions = kRows, two.function_count = 1;
    const uint64_t a = reinterpret_cast<uint64_t>(g_one), b = reinterpret_cast<uint64_t>(g_two), own = reinterpret_cast<uint64_t>(&g_head);
    g_head.game_from = 0x400000, g_head.game_to = 0x936c000;

    const uint32_t first = guard_add("mods/Kerosene.asi"), second = guard_add("plugins/vise-luau.asi");
    CHECK(first == 1 && second == 2 && !guard_at(a + 0x1000) && !is(a + 0x1000, false, "Kerosene.asi", 0x1000, 1)); // not in memory yet
    guard_image(first, one), guard_image(second, two);
    CHECK(guard_at(a) == 1 && guard_at(a + sizeof g_one - 1) == 1 && guard_at(b + 0x10) == 2 && !guard_at(0) && !guard_at(own));
    // the instruction pointer counts anywhere in a mod, a word of a stack only inside a known function and not at its beginning
    CHECK(is(a + 0x1000, false, "Kerosene.asi", 0x1000, 1) && is(a + 0x3000, false, "Kerosene.asi", 0x3000, 1));
    CHECK(is(a + 0x1010, true, "Kerosene.asi", 0x1010, 1) && is(a + 0x11ff, true, "Kerosene.asi", 0x11ff, 1) && is(b + 0x107f, true, "vise-luau.asi", 0x107f, 2));
    Spot s;
    CHECK(!guard_spot(a + 0x1000, true, &s) && !guard_spot(a + 0x1080, true, &s) && !guard_spot(a + 0x3000, true, &s) && !guard_spot(b + 0x1110, true, &s));
    CHECK(is(0x400000, true, "game", 0, 0) && is(0x707c1d0, true, "game", 0x6c7c1d0, 0) && !guard_spot(0x936c000, true, &s) && !guard_spot(0x3fffff, true, &s));
    CHECK(is(own + 0x20, true, APP_FILE, 0x20, 0) && !guard_spot(reinterpret_cast<uint64_t>(__text_end), true, &s));
    CHECK(is(kPc + 0x4380, false, "game.exe", 0x4380, 0) && !guard_spot(kPc + 0x6000, false, &s) && !guard_spot(0, false, &s) && !guard_spot(~0ull, false, &s));

    // who runs: nested, unknown code keeps the one before, and only on its own thread
    CHECK(who() == 0);
    {
        const Inside in(first, VP_DOES_SCRIPT);
        CHECK(who() == (1u | VP_DOES_SCRIPT << 8));
        {
            const Inside deeper(second, VP_DOES_EVENT);
            const Inside unknown(0, VP_DOES_KEY);
            CHECK(who() == (2u | VP_DOES_EVENT << 8));
        }
        CHECK(who() == (1u | VP_DOES_SCRIPT << 8) && who_mod(who()) == &vp_guard.mod[0]);
        g_thread = 8;
        CHECK(who() == 0);
        g_thread = 7;
        logLine("two\nlines\1 here\r\n");
    }
    CHECK(who() == 0 && !who_mod(0) && (vp_guard.last & 0xff) == 1);
    logLine("of nobody"), logLine(""), logLine(nullptr);
    const char* at = ring_text();
    int lines = 0;
    for (const char* const want : {"mods/Kerosene.asi\2two", "mods/Kerosene.asi\2lines  here ", "\2of nobody", "\2"}) {
        unsigned long long ms = 0;
        unsigned frame = 0;
        int n = 0;
        CHECK(sscanf(at, "\1%llx %x%n", &ms, &frame, &n) == 2 && ms > 1700000000000ull && frame == 0x1f && at[n] == ' ');
        CHECK(!strncmp(at + n + 1, want, strlen(want)) && at[n + 1 + strlen(want)] == '\n');
        at += n + 2 + strlen(want), lines++;
    }
    CHECK(lines == 4 && static_cast<uint64_t>(at - ring_text()) == g_head.log_total);

    // what state.txt lives on
    const uint32_t before = vp_guard.changes;
    guard_loaded(first), guard_failed(second, "status %d", 5), guard_loaded(0), guard_failed(0, "x");
    CHECK(vp_guard.mod[0].state == VP_MOD_LOADED && vp_guard.mod[1].state == VP_MOD_FAILED && !strcmp(vp_guard.mod[1].why, "status 5") && vp_guard.changes == before + 2);
    while (guard_add("mods/a.asi")) {}
    CHECK(vp_guard.count == VP_MODS && !guard_add("mods/one more.asi"));
    fprintf(stderr, "%d checks, %d wrong\n", g_checks, g_bad);
    return g_bad != 0;
}
