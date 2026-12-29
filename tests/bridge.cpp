// The way from a mod's call into the console game's functions (port/pe/pc_bridge.cpp), with a made-up game: every kind of argument, more than four and more than six of them, both kinds of result, the registers Windows expects to be kept; and the way back (port/pe/pc_back.cpp), when the game calls a function of the mod's. O: a folder for the result
// S=$(xcrun --show-sdk-path); /opt/homebrew/opt/llvm@18/bin/clang++ -arch x86_64 -isysroot $S --sysroot=$S -std=c++17 -O1 -g -Wall -Wextra -Wno-ignored-attributes -Iport/pe -Iport/win32 -Iport/rt -Ihost/core -fshort-wchar -fdeclspec -o $O/bridge tests/bridge.cpp port/pe/pc_bridge.cpp port/pe/pc_back.cpp port/pe/guard.cpp port/pe/image.cpp && $O/bridge
#include <mach-o/ldsyms.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <xmmintrin.h>

#include <algorithm>
#include <initializer_list>
#include <string>
#include <vector>

#include "../port/pe/abi.h"
#include "../port/pe/guard.h"
#include "../port/pe/pc_back.h"
#include "../port/pe/pc_bridge.h"
#include "../port/pe/win.h"

__asm__(".data\n.p2align 4\n.globl _g_head\n_g_head: .space 4096\n.globl ___text_end\n___text_end: .space 16\n.text\n");
extern "C" { VpGuard vp_guard; }
using namespace vp::pe;
static std::vector<std::string> g_said;
static Image g_mod; // this program is the mod as well: what stands in g_rows are its functions
static std::vector<FunctionRow> g_rows;
namespace vp {
uint64_t thread_base() { return 7; }
uint64_t pc_base() { return 0; }
uint64_t pc_size() { return 0; }
bool pc_page_runs(uint64_t) { return false; }
namespace pe {
void logf(const char* format, ...) { char line[300]; va_list a; va_start(a, format), vsnprintf(line, sizeof line, format, a), va_end(a), g_said.push_back(line); }
bool is_windows(const void*) { return false; }
const Module* module_at(const void* p) { static Module m; m.base = g_mod.base, m.size = g_mod.size, m.image = &g_mod; return g_mod.holds(reinterpret_cast<uint64_t>(p)) ? &m : nullptr; }
}
}
static int g_wrong;
#define CHECK(...) ((__VA_ARGS__) ? void() : void((g_wrong++, printf("%d: %s\n", __LINE__, #__VA_ARGS__))))

// what a mod sees: an address it can call. Ours puts the Way into rax, as the handler of the fault does
static void* place(const Way& way) {
    static uint8_t* room = static_cast<uint8_t*>(mmap(nullptr, 1 << 16, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_ANON | MAP_PRIVATE, -1, 0));
    static int n;
    uint8_t* const at = room + 32 * n++;
    const uint64_t to = pc_bridge(), w = reinterpret_cast<uint64_t>(&way);
    const uint8_t code[] = {0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0x25, 0, 0, 0, 0};
    memcpy(at, code, sizeof code), memcpy(at + 2, &w, 8), memcpy(at + sizeof code, &to, 8);
    return at;
}
template <class R, class... A> MsFn<R, A...> pc(R (*)(A...), void* p) { return reinterpret_cast<MsFn<R, A...>>(p); }
#define WAY(name, fn, k) CHECK(way_fits(k)); static const Way name = {reinterpret_cast<uint64_t>(&fn), k}
static bool level(const void* frame) { return reinterpret_cast<uint64_t>(frame) % 16 == 0; } // the game's code counts on it

struct Ref { uint64_t a, b; };
using u64 = uint64_t;
static u64 none() { return level(__builtin_frame_address(0)) ? 77 : 0; }
static u64 nine(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f, u64 g, u64 h, u64 i) { return level(__builtin_frame_address(0)) ? a + 10 * b + 100 * c + 1000 * d + 10000 * e + 100000 * f + 1000000 * g + 10000000 * h + 100000000 * i : 0; }
static u64 eight(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f, u64 g, u64 h) { return nine(a, b, c, d, e, f, g, h, 0); }
static u64 seven(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f, u64 g) { return level(__builtin_frame_address(0)) ? nine(a, b, c, d, e, f, g, 0, 0) : 0; }
static float reals(float a, float b, float c, float d, float e, float f) { return a + 10 * b + 100 * c + 1000 * d + 10000 * e + 100000 * f; }
static double ten_reals(double a, double b, double c, double d, double e, double f, double g, double h, double i, double j) { return a + 2 * b + 4 * c + 8 * d + 16 * e + 32 * f + 64 * g + 128 * h + 256 * i + 512 * j; }
static double mixed(u64 a, float b, u64 c, double d, int e, float f, u64 g) { return static_cast<double>(a) + 10.0 * b + 100.0 * static_cast<double>(c) + 1000 * d + 10000.0 * e + 100000.0 * f + 1000000.0 * static_cast<double>(g); }
static u64 narrow(uint32_t b, int32_t c, uint32_t w, int32_t s, uint32_t b5) { return b == 1 && c == -2 && w == 0x8003 && s == -4 && b5 == 5; } // the whole 32 bits are looked at, as clang does it there
static u64 by_value(Ref r, u64 c) { return r.a * 100 + r.b * 10 + c; }
static u64 by_value_late(u64 a, u64 b, u64 c, u64 d, u64 e, Ref r, u64 f) { return a + b + c + d + e == 15 ? r.a * 100 + r.b * 10 + f : 0; } // one register is left: the pair goes on the stack, what follows takes it
static float vector(__m128 v, float x) { float f[4]; _mm_storeu_ps(f, v); return f[0] + 10 * f[1] + 100 * f[2] + 1000 * f[3] + x; }
static Ref pair(u64 a, Ref r) { return {r.a + a, r.b + 2 * a}; }
static __m128 ahead(Ref who, float far) { return _mm_setr_ps(static_cast<float>(who.a), static_cast<float>(who.b), far, 4); }
static bool yes(void* p) { return p != nullptr; }
static MsFn<u64, u64> g_again;
static const Way* g_seen;
static u64 outer(u64 n) { const u64 v = g_again(n + 1); g_seen = way_open(); return v * 2; }
static u64 inner(u64 n) { return n + 100; }

// the game calls functions of the mod's: at once, later, and one that calls the game again
using Fn = u64 (*)(u64, u64, u64, u64, u64, u64);
static bool g_level = true;
static uint32_t g_ran;
static VP_MS u64 mod_six(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f) { g_level &= level(__builtin_frame_address(0)), g_ran = vp::who(); return nine(a, b, c, d, e, f, 0, 0, 0); }
static VP_MS u64 mod_again(u64 a) { g_level &= level(__builtin_frame_address(0)); return g_again(a) + 1000; }
static VP_MS bool mod_no() { return false; }
static u64 six(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f) { return a + b + c + d + e + f; }
static u64 asks(u64 a, Fn fn) { return fn ? fn(a, 2, 3, 4, 5, 6) : 99; }
static Fn g_kept;
static u64 keeps(Fn fn) { return g_kept = fn, 1; }
extern "C" void spoil();
static void asks_and_spoils() { g_kept(1, 2, 3, 4, 5, 6), spoil(); }

// a program with two sections, the first with code: two functions of the table, 0x1000 and 0x1010, and behind them small ones, texts and numbers without a row there
static bool begins(uint32_t at) {
    static uint8_t file[0x3000];
    static const FunctionRow rows[] = {{0x1000, 0x1010, 0}, {0x1010, 0x1080, 0}};
    const auto put = [&](uint32_t to, auto v) { memcpy(file + to, &v, sizeof v); };
    put(0, uint16_t{0x5a4d}), put(0x3c, 0x80), put(0x80, 0x4550), put(0x84, uint16_t{0x8664}), put(0x86, uint16_t{2}), put(0x94, uint16_t{0xf0}), put(0x98, uint16_t{0x20b}), put(0x98 + 56, 0x3000), put(0x98 + 60, 0x400), put(0x98 + 108, 16);
    put(0x188 + 8, 0x200), put(0x188 + 12, 0x1000), put(0x188 + 36, 0x60000020), put(0x1b0 + 8, 0x200), put(0x1b0 + 12, 0x2000), put(0x1b0 + 36, 0x40000040);
    put(0x1090, uint8_t{0xC3}), strcpy(reinterpret_cast<char*>(file + 0x10A0), "a text"), strcpy(reinterpret_cast<char*>(file + 0x10B0), "on"), put(0x10C0, uint8_t{0xE9}), put(0x10D0, uint16_t{0x25FF}), put(0x10E0, 1.5f);
    memcpy(file + 0x10F0, "\x4C\x39\x41\x20\x74\x05", 6), put(0x2000, uint8_t{0xC3}); // cmp [rcx+20h], r8 and je: five letters, then none; the same byte as at 0x1090 in the other section
    Image m = {};
    m.base = file, m.size = sizeof file, m.functions = rows, m.function_count = 2;
    return function_begins(m, reinterpret_cast<uint64_t>(file) + at);
}

// a function of the game's that keeps nothing of what only Windows wants kept, and a mod that looks at its registers after the call
struct alignas(16) Kept { uint64_t whole[8]; __m128 real[10]; };
extern "C" { void spoil(); void look(); uint64_t g_target; Kept g_before, g_after; }
#define EACH(op) op(6, 0) op(7, 16) op(8, 32) op(9, 48) op(10, 64) op(11, 80) op(12, 96) op(13, 112) op(14, 128) op(15, 144)
#define ZERO(n, at) "xorps %xmm" #n ", %xmm" #n "\n"
#define LOAD(n, at) "movaps _g_before+64+" #at "(%rip), %xmm" #n "\n"
#define SAVE(n, at) "movaps %xmm" #n ", _g_after+64+" #at "(%rip)\n"
__asm__(".globl _spoil\n_spoil:\nxorl %edi, %edi\nxorl %esi, %esi\nxorl %ecx, %ecx\nxorl %r8d, %r8d\nxorl %r9d, %r9d\nxorl %r10d, %r10d\nxorl %r11d, %r11d\n" EACH(ZERO) "movl $5, %eax\nret\n"
        ".globl _look\n_look:\npushq %rbx\npushq %rbp\npushq %rdi\npushq %rsi\npushq %r12\npushq %r13\npushq %r14\npushq %r15\nsubq $0x28, %rsp\n"
        "movq _g_before(%rip), %rbx\nmovq _g_before+8(%rip), %rbp\nmovq _g_before+16(%rip), %rdi\nmovq _g_before+24(%rip), %rsi\nmovq _g_before+32(%rip), %r12\nmovq _g_before+40(%rip), %r13\nmovq _g_before+48(%rip), %r14\nmovq _g_before+56(%rip), %r15\n" EACH(LOAD)
        "callq *_g_target(%rip)\n"
        "movq %rbx, _g_after(%rip)\nmovq %rbp, _g_after+8(%rip)\nmovq %rdi, _g_after+16(%rip)\nmovq %rsi, _g_after+24(%rip)\nmovq %r12, _g_after+32(%rip)\nmovq %r13, _g_after+40(%rip)\nmovq %r14, _g_after+48(%rip)\nmovq %r15, _g_after+56(%rip)\n" EACH(SAVE)
        "addq $0x28, %rsp\npopq %r15\npopq %r14\npopq %r13\npopq %r12\npopq %rsi\npopq %rdi\npopq %rbp\npopq %rbx\nret\n");

int main() {
    WAY(w_none, none, ""); CHECK(pc(none, place(w_none))() == 77 && !way_open());
    WAY(w_seven, seven, "iiiiiii"); CHECK(pc(seven, place(w_seven))(1, 2, 3, 4, 5, 6, 7) == 7654321);
    WAY(w_eight, eight, "iiiiiiii"); CHECK(pc(eight, place(w_eight))(1, 2, 3, 4, 5, 6, 7, 8) == 87654321);
    WAY(w_nine, nine, "iiiiiiiii"); CHECK(pc(nine, place(w_nine))(1, 2, 3, 4, 5, 6, 7, 8, 9) == 987654321);
    WAY(w_reals, reals, "ffffff"); CHECK(pc(reals, place(w_reals))(1, 2, 3, 4, 5, 6) == 654321.f);
    WAY(w_ten, ten_reals, "ffffffffff"); CHECK(pc(ten_reals, place(w_ten))(1, 0, 1, 0, 1, 0, 1, 0, 1, 1) == 1 + 4 + 16 + 64 + 256 + 512);
    WAY(w_mixed, mixed, "ifififi"); // on the PC the place decides the register or the cell of the stack, here whole numbers and reals are counted apart
    CHECK(pc(mixed, place(w_mixed))(1, 2, 3, 4, 5, 6, 7) == 7654321.0);
    WAY(w_narrow, narrow, "bcwsb");
    CHECK(reinterpret_cast<MsFn<u64, u64, u64, u64, u64, u64>>(place(w_narrow))(0xdeadbeefcafe5501, 0xdeadbeef123456fe, 0xdeadbeef77778003, 0x1234567800aafffc, 0xffffffffffffff05) == 1);
    WAY(w_value, by_value, "Hi"); const Ref r = {4, 2};
    CHECK(reinterpret_cast<MsFn<u64, const Ref*, u64>>(place(w_value))(&r, 7) == 427);
    WAY(w_late, by_value_late, "iiiiiHi");
    CHECK(reinterpret_cast<MsFn<u64, u64, u64, u64, u64, u64, const Ref*, u64>>(place(w_late))(1, 2, 3, 4, 5, &r, 9) == 429);
    WAY(w_vector, vector, "Vf"); const __m128 v = _mm_setr_ps(1, 2, 3, 4);
    CHECK(reinterpret_cast<MsFn<float, const __m128*, float>>(place(w_vector))(&v, 0.5f) == 4321.5f);
    WAY(w_pair, pair, "0iH"); Ref out = {};
    CHECK(reinterpret_cast<MsFn<Ref*, Ref*, u64, const Ref*>>(place(w_pair))(&out, 10, &r) == &out && out.a == 14 && out.b == 22);
    WAY(w_ahead, ahead, "XHf"); __m128 to;
    CHECK(reinterpret_cast<MsFn<__m128*, __m128*, const Ref*, float>>(place(w_ahead))(&to, &r, 2.5f) == &to); float f[4]; _mm_storeu_ps(f, to); CHECK(f[0] == 4 && f[1] == 2 && f[2] == 2.5f && f[3] == 4);
    WAY(w_yes, yes, "i"); CHECK(pc(yes, place(w_yes))(&out) && !pc(yes, place(w_yes))(nullptr));
    WAY(w_inner, inner, "i"); WAY(w_outer, outer, "i"); g_again = pc(inner, place(w_inner)); // the game calls a mod, which calls the game again
    CHECK(pc(outer, place(w_outer))(1) == 204 && g_seen == &w_outer && !way_open());

    WAY(w_spoil, spoil, "iiii"); g_target = reinterpret_cast<uint64_t>(place(w_spoil));
    for (int i = 0; i < 8; i++) g_before.whole[i] = 0x1111u * static_cast<unsigned>(i + 1);
    for (int i = 0; i < 10; i++) g_before.real[i] = _mm_setr_ps(static_cast<float>(i), 1, 2, 3);
    look(); CHECK(!memcmp(&g_before, &g_after, sizeof g_before));

    // the way back
    g_mod.base = reinterpret_cast<uint8_t*>(const_cast<mach_header_64*>(&_mh_execute_header)), g_mod.size = 1 << 20;
    const auto offset = [](auto f) { return static_cast<uint32_t>(reinterpret_cast<uint64_t>(f) - reinterpret_cast<uint64_t>(g_mod.base)); };
    for (const uint32_t at : {offset(&mod_six), offset(&mod_again), offset(&mod_no)}) g_rows.push_back({at, at + 1, 0});
    for (uint32_t i = 0; i < 64; i++) g_rows.push_back({0x80000 + 16 * i, 0x80001 + 16 * i, 0});
    std::sort(g_rows.begin(), g_rows.end(), [](const FunctionRow& a, const FunctionRow& b) { return a.begin < b.begin; });
    g_mod.functions = g_rows.data(), g_mod.function_count = static_cast<uint32_t>(g_rows.size()), guard_image(guard_add("mods/six.asi"), g_mod);
    const auto fn = [](auto f) { return reinterpret_cast<Fn>(f); };
    WAY(w_asks, asks, "ik"); const auto ask = pc(asks, place(w_asks));
    CHECK(ask(1, fn(&mod_six)) == 654321 && g_level && g_ran == (1 | VP_DOES_HOOK << 8) && !vp::who());
    CHECK(ask(1, nullptr) == 99 && ask(1, &six) == 21 && !static_cast<bool>(ask(1, fn(&mod_no)))); // none; one of the game's own goes over as it is; a small result
    CHECK(ask(5, fn(&mod_again)) == 1105 && g_level && !way_open()); // the game calls the mod, which calls the game
    WAY(w_keeps, keeps, "k"); CHECK(pc(keeps, place(w_keeps))(fn(&mod_six)) == 1 && g_kept != fn(&mod_six) && g_kept(9, 0, 0, 0, 0, 1) == 100009); // long after the call
    CHECK(back_for(reinterpret_cast<u64>(&mod_six)) == reinterpret_cast<u64>(g_kept) && back_for(reinterpret_cast<u64>(&mod_no)) != reinterpret_cast<u64>(g_kept) && g_said.size() == 3 && g_said[0].find("six.asi+0x") != std::string::npos); // one for each function, and one line
    WAY(w_both, asks_and_spoils, ""); g_target = reinterpret_cast<uint64_t>(place(w_both)), look(); CHECK(!memcmp(&g_before, &g_after, sizeof g_before));
    int found = 0;
    for (u64 i = 0; i < 64; i++) found += back_for(reinterpret_cast<u64>(g_mod.base) + 0x80000 + 16 * i) != 0;
    CHECK(found == 61 && ask(1, fn(&mod_six)) == 654321); // the room is full, those that have a place keep it
    for (const uint32_t at : {0x1000u, 0x1010u, 0x1090u, 0x10C0u, 0x10D0u, 0x10F0u}) CHECK(begins(at));
    for (const uint32_t at : {0x1004u, 0x1011u, 0x10A0u, 0x10B0u, 0x10E0u, 0x2000u, 0x3000u, 0u, ~0u}) CHECK(!begins(at)); // in the middle of one, texts, a number, the other section, outside

    for (const char* bad : {"q", "i-", "0i0", "VVVVVVVVV", "iiiiiiiiiiiiiiii", "HHHHHHHHHHHHHH"}) CHECK(!way_fits(bad));
    printf(g_wrong ? "%d wrong\n" : "bridge: all good\n", g_wrong);
    return g_wrong != 0;
}
