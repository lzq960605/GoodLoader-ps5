// The rest of msvcp140 and its companions: numbers for the headers, large numbers for random engines, memory resources, time zones.
#include "std.h"

extern "C" {
FROM void* calloc(size_t, size_t);
FROM double wcstod(const wchar_t*, wchar_t**);
FROM long long strtoll(const char*, char**, int);
FROM unsigned long long strtoull(const char*, char**, int);
FROM long strtol(const char*, char**, int);
FROM unsigned long strtoul(const char*, char**, int);
FROM int* _errno();
FROM double pow(double, double);
FROM double exp(double);
FROM double sinh(double);
FROM double cosh(double);
FROM double ldexp(double, int);
FROM void* _aligned_malloc(size_t, size_t);
FROM void _aligned_free(void*);
FROM int _crt_atexit(void (*)());
FROM unsigned long GetLastError();
}

// what a number is like: subnormal -2, normal -1, zero 0, infinite 1, none 2
static short class_of(double v) {
    const double a = __builtin_fabs(v);
    return v != v ? 2 : a == __builtin_inf() ? 1 : v == 0 ? 0 : a < 2.2250738585072014e-308 ? -2 : -1;
}
static short class_of(float v) { const float a = __builtin_fabsf(v); return v != v ? 2 : a == __builtin_inff() ? 1 : v == 0 ? 0 : a < 1.17549435e-38f ? -2 : -1; }
template <class T> static short set_exp(T* v, T times, short power) { return *v = static_cast<T>(ldexp(static_cast<double>(times) * exp(static_cast<double>(*v)), power)), class_of(*v); }
#define NUMBERS(pre, T) \
    API short pre##Dtest(T* v) { return class_of(*v); } \
    API short pre##Exp(T* v, T times, short power) { return set_exp(v, times, power); } \
    API T pre##Sinh(T v, T times) { return static_cast<T>(sinh(static_cast<double>(v)) * static_cast<double>(times)); } \
    API T pre##Cosh(T v, T times) { return static_cast<T>(cosh(static_cast<double>(v)) * static_cast<double>(times)); }
extern "C" {
NUMBERS(_, double) NUMBERS(_F, float)
API short _LDtest(long double* v) { return class_of(static_cast<double>(*v)); }
API short _LExp(long double* v, long double times, short power) { double d = static_cast<double>(*v); const short c = set_exp(&d, static_cast<double>(times), power); return *v = d, c; }
API long double _LSinh(long double v, long double times) { return sinh(static_cast<double>(v)) * times; }
API long double _LCosh(long double v, long double times) { return cosh(static_cast<double>(v)) * times; }
extern API const double _Inf, _Nan, _Snan, _Denorm, _Hugeval;
extern API const float _FInf, _FNan, _FSnan, _FDenorm;
extern API const long double _LInf, _LNan, _LSnan, _LDenorm;
const double _Inf = __builtin_inf(), _Nan = __builtin_nan(""), _Snan = __builtin_nans("1"), _Denorm = 4.9406564584124654e-324, _Hugeval = __builtin_inf();
const float _FInf = __builtin_inff(), _FNan = __builtin_nanf(""), _FSnan = __builtin_nansf("1"), _FDenorm = 1.4012985e-45f;
const long double _LInf = __builtin_inf(), _LNan = __builtin_nan(""), _LSnan = __builtin_nans("1"), _LDenorm = 4.9406564584124654e-324;

// numbers from text for the input functions compiled into older mods; `power` tens more, *e = did it fit
static double real(const char* s, char** end, long power, int* e) {
    const int was = *_errno();
    *_errno() = 0;
    double v = strtod(s, end);
    if (power) v *= pow(10, power);
    if (e) *e = *_errno();
    return *_errno() = was, v;
}
static double real(const wchar_t* s, wchar_t** end, long power, int* e) {
    const int was = *_errno();
    *_errno() = 0;
    double v = wcstod(s, end);
    if (power) v *= pow(10, power);
    if (e) *e = *_errno();
    return *_errno() = was, v;
}
#define REALS(name, C, T) \
    API T name(const C* s, C** end, long power) { return static_cast<T>(real(s, end, power, nullptr)); } \
    API T name##x(const C* s, C** end, long power, int* e) { return static_cast<T>(real(s, end, power, e)); }
REALS(_Stod, char, double) REALS(_Stof, char, float) REALS(_Stold, char, long double) REALS(_WStod, wchar_t, double) REALS(_WStof, wchar_t, float) REALS(_WStold, wchar_t, long double)
#define WHOLES(name, T, f) \
    API T name##x(const char* s, char** end, int base, int* e) { \
        const int was = *_errno(); \
        *_errno() = 0; \
        const T v = f(s, end, base); \
        if (e) *e = *_errno(); \
        return *_errno() = was, v; \
    }
WHOLES(_Stol, long, strtol) WHOLES(_Stoul, unsigned long, strtoul) WHOLES(_Stoll, long long, strtoll) WHOLES(_Stoull, unsigned long long, strtoull)
API unsigned long _Stoul(const char* s, char** end, int base) { return strtoul(s, end, base); }
API long long _Stoll(const char* s, char** end, int base) { return strtoll(s, end, base); }
API unsigned long long _Stoull(const char* s, char** end, int base) { return strtoull(s, end, base); }
API void __set_stl_sync_api_mode(int) {}
}

// numbers of 5 times 32 bits, for std::linear_congruential_engine
namespace std {
constexpr int kParts = 5;
constexpr uint64_t kPart = 0xffffffff;
API uint64_t _MP_Get(uint64_t* const w) { return (w[1] << 32) + w[0]; }
API void _MP_Add(uint64_t* const w, uint64_t v) {
    uint64_t carry = 0;
    for (int i = 0; i < kParts; i++, v >>= 32) carry += w[i] + (v & kPart), w[i] = carry & kPart, carry >>= 32;
}
API void _MP_Mul(uint64_t* const w, uint64_t a, uint64_t b) {
    const uint64_t x[] = {a & kPart, a >> 32}, y[] = {b & kPart, b >> 32};
    for (int i = 0; i < kParts; i++) w[i] = 0;
    for (int i = 0; i < 2; i++) {
        uint64_t carry = 0;
        for (int k = 0; k < 2; k++) carry += w[i + k] + x[i] * y[k], w[i + k] = carry & kPart, carry >>= 32;
        w[i + 2] = carry;
    }
}
API void _MP_Rem(uint64_t* const w, uint64_t by) {
    uint64_t rest = 0;
    for (int bit = kParts * 32 - 1; bit >= 0 && by; bit--) {
        const bool over = rest >> 63;
        rest = rest << 1 | (w[bit / 32] >> bit % 32 & 1);
        if (over || rest >= by) rest -= by;
    }
    w[0] = rest & kPart, w[1] = rest >> 32, w[2] = w[3] = w[4] = 0;
}

[[noreturn]] API void _XGetLastError() {
    char s[256] = "";
    API unsigned long _Winerror_message(unsigned long, char*, unsigned long);
    s[_Winerror_message(GetLastError(), s, sizeof s - 1)] = 0;
    API void _Xruntime_error(const char*);
    _Xruntime_error(s);
    __builtin_unreachable();
}
}
namespace stdext { class exception; }
namespace std { extern API void (*_Raise_handler)(const stdext::exception&); void (*_Raise_handler)(const stdext::exception&) = nullptr; }
API void _Atexit(void (*f)()) { _crt_atexit(f); }

// ---- std::pmr (msvcp140_1)
namespace std { namespace pmr {
class memory_resource {
public:
    virtual ~memory_resource() noexcept {}

private:
    virtual void* do_allocate(size_t n, size_t align) = 0;
    virtual void do_deallocate(void* p, size_t n, size_t align) = 0;
    virtual bool do_is_equal(const memory_resource& o) const noexcept = 0;
};
template <int kKind> class Resource : public memory_resource { // 0: with alignment, 1: plain, 2: never gives anything
    void* do_allocate(size_t n, size_t align) override {
        void* const p = kKind == 2 ? nullptr : kKind == 1 ? malloc(n) : _aligned_malloc(n, align);
        if (!p) throw bad_alloc();
        return p;
    }
    void do_deallocate(void* p, size_t, size_t) override { kKind == 2 ? void() : kKind == 1 ? free(p) : _aligned_free(p); }
    bool do_is_equal(const memory_resource& o) const noexcept override { return this == &o; }
};
static Resource<0> g_aligned;
static Resource<1> g_unaligned;
static Resource<2> g_none;
static memory_resource *g_usual_aligned = &g_aligned, *g_usual_unaligned = &g_unaligned;
} }
using Memory = std::pmr::memory_resource;
extern "C" {
API Memory* _Aligned_new_delete_resource() { return &std::pmr::g_aligned; }
API Memory* _Aligned_get_default_resource() { return std::pmr::g_usual_aligned; }
API Memory* _Aligned_set_default_resource(Memory* r) { Memory* const was = std::pmr::g_usual_aligned; return std::pmr::g_usual_aligned = r ? r : &std::pmr::g_aligned, was; }
API Memory* _Unaligned_new_delete_resource() { return &std::pmr::g_unaligned; }
API Memory* _Unaligned_get_default_resource() { return std::pmr::g_usual_unaligned; }
API Memory* _Unaligned_set_default_resource(Memory* r) { Memory* const was = std::pmr::g_usual_unaligned; return std::pmr::g_usual_unaligned = r ? r : &std::pmr::g_unaligned, was; }
API Memory* null_memory_resource() { return &std::pmr::g_none; }

// ---- time zones of C++20 (msvcp140_atomic_wait). The console's time is the only one there is, and it is called UTC.
struct Zones { int error; const char* version; size_t count; const char **names, **links; };
struct Zone { int error; const char* name; };
struct ZoneFacts { int error; double begin, end; int offset, save; const char* shorter; };
API Zones* __std_tzdb_get_time_zones() {
    static const char *names[] = {"Etc/UTC", "UTC"}, *links[] = {nullptr, "Etc/UTC"};
    static Zones all = {0, "2026a", 2, names, links};
    return &all;
}
API void __std_tzdb_delete_time_zones(Zones*) {}
API Zone* __std_tzdb_get_current_zone() { static Zone now = {0, "Etc/UTC"}; return &now; }
API void __std_tzdb_delete_current_zone(Zone*) {}
API ZoneFacts* __std_tzdb_get_sys_info(const char*, size_t, double) { static ZoneFacts facts = {0, -1e17, 1e17, 0, 0, "UTC"}; return &facts; }
API void __std_tzdb_delete_sys_info(ZoneFacts*) {}
struct Leap { unsigned short year, month, day, hour, negative, reserved; };
API Leap* __std_tzdb_get_leap_seconds(size_t, size_t* count) { return *count = 0, nullptr; } // none beside those the headers know
API void __std_tzdb_delete_leap_seconds(Leap*) {}
API void* __std_calloc_crt(size_t n, size_t size) { return calloc(n, size); }
API void __std_free_crt(void* p) { free(p); }

// std::atomic<std::shared_ptr>, and 16 bytes at once
static uint64_t g_lock;
API void* __std_atomic_get_mutex(const void*) { return &g_lock; }
API unsigned char __std_atomic_compare_exchange_128(volatile long long* at, long long high, long long low, long long* seen) {
    unsigned char same;
    __asm__ __volatile__("lock cmpxchg16b %1" : "=@ccz"(same), "+m"(*reinterpret_cast<volatile char(*)[16]>(const_cast<long long*>(at))), "+a"(seen[0]), "+d"(seen[1]) : "b"(low), "c"(high) : "memory");
    return same;
}
struct Shared { Shared* next; void* of; int users; uint64_t lock; };
static Shared* g_shared;
API uint64_t* __std_acquire_shared_mutex_for_instance(void* of) {
    for (Shared* s = g_shared; s; s = s->next) if (s->of == of) return s->users++, &s->lock;
    return g_shared = new Shared{g_shared, of, 1, 0}, &g_shared->lock;
}
API void __std_release_shared_mutex_for_instance(void* of) {
    for (Shared** p = &g_shared; *p; p = &(*p)->next)
        if (Shared* const s = *p; s->of == of) { if (!--s->users) *p = s->next, operator delete(s); return; }
}
}
