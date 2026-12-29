// Mathematics of the C runtime. A long double is a double here, as with Microsoft's compiler. The float forms round what the double forms give.
#include <math.h>

#include <type_traits>

#include "win_crt.h"

namespace vp {
namespace pe {
namespace {

template <class T> using Small = std::conditional_t<std::is_same_v<T, double>, float, T>;
template <auto F> struct Float;
template <class... A, double (*F)(A...)> struct Float<F> {
    static float call(Small<A>... a) { return static_cast<float>(F(a...)); }
};

uint64_t bits(double v) { uint64_t b; memcpy(&b, &v, sizeof b); return b; }
double real(uint64_t b) { double v; memcpy(&v, &b, sizeof v); return v; }
bool is_nan(double v) { return v != v; }
bool is_infinite(double v) { return __builtin_fabs(v) == __builtin_inf(); }

#define SAME1(n) double n##_d(double v) { return ::n(v); }
#define SAME2(n) double n##_d(double a, double b) { return ::n(a, b); }
SAME1(sin) SAME1(cos) SAME1(tan) SAME1(asin) SAME1(acos) SAME1(atan) SAME1(sinh) SAME1(cosh) SAME1(tanh) SAME1(asinh) SAME1(acosh) SAME1(atanh)
SAME1(exp) SAME1(exp2) SAME1(expm1) SAME1(log) SAME1(log2) SAME1(log10) SAME1(log1p) SAME1(cbrt) SAME2(atan2) SAME2(pow) SAME2(fmod) SAME2(hypot)
double sqrt_d(double v) { return __builtin_sqrt(v); }
double fabs_d(double v) { return __builtin_fabs(v); }
double floor_d(double v) { return __builtin_floor(v); }
double ceil_d(double v) { return __builtin_ceil(v); }
double trunc_d(double v) { return __builtin_trunc(v); }
double rint_d(double v) { return __builtin_rint(v); }
double round_d(double v) {
    const double t = trunc_d(v), rest = v - t;
    return rest >= 0.5 ? t + 1 : rest <= -0.5 ? t - 1 : t;
}
double copysign_d(double a, double b) { return __builtin_copysign(a, b); }
double fmin_d(double a, double b) { return is_nan(a) || b < a ? b : a; }
double fmax_d(double a, double b) { return is_nan(a) || b > a ? b : a; }
double fdim_d(double a, double b) { return is_nan(a) || is_nan(b) ? a + b : a > b ? a - b : 0; }
double nextafter_d(double a, double b) {
    if (is_nan(a) || is_nan(b)) return a + b;
    if (a == b) return b;
    if (a == 0) return copysign_d(real(1), b);
    return real(bits(a) + ((a < b) == (a > 0) ? 1 : ~0ull));
}
float nextafter_f(float a, float b) {
    if (is_nan(double(a)) || is_nan(double(b))) return a + b;
    if (a == b) return b;
    if (a == 0) return __builtin_copysignf(1.4012985e-45f, b);
    uint32_t v;
    memcpy(&v, &a, sizeof v), v += (a < b) == (a > 0) ? 1 : ~0u, memcpy(&a, &v, sizeof v);
    return a;
}
float nexttoward_f(float a, double b) { return nextafter_f(a, double(a) < b ? __builtin_inff() : double(a) > b ? -__builtin_inff() : a); }
double remquo_d(double a, double b, int* q) { // every step is exact; q keeps the last bits of the quotient
    const double by = fabs_d(b);
    double r = ::fmod(fabs_d(a), 8 * by);
    int n = 0;
    for (int part = 4; part; part /= 2)
        if (r >= part * by) r -= part * by, n += part;
    if (2 * r > by || (2 * r == by && n & 1)) r -= by, n++;
    return *q = (a < 0) != (b < 0) ? -n : n, bits(a) >> 63 ? -r : r;
}
double remainder_d(double a, double b) { int q; return remquo_d(a, b, &q); }
__attribute__((target("fma"))) double fma_d(double a, double b, double c) { return __builtin_fma(a, b, c); }
double frexp_d(double v, int* e) { return ::frexp(v, e); }
double ldexp_d(double v, int e) { return ::ldexp(v, e); }
double modf_d(double v, double* whole) { return ::modf(v, whole); }
float modf_f(float v, float* whole) {
    double w;
    const double rest = ::modf(double(v), &w);
    return *whole = static_cast<float>(w), static_cast<float>(rest);
}
int ilogb_d(double v) {
    int e;
    if (v == 0) return INT32_MIN;
    if (is_nan(v) || is_infinite(v)) return INT32_MAX;
    return ::frexp(v, &e), e - 1;
}
int ilogb_f(float v) { return ilogb_d(double(v)); }
double logb_d(double v) { return v == 0 ? -__builtin_inf() : is_infinite(v) ? __builtin_inf() : is_nan(v) ? v : ilogb_d(v); }

// erf: its series near 0, a continued fraction of erfc further out
double erfc_far(double v) {
    double f = 0;
    for (int i = 60; i > 0; i--) f = i / 2.0 / (v + f);
    return ::exp(-v * v) / 1.7724538509055160273 / (v + f);
}
double erf_d(double v) {
    const double a = fabs_d(v);
    if (is_nan(v)) return v;
    if (a > 2) return copysign_d(a > 6 ? 1 : 1 - erfc_far(a), v);
    double term = v, sum = v;
    for (int i = 1; i < 60; i++) term *= -v * v / i, sum += term / (2 * i + 1);
    return sum * 1.1283791670955125739;
}
double erfc_d(double v) { return v > 2 ? v > 27.3 ? 0 : erfc_far(v) : 1 - erf_d(v); }
// Lanczos' approximation (g = 7, 9 terms)
double gamma_part(double v) {
    static const double kTerms[] = {676.5203681218851, -1259.1392167224028, 771.32342877765313, -176.61502916214059, 12.507343278686905, -0.13857109526572012, 9.9843695780195716e-6, 1.5056327351493116e-7};
    double sum = 0.99999999999980993;
    for (int i = 0; i < 8; i++) sum += kTerms[i] / (v + i);
    return sum;
}
constexpr double kPi = 3.14159265358979323846, kHalfLog2Pi = 0.91893853320467274178;
double lgamma_d(double v) {
    if (is_nan(v) || is_infinite(v)) return v * v;
    if (v <= 0 && floor_d(v) == v) return __builtin_inf();
    if (v < 0.5) return ::log(kPi / fabs_d(::sin(kPi * v))) - lgamma_d(1 - v);
    const double t = v + 6.5;
    return kHalfLog2Pi + (v - 0.5) * ::log(t) - t + ::log(gamma_part(v));
}
double tgamma_d(double v) {
    if (v <= 0 && floor_d(v) == v) return v == 0 ? copysign_d(__builtin_inf(), v) : __builtin_nan("");
    if (v < 0.5) return kPi / (::sin(kPi * v) * tgamma_d(1 - v));
    if (v > 171.7) return __builtin_inf();
    double whole = 1;
    if (v == floor_d(v) && v < 24) { // small factorials are exact
        for (double i = 2; i < v; i++) whole *= i;
        return whole;
    }
    const double t = v + 6.5, half = ::pow(t, (v - 0.5) / 2);
    return 2.5066282746310005024 * half * ::exp(-t) * half * gamma_part(v);
}

template <class R, class T> R nearest(T v) { return static_cast<R>(round_d(double(v))); }
template <class R, class T> R nearest_even(T v) { return static_cast<R>(rint_d(double(v))); }

enum { kSubnormal = -2, kNormal = -1, kZeroClass = 0, kInfiniteClass = 1, kNanClass = 2 };
template <class T> int16_t class_of(T v) {
    return is_nan(double(v)) ? kNanClass : is_infinite(double(v)) ? kInfiniteClass : v == 0 ? kZeroClass : fabs_d(double(v)) >= (sizeof(T) == 4 ? 1.17549435082228750797e-38 : 2.2250738585072014e-308) ? kNormal : kSubnormal;
}
template <class T> int16_t class_at(const T* v) { return class_of(*v); }
template <class T> int is_negative(T v) { return bits(double(v)) >> 63 ? 0x8000 : 0; }
template <class T> int compare(T a, T b) { return (a < b ? 1 : 0) | (a == b ? 2 : 0) | (a > b ? 4 : 0); }
template <class T> int is_finite(T v) { return class_of(v) <= kZeroClass; }
template <class T> int is_not_number(T v) { return is_nan(double(v)); }
int old_class_of(double v) {
    const bool minus = is_negative(v);
    switch (class_of(v)) {
    case kNanClass: return 2;
    case kInfiniteClass: return minus ? 4 : 0x200;
    case kNormal: return minus ? 8 : 0x100;
    case kSubnormal: return minus ? 0x10 : 0x80;
    default: return minus ? 0x20 : 0x40;
    }
}
int old_class_of_small(float v) { return class_of(v) == kSubnormal ? is_negative(v) ? 0x10 : 0x80 : old_class_of(double(v)); }
double opposite(double v) { return -v; }
double nan_d(const char*) { return __builtin_nan(""); }
float nan_f(const char*) { return __builtin_nanf(""); }
template <class T> struct Pair { T quotient, rest; };
template <class T> Pair<T> divide(T a, T b) { return {static_cast<T>(a / b), static_cast<T>(a % b)}; }
template <class T> T positive(T v) { return v < 0 ? static_cast<T>(0 - v) : v; }
template <class T> T swapped(T v) { return sizeof(T) == 2 ? __builtin_bswap16(static_cast<uint16_t>(v)) : sizeof(T) == 4 ? __builtin_bswap32(static_cast<uint32_t>(v)) : static_cast<T>(__builtin_bswap64(v)); }
template <class T> T rotated(T v, int by) { constexpr int kBits = sizeof(T) * 8; by &= kBits - 1; return by ? static_cast<T>(v << by | v >> (kBits - by)) : v; }
template <class T> T rotated_back(T v, int by) { return rotated(v, -by); }

// How the processor rounds, what it does with tiny numbers and which errors it reports. Each thread of a mod has its own setting (thread.cpp); the game keeps its.
// The runtime's bits are not the processor's.
constexpr uint32_t kReports = 0x8001f, kRounding = 0x300, kTiny = 0x3000000, kDenormal = 0x80000;
constexpr struct { uint32_t ours, at; } kErrors[] = {{1, 5}, {2, 4}, {4, 3}, {8, 2}, {0x10, 0}, {kDenormal, 1}}; // inexact, underflow, overflow, division by zero, invalid, denormal: their place in the register
uint32_t errors_at(uint32_t csr, uint32_t shift) { uint32_t v = 0; for (const auto& e : kErrors) if (csr >> (e.at + shift) & 1) v |= e.ours; return v; }
uint32_t to_register(uint32_t v, uint32_t shift) { uint32_t csr = 0; for (const auto& e : kErrors) if (v & e.ours) csr |= 1u << (e.at + shift); return csr; }
uint32_t setting_of(uint32_t csr) {
    const uint32_t zeroes = csr >> 15 & 1, reads = csr >> 6 & 1; // what comes out tiny is 0; what goes in tiny counts as 0
    return errors_at(csr, 7) | (csr >> 13 & 3) << 8 | (zeroes && reads ? 0x1000000 : reads ? 0x2000000 : zeroes ? 0x3000000 : 0);
}
uint32_t change_setting(uint32_t to, uint32_t mask) {
    const uint32_t csr = __builtin_ia32_stmxcsr(), v = (setting_of(csr) & ~mask) | (to & mask & (kReports | kRounding | kTiny)), tiny = v & kTiny;
    if (mask) __builtin_ia32_ldmxcsr((csr & 0x3f) | to_register(v, 7) | (v & kRounding) << 5 | (tiny == 0x1000000 || tiny == 0x3000000) << 15 | (tiny == 0x1000000 || tiny == 0x2000000) << 6);
    return v;
}
uint32_t control(uint32_t to, uint32_t mask) { return change_setting(to, mask & ~kDenormal); } // _controlfp leaves this one alone, _control87 does not
int control_checked(uint32_t* now, uint32_t to, uint32_t mask) {
    if (mask & to & ~(kReports | kRounding | kTiny | 0x70000)) return now ? *now = control(0, 0) : 0, crt_fail(kInvalid);
    const uint32_t v = control(to, mask);
    return now ? *now = v, 0 : 0;
}
void set_control(uint32_t to, uint32_t mask) { control(to, mask); }
uint32_t status() { return errors_at(__builtin_ia32_stmxcsr(), 0); }
uint32_t clear_status() { const uint32_t was = status(); return __builtin_ia32_ldmxcsr(__builtin_ia32_stmxcsr() & ~0x3fu), was; }
void usual_setting() { __builtin_ia32_ldmxcsr(0x1f80); }
struct FloatState { uint32_t control, status; }; // fenv_t
constexpr uint32_t kFive = 0x1f;
int get_rounding() { return static_cast<int>(change_setting(0, 0) & kRounding); }
int set_rounding(int how) { return how & ~static_cast<int>(kRounding) ? 1 : (change_setting(static_cast<uint32_t>(how), kRounding), 0); }
int clear_errors(int which) { return __builtin_ia32_ldmxcsr(__builtin_ia32_stmxcsr() & ~to_register(static_cast<uint32_t>(which) & kFive, 0)), 0; }
int test_errors(int which) { return static_cast<int>(status() & static_cast<uint32_t>(which) & kFive); }
int get_state(FloatState* out) { return *out = {change_setting(0, 0), status()}, 0; }
int set_state(const FloatState* s) {
    const FloatState v = reinterpret_cast<uint64_t>(s) > 1 ? *s : FloatState{kReports, 0}; // FE_DFL_ENV
    change_setting(v.control, ~0u), __builtin_ia32_ldmxcsr((__builtin_ia32_stmxcsr() & ~0x3fu) | to_register(v.status, 0));
    return 0;
}
int hold_errors(FloatState* out) { return get_state(out), clear_errors(kFive), change_setting(kReports, kReports), 0; }
int update_state(const FloatState* s) { const uint32_t raised = status() & kFive; return set_state(s), __builtin_ia32_ldmxcsr(__builtin_ia32_stmxcsr() | to_register(raised, 0)), 0; }
int get_errors(uint32_t* out, int which) { return *out = static_cast<uint32_t>(test_errors(which)), 0; }
int set_errors(const uint32_t* v, int which) { return clear_errors(which), __builtin_ia32_ldmxcsr(__builtin_ia32_stmxcsr() | to_register(*v & static_cast<uint32_t>(which) & kFive, 0)), 0; }
int raise_errors(int which) { return __builtin_ia32_ldmxcsr(__builtin_ia32_stmxcsr() | to_register(static_cast<uint32_t>(which) & kFive, 0)), 0; }
int how_floats_round() { static const int kAnswers[] = {1, 3, 2, 0}; return kAnswers[get_rounding() >> 8]; } // FLT_ROUNDS
float logb_f(float v) { return static_cast<float>(logb_d(double(v))); }
int no_answer() { return 0; }
int g_fma = 1;
int set_fma(int on) { const int was = g_fma; return g_fma = on != 0, was; } // kept: the functions here do not depend on it
int get_fma() { return g_fma; }

#define ROWS(n, f) VP_ROW_AS(n, f), VP_ROW_AS(n "f", Float<f>::call)
#define ROWS_T(n, nf, f) VP_ROW_AS(n, f<double>), VP_ROW_AS(nf, f<float>)
const Row kRows[] = {
#define GAME(n) VP_ROW_AS(#n, n##_d), VP_ROW_AS(#n "f", ::n##f)
    GAME(sin), GAME(cos), GAME(tan), GAME(asin), GAME(acos), GAME(atan), GAME(atan2), GAME(pow), GAME(exp), GAME(log), GAME(fmod),
    ROWS("sinh", sinh_d), ROWS("cosh", cosh_d), ROWS("tanh", tanh_d), ROWS("asinh", asinh_d), ROWS("acosh", acosh_d), ROWS("atanh", atanh_d), ROWS("expm1", expm1_d), ROWS("exp2", exp2_d), ROWS("log2", log2_d), ROWS("log10", log10_d),
    ROWS("log1p", log1p_d), ROWS("logb", logb_d), VP_ROW_AS("_logb", logb_d), ROWS("sqrt", sqrt_d), ROWS("cbrt", cbrt_d), ROWS("hypot", hypot_d), ROWS("_hypot", hypot_d), ROWS("fabs", fabs_d), ROWS("floor", floor_d), ROWS("ceil", ceil_d),
    ROWS("trunc", trunc_d), ROWS("round", round_d), ROWS("rint", rint_d), ROWS("nearbyint", rint_d), ROWS("copysign", copysign_d), ROWS("_copysign", copysign_d), ROWS("fmin", fmin_d), ROWS("fmax", fmax_d), ROWS("fdim", fdim_d),
    ROWS("remainder", remainder_d), ROWS("remquo", remquo_d), ROWS("fma", fma_d), ROWS("frexp", frexp_d), ROWS("ldexp", ldexp_d), ROWS("scalbn", ldexp_d), ROWS("scalbln", ldexp_d), ROWS("erf", erf_d), ROWS("erfc", erfc_d), ROWS("tgamma", tgamma_d), ROWS("lgamma", lgamma_d),
    VP_ROW_AS("nextafter", nextafter_d), VP_ROW_AS("_nextafter", nextafter_d), VP_ROW_AS("nexttoward", nextafter_d), VP_ROW_AS("nextafterf", nextafter_f), VP_ROW_AS("nexttowardf", nexttoward_f), VP_ROW_AS("modf", modf_d), VP_ROW_AS("modff", modf_f),
    VP_ROW_AS("ilogb", ilogb_d), VP_ROW_AS("ilogbf", ilogb_f), VP_ROW_AS("nan", nan_d), VP_ROW_AS("nanf", nan_f), VP_ROW_AS("_chgsign", opposite), VP_ROW_AS("_chgsignf", Float<opposite>::call),
    VP_ROW_AS("lround", (nearest<int32_t, double>)), VP_ROW_AS("lroundf", (nearest<int32_t, float>)), VP_ROW_AS("llround", (nearest<int64_t, double>)), VP_ROW_AS("llroundf", (nearest<int64_t, float>)),
    VP_ROW_AS("lrint", (nearest_even<int32_t, double>)), VP_ROW_AS("lrintf", (nearest_even<int32_t, float>)), VP_ROW_AS("llrint", (nearest_even<int64_t, double>)), VP_ROW_AS("llrintf", (nearest_even<int64_t, float>)),
    ROWS_T("_dclass", "_fdclass", class_of), ROWS_T("_dtest", "_fdtest", class_at), ROWS_T("_dsign", "_fdsign", is_negative), ROWS_T("_dpcomp", "_fdpcomp", compare), ROWS_T("_finite", "_finitef", is_finite), ROWS_T("_isnan", "_isnanf", is_not_number),
    VP_ROW_AS("_ldclass", class_of<double>), VP_ROW_AS("_ldtest", class_at<double>), VP_ROW_AS("_ldsign", is_negative<double>), VP_ROW_AS("_ldpcomp", compare<double>), VP_ROW_AS("_fpclass", old_class_of),
    VP_ROW_AS("abs", positive<int32_t>), VP_ROW_AS("labs", positive<int32_t>), VP_ROW_AS("llabs", positive<int64_t>), VP_ROW_AS("_abs64", positive<int64_t>), VP_ROW_AS("div", divide<int32_t>), VP_ROW_AS("ldiv", divide<int32_t>), VP_ROW_AS("lldiv", divide<int64_t>),
    VP_ROW_AS("_byteswap_ushort", swapped<uint16_t>), VP_ROW_AS("_byteswap_ulong", swapped<uint32_t>), VP_ROW_AS("_byteswap_uint64", swapped<uint64_t>),
    VP_ROW_AS("_rotl", rotated<uint32_t>), VP_ROW_AS("_lrotl", rotated<uint32_t>), VP_ROW_AS("_rotl64", rotated<uint64_t>), VP_ROW_AS("_rotr", rotated_back<uint32_t>), VP_ROW_AS("_lrotr", rotated_back<uint32_t>), VP_ROW_AS("_rotr64", rotated_back<uint64_t>),
    VP_ROW_AS("_controlfp", control), VP_ROW_AS("_control87", change_setting), VP_ROW_AS("_controlfp_s", control_checked), VP_ROW_AS("_set_controlfp", set_control), VP_ROW_AS("_clearfp", clear_status), VP_ROW_AS("_statusfp", status), VP_ROW_AS("_fpreset", usual_setting),
    VP_ROW_AS("fegetround", get_rounding), VP_ROW_AS("fesetround", set_rounding), VP_ROW_AS("feclearexcept", clear_errors), VP_ROW_AS("fetestexcept", test_errors), VP_ROW_AS("fegetenv", get_state), VP_ROW_AS("fesetenv", set_state), VP_ROW_AS("feholdexcept", hold_errors),
    VP_ROW_AS("feupdateenv", update_state), VP_ROW_AS("fegetexceptflag", get_errors), VP_ROW_AS("fesetexceptflag", set_errors), VP_ROW_AS("feraiseexcept", raise_errors), VP_ROW_AS("__fpe_flt_rounds", how_floats_round), VP_ROW_AS("_fpieee_flt", no_answer),
    VP_ROW_AS("_set_FMA3_enable", set_fma), VP_ROW_AS("_get_FMA3_enable", get_fma), VP_ROW_AS("_logbf", logb_f), VP_ROW_AS("_nextafterf", nextafter_f), VP_ROW_AS("_fpclassf", old_class_of_small), VP_ROW_AS("_scalb", ldexp_d), VP_ROW_AS("_scalbf", Float<ldexp_d>::call),
    VP_ROW_AS("imaxabs", positive<int64_t>), VP_ROW_AS("imaxdiv", divide<int64_t>),
};
const Table kTable = table_of(kRows);

}

const Table* crt_math_table() { return &kTable; }

}
}
