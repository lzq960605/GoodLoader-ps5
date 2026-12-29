// Structured exceptions: __try, __except, __finally, faults. Built by clang for the MSVC target.
#include "cases.h"

typedef unsigned long long u64;
struct Record { unsigned code, flags; Record* next; void* address; unsigned count, pad; u64 info[15]; };
struct Context { u64 home[6]; unsigned flags, mxcsr; unsigned short segments[6]; unsigned eflags; u64 debug[6]; u64 rax, rcx, rdx, rbx, rsp, rbp, rsi, rdi, r8, r9, r10, r11, r12, r13, r14, r15, rip; unsigned char rest[1232 - 0x100]; };
struct Both { Record* record; Context* context; };
extern "C" __declspec(dllimport) void RaiseException(unsigned code, unsigned flags, unsigned count, const u64* info);
extern "C" __declspec(dllimport) void RtlCaptureContext(Context* c);
extern "C" __declspec(dllimport) void RtlRestoreContext(Context* c, Record* r);
extern "C" __declspec(dllimport) const void* RtlLookupFunctionEntry(u64 pc, u64* image, void* history);
extern "C" __declspec(dllimport) void* RtlVirtualUnwind(unsigned kind, u64 image, u64 pc, const void* row, Context* c, void** data, u64* frame, void* where);
extern "C" __declspec(dllimport) __attribute__((returns_twice)) int _setjmpex(void* buffer, void* frame);
extern "C" __declspec(dllimport) void longjmp(void* buffer, int value);
extern "C" void* memcpy(void* to, const void* from, u64 n);
extern "C" __declspec(dllimport) u64 strlen(const char* s);
extern "C" unsigned long _exception_code();
extern "C" void* _exception_info();
extern "C" int _abnormal_termination();
#define COLD __attribute__((noinline))
constexpr unsigned kOne = 0xE0000001, kTwo = 0xE0000002;

COLD static void raise(unsigned code) { RaiseException(code, 0, 0, nullptr); say('c'); }
COLD static int digit(unsigned code, int answer) { say(static_cast<char>('0' + (code & 15))); return answer; }

static void caught() { __try { raise(kOne); say('x'); } __except (digit(_exception_code(), 1)) { say('e'); } say('.'); }
static void goes_on() { __try { raise(kTwo); say('w'); } __except (digit(_exception_code(), -1)) { say('?'); } say('.'); }
COLD static void with_finally() { __try { raise(kOne); say('x'); } __finally { say(_abnormal_termination() ? 'F' : 'f'); } }
static void finally_runs() { __try { with_finally(); } __except (digit(_exception_code(), 1)) { say('e'); } say('.'); }
static void quiet_finally() { __try { say('t'); } __finally { say(_abnormal_termination() ? 'F' : 'f'); } say('.'); }
static void not_mine() {
    __try {
        __try { with_finally(); } __except (digit(_exception_code(), 0)) { say('?'); }
    } __except (digit(_exception_code(), 1)) { say('e'); }
    say('.');
}

__attribute__((naked, used)) static int peek(const int*) { __asm__("movl (%rcx), %eax\n\tretq"); }  // the address stays in rcx, where the filter mends it
COLD static int divide(int a, int b) { return a / b; }
static const int kSeven = 7;
COLD static int mend(Both* b) {
    say(b->record->code == 0xC0000005 && b->record->count == 2 && b->record->info[0] == 0 && b->record->info[1] == 0x40 ? 'a' : '?');
    b->context->rcx = reinterpret_cast<u64>(&kSeven);
    return -1;
}
static void mended() { int v = 0; __try { v = peek(reinterpret_cast<const int*>(0x40)); } __except (mend(static_cast<Both*>(_exception_info()))) { say('?'); } say(static_cast<char>('0' + v)), say('.'); }
static void fault() { __try { peek(reinterpret_cast<const int*>(0x40)); say('x'); } __except (1) { say(_exception_code() == 0xC0000005 ? 'v' : '?'); } say('.'); }
static volatile int g_none;
static void zero() { __try { say(static_cast<char>(divide(7, g_none))); } __except (_exception_code() == 0xC0000094) { say('z'); } say('.'); }
static void many_faults() { int n = 0; for (int i = 0; i < 300; i++) { __try { peek(reinterpret_cast<const int*>(0x40)); } __except (1) { n++; } } say(n == 300 ? 'k' : '?'), say('.'); }

COLD static int careful(unsigned code) { __try { raise(kTwo); } __except (digit(_exception_code(), 1)) { say('i'); } return digit(code, 1); }
static void inside_filter() { __try { raise(kOne); } __except (careful(_exception_code())) { say('e'); } say('.'); }
COLD static int rough(unsigned code) { say(static_cast<char>('a' + (code & 15))); if ((code & 15) == 1) raise(kTwo); return 1; }
static void filter_raises() { __try { raise(kOne); } __except (rough(_exception_code())) { say('e'); } say('.'); }
COLD static void rough_finally() { __try { raise(kOne); } __finally { say('F'); raise(kTwo); } }
static void finally_raises() { __try { rough_finally(); } __except (digit(_exception_code(), 1)) { say('e'); } say('.'); }
static void same_function() {
    __try {
        __try { raise(kOne); } __finally { say('F'); raise(kTwo); }
    } __except (digit(_exception_code(), 1)) { say('e'); }
    say('.');
}
COLD static void both_finally() { __try { with_finally(); } __finally { say('G'); } }
static void order() { __try { both_finally(); } __except (digit(_exception_code(), 1)) { say('e'); } say('.'); }
static void restored() {
    static Context c;
    static volatile int turn;
    turn = 0;
    RtlCaptureContext(&c);
    say('r');
    turn = turn + 1;
    if (turn < 3) RtlRestoreContext(&c, nullptr);
    say('.');
}
static u64 callback(Record* r) { say(r->info[1] == 5 ? '5' : '?'); return r->info[2]; }
static void consolidated() {
    static Context c;
    static Record r;
    static volatile int turn;
    turn = 0;
    RtlCaptureContext(&c);
    say('r');
    turn = turn + 1;
    r.code = 0x80000029, r.count = 3, r.info[0] = reinterpret_cast<u64>(&callback), r.info[1] = 5, r.info[2] = c.rip;
    if (turn < 2) RtlRestoreContext(&c, &r);
    say('.');
}
static void values_kept() {
    long a = g_trace[0] + 1, b = a + 2, d = b + 3, e = d + 4, sum = 0;
    double x = static_cast<double>(a), y = 0;
    for (int i = 0; i < 5; i++) { __try { peek(reinterpret_cast<const int*>(0x40)); } __except (1) { sum += a + b + d + e; y += x; } }
    say(sum == 5 * (a + b + d + e) && y == 5 * x ? 'k' : '?'), say('.');
}

alignas(16) static u64 g_buffer[32];
COLD static void deeper() { longjmp(g_buffer, 6); }
COLD static void leaper() { __try { deeper(); } __finally { say(_abnormal_termination() ? 'F' : 'f'); } }
static void long_jump_to(u64 aside) {
    static Context c;
    static u64 image, frame;
    static void* data;
    RtlCaptureContext(&c);
    const void* const row = RtlLookupFunctionEntry(c.rip, &image, nullptr);
    RtlVirtualUnwind(0, image, c.rip, row, &c, &data, &frame, nullptr);
    const int v = _setjmpex(g_buffer, reinterpret_cast<void*>(frame - aside));
    if (!v) say('s'), leaper(); else say(static_cast<char>('0' + v));
    say('.');
}
static void long_jump() { long_jump_to(0); }
static void odd_frame() { long_jump_to(8); }
static void* (*volatile g_copy)(void*, const void*, u64) = memcpy;
static void in_memcpy() {
    static char to[16];
    __try { g_copy(to, reinterpret_cast<const void*>(0x40), 8); say('x'); } __except (_exception_code() == 0xC0000005) { say('m'); }
    say('.');
}

// Memory that is gone although our own list of the memory had it a moment ago (host.cpp): zeros for whoever has no handler, and the handler of whoever has one
static const char* volatile g_gone = reinterpret_cast<const char*>(0x123400000000);
COLD static int look_for(const char* p, int n, char c) { for (int i = 0; i < n; i++) if (p[i] == c) return i; return -1; }
COLD static double add_up(const float* p, int n) { double sum = 0; for (int i = 0; i < n; i++) sum += p[i]; return sum; }
struct Many { u64 word[40]; };
static void gone() {
    static Many here;
    const char* const p = g_gone;
    here.word[3] = 7;
    say(look_for(p + 1, 200, 'x') == -1 ? 'n' : '?'), say(look_for(p + 0x3f00, 200, 0) == 0 ? 'z' : '?');
    say(*reinterpret_cast<const u64*>(p + 8) == 0 && *reinterpret_cast<const short*>(p + 3) == 0 ? 'w' : '?'), say(add_up(reinterpret_cast<const float*>(p + 16), 50) == 0 ? 'f' : '?');
    here = *reinterpret_cast<const Many*>(p), say(here.word[3] == 0 ? 's' : '?'), here.word[3] = 7;
    g_copy(&here, p + 64, sizeof here), say(here.word[3] == 0 ? 'm' : '?'), say(strlen(p + 5) == 0 ? 'l' : '?'), say('.');
}
static void gone_caught() { __try { say(peek(reinterpret_cast<const int*>(g_gone)) ? '?' : 'x'); } __except (_exception_code() == 0xC0000005) { say('v'); } say('.'); }

// What the runtime beside the handler keeps count of. A DLL with a static runtime has its own: there these two have nothing to test.
extern "C" const bool kStaticRuntime;
extern "C" __declspec(dllimport) int __uncaught_exceptions();
extern "C" __declspec(dllimport) void* _set_se_translator(void (*)(unsigned, Both*));
static void say_all(const char* s) { while (*s) say(*s++); }
struct Asks { ~Asks() { say(static_cast<char>('0' + (kStaticRuntime ? 0 : __uncaught_exceptions()))); } };
static void on_the_way() { // destructors learn whether an exception is on its way
    if (kStaticRuntime) return say_all("011c0.");
    { Asks calm; }
    try { Asks a; Asks b; throw 1; } catch (int) { Asks over; say('c'); }
    say('.');
}
struct Fault { unsigned code; };
COLD static void touch(int* at) { *at = 1; }
static void translated() { // a fault becomes a C++ exception
    if (kStaticRuntime) return say_all("A15n.");
    void* const was = _set_se_translator([](unsigned code, Both* both) { say('A'); if (both->record->code == code) throw Fault{code}; });
    try { Asks a; touch(reinterpret_cast<int*>(0x40)); say('x'); } catch (const Fault& f) { say(f.code == 0xC0000005 ? '5' : '?'); }
    _set_se_translator(reinterpret_cast<void (*)(unsigned, Both*)>(was));
    say(was ? '?' : 'n'), say('.');
}

extern "C" const Case kOwnCases[] = {
    {"uncaught exceptions", "011c0.", on_the_way}, {"fault translated", "A15n.", translated},
    {"gone a moment ago", "nzwfsml.", gone}, {"gone, with a handler", "v.", gone_caught},
    {"longjmp and finally", "sF6.", long_jump}, {"longjmp, odd frame", "sF6.", odd_frame}, {"fault in memcpy", "m.", in_memcpy},
    {"seh caught", "1e.", caught}, {"seh goes on", "2cw.", goes_on}, {"finally runs", "1Fe.", finally_runs}, {"quiet finally", "tf.", quiet_finally}, {"not mine", "11Fe.", not_mine},
    {"fault mended", "a7.", mended}, {"fault caught", "v.", fault}, {"divide by zero", "z.", zero}, {"many faults", "k.", many_faults}, {"try inside a filter", "2i1e.", inside_filter},
    {"filter raises", "bce.", filter_raises}, {"finally raises", "1F2e.", finally_raises}, {"same function", "1F2e.", same_function}, {"order", "1FGe.", order},
    {"context restored", "rrr.", restored}, {"context consolidated", "r5r.", consolidated}, {"values kept", "k.", values_kept},
};
extern "C" const int kOwnCount = sizeof kOwnCases / sizeof *kOwnCases;
