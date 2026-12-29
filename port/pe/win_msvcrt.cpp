// What only the old msvcrt.dll has: printf and its kin as functions of their own (exponents of three digits, %s is wide in wide formats, -1 when a text does not fit),
// new and delete, and which Windows this is. Its variables stand beside their functions in win_crt.cpp, win_crt_text.cpp and win_stream.cpp, its classes in port/cxx/old.cpp.
#include "pc_facts.h"
#include "win_crt.h"

namespace vp {
namespace pe {
namespace {

constexpr size_t kNoLimit = ~size_t{0} / 4;
using Args = const uint64_t*;
uint64_t g_two_digits; // _set_output_format: exponents of two digits when they do
uint64_t how() { return kWideMeansWide | (g_two_digits ? 0 : kThreeDigits); }

// Every function of the family in one form: its arguments, and then a list.
template <class C> int v_print(C* out, const C* f, Args args) { return print_to(how(), out, kNoLimit, f, args); }
template <class C> int v_print_n(C* out, uint64_t cap, const C* f, Args args) { return print_to(how(), out, cap, f, args); }
template <class C> int v_print_s(C* out, uint64_t cap, const C* f, Args args) { return print_checked(how(), out, cap, cap, f, args); }
template <class C> int v_print_c(C* out, uint64_t cap, const C* f, Args args) { return print_checked(how(), out, cap, kCutToFit, f, args); } // what does not fit is cut, and the answer is -1
template <class C> int v_print_n_s(C* out, uint64_t cap, uint64_t most, const C* f, Args args) { return print_checked(how(), out, cap, most, f, args); }
template <class C> int v_length(const C* f, Args args) { return print_to(how(), static_cast<C*>(nullptr), 0, f, args); }
template <class C> int v_say(const C* f, Args args) { return print_stream(how(), standard_stream(1), f, args); }
template <class C> int v_f_print(Stream* s, const C* f, Args args) { return print_stream(how(), s, f, args); }
template <class C> int v_con(const C* f, Args args) { static const auto put = windows<int, uint64_t, const C*, void*, Args>(sizeof(C) == 1 ? "__conio_common_vcprintf" : "__conio_common_vcwprintf"); return put(how(), f, nullptr, args); }
template <class C, uint64_t kWay> int v_s_scan(const C* s, const C* f, Args args) { return scan(kWay, s, kNoLimit, f, args, nullptr); }
template <class C, uint64_t kWay> int v_n_scan(const C* s, uint64_t n, const C* f, Args args) { return scan(kWay, s, n, f, args, nullptr); }
template <class C, uint64_t kWay> int v_f_scan(Stream* s, const C* f, Args args) { return scan_stream(kWay, s, f, args); }
template <class C, uint64_t kWay> int v_ask(const C* f, Args args) { return scan_stream(kWay, standard_stream(0), f, args); }
template <class C> int v_con_scan(const C*, Args) { return windows<int>("_getch")(); }

// The other forms from that one: with "..", with a locale before it, with a locale before the list.
template <auto F> struct Forms;
#define WITH_ARGS(last, ...)                                       \
    __builtin_ms_va_list list;                                     \
    __builtin_ms_va_start(list, last);                             \
    const int answer_ = F(__VA_ARGS__, reinterpret_cast<Args>(list)); \
    __builtin_ms_va_end(list);                                     \
    return answer_
template <class A, int (*F)(A, Args)> struct Forms<F> {
    static VP_MS int dots(A a, ...) { WITH_ARGS(a, a); }
    static VP_MS int locale(A a, void* l, ...) { WITH_ARGS(l, a); }
    static VP_MS int list(A a, Args args) { return F(a, args); }
    static VP_MS int locale_list(A a, void*, Args args) { return F(a, args); }
};
template <class A, class B, int (*F)(A, B, Args)> struct Forms<F> {
    static VP_MS int dots(A a, B b, ...) { WITH_ARGS(b, a, b); }
    static VP_MS int locale(A a, B b, void* l, ...) { WITH_ARGS(l, a, b); }
    static VP_MS int list(A a, B b, Args args) { return F(a, b, args); }
    static VP_MS int locale_list(A a, B b, void*, Args args) { return F(a, b, args); }
};
template <class A, class B, class C, int (*F)(A, B, C, Args)> struct Forms<F> {
    static VP_MS int dots(A a, B b, C c, ...) { WITH_ARGS(c, a, b, c); }
    static VP_MS int locale(A a, B b, C c, void* l, ...) { WITH_ARGS(l, a, b, c); }
    static VP_MS int list(A a, B b, C c, Args args) { return F(a, b, c, args); }
    static VP_MS int locale_list(A a, B b, C c, void*, Args args) { return F(a, b, c, args); }
};
template <class A, class B, class C, class D, int (*F)(A, B, C, D, Args)> struct Forms<F> {
    static VP_MS int dots(A a, B b, C c, D d, ...) { WITH_ARGS(d, a, b, c, d); }
    static VP_MS int locale(A a, B b, C c, D d, void* l, ...) { WITH_ARGS(l, a, b, c, d); }
    static VP_MS int list(A a, B b, C c, D d, Args args) { return F(a, b, c, d, args); }
    static VP_MS int locale_list(A a, B b, C c, D d, void*, Args args) { return F(a, b, c, d, args); }
};

int zero() { return 0; }
int one() { return 1; }
void runtime_error(int number) {
    logf("the mod stops itself (runtime error R60%02d): the game will close", number);
    __builtin_trap();
}

// Which Windows this is, and settings of a heap that is not there
int g_version = kWinMajor << 8 | kWinMinor, g_major = kWinMajor, g_minor = kWinMinor, g_build = kWinBuild, g_platform = kWinPlatform, g_none[4];
template <int* kFrom> int tell(int* out) { return out ? *out = *kFrom, 0 : crt_fail(kInvalid); }
uint32_t set_output_format(uint32_t v) { const uint32_t was = static_cast<uint32_t>(g_two_digits); return g_two_digits = v & 1, was; }
uint32_t get_output_format() { return static_cast<uint32_t>(g_two_digits); }
template <class C> int tell_environment(C*** out) { return out ? *out = *windows<C***>(sizeof(C) == 1 ? "__p__environ" : "__p__wenviron")(), 0 : crt_fail(kInvalid); }
double g_huge = __builtin_inf();

using N = char;
using W = wchar_t;
constexpr uint64_t kScan = kScanWideMeansWide, kScanSafe = kScanWideMeansWide | kSizesGiven;
#define MS_ROW(name, ...) {name, reinterpret_cast<void*>(&__VA_ARGS__)}
#define PAIR_V(n, w, f) VP_ROW_AS(n, f<N>), VP_ROW_AS(w, f<W>)
// name, _name_l, vname and _vname_l; FOUR_ and TWO_ where the plain names begin with _
#define FOUR(v, n, ...) MS_ROW(n, Forms<__VA_ARGS__>::dots), MS_ROW("_" n "_l", Forms<__VA_ARGS__>::locale), MS_ROW(v n, Forms<__VA_ARGS__>::list), MS_ROW("_" v n "_l", Forms<__VA_ARGS__>::locale_list)
#define FOUR_(v, n, ...) MS_ROW("_" n, Forms<__VA_ARGS__>::dots), MS_ROW("_" n "_l", Forms<__VA_ARGS__>::locale), MS_ROW("_" v n, Forms<__VA_ARGS__>::list), MS_ROW("_" v n "_l", Forms<__VA_ARGS__>::locale_list)
#define TWO(n, ...) MS_ROW(n, Forms<__VA_ARGS__>::dots), MS_ROW("_" n "_l", Forms<__VA_ARGS__>::locale)
#define TWO_(n, ...) MS_ROW("_" n, Forms<__VA_ARGS__>::dots), MS_ROW("_" n "_l", Forms<__VA_ARGS__>::locale)
const Row kRows[] = {
    FOUR("v", "sprintf", v_print<N>), FOUR("v", "swprintf", v_print<W>), MS_ROW("_swprintf", Forms<v_print<W>>::dots), MS_ROW("_vswprintf", Forms<v_print<W>>::list), FOUR_("v", "snprintf", v_print_n<N>), FOUR_("v", "snwprintf", v_print_n<W>), MS_ROW("vsnprintf", Forms<v_print_n<N>>::list),
    FOUR("v", "sprintf_s", v_print_s<N>), FOUR("v", "swprintf_s", v_print_s<W>), FOUR_("v", "sprintf_p", v_print_s<N>), FOUR_("v", "swprintf_p", v_print_s<W>), FOUR_("v", "snprintf_c", v_print_c<N>), FOUR_("v", "swprintf_c", v_print_c<W>),
    FOUR_("v", "snprintf_s", v_print_n_s<N>), FOUR_("v", "snwprintf_s", v_print_n_s<W>), FOUR_("v", "scprintf", v_length<N>), FOUR_("v", "scwprintf", v_length<W>), FOUR_("v", "scprintf_p", v_length<N>), FOUR_("v", "scwprintf_p", v_length<W>),
    FOUR("v", "printf", v_say<N>), FOUR("v", "wprintf", v_say<W>), FOUR("v", "printf_s", v_say<N>), FOUR("v", "wprintf_s", v_say<W>), FOUR_("v", "printf_p", v_say<N>), FOUR_("v", "wprintf_p", v_say<W>),
    FOUR("v", "fprintf", v_f_print<N>), FOUR("v", "fwprintf", v_f_print<W>), FOUR("v", "fprintf_s", v_f_print<N>), FOUR("v", "fwprintf_s", v_f_print<W>), FOUR_("v", "fprintf_p", v_f_print<N>), FOUR_("v", "fwprintf_p", v_f_print<W>),
    FOUR_("v", "cprintf", v_con<N>), FOUR_("v", "cwprintf", v_con<W>), FOUR_("v", "cprintf_s", v_con<N>), FOUR_("v", "cwprintf_s", v_con<W>), FOUR_("v", "cprintf_p", v_con<N>), FOUR_("v", "cwprintf_p", v_con<W>),
    TWO("sscanf", v_s_scan<N, kScan>), TWO("swscanf", v_s_scan<W, kScan>), TWO("sscanf_s", v_s_scan<N, kScanSafe>), TWO("swscanf_s", v_s_scan<W, kScanSafe>), TWO_("snscanf", v_n_scan<N, kScan>), TWO_("snwscanf", v_n_scan<W, kScan>),
    TWO_("snscanf_s", v_n_scan<N, kScanSafe>), TWO_("snwscanf_s", v_n_scan<W, kScanSafe>), TWO("fscanf", v_f_scan<N, kScan>), TWO("fwscanf", v_f_scan<W, kScan>), TWO("fscanf_s", v_f_scan<N, kScanSafe>), TWO("fwscanf_s", v_f_scan<W, kScanSafe>),
    TWO("scanf", v_ask<N, kScan>), TWO("wscanf", v_ask<W, kScan>), TWO("scanf_s", v_ask<N, kScanSafe>), TWO("wscanf_s", v_ask<W, kScanSafe>), TWO_("cscanf", v_con_scan<N>), TWO_("cwscanf", v_con_scan<W>), TWO_("cscanf_s", v_con_scan<N>), TWO_("cwscanf_s", v_con_scan<W>),
    VP_ROW_AS("??2@YAPEAX_K@Z", crt_alloc), VP_ROW_AS("??_U@YAPEAX_K@Z", crt_alloc), VP_ROW_AS("??2@YAPEAX_KHPEBDH@Z", crt_alloc), VP_ROW_AS("??_U@YAPEAX_KHPEBDH@Z", crt_alloc), VP_ROW_AS("??3@YAXPEAX@Z", crt_free), VP_ROW_AS("??_V@YAXPEAX@Z", crt_free),
    VP_ROW_AS("__set_app_type", zero), VP_ROW_AS("__get_app_type", always<2>), VP_ROW_AS("_XcptFilter", zero), VP_ROW_AS("__CppXcptFilter", zero), VP_ROW_AS("__lconv_init", zero), VP_ROW_AS("_lock", zero), VP_ROW_AS("_unlock", zero), VP_ROW_AS("_abnormal_termination", zero),
    VP_ROW_AS("_amsg_exit", runtime_error), VP_ROW_AS("_set_output_format", set_output_format), VP_ROW_AS("_get_output_format", get_output_format), PAIR_V("_get_environ", "_get_wenviron", tell_environment),
    VP_ROW_AS("_get_osplatform", tell<&g_platform>), VP_ROW_AS("_get_osver", tell<&g_build>), VP_ROW_AS("_get_winmajor", tell<&g_major>), VP_ROW_AS("_get_winminor", tell<&g_minor>), {"_winver", &g_version}, {"_winmajor", &g_major}, {"_winminor", &g_minor}, {"_osver", &g_build}, {"_osplatform", &g_platform},
    VP_ROW_AS("_get_sbh_threshold", zero), VP_ROW_AS("_set_sbh_threshold", one), VP_ROW_AS("_heapadd", always<-1>), VP_ROW_AS("_heapset", always<-2>), VP_ROW_AS("_heapused", zero), VP_ROW_AS("_set_SSE2_enable", one),
    VP_ROW_AS("___setlc_active_func", zero), VP_ROW_AS("___unguarded_readlc_active_add_func", zero), VP_ROW_AS("___lc_handle_func", always<g_none>), {"__lc_codepage", g_none}, {"__lc_collate_cp", g_none}, {"__lc_handle", g_none}, {"__setlc_active", g_none}, {"__unguarded_readlc_active", g_none}, {"_HUGE", &g_huge},
};
const Table kTable = table_of(kRows);

}

const Table* msvcrt_table() { return &kTable; }

}
}
