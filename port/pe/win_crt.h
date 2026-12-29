// What the parts of the C runtime share (win_crt*.cpp, win_stdio.cpp, win_stream.cpp, win_msvcrt.cpp). Narrow text is UTF-8, as everywhere here.
#pragma once
#include "win.h"

namespace vp {
namespace pe {

constexpr int kNoEntry = 2, kBadNumber = 9, kTooManyThreads = 11, kNoMemory = 12, kNoAccess = 13, kThere = 17, kInvalid = 22, kTooMany = 24, kOutOfRange = 34, kNotEmpty = 41, kCutOff = 80; // errno
constexpr size_t kCutToFit = ~size_t{0}; // _TRUNCATE

struct Tm { int32_t second, minute, hour, day, month, year, week_day, year_day, summer; };
struct CrtThread {
    int32_t error;
    uint32_t dos_error;
    void* token[2];
    Tm time;
    char date[32];
    wchar_t wide_date[32];
    uint32_t seed; // of rand, less 1
    int32_t float_error;
    void *fault, *invalid; // _pxcptinfoptrs; the handler for wrong arguments
    bool complains;
    char digits[400]; // _ecvt, _fcvt
};
CrtThread& crt_now(); // of the thread that runs
int crt_fail(int e); // errno; a wrong argument is told to the mod's handler, if it has one
int crt_fail_windows(); // errno from what GetLastError says; -1

void* crt_alloc(uint64_t n); // these three are one heap with malloc of the C runtime and with HeapAlloc: every block knows its size
void* crt_again(void* old, uint64_t n);
void crt_free(void* p);
int64_t crt_time_us(); // since 1970
size_t crt_strftime(char* out, size_t room, const char* f, const Tm* t);

void* crt_twin(const char* name); // a function that has a second name
extern bool crt_counts;          // _set_printf_count_output: %n is served
template <auto V> auto always() { return V; }

template <class R, class... A> MsFn<R, A...> windows(const char* name) { return reinterpret_cast<MsFn<R, A...>>(find_windows(name)); }

template <class C> size_t length(const C* s) { size_t n = 0; while (s[n]) n++; return n; }
template <class C> size_t length(const C* s, size_t most) { size_t n = 0; while (n < most && s[n]) n++; return n; }
template <class C> bool is_space(C c) { return c == ' ' || (c >= 9 && c <= 13); }
template <class C> uint32_t digit(C c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'z' ? (c | 32) - 'a' + 10u : 99u; }

// Counts everything, keeps what fits.
template <class C> struct Out {
    C* to;
    size_t cap, n;
    void put(uint32_t unit) { if (n < cap) to[n] = static_cast<C>(unit); n++; }
    void fill(char c, int64_t count) { for (; count > 0; count--) put(static_cast<uint8_t>(c)); }
    void code(uint32_t c);
};
template <> inline void Out<char>::code(uint32_t c) {
    if (c < 0x80) return put(c);
    const int more = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
    put((0xff00u >> (more + 1) & 0xff) | c >> 6 * more);
    for (int i = more - 1; i >= 0; i--) put(0x80 | (c >> 6 * i & 63));
}
template <> inline void Out<wchar_t>::code(uint32_t c) {
    if (c >= 0x10000) put(0xd800 + ((c - 0x10000) >> 10)), c = 0xdc00 + ((c - 0x10000) & 0x3ff);
    put(c);
}
uint32_t next_code(const char* s, size_t n, size_t* at); // a byte that is not UTF-8 counts as Latin-1
uint32_t next_code(const wchar_t* s, size_t n, size_t* at);
// n units in; out is always ended. The length it needs, without the end.
template <class To, class From> size_t recode(const From* in, size_t n, To* out, size_t cap) {
    Out<To> o{out, cap, 0};
    for (size_t i = 0; i < n;) o.code(next_code(in, n, &i));
    if (cap) out[o.n < cap ? o.n : cap - 1] = 0;
    return o.n;
}

// The printf and scanf families. `args`: 8 bytes each, as in a Windows va_list.
constexpr uint64_t kStandard = 2, kWideMeansWide = 4, kThreeDigits = 16; // _CRT_INTERNAL_PRINTF_*
constexpr uint64_t kOldPrintf = kWideMeansWide | kThreeDigits; // what msvcrt.dll does
constexpr uint64_t kSizesGiven = 1, kScanWideMeansWide = 2;    // _CRT_INTERNAL_SCANF_*
template <class C> void print(Out<C>& out, const C* f, const uint64_t* args, uint64_t options);
template <class C> int print_to(uint64_t options, C* out, size_t cap, const C* f, const uint64_t* args);
template <class C> int print_checked(uint64_t options, C* out, size_t cap, size_t most, const C* f, const uint64_t* args); // most = cap: the _s functions without a count
template <class C> int scan(uint64_t options, const C* s, size_t n, const C* f, const uint64_t* args, size_t* used);

// A letter of UTF-8 may come in pieces; what is known of it waits in the mbstate_t.
struct Pieces { uint32_t bits; uint16_t left, all; };
size_t read_piece(uint32_t* code, const char* s, size_t n, Pieces* state); // how many bytes it took, -2: goes on behind n, -1: none

struct Stream;
Stream* standard_stream(uint32_t i);
template <class C> int print_stream(uint64_t options, Stream* to, const C* f, const uint64_t* args);
template <class C> int scan_stream(uint64_t options, Stream* from, const C* f, const uint64_t* args);

}
}
