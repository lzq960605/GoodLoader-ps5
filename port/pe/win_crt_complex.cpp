// Complex numbers of the C runtime (<complex.h>), Bessel functions, and the small helpers the headers of older compilers call for exp, log, sin and polynomials.
// A complex number of two doubles goes by its address, one of two floats as a whole number of 8 bytes: that is what the compiler makes of these types by itself.
#include <math.h>

#include "win_crt.h"

namespace vp {
namespace pe {
namespace {

template <class T> struct Complex { T re, im; };
using D = Complex<double>;
using F = Complex<float>;
constexpr double kPi = 3.14159265358979323846;
D wide(F v) { return {double(v.re), double(v.im)}; }
F narrow(D v) { return {static_cast<float>(v.re), static_cast<float>(v.im)}; }

D plus(D a, D b) { return {a.re + b.re, a.im + b.im}; }
D minus(D a, D b) { return {a.re - b.re, a.im - b.im}; }
D times(D a, D b) { return {a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re}; }
D by_i(D v) { return {-v.im, v.re}; }
D by_minus_i(D v) { return {v.im, -v.re}; }
double c_abs(D v) { return ::hypot(v.re, v.im); }
double c_arg(D v) { return ::atan2(v.im, v.re); }
double c_real(D v) { return v.re; }
double c_imag(D v) { return v.im; }
double c_norm(D v) { return v.re * v.re + v.im * v.im; }
D c_conj(D v) { return {v.re, -v.im}; }
D c_proj(D v) { return __builtin_isinf(v.re) || __builtin_isinf(v.im) ? D{__builtin_inf(), __builtin_copysign(0, v.im)} : v; }
D c_exp(D v) { const double e = ::exp(v.re); return v.im == 0 ? D{e, v.im} : D{e * ::cos(v.im), e * ::sin(v.im)}; }
D c_log(D v) {
    const double a = c_abs(v), big = ::fmax(::fabs(v.re), ::fabs(v.im)), small = ::fmin(::fabs(v.re), ::fabs(v.im));
    return {a > 0.5 && a < 2 ? ::log1p((big - 1) * (big + 1) + small * small) / 2 : ::log(a), c_arg(v)}; // near 1 the logarithm of the length would lose its digits
}
D c_log10(D v) { const D l = c_log(v); return {l.re / 2.302585092994045684, l.im / 2.302585092994045684}; }
D c_sqrt(D v) {
    if (v.re == 0 && v.im == 0) return {0, v.im};
    const double t = __builtin_sqrt((::fabs(v.re) + c_abs(v)) / 2);
    return v.re >= 0 ? D{t, v.im / (2 * t)} : D{::fabs(v.im) / (2 * t), __builtin_copysign(t, v.im)};
}
D c_pow(D a, D b) {
    if (a.re == 0 && a.im == 0) return b.re == 0 && b.im == 0 ? D{1, 0} : D{0, 0};
    return c_exp(times(b, c_log(a)));
}
D c_sinh(D v) { return {::sinh(v.re) * ::cos(v.im), ::cosh(v.re) * ::sin(v.im)}; }
D c_cosh(D v) { return {::cosh(v.re) * ::cos(v.im), ::sinh(v.re) * ::sin(v.im)}; }
D c_tanh(D v) {
    if (::fabs(v.re) > 20) return {__builtin_copysign(1, v.re), 4 * ::sin(v.im) * ::cos(v.im) * ::exp(-2 * ::fabs(v.re))};
    const double t = ::tan(v.im), s = ::sinh(v.re), b = 1 + t * t, r = __builtin_sqrt(1 + s * s), d = 1 + b * s * s;
    return {b * r * s / d, t / d};
}
D c_sin(D v) { return by_minus_i(c_sinh(by_i(v))); }
D c_cos(D v) { return c_cosh(by_i(v)); }
D c_tan(D v) { return by_minus_i(c_tanh(by_i(v))); }
D c_asinh(D v) { // log(v + sqrt(v*v + 1)), with v's sign taken out first
    const bool turned = v.re < 0;
    const D a = turned ? D{-v.re, -v.im} : v, l = c_log(plus(a, times(c_sqrt({1 - a.im, a.re}), c_sqrt({1 + a.im, -a.re}))));
    return turned ? D{-l.re, -l.im} : l;
}
D c_asin(D v) { return by_minus_i(c_asinh(by_i(v))); }
D c_acos(D v) { const D s = c_asin(v); return {kPi / 2 - s.re, -s.im}; }
D c_acosh(D v) { return c_log(plus(v, times(c_sqrt({v.re + 1, v.im}), c_sqrt({v.re - 1, v.im})))); }
D c_atanh(D v) {
    const D a = c_log({1 + v.re, v.im}), b = c_log({1 - v.re, -v.im}), d = minus(a, b);
    return {d.re / 2, d.im / 2};
}
D c_atan(D v) { return by_minus_i(c_atanh(by_i(v))); }

template <D (*Fn)(D)> VP_MS D one(D v) { return Fn(v); }
template <D (*Fn)(D)> VP_MS F one_small(F v) { return narrow(Fn(wide(v))); }
template <double (*Fn)(D)> VP_MS double real_one(D v) { return Fn(v); }
template <double (*Fn)(D)> VP_MS float real_one_small(F v) { return static_cast<float>(Fn(wide(v))); }
VP_MS D two(D a, D b) { return c_pow(a, b); }
VP_MS F two_small(F a, F b) { return narrow(c_pow(wide(a), wide(b))); }
template <class T> VP_MS Complex<T> build(T re, T im) { return {re, im}; }
template <class T> VP_MS Complex<T> multiply(Complex<T> a, Complex<T> b) { return {a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re}; }
template <class T> VP_MS Complex<T> multiply_real(Complex<T> a, T b) { return {a.re * b, a.im * b}; }
VP_MS double old_abs(D v) { return c_abs(v); } // _cabs(struct _complex)

// Bessel functions. J by the recurrence that runs down from far above, which is stable; for a large argument by the expansion for it. Y0 and Y1 from the J's.
constexpr double kEuler = 0.57721566490153286061;
constexpr int kMostOrders = 160;
void all_j(double x, double (&j)[kMostOrders]) { // J0(x) .. for x below 30
    double next = 0, now = 1e-300, sum = 0;
    for (double& v : j) v = 0;
    for (int k = kMostOrders - 1; k >= 0; k--) {
        j[k] = now;
        if (!(k & 1)) sum += k ? 2 * now : now;
        const double before = k ? 2 * k / x * now - next : 0;
        next = now, now = before;
        if (::fabs(now) > 1e250) { // starts again smaller: what is above is nothing beside it
            now *= 1e-250, next *= 1e-250, sum *= 1e-250;
            for (int i = k; i < kMostOrders; i++) j[i] *= 1e-250;
        }
    }
    for (double& v : j) v /= sum;
}
void far_away(double x, int order, double* j, double* y) { // Hankel's expansion
    const double mu = 4.0 * order * order, angle = x - (order / 2.0 + 0.25) * kPi;
    double p = 1, q = 0, term = 1;
    for (int k = 1; k < 30; k++) {
        const double fresh = term * (mu - (2 * k - 1) * (2 * k - 1)) / (k * 8 * x);
        if (::fabs(fresh) > ::fabs(term) || ::fabs(fresh) < 1e-18) break;
        term = fresh;
        if (k & 1) q += k & 2 ? -term : term;
        else p += k & 2 ? -term : term;
    }
    const double size = __builtin_sqrt(2 / (kPi * x));
    *j = size * (p * ::cos(angle) - q * ::sin(angle)), *y = size * (p * ::sin(angle) + q * ::cos(angle));
}
constexpr double kFar = 30;
double bessel_j(int n, double x) {
    if (n < 0) return n & 1 ? -bessel_j(-n, x) : bessel_j(-n, x);
    if (x < 0) return n & 1 ? -bessel_j(n, -x) : bessel_j(n, -x);
    if (x != x) return x;
    if (x == 0 || __builtin_isinf(x)) return x == 0 && !n;
    double j[kMostOrders], y;
    if (x < kFar) return n < kMostOrders ? all_j(x, j), j[n] : 0;
    double a, b;
    far_away(x, 0, &a, &y), far_away(x, 1, &b, &y);
    if (n < 2) return n ? b : a;
    if (n < x) { // upwards is stable as long as the order is below the argument
        for (int k = 1; k < n; k++) { const double c = 2 * k / x * b - a; a = b, b = c; }
        return b;
    }
    double next = 0, now = 1e-300, wanted = 0;
    for (int k = n + 40 + static_cast<int>(__builtin_sqrt(80.0 * n)); k > 0; k--) {
        const double before = 2 * k / x * now - next;
        next = now, now = before;
        if (::fabs(now) > 1e250) now *= 1e-250, next *= 1e-250, wanted *= 1e-250;
        if (k - 1 == n) wanted = now;
    }
    return ::fabs(a) > ::fabs(b) ? wanted * a / now : wanted * b / next;
}
double bessel_y(int n, double x) {
    if (n < 0) return n & 1 ? -bessel_y(-n, x) : bessel_y(-n, x);
    if (x < 0 || x != x) return crt_now().error = 33, __builtin_nan("");
    if (x == 0) return crt_now().error = kOutOfRange, -__builtin_inf();
    if (__builtin_isinf(x)) return 0;
    double a, b, unused;
    if (x < kFar) {
        double j[kMostOrders];
        all_j(x, j);
        const double l = ::log(x / 2) + kEuler;
        a = 2 / kPi * l * j[0], b = -2 / (kPi * x) * j[0] + 2 / kPi * (l - 1) * j[1];
        for (int k = 1; 2 * k + 1 < kMostOrders; k++) {
            const double sign = k & 1 ? -1 : 1;
            a -= 4 / kPi * sign * j[2 * k] / k, b -= 2 / kPi * sign * (2 * k + 1) * j[2 * k + 1] / (static_cast<double>(k) * (k + 1));
        }
    } else far_away(x, 0, &unused, &a), far_away(x, 1, &unused, &b);
    if (n == 0) return a;
    for (int k = 1; k < n; k++) { const double c = 2 * k / x * b - a; a = b, b = c; }
    return b;
}
double j0_(double x) { return bessel_j(0, x); }
double j1_(double x) { return bessel_j(1, x); }
double jn_(int n, double x) { return bessel_j(n, x); }
double y0_(double x) { return bessel_y(0, x); }
double y1_(double x) { return bessel_y(1, x); }
double yn_(int n, double x) { return bessel_y(n, x); }

// the helpers: each changes a number in its place and tells its class (-1 normal, 0 zero, 1 infinite, 2 not a number)
template <class T> int16_t class_of(T v) { return v != v ? 2 : __builtin_isinf(v) ? 1 : v == 0 ? 0 : __builtin_fabs(double(v)) < (sizeof(T) == 4 ? 1.17549435e-38 : 2.2250738585072014e-308) ? -2 : -1; }
template <class T> int16_t scale(T* v, int32_t power) { return *v = static_cast<T>(::ldexp(double(*v), power)), class_of(*v); }
template <class T> int16_t scaled_exp(T* v, T times, int32_t power) { return *v = static_cast<T>(::ldexp(::exp(double(*v)) * double(times), power)), class_of(*v); }
template <class T> T log_of(T v, int ten) { return static_cast<T>(ten ? ::log10(double(v)) : ::log(double(v))); }
template <class T> T polynomial(T v, const T* parts, int n) { T sum = parts[0]; for (int i = 1; i <= n; i++) sum = sum * v + parts[i]; return sum; }
template <class T> T turned_sine(T v, uint32_t quarters) { return static_cast<T>(quarters & 1 ? (quarters & 2 ? -::cos(double(v)) : ::cos(double(v))) : quarters & 2 ? -::sin(double(v)) : ::sin(double(v))); }
template <class T> int16_t split_power(int16_t* power, T* v) {
    int e = 0;
    const int16_t c = class_of(*v);
    if (c < 0) *v = static_cast<T>(::frexp(double(*v), &e));
    return *power = static_cast<int16_t>(e), c;
}
template <class T> int16_t cut_at(T* v, int16_t bit) { // drops what lies below 2^-bit; is anything left out?
    const T was = *v;
    if (class_of(was) >= 0) return class_of(was);
    *v = static_cast<T>(::ldexp(__builtin_trunc(::ldexp(double(was), bit)), -bit));
    return *v == was ? 0 : -1;
}
template <class T> int16_t normalize(T* v) { // shifts a subnormal number up; how far
    int e = 0;
    if (class_of(*v) >= 0) return 0;
    *v = static_cast<T>(::frexp(double(*v), &e));
    return static_cast<int16_t>(e);
}

#define MS_ROW(name, f) {name, reinterpret_cast<void*>(&f)}
#define PAIR(name, f) MS_ROW("c" name, one<f>), MS_ROW("c" name "f", one_small<f>)
#define REAL_PAIR(name, f) MS_ROW(name, real_one<f>), MS_ROW(name "f", real_one_small<f>)
#define THREE(rest, f) VP_ROW_AS("_d" rest, f<double>), VP_ROW_AS("_ld" rest, f<double>), VP_ROW_AS("_fd" rest, f<float>)
const Row kRows[] = {
    PAIR("exp", c_exp), PAIR("log", c_log), PAIR("log10", c_log10), PAIR("sqrt", c_sqrt), PAIR("sinh", c_sinh), PAIR("cosh", c_cosh), PAIR("tanh", c_tanh), PAIR("sin", c_sin), PAIR("cos", c_cos), PAIR("tan", c_tan), PAIR("asinh", c_asinh), PAIR("acosh", c_acosh),
    PAIR("atanh", c_atanh), PAIR("asin", c_asin), PAIR("acos", c_acos), PAIR("atan", c_atan), PAIR("proj", c_proj), MS_ROW("conj", one<c_conj>), MS_ROW("conjf", one_small<c_conj>), MS_ROW("cpow", two), MS_ROW("cpowf", two_small),
    REAL_PAIR("cabs", c_abs), REAL_PAIR("carg", c_arg), REAL_PAIR("creal", c_real), REAL_PAIR("cimag", c_imag), REAL_PAIR("norm", c_norm), MS_ROW("_cabs", old_abs),
    MS_ROW("_Cbuild", build<double>), MS_ROW("_LCbuild", build<double>), MS_ROW("_FCbuild", build<float>), MS_ROW("_Cmulcc", multiply<double>), MS_ROW("_LCmulcc", multiply<double>), MS_ROW("_FCmulcc", multiply<float>),
    MS_ROW("_Cmulcr", multiply_real<double>), MS_ROW("_LCmulcr", multiply_real<double>), MS_ROW("_FCmulcr", multiply_real<float>),
    VP_ROW_AS("_j0", j0_), VP_ROW_AS("_j1", j1_), VP_ROW_AS("_jn", jn_), VP_ROW_AS("_y0", y0_), VP_ROW_AS("_y1", y1_), VP_ROW_AS("_yn", yn_),
    THREE("scale", scale), THREE("exp", scaled_exp), THREE("log", log_of), THREE("poly", polynomial), THREE("sin", turned_sine), THREE("unscale", split_power), THREE("_int", cut_at), VP_ROW_AS("_dnorm", normalize<double>), VP_ROW_AS("_fdnorm", normalize<float>),
};
const Table kTable = table_of(kRows);

}

const Table* crt_complex_table() { return &kTable; }

}
}
