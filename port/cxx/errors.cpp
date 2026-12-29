// Everything of the C++ library that throws, keeps or names an error, and the casts by type information (vcruntime's, here because they can throw).
#include "std.h"

struct Record { uint32_t code, flags; Record* next; void* address; uint32_t count, pad; uint64_t info[15]; };
struct ThrowInfo { uint32_t attributes; int32_t destroy, forward, types; };
struct Catchable { uint32_t properties; int32_t type, shift, table, in_table; uint32_t size; int32_t copy; };
extern "C" {
FROM Record** __current_exception();
FROM void _CxxThrowException(void* object, const ThrowInfo* info);
FROM void RaiseException(uint32_t code, uint32_t flags, uint32_t count, const uint64_t* info);
FROM void* RtlPcToFileHeader(const void*, void** base);
FROM void terminate();
FROM int rand_s(uint32_t*);
FROM int _callnewh(size_t);
FROM int __uncaught_exceptions();
FROM void* _set_new_handler(int (*)(size_t));
FROM unsigned long FormatMessageA(unsigned long flags, const void*, unsigned long code, unsigned long language, char* out, unsigned long room, void*);
FROM double lgamma(double);
}

namespace std {

namespace {
struct Named { int code; const char* text; };
constexpr Named kGeneric[] = { // the words of std::generic_category
    {1, "operation not permitted"}, {2, "no such file or directory"}, {3, "no such process"}, {4, "interrupted"}, {5, "io error"}, {6, "no such device or address"}, {7, "argument list too long"}, {8, "executable format error"}, {9, "bad file descriptor"},
    {10, "no child process"}, {11, "resource unavailable try again"}, {12, "not enough memory"}, {13, "permission denied"}, {14, "bad address"}, {16, "device or resource busy"}, {17, "file exists"}, {18, "cross device link"}, {19, "no such device"},
    {20, "not a directory"}, {21, "is a directory"}, {22, "invalid argument"}, {23, "too many files open in system"}, {24, "too many files open"}, {25, "inappropriate io control operation"}, {27, "file too large"}, {28, "no space on device"}, {29, "invalid seek"},
    {30, "read only file system"}, {31, "too many links"}, {32, "broken pipe"}, {33, "argument out of domain"}, {34, "result out of range"}, {36, "resource deadlock would occur"}, {38, "filename too long"}, {39, "no lock available"}, {40, "function not supported"},
    {41, "directory not empty"}, {42, "illegal byte sequence"}, {100, "address in use"}, {101, "address not available"}, {102, "address family not supported"}, {103, "connection already in progress"}, {104, "bad message"}, {105, "operation canceled"},
    {106, "connection aborted"}, {107, "connection refused"}, {108, "connection reset"}, {109, "destination address required"}, {110, "host unreachable"}, {111, "identifier removed"}, {112, "operation in progress"}, {113, "already connected"},
    {114, "too many symbolic link levels"}, {115, "message size"}, {116, "network down"}, {117, "network reset"}, {118, "network unreachable"}, {119, "no buffer space"}, {120, "no message available"}, {121, "no link"}, {122, "no message"}, {123, "no protocol option"},
    {124, "no stream resources"}, {125, "not a stream"}, {126, "not connected"}, {127, "state not recoverable"}, {128, "not a socket"}, {129, "not supported"}, {130, "operation not supported"}, {132, "value too large"}, {133, "owner dead"}, {134, "protocol error"},
    {135, "protocol not supported"}, {136, "wrong protocol type"}, {137, "stream timeout"}, {138, "timed out"}, {139, "text file busy"}, {140, "operation would block"},
};
constexpr struct { unsigned short windows; unsigned char generic; } kFromWindows[] = {
    {1, 40}, {2, 2}, {3, 2}, {4, 24}, {5, 13}, {6, 22}, {8, 12}, {12, 13}, {14, 12}, {15, 19}, {16, 13}, {17, 18}, {19, 13}, {20, 19}, {21, 11}, {25, 5}, {29, 5}, {30, 5}, {32, 13}, {33, 39}, {38, 22}, {39, 28}, {50, 129}, {53, 2}, {55, 19}, {67, 2}, {80, 17},
    {82, 13}, {87, 22}, {110, 5}, {111, 38}, {112, 28}, {120, 40}, {123, 2}, {131, 22}, {142, 16}, {145, 41}, {161, 2}, {170, 16}, {183, 17}, {206, 38}, {212, 39}, {267, 22}, {995, 105}, {998, 13}, {1011, 5}, {1012, 5}, {1013, 5}, {1237, 11}, {2401, 16}, {2404, 16},
    {10004, 4}, {10009, 9}, {10013, 13}, {10014, 14}, {10022, 22}, {10024, 24}, {10035, 140}, {10036, 112}, {10037, 103}, {10038, 128}, {10039, 109}, {10040, 115}, {10041, 136}, {10042, 123}, {10043, 135}, {10045, 130}, {10047, 102}, {10048, 100}, {10049, 101},
    {10050, 116}, {10051, 118}, {10052, 117}, {10053, 106}, {10054, 108}, {10055, 119}, {10056, 113}, {10057, 126}, {10060, 138}, {10061, 107}, {10063, 38}, {10065, 110},
};
const char* generic_text(int code) {
    for (const Named& n : kGeneric) if (n.code == code) return n.text;
    return "unknown error";
}
constexpr uintptr_t kGenericAddress = 1, kFutureAddress = 7, kStreamAddress = 5;
class Category : public error_category {
public:
    Category(uintptr_t which, const char* name, const char* (*say)(int)) : error_category(which), _Name(name), _Say(say) {}
    const char* name() const noexcept override { return _Name; }
    text message(int code) const override { const char* const s = _Say(code); return text(s, strlen(s)); }

private:
    const char* _Name;
    const char* (*_Say)(int);
};
Category g_generic(kGenericAddress, "generic", &generic_text);
Category g_stream(kStreamAddress, "iostream", [](int code) { return code == 1 ? "iostream stream error" : generic_text(code); });
const char* future_text(int code) { return code == 1 ? "broken promise" : code == 2 ? "future already retrieved" : code == 3 ? "promise already satisfied" : code == 4 ? "no state" : ""; }
Category g_future(kFutureAddress, "future", &future_text);
[[noreturn]] void throw_generic(int code) { throw system_error({code, &g_generic}, generic_text(code)); }
}
error_code stream_error() { return {1, &g_stream}; }

API const char* _Syserror_map(int code) { return generic_text(code); }
API int _Winerror_map(int code) {
    for (const auto& m : kFromWindows) if (m.windows == code) return m.generic;
    return 0;
}
API unsigned long _Winerror_message(unsigned long code, char* out, unsigned long room) {
    constexpr unsigned long kFromSystem = 0x1000, kPlain = 0x200;
    unsigned long n = FormatMessageA(kFromSystem | kPlain, nullptr, code, 0, out, room, nullptr);
    while (n && static_cast<unsigned char>(out[n - 1]) <= ' ') n--;
    return n;
}

namespace regex_constants { enum error_type { error_collate }; }
class regex_error : public runtime_error {
public:
    explicit regex_error(regex_constants::error_type e) : runtime_error(text_of(e)), _Err(e) {}

private:
    static const char* text_of(int e) {
        static const char* const kTexts[] = {
            "regex_error(error_collate): The expression contained an invalid collating element name.", "regex_error(error_ctype): The expression contained an invalid character class name.",
            "regex_error(error_escape): The expression contained an invalid escaped character, or a trailing escape.", "regex_error(error_backref): The expression contained an invalid back reference.", "regex_error(error_brack): The expression contained mismatched [ and ].",
            "regex_error(error_paren): The expression contained mismatched ( and ).", "regex_error(error_brace): The expression contained mismatched { and }.", "regex_error(error_badbrace): The expression contained an invalid range in a { expression }.",
            "regex_error(error_range): The expression contained an invalid character range, such as [b-a] in most encodings.", "regex_error(error_space): There was insufficient memory to convert the expression into a finite state machine.",
            "regex_error(error_badrepeat): One of *?+{ was not preceded by a valid regular expression.", "regex_error(error_complexity): The complexity of an attempted match against a regular expression exceeded a pre-set level.",
            "regex_error(error_stack): There was insufficient memory to determine whether the regular expression could match the specified character sequence.", "regex_error(error_parse)", "regex_error(error_syntax)"};
        return e >= 0 && e < 15 ? kTexts[e] : "regex_error";
    }
    regex_constants::error_type _Err;
};
class future_error : public logic_error {
public:
    explicit future_error(const error_code& code) : logic_error(future_text(code._Myval)), _Mycode(code) {}

private:
    error_code _Mycode;
};

[[noreturn]] API void _Xbad_alloc() { throw bad_alloc(); }
[[noreturn]] API void _Xbad_function_call() { throw bad_function_call(); }
[[noreturn]] API void _Xinvalid_argument(const char* s) { throw invalid_argument(s); }
[[noreturn]] API void _Xlength_error(const char* s) { throw length_error(s); }
[[noreturn]] API void _Xout_of_range(const char* s) { throw out_of_range(s); }
[[noreturn]] API void _Xoverflow_error(const char* s) { throw overflow_error(s); }
[[noreturn]] API void _Xruntime_error(const char* s) { throw runtime_error(s); }
[[noreturn]] API void _Xregex_error(regex_constants::error_type e) { throw regex_error(e); }
[[noreturn]] API void _Rng_abort(const char* s) { _Xruntime_error(s); }
[[noreturn]] API void _Throw_C_error(int code) { // of the thread functions: no memory, timed out, busy, error
    enum { kNoMemory = 1, kTimedOut, kBusy, kError };
    if (code == kNoMemory || code == kError) throw_generic(11);
    if (code == kTimedOut || code == kBusy) throw_generic(16);
    terminate();
    __builtin_unreachable();
}
[[noreturn]] API void _Throw_Cpp_error(int code) {
    static const int kCodes[] = {16, 22, 3, 12, 1, 36, 11}; // busy, invalid argument, no such process, no memory, not permitted, deadlock, try again
    throw_generic(code >= 0 && code < 7 ? kCodes[code] : 22);
}
[[noreturn]] API void _Throw_future_error(const error_code& code) { throw future_error(error_code{code._Myval, &g_future}); }

API bool uncaught_exception() { return __uncaught_exceptions() > 0; }
API int uncaught_exceptions() { return __uncaught_exceptions(); }
API unsigned _Random_device() { uint32_t v = 0; return rand_s(&v), v; }
API double _XLgamma(double v) { return lgamma(v); }
API float _XLgamma(float v) { return static_cast<float>(lgamma(static_cast<double>(v))); }
API long double _XLgamma(long double v) { return lgamma(static_cast<double>(v)); }

using NewHandler = void (*)();
static NewHandler g_new_handler;
API NewHandler set_new_handler(NewHandler f) { const NewHandler was = g_new_handler; return g_new_handler = f, _set_new_handler(f ? [](size_t) { return g_new_handler(), 1; } : nullptr), was; }
API NewHandler get_new_handler() { return g_new_handler; }

}

void* operator new(size_t n) {
    for (;;) {
        if (void* const p = malloc(n)) return p;
        if (!_callnewh(n)) throw std::bad_alloc();
    }
}
void operator delete(void* p) noexcept { free(p); }
void operator delete(void* p, size_t) noexcept { free(p); }

// ---- std::exception_ptr: 16 bytes in the mod, of which the first 8 lead to a copy of the exception with its count
constexpr uint32_t kCpp = 0xe06d7363u;
struct Kept {
    long users;
    uint32_t code, flags, count;
    uint64_t info[15];
    const ThrowInfo* thrown;
    const char* base;
    alignas(16) char object[1];
};
static const Catchable* what_of(const ThrowInfo* t, const char* base) { return reinterpret_cast<const Catchable*>(base + reinterpret_cast<const int32_t*>(base + t->types)[1]); }
static void copy_object(void* to, const void* from, const Catchable& c, const char* base) {
    enum { kSimple = 1, kVirtualBase = 4 };
    if (c.properties & kSimple || !c.copy) memcpy(to, from, c.size);
    else if (c.properties & kVirtualBase) reinterpret_cast<void (*)(void*, const void*, int)>(const_cast<char*>(base + c.copy))(to, from, 1);
    else reinterpret_cast<void (*)(void*, const void*)>(const_cast<char*>(base + c.copy))(to, from);
}
static Kept* keep(const void* object, const ThrowInfo* t) {
    void* base = nullptr;
    RtlPcToFileHeader(t, &base);
    const Catchable& c = *what_of(t, static_cast<const char*>(base));
    Kept* const k = static_cast<Kept*>(operator new(sizeof(Kept) + c.size));
    k->users = 1, k->code = kCpp, k->thrown = t, k->base = static_cast<const char*>(base);
    copy_object(k->object, object, c, k->base);
    return k;
}
static Kept*& kept(const void* p) { return *static_cast<Kept**>(const_cast<void*>(p)); }
API void __ExceptionPtrCreate(void* p) { memset(p, 0, 16); }
API void __ExceptionPtrDestroy(void* p) {
    Kept* const k = kept(p);
    memset(p, 0, 16);
    if (!k || --k->users) return;
    if (k->code == kCpp && k->thrown->destroy) reinterpret_cast<void (*)(void*)>(const_cast<char*>(k->base + k->thrown->destroy))(k->object);
    operator delete(k);
}
API void __ExceptionPtrCopy(void* p, const void* o) { memcpy(p, o, 16); if (kept(p)) kept(p)->users++; }
API void __ExceptionPtrAssign(void* p, const void* o) {
    if (kept(o)) kept(o)->users++;
    Kept* const now = kept(o);
    __ExceptionPtrDestroy(p), kept(p) = now;
}
API bool __ExceptionPtrCompare(const void* a, const void* b) { return kept(a) == kept(b); }
API bool __ExceptionPtrToBool(const void* p) { return kept(p) != nullptr; }
API void __ExceptionPtrSwap(void* a, void* b) { std::exchange(kept(a), kept(b)); }
API void __ExceptionPtrCopyException(void* p, const void* object, const void* info) { __ExceptionPtrDestroy(p), kept(p) = keep(object, static_cast<const ThrowInfo*>(info)); }
API void __ExceptionPtrCurrentException(void* p) {
    const Record* const r = *__current_exception();
    __ExceptionPtrDestroy(p);
    if (!r) return;
    if (r->code == kCpp && r->info[2]) return void(kept(p) = keep(reinterpret_cast<const void*>(r->info[1]), reinterpret_cast<const ThrowInfo*>(r->info[2])));
    Kept* const k = static_cast<Kept*>(operator new(sizeof(Kept))); // not a C++ one: a fault that catch (...) took
    k->users = 1, k->code = r->code, k->flags = r->flags & 1, k->count = r->count;
    memcpy(k->info, r->info, sizeof k->info);
    kept(p) = k;
}
API void __ExceptionPtrRethrow(const void* p) {
    const Kept* const k = kept(p);
    if (!k) throw std::exception("bad exception");
    if (k->code != kCpp) return RaiseException(k->code, k->flags, k->count, k->info);
    const Catchable& c = *what_of(k->thrown, k->base);
    void* const copy = reinterpret_cast<void*>((reinterpret_cast<uintptr_t>(__builtin_alloca(c.size + 16)) + 15) & ~uintptr_t{15});
    copy_object(copy, k->object, c, k->base);
    _CxxThrowException(copy, k->thrown);
}
namespace std {
class API exception_ptr { // the mods have it whole; it is here for the function that takes one
public:
    exception_ptr(const exception_ptr& o) { __ExceptionPtrCopy(this, &o); }
    ~exception_ptr() { __ExceptionPtrDestroy(this); }

private:
    void* _Data[2];
};
[[noreturn]] API void _Rethrow_future_exception(exception_ptr p) { __ExceptionPtrRethrow(&p); __builtin_unreachable(); }
}

// ---- dynamic_cast and typeid. Behind the function table of an object stands which class it is really of, and all bases of that class, each followed by its own.
struct TypeName { const void* table; char* shown; char name[1]; };
struct Bases { uint32_t signature, attributes, count; int32_t list; };
struct Base { int32_t type; uint32_t inner; int32_t at, table, in_table; uint32_t flags; int32_t hierarchy; };
struct Locator { uint32_t signature, at, moved; int32_t type, bases, self; };
struct Real { const char* image; char* object; const Bases* all; const Locator* l; };
static Real really(void* p) {
    const Locator* const l = (*static_cast<const Locator***>(p))[-1];
    if (!l) throw std::__non_rtti_object("Access violation - no RTTI data!");
    const char* const image = reinterpret_cast<const char*>(l) - l->self;
    char* object = static_cast<char*>(p) - l->at;
    if (l->moved) object -= *reinterpret_cast<int32_t*>(static_cast<char*>(p) - l->moved); // inside a constructor a virtual base is not in its place yet
    return {image, object, reinterpret_cast<const Bases*>(image + l->bases), l};
}
static const Base& base_of(const Real& r, uint32_t i) { return *reinterpret_cast<const Base*>(r.image + reinterpret_cast<const int32_t*>(r.image + r.all->list)[i]); }
static char* place_of(const Real& r, const Base& b) {
    char* p = r.object;
    if (b.table >= 0) p += b.table, p += *reinterpret_cast<int32_t*>(*reinterpret_cast<char**>(p) + b.in_table);
    return p + b.at;
}
static bool is_type(const Real& r, const Base& b, const void* type) { return !strcmp(reinterpret_cast<const TypeName*>(r.image + b.type)->name, static_cast<const TypeName*>(type)->name); }
static void* cast(char* p, long to_table, const void* from, const void* to) { // p is where the function table lies, and `to_table` behind the part that is cast
    enum { kHidden = 1, kAmbiguous = 2, kPrivate = 4 };
    const Real r = really(p);
    p -= to_table;
    void* down = nullptr;
    int found = 0;
    bool open = false;
    for (uint32_t i = 0; i < r.all->count; i++) {
        const Base& t = base_of(r, i);
        if (is_type(r, t, from) && place_of(r, t) == p && !(t.flags & kHidden)) open = true;
        if (!is_type(r, t, to)) continue;
        for (uint32_t j = i; j <= i + t.inner; j++) { // does this one hold the part we came from, and openly?
            const Base& s = base_of(r, j);
            if (!is_type(r, s, from) || place_of(r, s) != p) continue;
            bool seen = true;
            for (uint32_t k = i + 1; k <= j; k++) if (j <= k + base_of(r, k).inner && base_of(r, k).flags & kPrivate) seen = false;
            if (seen && place_of(r, t) != down) down = place_of(r, t), found++;
        }
    }
    if (found == 1) return down;
    if (found || !open) return nullptr;
    for (uint32_t i = 0; i < r.all->count; i++) { // to a sibling
        const Base& t = base_of(r, i);
        if (is_type(r, t, to)) return t.flags & (kHidden | kAmbiguous) ? nullptr : place_of(r, t);
    }
    return nullptr;
}
extern "C" {
API void* __RTDynamicCast(void* p, long to_table, void* from, void* to, int is_reference) {
    void* const found = p ? cast(static_cast<char*>(p), to_table, from, to) : nullptr;
    if (!found && is_reference) throw std::bad_cast("Bad dynamic_cast!");
    return found;
}
API void* __RTCastToVoid(void* p) { return p ? really(p).object : nullptr; }
API void* __RTtypeid(void* p) {
    if (!p) throw std::bad_typeid("Attempted a typeid of nullptr pointer!");
    const Real r = really(p);
    return const_cast<char*>(r.image + r.l->type);
}
}

// ---- what the compiler expects of a runtime
extern "C" int _fltused = 0;
using Starter = void (*)();
#pragma section(".CRT$XCA", long, read)
#pragma section(".CRT$XCZ", long, read)
__declspec(allocate(".CRT$XCA")) static const Starter g_first = nullptr;
__declspec(allocate(".CRT$XCZ")) static const Starter g_last = nullptr;
extern "C" int start(void*, uint32_t why, void*) {
    if (why == 1)
        for (const Starter* f = &g_first; f != &g_last; f++)
            if (*f) (*f)();
    return 1;
}
