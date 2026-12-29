// The C runtime a mod brings no copy of: start-up and end, errno, the heap, threads, the environment, the clock and the locale ("C", with UTF-8).
#include <stdlib.h>

#include "win_crt.h"

extern "C" int gettimeofday(void* tv, void* zone);

namespace vp {
namespace pe {
namespace {

int zero() { return 0; }

using Fn = MsFn<void>;
using FnInt = MsFn<int>;
void run_all(Fn* first, Fn* last) {
    for (; first < last; first++)
        if (*first) (*first)();
}
int run_all_checked(FnInt* first, FnInt* last) {
    for (; first < last; first++)
        if (const int e = *first ? (*first)() : 0) return e;
    return 0;
}

// What runs at the end. A DLL has a table of its own for that, the program has two; the last one that came runs first.
struct ExitTable { Fn *first, *last, *end; } g_at_exit, g_at_quick_exit;
int exit_table_begin(ExitTable* t) { return t ? t->first == t->end ? void(*t = {}) : void(), 0 : -1; }
int exit_table_add(ExitTable* t, Fn f) {
    if (!t) return -1;
    if (t->last == t->end) {
        const size_t had = static_cast<size_t>(t->last - t->first), room = had ? 2 * had : 32;
        Fn* const more = static_cast<Fn*>(windows<void*, void*, uint64_t>("realloc")(t->first, room * sizeof *more));
        if (!more) return -1;
        *t = {more, more + had, more + room};
    }
    return *t->last++ = f, 0;
}
int exit_table_run(ExitTable* t) {
    if (!t) return -1;
    while (t->last != t->first) if (const Fn f = *--t->last) f();
    return crt_free(t->first), *t = {}, 0;
}
int at_exit(Fn f) { return exit_table_add(&g_at_exit, f); }
int at_quick_exit(Fn f) { return exit_table_add(&g_at_quick_exit, f); }
Fn at_exit_same(Fn f) { return at_exit(f) ? nullptr : f; }
Fn at_dll_exit(Fn f, Fn** first, Fn** last) { // the table of an old DLL: only its two ends are known
    const uint64_t n = static_cast<uint64_t>(*last - *first), room = windows<uint64_t, void*>("_msize")(*first) / sizeof(Fn);
    if (n + 1 > room) {
        Fn* const more = static_cast<Fn*>(windows<void*, void*, uint64_t>("realloc")(*first, (n + 32) * sizeof *more));
        if (!more) return nullptr;
        *first = more, *last = more + n;
    }
    return *(*last)++ = f, f;
}
void end_now(int code) { windows<void, uint32_t>("ExitProcess")(static_cast<uint32_t>(code)); }
void c_cexit() { exit_table_run(&g_at_exit); }
void c_exit(int code) { c_cexit(), end_now(code); }
void c_quick_exit(int code) { exit_table_run(&g_at_quick_exit), end_now(code); }

[[noreturn]] void stop(const char* why) {
    logf("the mod stops itself (%s): the game will close", why);
    __builtin_trap();
}
Fn g_terminate, g_pure;
Fn set_terminate(Fn f) { const Fn was = g_terminate; return g_terminate = f, was; }
Fn get_terminate() { return g_terminate; }
void terminate() {
    const Fn theirs = set_terminate(nullptr);
    if (theirs) theirs();
    stop("a C++ exception that nobody handles");
}
Fn set_pure(Fn f) { const Fn was = g_pure; return g_pure = f, was; }
Fn get_pure() { return g_pure; }
void pure_call() {
    if (g_pure) g_pure();
    stop("a pure virtual function was called");
}

using Handler = MsFn<void, int>;
constexpr uint64_t kUsualWay = 0, kIgnored = 1, kOnlyAsk = 2, kNoHandler = ~0ull;
constexpr int kAbort = 22;
Handler* handler_of(int signal) {
    static Handler all[7];
    static const uint8_t kSignals[] = {2, 4, 8, 11, 15, 21, kAbort}; // interrupt, illegal instruction, floating point, access violation, terminate, break, abort
    for (size_t i = 0; i < sizeof kSignals; i++) if (signal == kSignals[i] || (signal == 6 && kSignals[i] == kAbort)) return &all[i];
    return nullptr;
}
uint64_t number_of(Handler h) { return reinterpret_cast<uint64_t>(h); }
Handler c_signal(int signal, Handler h) {
    Handler* const at = handler_of(signal);
    if (!at || number_of(h) == 3 || number_of(h) == 4) return crt_fail(kInvalid), reinterpret_cast<Handler>(kNoHandler);
    const Handler was = *at;
    return number_of(h) == kOnlyAsk ? was : (*at = h, was);
}
int c_raise(int signal) {
    Handler* const at = handler_of(signal);
    if (!at) return crt_fail(kInvalid), -1;
    const Handler h = *at;
    if (number_of(h) == kIgnored) return 0;
    if (number_of(h) == kUsualWay) end_now(3);
    return *at = nullptr, h(signal), 0;
}
uint32_t g_abort_flags = 3;
uint32_t set_abort(uint32_t flags, uint32_t mask) { const uint32_t was = g_abort_flags; return g_abort_flags = (was & ~mask) | (flags & mask), was; }
void c_abort() {
    if (number_of(*handler_of(kAbort)) > kIgnored) c_raise(kAbort);
    stop("abort");
}

using Complain = MsFn<void, const wchar_t*, const wchar_t*, const wchar_t*, uint32_t, uint64_t>;
Complain g_invalid;
Complain set_invalid(Complain f) { const Complain was = g_invalid; return g_invalid = f, was; }
Complain get_invalid() { return g_invalid; }
Complain get_own_invalid() { return reinterpret_cast<Complain>(crt_now().invalid); }
Complain set_own_invalid(Complain f) { const Complain was = get_own_invalid(); return crt_now().invalid = reinterpret_cast<void*>(f), was; }
bool complain(const wchar_t* what, const wchar_t* where, const wchar_t* file, uint32_t line, uint64_t more) {
    const Complain f = get_own_invalid() ? get_own_invalid() : g_invalid;
    if (!f || crt_now().complains) return false;
    crt_now().complains = true, f(what, where, file, line, more), crt_now().complains = false;
    return true;
}
void invalid_argument(const wchar_t* what, const wchar_t* where, const wchar_t* file, uint32_t line, uint64_t more) { // without a handler a PC would end the program: here the function only fails
    if (!complain(what, where, file, line, more)) logf("a wrong argument for the C runtime");
}
void invalid_argument_plain() { invalid_argument(nullptr, nullptr, nullptr, 0, 0); }
void bad_argument() { complain(nullptr, nullptr, nullptr, 0, 0), stop("a wrong argument for the C runtime"); }
template <class C> void failed_assert(const C* what, const C* file, uint32_t line) {
    char text[300], where[200];
    recode(what ? what : file, length(what ? what : file), text, sizeof text), recode(file, length(file), where, sizeof where);
    logf("assert: %s (%s:%u)", text, where, line);
    stop("a failed assert");
}

CrtThread* all_threads() { static CrtThread all[kThreads]; return all; }
int32_t* error_place() { return &crt_now().error; }
uint32_t* dos_error_place() { return &crt_now().dos_error; }
int get_error(int32_t* out) { return out ? *out = crt_now().error, 0 : kInvalid; }
int set_error_number(int e) { return crt_now().error = e, 0; }
int get_dos_error(uint32_t* out) { return out ? *out = crt_now().dos_error, 0 : kInvalid; }
int set_dos_error(uint32_t e) { return crt_now().dos_error = e, 0; }
const char* kErrors[] = {
    "No error", "Operation not permitted", "No such file or directory", "No such process", "Interrupted function call", "Input/output error", "No such device or address", "Arg list too long", "Exec format error",
    "Bad file descriptor", "No child processes", "Resource temporarily unavailable", "Not enough space", "Permission denied", "Bad address", "Unknown error", "Resource device", "File exists", "Improper link", "No such device",
    "Not a directory", "Is a directory", "Invalid argument", "Too many open files in system", "Too many open files", "Inappropriate I/O control operation", "Unknown error", "File too large", "No space left on device",
    "Invalid seek", "Read-only file system", "Too many links", "Broken pipe", "Domain error", "Result too large", "Unknown error", "Resource deadlock avoided", "Unknown error", "Filename too long", "No locks available",
    "Function not implemented", "Directory not empty", "Illegal byte sequence",
};
constexpr int kKnownErrors = sizeof kErrors / sizeof *kErrors;
const char* error_text(int e) { return kErrors[e >= 0 && e < kKnownErrors ? e : 15]; }
int g_error_count = kKnownErrors;
const char** error_list() { return kErrors; }
const wchar_t* wide_error_text(int e) {
    static wchar_t text[64];
    return recode(error_text(e), strlen(error_text(e)), text, 64), text;
}
template <class C> int error_text_to(C* out, uint64_t cap, int e) { return out && cap ? recode(error_text(e), strlen(error_text(e)), out, cap), 0 : crt_fail(kInvalid); }
template <class C> int error_line_to(C* out, uint64_t cap, const C* what) { // "what: No such file or directory\n"
    if (!out || !cap) return crt_fail(kInvalid);
    char head[120] = "", line[200];
    if (what && *what) recode(what, length(what), head, sizeof head);
    const int n = snprintf(line, sizeof line, "%s%s%s\n", head, *head ? ": " : "", error_text(crt_now().error));
    return recode(line, static_cast<size_t>(n), out, cap), 0;
}
template <class C> C* error_line(const C* what) { static C text[200]; return error_line_to(text, 200, what), text; }
template <class C> void say_error(const C* what) {
    char line[200];
    const int e = crt_now().error;
    char head[120] = "";
    if (what && *what) recode(what, length(what), head, sizeof head);
    const int n = snprintf(line, sizeof line, "%s%s%s\n", head, *head ? ": " : "", error_text(e));
    console_say(2, line, static_cast<size_t>(n));
}

// One heap: these blocks and those of HeapAlloc have the same head, so either side frees both, as on Windows.
struct __attribute__((packed)) Head { uint64_t size; void* raw; };
Head& head(void* p) { return static_cast<Head*>(p)[-1]; }
using NoMemory = MsFn<int, uint64_t>;
NoMemory g_no_memory;
int g_asks;
NoMemory set_no_memory(NoMemory f) { const NoMemory was = g_no_memory; return g_no_memory = f, was; }
NoMemory get_no_memory() { return g_no_memory; }
int ask_for_memory(uint64_t n) { return g_no_memory && g_no_memory(n); }
int set_asks(int mode) { const int was = g_asks; return mode == 0 || mode == 1 ? g_asks = mode, was : (crt_fail(kInvalid), -1); } // does malloc ask the handler too?
int get_asks() { return g_asks; }
void* take(uint64_t n, uint64_t align, uint64_t offset) { // p + offset lies on a multiple of align
    if (align & (align - 1)) return crt_fail(kInvalid), nullptr;
    if (align < 16) align = 16;
    const uint64_t more = align + sizeof(Head) + offset;
    uint8_t* raw = nullptr;
    do raw = n > ~0ull - more ? nullptr : static_cast<uint8_t*>(malloc(n + more)); while (!raw && g_asks && ask_for_memory(n));
    if (!raw) return crt_fail(kNoMemory), nullptr;
    void* const at = reinterpret_cast<void*>(((reinterpret_cast<uint64_t>(raw) + more - 1) & ~(align - 1)) - offset);
    return head(at) = {n, raw}, at;
}
void* take(uint64_t n, uint64_t align) { return take(n, align, 0); }
void* take_zeroed(uint64_t n, uint64_t each) {
    uint64_t all;
    if (__builtin_mul_overflow(n, each, &all)) return crt_fail(kNoMemory), nullptr;
    void* const p = take(all, 16);
    return p ? memset(p, 0, all) : nullptr;
}
void* take_again(void* old, uint64_t n, uint64_t align, uint64_t offset) {
    if (!old) return take(n, align, offset);
    if (!n) return crt_free(old), nullptr;
    void* const p = take(n, align, offset);
    if (!p) return nullptr;
    memcpy(p, old, head(old).size < n ? head(old).size : n);
    return crt_free(old), p;
}
void* take_again(void* old, uint64_t n, uint64_t align) { return take_again(old, n, align, 0); }
void* c_realloc(void* old, uint64_t n) { return take_again(old, n, 16); }
void* take_again_zeroed(void* old, uint64_t n, uint64_t each, uint64_t align, uint64_t offset) {
    uint64_t all;
    if (__builtin_mul_overflow(n, each, &all)) return crt_fail(kNoMemory), nullptr;
    const uint64_t had = old ? head(old).size : 0;
    uint8_t* const p = static_cast<uint8_t*>(take_again(old, all, align, offset));
    if (p && all > had) memset(p + had, 0, all - had);
    return p;
}
void* take_again_zeroed(void* old, uint64_t n, uint64_t each, uint64_t align) { return take_again_zeroed(old, n, each, align, 0); }
void* take_plain(uint64_t n, uint64_t align) { return take(n, align); }
void* take_from(uint64_t n, uint64_t align, uint64_t offset) { return take(n, align, offset); }
void* take_again_plain(void* old, uint64_t n, uint64_t align) { return take_again(old, n, align); }
void* take_again_from(void* old, uint64_t n, uint64_t align, uint64_t offset) { return take_again(old, n, align, offset); }
void* take_again_zeroed_plain(void* old, uint64_t n, uint64_t each, uint64_t align) { return take_again_zeroed(old, n, each, align); }
void* take_again_zeroed_from(void* old, uint64_t n, uint64_t each, uint64_t align, uint64_t offset) { return take_again_zeroed(old, n, each, align, offset); }
void* recalloc(void* old, uint64_t n, uint64_t each) { return take_again_zeroed(old, n, each, 16); }
uint64_t size_of(void* p) { return p ? head(p).size : ~0ull; }
void* expand(void* p, uint64_t n) { return p && n <= head(p).size ? p : nullptr; }
void* heap() { return windows<void*>("GetProcessHeap")(); }

struct Began { MsFn<void, void*> start; void *arg, *handle; };
void close_handle(void* h) { windows<int, void*>("CloseHandle")(h); }
VP_MS uint32_t run_began(void* p) {
    const Began b = *static_cast<Began*>(p);
    crt_free(p), close_handle(b.handle);
    return b.start(b.arg), 0;
}
uint64_t begin_thread(void* rights, uint32_t stack, MsFn<uint32_t, void*> start, void* arg, uint32_t flags, uint32_t* id) {
    void* const h = windows<void*, void*, uint64_t, MsFn<uint32_t, void*>, void*, uint32_t, uint32_t*>("CreateThread")(rights, stack, start, arg, flags, id);
    if (!h) crt_fail(kTooManyThreads);
    return reinterpret_cast<uint64_t>(h);
}
uint64_t begin_plain_thread(MsFn<void, void*> start, uint32_t stack, void* arg) { // this kind closes its own handle at the end
    Began* const b = static_cast<Began*>(crt_alloc(sizeof *b));
    if (!b) return ~0ull;
    *b = {start, arg, nullptr};
    const uint64_t h = begin_thread(nullptr, stack, &run_began, b, 0, nullptr);
    if (!h) return crt_free(b), ~0ull;
    return b->handle = reinterpret_cast<void*>(h), h; // threads take turns: the new one has not started yet
}
void end_thread(uint32_t code) { windows<void, uint32_t>("ExitThread")(code); }
void end_plain_thread() { end_thread(0); }
void nap(uint32_t ms) { windows<void, uint32_t>("Sleep")(ms); }

void c_srand(uint32_t s) { crt_now().seed = s - 1; } // each thread has its own
int c_rand() {
    const uint32_t next = (crt_now().seed + 1) * 214013 + 2531011;
    return c_srand(next), static_cast<int>(next >> 16 & 0x7fff);
}
int rand_s(uint32_t* out) {
    static const auto random = windows<int, void*, uint64_t>("ProcessPrng");
    return out ? random(out, sizeof *out), 0 : crt_fail(kInvalid);
}

// A program without arguments.
char g_name[] = "game.exe";
wchar_t g_wide_name[] = L"game.exe";
char *g_args[] = {g_name, nullptr}, **g_args_at = g_args, *g_line_at = g_name;
wchar_t *g_wide_args[] = {g_wide_name, nullptr}, **g_wide_args_at = g_wide_args, *g_wide_line_at = g_wide_name;
int g_arg_count = 1, g_commode, g_most_bytes = 4; // of a letter
template <class C> int main_args(int* count, C*** args, C*** vars, int, void*) {
    *count = g_arg_count;
    if constexpr (sizeof(C) == 1) *args = g_args, *vars = windows<C**>("_get_initial_narrow_environment")();
    else *args = g_wide_args, *vars = windows<C**>("_get_initial_wide_environment")();
    return 0;
}

// The clock. The console's own time is the only zone there is, as in GetLocalTime.
Tm split(int64_t t) {
    int64_t days = t / 86400;
    int32_t rest = static_cast<int32_t>(t % 86400);
    if (rest < 0) rest += 86400, days--;
    const int64_t since = days + 719468, era = (since >= 0 ? since : since - 146096) / 146097; // eras of 400 years, from March
    const int32_t in_era = static_cast<int32_t>(since - era * 146097), year = (in_era - in_era / 1460 + in_era / 36524 - in_era / 146096) / 365;
    const int32_t in_year = in_era - (365 * year + year / 4 - year / 100), month = (5 * in_year + 2) / 153;
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year == 0;
    return {rest % 60, rest / 60 % 60, rest / 3600, in_year - (153 * month + 2) / 5 + 1, month < 10 ? month + 2 : month - 10, static_cast<int32_t>(era * 400 + year + (month >= 10) - 1900),
            static_cast<int32_t>(((days + 4) % 7 + 7) % 7), month < 10 ? in_year + 59 + leap : in_year - 306, 0};
}
int64_t join(Tm* t) { // and puts the fields in order: the 32nd of January is the 1st of February
    int64_t year = t->year + 1900 + t->month / 12;
    int32_t month = t->month % 12;
    if (month < 0) month += 12, year--;
    year -= month < 2;
    const int64_t era = (year >= 0 ? year : year - 399) / 400, in_era = year - era * 400, days = era * 146097 + in_era * 365 + in_era / 4 - in_era / 100 + (153 * ((month + 10) % 12) + 2) / 5 + t->day - 1 - 719468;
    const int64_t at = days * 86400 + int64_t{t->hour} * 3600 + int64_t{t->minute} * 60 + t->second;
    return *t = split(at), at;
}
int64_t now() { return crt_time_us() / 1000000; }
template <class T> T time_now(T* out) { const T t = static_cast<T>(now()); return out ? *out = t : t; }
template <class T> int split_to(Tm* out, const T* t) { return out && t ? *out = split(*t), 0 : crt_fail(kInvalid); }
template <class T> Tm* split_here(const T* t) { return t ? crt_now().time = split(*t), &crt_now().time : nullptr; }
template <class T> T join_time(Tm* t) { return static_cast<T>(join(t)); }
template <class T> double time_between(T a, T b) { return static_cast<double>(a - b); }
int32_t c_clock() { static const uint32_t first = clock_ms(); return static_cast<int32_t>(clock_ms() - first); }

struct Text { char* to; size_t cap, n; bool good; };
void put_moment(Text& out, const char* f, const Tm& t) {
    static const char* const kDays[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    static const char* const kMonths[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
    const auto text = [&](const char* s, size_t most) { for (; *s && most; s++, most--) out.n < out.cap ? void(out.to[out.n++] = *s) : void(out.good = false); };
    bool plain = false;
    const auto number = [&](int64_t v, int width) { char s[24]; snprintf(s, sizeof s, "%0*lld", plain ? 1 : width, static_cast<long long>(v)), text(s, sizeof s); };
    const auto of = [&](const auto& names, int32_t i, size_t most) { i >= 0 && i < static_cast<int32_t>(sizeof names / sizeof *names) ? text(names[i], most) : void(out.good = false); };
    const int hour = t.hour % 12 ? t.hour % 12 : 12, year = t.year + 1900;
    // ISO weeks start on Monday, and the first one holds the year's first Thursday
    const int monday = (t.week_day + 6) % 7, thursday = t.year_day - monday + 3;
    const auto days_in = [](int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0 ? 366 : 365; };
    const int iso_year = thursday < 0 ? year - 1 : thursday >= days_in(year) ? year + 1 : year;
    const int iso_week = (thursday < 0 ? thursday + days_in(year - 1) : thursday >= days_in(year) ? thursday - days_in(year) : thursday) / 7 + 1;
    for (; *f; f++) {
        if (*f != '%') { text(f, 1); continue; }
        plain = *++f == '#';
        f += plain;
        f += *f == 'E' || *f == 'O';
        switch (*f) {
        case 'a': of(kDays, t.week_day, 3); break;
        case 'A': of(kDays, t.week_day, 99); break;
        case 'b': case 'h': of(kMonths, t.month, 3); break;
        case 'B': of(kMonths, t.month, 99); break;
        case 'c': put_moment(out, plain ? "%A, %B %#d, %Y %H:%M:%S" : "%a %b %e %H:%M:%S %Y", t); break;
        case 'C': number(year / 100, 2); break;
        case 'd': number(t.day, 2); break;
        case 'D': put_moment(out, "%m/%d/%y", t); break;
        case 'e': if (t.day < 10) text(" ", 1); number(t.day, 1); break;
        case 'F': put_moment(out, "%Y-%m-%d", t); break;
        case 'g': number(iso_year % 100, 2); break;
        case 'G': number(iso_year, 4); break;
        case 'H': number(t.hour, 2); break;
        case 'I': number(hour, 2); break;
        case 'j': number(t.year_day + 1, 3); break;
        case 'm': number(t.month + 1, 2); break;
        case 'M': number(t.minute, 2); break;
        case 'n': text("\n", 1); break;
        case 'p': text(t.hour < 12 ? "AM" : "PM", 2); break;
        case 'r': put_moment(out, "%I:%M:%S %p", t); break;
        case 'R': put_moment(out, "%H:%M", t); break;
        case 'S': number(t.second, 2); break;
        case 't': text("\t", 1); break;
        case 'T': case 'X': put_moment(out, "%H:%M:%S", t); break;
        case 'u': number(t.week_day ? t.week_day : 7, 1); break;
        case 'U': number((t.year_day + 7 - t.week_day) / 7, 2); break;
        case 'V': number(iso_week, 2); break;
        case 'w': number(t.week_day, 1); break;
        case 'W': number((t.year_day + 7 - monday) / 7, 2); break;
        case 'x': put_moment(out, plain ? "%A, %B %#d, %Y" : "%m/%d/%y", t); break;
        case 'y': number(year % 100, 2); break;
        case 'Y': number(year, 4); break;
        case 'z': text("+0000", 5); break;
        case 'Z': text("UTC", 3); break;
        case '%': text("%", 1); break;
        default: out.good = false; return;
        }
    }
}
uint64_t wide_strftime(wchar_t* out, uint64_t room, const wchar_t* f, const Tm* t) {
    char how[256], text[512];
    if (!out || !room || !f || recode(f, length(f), how, sizeof how) >= sizeof how) return crt_fail(kInvalid), 0;
    const size_t n = crt_strftime(text, sizeof text, how, t);
    const size_t units = recode(text, n, out, room);
    return units < room ? units : (*out = 0, crt_fail(kOutOfRange), 0);
}
constexpr char kDate[] = "%a %b %d %H:%M:%S %Y\n";
template <class C> int moment_to(const char* f, C* out, uint64_t cap, const Tm* t) {
    char text[64];
    if (!out || !cap || !t) return crt_fail(kInvalid);
    const size_t n = crt_strftime(text, sizeof text, f, t);
    return recode(text, n, out, cap) < cap ? 0 : (*out = 0, crt_fail(kOutOfRange));
}
template <class C> int date_to(C* out, uint64_t cap, const Tm* t) { return moment_to(kDate, out, cap, t); }
template <class C> C* date_here(const Tm* t) {
    if constexpr (sizeof(C) == 1) return date_to(crt_now().date, 32, t) ? nullptr : crt_now().date;
    else return date_to(crt_now().wide_date, 32, t) ? nullptr : crt_now().wide_date;
}
template <class C, class T> int time_text_to(C* out, uint64_t cap, const T* t) { return t ? date_to(out, cap, split_here(t)) : crt_fail(kInvalid); }
template <class C, class T> C* time_text_here(const T* t) { return t ? date_here<C>(split_here(t)) : nullptr; }
template <class C> int day_to(C* out, uint64_t cap) { const Tm t = split(now()); return moment_to("%m/%d/%y", out, cap, &t); }
template <class C> int hour_to(C* out, uint64_t cap) { const Tm t = split(now()); return moment_to("%H:%M:%S", out, cap, &t); }
template <class C> C* day_into(C* out) { return day_to(out, 9), out; }
template <class C> C* hour_into(C* out) { return hour_to(out, 9), out; }
template <class T> struct Moment { T seconds; uint16_t ms; int16_t zone, summer; };
template <class T> int moment_now(Moment<T>* out) {
    const int64_t us = crt_time_us();
    return out ? *out = {static_cast<T>(us / 1000000), static_cast<uint16_t>(us / 1000 % 1000), 0, 0}, 0 : crt_fail(kInvalid);
}
template <class T> struct Spec { T seconds; int32_t ns; };
template <class T> int spec_now(Spec<T>* out, int base) {
    const int64_t us = crt_time_us();
    return out && base == 1 ? *out = {static_cast<T>(us / 1000000), static_cast<int32_t>(us % 1000000 * 1000)}, 1 : 0;
}
uint32_t system_now(Tm* out) { const int64_t us = crt_time_us(); return *out = split(us / 1000000), static_cast<uint32_t>(us / 1000 % 1000); }
uint32_t set_system_time(const Tm*, uint32_t) { return 1314; } // only an administrator may
int32_t g_no_offset;
int no_offset(int32_t* out) { return out ? *out = 0, 0 : crt_fail(kInvalid); }
char g_zone[] = "UTC", *g_zones[] = {g_zone, g_zone};
int zone_name(uint64_t* need, char* out, uint64_t cap, int which) {
    if (!need || (!out && cap) || (out && !cap) || which < 0 || which > 1) return crt_fail(kInvalid);
    *need = sizeof g_zone;
    if (!out) return 0;
    return cap < sizeof g_zone ? crt_fail(kOutOfRange) : (memcpy(out, g_zone, sizeof g_zone), 0);
}
// ":Sun:Sunday:Mon:.." as the C++ library asks for it; the caller frees it
template <class C, bool kMonths> C* name_list() {
    Text t = {nullptr, 0, 0, true};
    char all[200];
    t.to = all, t.cap = sizeof all;
    Tm when = {};
    for (int i = 0; i < (kMonths ? 12 : 7); i++) when.month = when.week_day = i, put_moment(t, kMonths ? ":%b:%B" : ":%a:%A", when);
    C* const out = static_cast<C*>(crt_alloc((t.n + 1) * sizeof(C)));
    return out ? recode(all, t.n, out, t.n + 1), out : nullptr;
}
void* time_names() { // __crt_lc_time_data: 43 texts, narrow, then wide. Only this library's own strftime takes it back, and that one does not look
    void** const p = static_cast<void**>(take_zeroed(100, sizeof(void*)));
    return p;
}

// What a locale changes in localeconv: "C", and the English one of this layer.
struct Conventions { const char* text[10]; char numbers[8]; const wchar_t* wide[8]; };
char g_locale_names[6][48] = {"", "C", "C", "C", "C", "C"}; // of collation, letters, money, numbers and time; 0 is for all of them
wchar_t g_wide_names[6][48], *g_wide_name_list[6];
constexpr int kMoney = 3, kNumbers = 4;
const Conventions* conventions() {
    static Conventions c;
    const bool numbers = strcmp(g_locale_names[kNumbers], "C"), money = strcmp(g_locale_names[kMoney], "C");
    c = {{".", numbers ? "," : "", numbers ? "\3" : "", money ? "USD" : "", money ? "$" : "", money ? "." : "", money ? "," : "", money ? "\3" : "", "", money ? "-" : ""}, {}, {L".", numbers ? L"," : L"", money ? L"USD" : L"", money ? L"$" : L"", money ? L"." : L"", money ? L"," : L"", L"", money ? L"-" : L""}};
    static const char kDollars[8] = {2, 2, 1, 0, 1, 0, 0, 0};
    money ? memcpy(c.numbers, kDollars, sizeof kDollars) : memset(c.numbers, 127, sizeof c.numbers);
    return &c;
}
bool locale_known(const char* name, char out[48]) { // which there are: "C", and English with any spelling
    static const char* const kEnglish[] = {"en-US", "en_US", "English_United States", "English", "american", "en", "us"};
    const char* const page = strchr(name, '.');
    const size_t n = page ? static_cast<size_t>(page - name) : strlen(name);
    if (!strcmp(name, "C") || !strcmp(name, "POSIX")) return strcpy(out, "C"), true;
    if (page && strcasecmp(page, ".utf8") && strcasecmp(page, ".utf-8") && strcasecmp(page, ".65001") && strcasecmp(page, ".ACP") && strcasecmp(page, ".OCP") && strcmp(page, ".1252")) return false;
    bool ours = !n;
    for (const char* const e : kEnglish) ours = ours || (strlen(e) == n && !strncasecmp(e, name, n));
    if (!ours || strlen(name) >= 48) return false;
    return strcpy(out, !n || strlen(kEnglish[2]) == n || !strncasecmp(name, "English", n) ? "English_United States.utf8" : name), true;
}
char* locale_answer(int what) {
    static char all[300];
    if (what) return g_locale_names[what];
    bool same = true;
    for (int i = 2; i < 6; i++) same = same && !strcmp(g_locale_names[1], g_locale_names[i]);
    if (same) return g_locale_names[1];
    static const char* const kNames[] = {"LC_COLLATE", "LC_CTYPE", "LC_MONETARY", "LC_NUMERIC", "LC_TIME"};
    size_t n = 0;
    for (int i = 1; i < 6; i++) n += static_cast<size_t>(snprintf(all + n, sizeof all - n, "%s%s=%s", i > 1 ? ";" : "", kNames[i - 1], g_locale_names[i]));
    return all;
}
char* c_setlocale(int what, const char* name) {
    char fresh[6][48];
    if (what < 0 || what > 5) return crt_fail(kInvalid), nullptr;
    if (!name) return locale_answer(what);
    memcpy(fresh, g_locale_names, sizeof fresh);
    if (!what && !strncmp(name, "LC_", 3)) { // what the function has answered itself: one name for each part
        for (int i = 1; i < 6; i++) {
            char one[48];
            const char* const from = strchr(name, '=');
            const size_t n = from ? strcspn(from + 1, ";") : 0;
            if (!n || n >= sizeof one) return nullptr;
            memcpy(one, from + 1, n), one[n] = 0, name = from + 1 + n;
            if (!locale_known(one, fresh[i])) return nullptr;
        }
    } else {
        for (int i = what ? what : 1; i <= (what ? what : 5); i++) if (!locale_known(name, fresh[i])) return nullptr;
    }
    memcpy(g_locale_names, fresh, sizeof fresh);
    for (int i = 1; i < 6; i++) recode(g_locale_names[i], strlen(g_locale_names[i]), g_wide_names[i], 48), g_wide_name_list[i] = strcmp(g_locale_names[i], "C") ? g_wide_names[i] : nullptr;
    return locale_answer(what);
}
wchar_t* c_wsetlocale(int what, const wchar_t* name) {
    static wchar_t text[300];
    char narrow[300];
    if (name) recode(name, length(name), narrow, sizeof narrow);
    const char* const s = c_setlocale(what, name ? narrow : nullptr);
    return s ? recode(s, strlen(s), text, 300), text : nullptr;
}
void* g_locale[2];
template <class C> void* make_locale(int, const C* name) { char narrow[100], out[48]; return name && recode(name, length(name), narrow, sizeof narrow) < sizeof narrow && locale_known(narrow, out) ? g_locale : nullptr; }
int g_own_locale = 2;
int own_locale(int how) { const int was = g_own_locale; return how == 1 || how == 2 ? g_own_locale = how, was : how ? -1 : was; } // shortcut: kept, but the locale is one for all threads
int letter_bytes() { return g_most_bytes; }
int get_page() { return 0; } // of the _mbs functions: UTF-8 has no lead bytes in their sense, they take it byte by byte
int set_page(int page) { return page == CP_UTF8 || (page <= 0 && page >= -4) ? 0 : (crt_fail(kInvalid), -1); }

// the program, as the runtime names it
char g_path[80];
wchar_t g_wide_path[80], *g_wide_path_at = g_wide_path;
char* g_path_at = g_path;
void name_program() { if (!*g_path) snprintf(g_path, sizeof g_path, "%s%s", kGameDir, g_name), recode(g_path, strlen(g_path), g_wide_path, 80); }
char** program_path() { return name_program(), &g_path_at; }
wchar_t** wide_program_path() { return name_program(), &g_wide_path_at; }
int get_program_path(char** out) { return out ? *out = *program_path(), 0 : crt_fail(kInvalid); }
int get_wide_program_path(wchar_t** out) { return out ? *out = *wide_program_path(), 0 : crt_fail(kInvalid); }
int set_counts(int on) { const int was = crt_counts; return crt_counts = on != 0, was; }
int get_counts() { return crt_counts; }
void beep(uint32_t pitch, uint32_t ms) { windows<int, uint32_t, uint32_t>("Beep")(pitch, ms); }
void set_error_mode(uint32_t mode) { windows<uint32_t, uint32_t>("SetErrorMode")(mode); }
void* load_dll(const char* name) { return windows<void*, const char*>("LoadLibraryA")(name); }
int unload_dll(void* h) { return !windows<int, void*>("FreeLibrary")(h); }
void* dll_function(void* h, const char* name, uint64_t number) { return windows<void*, void*, const char*>("GetProcAddress")(h, name ? name : reinterpret_cast<const char*>(number)); }
int32_t* float_error() { return &crt_now().float_error; }
void** fault_place() { return &crt_now().fault; }

const Row kRows[] = {
    VP_ROW_AS("_initterm", run_all), VP_ROW_AS("_initterm_e", run_all_checked), VP_ROW_AS("_initialize_onexit_table", exit_table_begin), VP_ROW_AS("_register_onexit_function", exit_table_add), VP_ROW_AS("_execute_onexit_table", exit_table_run),
    VP_ROW_AS("_crt_atexit", at_exit), VP_ROW_AS("_crt_at_quick_exit", at_quick_exit), VP_ROW_AS("atexit", at_exit), VP_ROW_AS("_onexit", at_exit_same), VP_ROW_AS("__dllonexit", at_dll_exit), VP_ROW_AS("_register_thread_local_exe_atexit_callback", zero), VP_ROW_AS("_cexit", c_cexit), VP_ROW_AS("_c_exit", zero),
    VP_ROW_AS("_seh_filter_dll", zero), VP_ROW_AS("_seh_filter_exe", zero), VP_ROW_AS("_set_app_type", zero), VP_ROW_AS("_query_app_type", always<2>), VP_ROW_AS("__setusermatherr", zero), VP_ROW_AS("_lock_locales", zero), VP_ROW_AS("_unlock_locales", zero),
    VP_ROW_AS("exit", c_exit), VP_ROW_AS("_exit", end_now), VP_ROW_AS("_Exit", end_now), VP_ROW_AS("quick_exit", c_quick_exit), VP_ROW_AS("abort", c_abort), VP_ROW_AS("terminate", terminate), VP_ROW_AS("__std_terminate", terminate),
    VP_ROW(set_terminate), VP_ROW_AS("_get_terminate", get_terminate), VP_ROW_AS("_purecall", pure_call), VP_ROW_AS("_set_purecall_handler", set_pure), VP_ROW_AS("_get_purecall_handler", get_pure),
    VP_ROW_AS("_invalid_parameter_noinfo", invalid_argument_plain), VP_ROW_AS("_invalid_parameter", invalid_argument), VP_ROW_AS("_invalid_parameter_noinfo_noreturn", bad_argument), VP_ROW_AS("_invoke_watson", bad_argument),
    VP_ROW_AS("_set_invalid_parameter_handler", set_invalid), VP_ROW_AS("_get_invalid_parameter_handler", get_invalid), VP_ROW_AS("_set_thread_local_invalid_parameter_handler", set_own_invalid), VP_ROW_AS("_get_thread_local_invalid_parameter_handler", get_own_invalid),
    VP_ROW_AS("_assert", failed_assert<char>), VP_ROW_AS("_wassert", failed_assert<wchar_t>), VP_ROW_AS("raise", c_raise), VP_ROW_AS("signal", c_signal), VP_ROW_AS("_set_abort_behavior", set_abort), VP_ROW_AS("_set_error_mode", zero),
    VP_ROW_AS("_errno", error_place), VP_ROW_AS("__doserrno", dos_error_place), VP_ROW_AS("_get_errno", get_error), VP_ROW_AS("_set_errno", set_error_number), VP_ROW_AS("_get_doserrno", get_dos_error), VP_ROW_AS("_set_doserrno", set_dos_error),
    VP_ROW_AS("strerror", error_text), VP_ROW_AS("_wcserror", wide_error_text), VP_ROW_AS("strerror_s", error_text_to<char>), VP_ROW_AS("_wcserror_s", error_text_to<wchar_t>), VP_ROW_AS("perror", say_error<char>), VP_ROW_AS("_wperror", say_error<wchar_t>), VP_ROW_AS("_strerror", error_line<char>), VP_ROW_AS("__wcserror", error_line<wchar_t>), VP_ROW_AS("_strerror_s", error_line_to<char>), VP_ROW_AS("__wcserror_s", error_line_to<wchar_t>),
    VP_ROW_AS("__sys_errlist", error_list), VP_ROW_AS("__sys_nerr", always<&g_error_count>), VP_ROW_AS("__fpecode", float_error), VP_ROW_AS("__pxcptinfoptrs", fault_place),
    VP_ROW_AS("malloc", crt_alloc), VP_ROW_AS("free", crt_free), VP_ROW_AS("calloc", take_zeroed), VP_ROW_AS("realloc", c_realloc), VP_ROW_AS("_recalloc", recalloc), VP_ROW_AS("_msize", size_of), VP_ROW_AS("_expand", expand),
    VP_ROW_AS("_malloc_base", crt_alloc), VP_ROW_AS("_free_base", crt_free), VP_ROW_AS("_calloc_base", take_zeroed), VP_ROW_AS("_realloc_base", c_realloc),
    VP_ROW_AS("_aligned_malloc", take_plain), VP_ROW_AS("_aligned_free", crt_free), VP_ROW_AS("_aligned_realloc", take_again_plain), VP_ROW_AS("_aligned_recalloc", take_again_zeroed_plain),
    VP_ROW_AS("_aligned_offset_malloc", take_from), VP_ROW_AS("_aligned_offset_realloc", take_again_from), VP_ROW_AS("_aligned_offset_recalloc", take_again_zeroed_from), VP_ROW_AS("_aligned_msize", size_of),
    VP_ROW_AS("_heapchk", always<-2>), VP_ROW_AS("_heapmin", zero), VP_ROW_AS("_heapwalk", always<-5>), VP_ROW_AS("_resetstkoflw", always<1>), VP_ROW_AS("_get_heap_handle", heap), VP_ROW_AS("_callnewh", ask_for_memory), VP_ROW_AS("_set_new_mode", set_asks), VP_ROW_AS("_query_new_mode", get_asks), VP_ROW_AS("_set_new_handler", set_no_memory), VP_ROW_AS("_query_new_handler", get_no_memory),
    VP_ROW_AS("_beginthreadex", begin_thread), VP_ROW_AS("_beginthread", begin_plain_thread), VP_ROW_AS("_endthreadex", end_thread), VP_ROW_AS("_endthread", end_plain_thread), VP_ROW_AS("_sleep", nap), VP_ROW_AS("_getpid", always<1>),
    VP_ROW_AS("srand", c_srand), VP_ROW_AS("rand", c_rand), VP_ROW(rand_s),
    VP_ROW_AS("_configure_narrow_argv", zero), VP_ROW_AS("_configure_wide_argv", zero), VP_ROW_AS("_initialize_narrow_environment", zero), VP_ROW_AS("_initialize_wide_environment", zero),
    VP_ROW_AS("__p___argc", always<&g_arg_count>), VP_ROW_AS("__p___argv", always<&g_args_at>), VP_ROW_AS("__p___wargv", always<&g_wide_args_at>),
    VP_ROW_AS("__p__acmdln", always<&g_line_at>), VP_ROW_AS("__p__wcmdln", always<&g_wide_line_at>), VP_ROW_AS("__p__commode", always<&g_commode>),
    VP_ROW_AS("_get_narrow_winmain_command_line", always<g_name>), VP_ROW_AS("_get_wide_winmain_command_line", always<g_wide_name>), VP_ROW_AS("__getmainargs", main_args<char>), VP_ROW_AS("__wgetmainargs", main_args<wchar_t>),
    VP_ROW_AS("_time64", time_now<int64_t>), VP_ROW_AS("_time32", time_now<int32_t>), VP_ROW_AS("time", time_now<int64_t>), VP_ROW_AS("clock", c_clock), VP_ROW_AS("_difftime64", time_between<int64_t>), VP_ROW_AS("_difftime32", time_between<int32_t>), VP_ROW_AS("difftime", time_between<int64_t>),
    VP_ROW_AS("_localtime64_s", split_to<int64_t>), VP_ROW_AS("_gmtime64_s", split_to<int64_t>), VP_ROW_AS("_localtime32_s", split_to<int32_t>), VP_ROW_AS("_gmtime32_s", split_to<int32_t>),
    VP_ROW_AS("_localtime64", split_here<int64_t>), VP_ROW_AS("_gmtime64", split_here<int64_t>), VP_ROW_AS("_localtime32", split_here<int32_t>), VP_ROW_AS("_gmtime32", split_here<int32_t>), VP_ROW_AS("localtime", split_here<int64_t>), VP_ROW_AS("gmtime", split_here<int64_t>),
    VP_ROW_AS("_mktime64", join_time<int64_t>), VP_ROW_AS("_mkgmtime64", join_time<int64_t>), VP_ROW_AS("_mktime32", join_time<int32_t>), VP_ROW_AS("_mkgmtime32", join_time<int32_t>), VP_ROW_AS("mktime", join_time<int64_t>), VP_ROW_AS("_mkgmtime", join_time<int64_t>),
    VP_ROW_AS("strftime", crt_strftime), VP_ROW_AS("wcsftime", wide_strftime), VP_ROW_AS("_Strftime", crt_strftime), VP_ROW_AS("_Wcsftime", wide_strftime),
    VP_ROW_AS("asctime", date_here<char>), VP_ROW_AS("_wasctime", date_here<wchar_t>), VP_ROW_AS("asctime_s", date_to<char>), VP_ROW_AS("_wasctime_s", date_to<wchar_t>),
    VP_ROW_AS("_ctime64", (time_text_here<char, int64_t>)), VP_ROW_AS("_ctime32", (time_text_here<char, int32_t>)), VP_ROW_AS("ctime", (time_text_here<char, int64_t>)), VP_ROW_AS("_wctime64", (time_text_here<wchar_t, int64_t>)), VP_ROW_AS("_wctime", (time_text_here<wchar_t, int64_t>)), VP_ROW_AS("_wctime32", (time_text_here<wchar_t, int32_t>)),
    VP_ROW_AS("_ctime64_s", (time_text_to<char, int64_t>)), VP_ROW_AS("_ctime32_s", (time_text_to<char, int32_t>)), VP_ROW_AS("_wctime64_s", (time_text_to<wchar_t, int64_t>)), VP_ROW_AS("_wctime32_s", (time_text_to<wchar_t, int32_t>)),
    VP_ROW_AS("_strdate_s", day_to<char>), VP_ROW_AS("_wstrdate_s", day_to<wchar_t>), VP_ROW_AS("_strtime_s", hour_to<char>), VP_ROW_AS("_wstrtime_s", hour_to<wchar_t>),
    VP_ROW_AS("_strdate", day_into<char>), VP_ROW_AS("_wstrdate", day_into<wchar_t>), VP_ROW_AS("_strtime", hour_into<char>), VP_ROW_AS("_wstrtime", hour_into<wchar_t>),
    VP_ROW_AS("_ftime64", moment_now<int64_t>), VP_ROW_AS("_ftime64_s", moment_now<int64_t>), VP_ROW_AS("_ftime", moment_now<int64_t>), VP_ROW_AS("_ftime32", moment_now<int32_t>), VP_ROW_AS("_ftime32_s", moment_now<int32_t>), VP_ROW_AS("_timespec64_get", spec_now<int64_t>), VP_ROW_AS("_timespec32_get", spec_now<int32_t>),
    VP_ROW_AS("_getsystime", system_now), VP_ROW_AS("_setsystime", set_system_time), VP_ROW_AS("_get_tzname", zone_name), VP_ROW_AS("__tzname", always<&g_zones>), VP_ROW_AS("__dstbias", always<&g_no_offset>),
    VP_ROW_AS("_Getdays", (name_list<char, false>)), VP_ROW_AS("_Getmonths", (name_list<char, true>)), VP_ROW_AS("_W_Getdays", (name_list<wchar_t, false>)), VP_ROW_AS("_W_Getmonths", (name_list<wchar_t, true>)), VP_ROW_AS("_Gettnames", time_names), VP_ROW_AS("_W_Gettnames", time_names),
    VP_ROW_AS("_get_timezone", no_offset), VP_ROW_AS("_get_daylight", no_offset), VP_ROW_AS("_get_dstbias", no_offset), VP_ROW_AS("__timezone", always<&g_no_offset>), VP_ROW_AS("__daylight", always<&g_no_offset>), VP_ROW_AS("_tzset", zero),
    VP_ROW_AS("localeconv", conventions), VP_ROW_AS("setlocale", c_setlocale), VP_ROW_AS("_wsetlocale", c_wsetlocale), VP_ROW_AS("_configthreadlocale", own_locale),
    VP_ROW_AS("_create_locale", make_locale<char>), VP_ROW_AS("_wcreate_locale", make_locale<wchar_t>), VP_ROW_AS("_get_current_locale", always<g_locale>), VP_ROW_AS("_free_locale", zero),
    VP_ROW_AS("___mb_cur_max_func", letter_bytes), VP_ROW_AS("___mb_cur_max_l_func", letter_bytes), VP_ROW_AS("___lc_codepage_func", always<CP_UTF8>), VP_ROW_AS("___lc_collate_cp_func", always<CP_UTF8>), VP_ROW_AS("_getmbcp", get_page), VP_ROW_AS("_setmbcp", set_page), VP_ROW_AS("___lc_locale_name_func", always<g_wide_name_list>), VP_ROW_AS("__initialize_lconv_for_unsigned_char", zero),
    VP_ROW_AS("__p__pgmptr", program_path), VP_ROW_AS("__p__wpgmptr", wide_program_path), VP_ROW_AS("_get_pgmptr", get_program_path), VP_ROW_AS("_get_wpgmptr", get_wide_program_path),
    VP_ROW_AS("_set_printf_count_output", set_counts), VP_ROW_AS("_get_printf_count_output", get_counts), VP_ROW_AS("_beep", beep), VP_ROW_AS("_seterrormode", set_error_mode), VP_ROW_AS("_loaddll", load_dll), VP_ROW_AS("_unloaddll", unload_dll),
    VP_ROW_AS("_getdllprocaddr", dll_function), VP_ROW_AS("_crt_debugger_hook", zero), VP_ROW_AS("_SetWinRTOutOfMemoryExceptionCallback", zero), VP_ROW_AS("IsPackagedApp", zero),
    // msvcrt.dll has these as variables
    {"__argc", &g_arg_count}, {"__argv", &g_args_at}, {"__wargv", &g_wide_args_at}, {"_acmdln", &g_line_at}, {"_wcmdln", &g_wide_line_at},
    {"_commode", &g_commode}, {"__mb_cur_max", &g_most_bytes}, {"_timezone", &g_no_offset}, {"_daylight", &g_no_offset}, {"_dstbias", &g_no_offset}, {"_tzname", g_zones}, {"_pgmptr", &g_path_at}, {"_wpgmptr", &g_wide_path_at}, {"_sys_nerr", &g_error_count}, {"_sys_errlist", kErrors},
};
const Table kTable = table_of(kRows);

}

bool crt_counts;
int crt_fail(int e) {
    crt_now().error = e;
    if (e == kInvalid) complain(nullptr, nullptr, nullptr, 0, 0);
    return e;
}
void crt_thread_ends(const Thread* t) { all_threads()[(t->id - 0x1000) / 4 % kThreads] = {}; }
// Second names. A locale changes nothing here, so _atoi_l is atoi; nobody else touches a stream meanwhile, so _fgetc_nolock is fgetc; a long double is a double;
// and the functions for texts of several bytes (_mbs..) take UTF-8 byte by byte, as Microsoft's do.
void* crt_twin(const char* name) {
    char s[120], other[130];
    const size_t n = strlen(name);
    if (n < 4 || n >= sizeof s) return nullptr;
    strcpy(s, name);
    const char* const last = strrchr(s, '_');
    if (*s == '_' && last && (!strcmp(last, "_l") || !strcmp(last, "_nolock")) && !strstr(s, "printf") && !strstr(s, "scanf")) {
        s[last - s] = 0;
        void* const f = find_windows(s);
        return f ? f : find_windows(s + 1);
    }
    static constexpr struct { const char *name, *of; } kCpp[] = {{"terminate@@", "terminate"}, {"unexpected@@", "unexpected"}, {"set_terminate@@", "set_terminate"}, {"set_unexpected@@", "set_unexpected"}, {"_set_se_translator@@", "_set_se_translator"},
        {"_set_new_handler@@", "_set_new_handler"}, {"_query_new_handler@@", "_query_new_handler"}, {"_set_new_mode@@", "_set_new_mode"}, {"_query_new_mode@@", "_query_new_mode"}}; // msvcrt.dll has these under their C++ names
    if (*s == '?')
        for (const auto& c : kCpp) if (!strncmp(s + 1, c.name, strlen(c.name))) return find_windows(c.of);
    if (!strncmp(s, "_mbs", 4)) {
        const char* const rest = s + (strncmp(s + 4, "nb", 2) ? 4 : 5); // _mbsnbcpy counts bytes, _mbsncpy letters: here that is the same
        snprintf(other, sizeof other, "_str%s%s", s[4] == 'n' && s[5] == 'b' ? "n" : "", rest + (rest != s + 4));
        void* const f = find_row(*crt_text_table(), other + 1);
        return f ? f : find_row(*crt_text_table(), other);
    }
    if (!strncmp(s, "_ismbb", 6) || !strncmp(s, "_ismbc", 6)) return snprintf(other, sizeof other, "is%s", s + 6), find_row(*crt_text_table(), other);
    if (s[n - 1] != 'l') return nullptr;
    s[n - 1] = 0;
    void* const f = find_row(*crt_math_table(), s);
    return f ? f : find_row(*crt_complex_table(), s);
}
CrtThread& crt_now() {
    return all_threads()[(thread_now()->id - 0x1000) / 4 % kThreads];
}
int crt_fail_windows() {
    const uint32_t e = thread_now()->last_error;
    crt_now().dos_error = e;
    const auto crt_fail = [](int v) { crt_now().error = v; }; // of these the handler for wrong arguments hears nothing
    switch (e) {
    case kErrFileNotFound: case kErrPathNotFound: case kErrNoMoreFiles: crt_fail(kNoEntry); break;
    case kErrAccess: crt_fail(kNoAccess); break;
    case kErrBadHandle: crt_fail(kBadNumber); break;
    case kErrNoMemory: crt_fail(kNoMemory); break;
    case kErrExists: case kErrAlreadyExists: crt_fail(kThere); break;
    case 145: crt_fail(kNotEmpty); break;
    default: crt_fail(kInvalid);
    }
    return -1;
}
void* crt_alloc(uint64_t n) { return take(n, 16); }
void* crt_again(void* old, uint64_t n) { return take_again(old, n, 16); }
void crt_free(void* p) { if (p) free(head(p).raw); }
int64_t crt_time_us() {
    int64_t tv[2] = {};
    gettimeofday(tv, nullptr);
    return tv[0] * 1000000 + static_cast<int64_t>(tv[1] & 0xffffffff);
}
size_t crt_strftime(char* out, size_t room, const char* f, const Tm* t) {
    if (!out || !room || !f || !t) return crt_fail(kInvalid), 0;
    Text text{out, room - 1, 0, true};
    put_moment(text, f, *t);
    out[text.good ? text.n : 0] = '\0';
    return text.good ? text.n : (crt_fail(kOutOfRange), 0);
}

const Table* crt_table() { return &kTable; }

}
}
