// The rarer half of the C runtime's text functions: letters that come in pieces (mbrtowc, mbrtoc16 ..), what the _mbs functions have of their own, letters by the name of their
// class, digits of a real number (_ecvt ..), searching in plain arrays.
#include <stdlib.h>

#include <type_traits>

#include "win_crt.h"

namespace vp {
namespace pe {

// `bits` holds what is known of a letter, `left` how many bytes are still to come, `all` how many it has.
size_t read_piece(uint32_t* code, const char* s, size_t n, Pieces* p) {
    size_t at = 0;
    if (!n) return ~size_t{1};
    if (!p->left) {
        const uint8_t c = static_cast<uint8_t>(s[at++]);
        const uint16_t all = c < 0xc2 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : c < 0xf5 ? 4 : 1;
        if (all == 1) return *code = c, at; // also a byte that begins no letter: it stands for itself, as in the "C" locale
        *p = {c & (0x7fu >> all), static_cast<uint16_t>(all - 1), all};
    }
    for (; p->left; p->left--) {
        if (at == n) return ~size_t{1};
        const uint8_t c = static_cast<uint8_t>(s[at]);
        if ((c & 0xc0) != 0x80) return *p = {}, crt_fail(42), ~size_t{0};
        p->bits = p->bits << 6 | (c & 63), at++;
    }
    const uint32_t v = p->bits;
    const bool good = v >= (p->all == 2 ? 0x80u : p->all == 3 ? 0x800u : 0x10000u) && v < 0x110000 && (v & 0xfffff800) != 0xd800;
    *p = {};
    return good ? *code = v, at : (crt_fail(42), ~size_t{0});
}

namespace {

constexpr size_t kUnfinished = ~size_t{1}, kNone = ~size_t{0}, kSecondHalf = ~size_t{2};
constexpr uint16_t kLowWaits = 0xffff; // in `all`: the second half of a pair is ready in `bits`
Pieces* own(Pieces* given, Pieces* kept) { return given ? given : kept; }
// One unit of UTF-16. The second half of a pair comes at the next call, which takes no byte.
size_t read16(char16_t* out, const char* s, size_t n, Pieces* p) {
    static Pieces g_kept;
    p = own(p, &g_kept);
    if (!s) return *p = {}, 0;
    if (p->all == kLowWaits) return out ? void(*out = static_cast<char16_t>(p->bits)) : void(), *p = {}, kSecondHalf;
    uint32_t c;
    const size_t used = read_piece(&c, s, n, p);
    if (used == kUnfinished || used == kNone) return used;
    if (c >= 0x10000) *p = {0xdc00 + (c & 0x3ff), 0, kLowWaits}, c = 0xd7c0 + (c >> 10);
    if (out) *out = static_cast<char16_t>(c);
    return c ? used : 0;
}
size_t read32(char32_t* out, const char* s, size_t n, Pieces* p) {
    static Pieces g_kept;
    p = own(p, &g_kept);
    uint32_t c;
    const size_t used = s ? read_piece(&c, s, n, p) : (*p = {}, 0);
    if (!s || used == kUnfinished || used == kNone) return used;
    if (out) *out = c;
    return c ? used : 0;
}
size_t read_length(const char* s, size_t n, Pieces* p) { static Pieces kept; return read16(nullptr, s, n, own(p, &kept)); }
size_t write32(char* out, char32_t c, Pieces* p) {
    if (p) *p = {};
    if (!out) return 1;
    if (c >= 0x110000 || (c & 0xfffff800) == 0xd800) return crt_fail(42), kNone;
    Out<char> o{out, 4, 0};
    return o.code(c), o.n;
}
size_t write16(char* out, char16_t c, Pieces* p) { // the first half of a pair writes nothing yet
    static Pieces g_kept;
    p = own(p, &g_kept);
    if (!out) return *p = {}, 1;
    const bool high = (c & 0xfc00) == 0xd800, low = (c & 0xfc00) == 0xdc00;
    if (low != (p->bits != 0)) return *p = {}, crt_fail(42), kNone;
    if (high) return p->bits = c, 0;
    const char32_t whole = low ? ((p->bits - 0xd7c0) << 10) + (c - 0xdc00) : c;
    return write32(out, whole, p);
}
// A text piece by piece: *s moves on, and is null when the end was reached.
size_t read_text(wchar_t* out, const char** s, size_t room, Pieces* p) {
    static Pieces g_kept;
    p = own(p, &g_kept);
    size_t n = 0;
    const char* at = *s;
    for (; !out || n < room; n++) {
        char16_t c;
        const size_t used = read16(&c, at, 4, p);
        if (used == kNone || used == kUnfinished) return out ? void(*s = at) : void(), kNone;
        if (out) out[n] = static_cast<wchar_t>(c);
        if (!used) return out ? void(*s = nullptr) : void(), n;
        if (used != kSecondHalf) at += used;
    }
    return *s = at, n;
}
size_t write_text(char* out, const wchar_t** s, size_t room, Pieces* p) {
    static Pieces g_kept;
    p = own(p, &g_kept);
    size_t n = 0;
    for (const wchar_t* at = *s;; at++) {
        char letter[4];
        const Pieces before = *p;
        const size_t k = write16(letter, static_cast<char16_t>(*at), p);
        if (k == kNone) return out ? void(*s = at) : void(), kNone;
        if (out && n + k > room) return *p = before, *s = at, n;
        if (out) memcpy(out + n, letter, k);
        if (!*at) return out ? void(*s = nullptr) : void(), n;
        n += k;
    }
}
template <class To, class From, size_t (*F)(To*, const From**, size_t, Pieces*)> int text_checked(size_t* done, To* out, size_t room, const From** s, size_t most, Pieces* p) {
    if (done) *done = 0;
    if (!s || !*s || (!out && room) || (out && !room)) return crt_fail(kInvalid);
    const From* from = *s;
    Pieces first = p ? *p : Pieces{};
    if (!out) { const size_t n = F(nullptr, &from, 0, &first); return n == kNone ? crt_now().error : (done ? void(*done = n + 1) : void(), 0); }
    const size_t n = F(out, &from, most < room ? most : room, p);
    if (n == kNone) return *out = 0, crt_now().error;
    if (n == room && from) { // no room for the end
        out[most == kCutToFit ? room - 1 : 0] = 0;
        return most == kCutToFit ? (*s = from, done ? void(*done = room) : void(), kCutOff) : crt_fail(kOutOfRange);
    }
    return out[n] = 0, *s = from, done ? void(*done = n + 1) : void(), 0;
}
int write_checked(size_t* done, char* out, size_t room, wchar_t c, Pieces* p) {
    char letter[4];
    const size_t n = write16(out ? letter : nullptr, static_cast<char16_t>(c), p);
    if (done) *done = n;
    if (n == kNone) return crt_now().error;
    if (!out) return 0;
    if (n > room) return room ? void(*out = 0) : void(), crt_fail(kOutOfRange);
    return memcpy(out, letter, n), 0;
}

// _mbs..: each byte is a letter
const char* byte_next(const char* s) { return s + 1; }
const char* byte_before(const char* first, const char* s) { return s > first ? s - 1 : nullptr; }
uint32_t byte_at(const char* s) { return static_cast<uint8_t>(*s); }
const char* bytes_on(const char* s, size_t n) { return s ? s + length(s, n) : nullptr; }
size_t bytes_in(const char* s, size_t n) { return s ? length(s, n) : 0; }
size_t units_in(const wchar_t* s, size_t n) { return s ? length(s, n) : 0; }
size_t letters_in(const char* s, size_t n) { size_t k = 0; for (size_t at = 0, all = s ? length(s, n) : 0; at < all; k++) next_code(s, all, &at); return k; }
const char* behind(const char* s, const char* set) { while (*s && strchr(set, *s)) s++; return *s ? s : nullptr; }
void copy_byte(char* out, const char* s) { *out = *s; }
int copy_byte_checked(char* out, size_t room, int* n, const char* s) { return !out || !room || !s ? crt_fail(kInvalid) : (*out = *s, n ? void(*n = 1) : void(), 0); }
uint32_t same(uint32_t c) { return c; }
uint32_t tolower_byte(uint32_t c) { return c - 'A' < 26u ? c + 32 : c; }
uint32_t toupper_byte(uint32_t c) { return c - 'a' < 26u ? c - 32 : c; }
int zero() { return 0; }
int kind_of_byte(uint8_t c, int) { return c >= 32 && c != 127 ? 0 : -1; } // _MBC_SINGLE, _MBC_ILLEGAL
int kind_in_text(const char* s, size_t n) { return length(s, n + 1) <= n ? -1 : kind_of_byte(static_cast<uint8_t>(s[n]), 0); }
uint8_t g_byte_kinds[257], g_byte_cases[256], *g_byte_kinds_at = g_byte_kinds, *g_byte_cases_at = g_byte_cases; // _mbctype, _mbcasemap: nothing stands in them in UTF-8

// letters by the name of their class
constexpr struct { const char* name; uint16_t mask; } kNames[] = {{"alnum", 0x107}, {"alpha", 0x103}, {"blank", 0x48}, {"cntrl", 0x20}, {"digit", 4}, {"graph", 0x117}, {"lower", 2}, {"print", 0x157}, {"punct", 0x10}, {"space", 8}, {"upper", 1}, {"xdigit", 0x80}};
uint16_t c_wctype(const char* name) { for (const auto& n : kNames) if (!strcmp(n.name, name)) return n.mask; return 0; }
enum { kToUpper = 1, kToLower = 2 };
uint16_t c_wctrans(const char* name) { return !strcmp(name, "tolower") ? kToLower : !strcmp(name, "toupper") ? kToUpper : 0; }
uint16_t c_towctrans(uint16_t c, uint16_t how) {
    static const auto low = windows<uint16_t, uint16_t>("towlower"), high = windows<uint16_t, uint16_t>("towupper");
    return how == kToUpper ? high(c) : low(c);
}
int to_ascii(int c) { return c & 0x7f; }
int is_ascii(uint16_t c) { return c < 128; }
template <bool kFirst> int is_name(uint32_t c) { return (c | 32) - 'a' < 26u || c == '_' || (!kFirst && c - '0' < 10u); }
template <bool kFirst> int is_wide_name(uint16_t c) { static const auto is = windows<int, uint16_t, uint16_t>("iswctype"); return is(c, kFirst ? 0x103 : 0x107) || c == '_'; }

// the digits of a number: without a point, whose place is told
int digits_of(char* out, size_t room, double v, int count, int* point, int* minus, bool behind_point) {
    if (!out || !room || !point || !minus) return crt_fail(kInvalid);
    char text[400];
    *out = 0, *point = 0, *minus = __builtin_signbit(v);
    if (count < 0) count = 0;
    if (count > 340) count = 340;
    v = __builtin_fabs(v);
    if (behind_point) snprintf(text, sizeof text, "%.*f", count, v);
    else snprintf(text, sizeof text, "%.*e", count ? count - 1 : 0, v);
    if (text[0] < '0' || text[0] > '9') { // inf, nan
        const bool is_nan = v != v;
        *point = 1;
        return snprintf(out, room, "%s", is_nan ? "1#QNAN" : "1#INF") < static_cast<int>(room) ? 0 : crt_fail(kOutOfRange);
    }
    char all[400];
    size_t n = 0;
    const char *s = text, *e = strchr(text, 'e');
    for (; *s && s != e; s++) if (*s != '.') all[n++] = *s; else if (behind_point) *point = static_cast<int>(n);
    if (behind_point && !strchr(text, '.')) *point = static_cast<int>(n);
    size_t skip = 0;
    if (!behind_point) *point = v == 0 ? 0 : atoi(e + 1) + 1;
    else while (skip < n && all[skip] == '0' && (v != 0 || skip < static_cast<size_t>(*point))) skip++, --*point; // 0.05 has its point one before the 5
    if (behind_point && v == 0) *point = 0;
    if (!count && !behind_point) n = 0;
    if (n - skip >= room) return crt_fail(kOutOfRange);
    return memcpy(out, all + skip, n - skip), out[n - skip] = 0, 0;
}
int e_digits_to(char* out, size_t room, double v, int count, int* point, int* minus) { return digits_of(out, room, v, count, point, minus, false); }
int f_digits_to(char* out, size_t room, double v, int count, int* point, int* minus) { return digits_of(out, room, v, count, point, minus, true); }
char* e_digits(double v, int count, int* point, int* minus) { return digits_of(crt_now().digits, sizeof crt_now().digits, v, count, point, minus, false) ? nullptr : crt_now().digits; }
char* f_digits(double v, int count, int* point, int* minus) { return digits_of(crt_now().digits, sizeof crt_now().digits, v, count, point, minus, true) ? nullptr : crt_now().digits; }
int g_digits_to(char* out, size_t room, double v, int count) {
    if (!out || !room) return crt_fail(kInvalid);
    char text[400];
    int n = snprintf(text, sizeof text, "%.*g", count < 1 ? 1 : count > 340 ? 340 : count, v);
    if (!strpbrk(text, ".en")) text[n++] = '.', text[n] = 0; // "5." as this function has always written it
    else if (char* const e = strchr(text, 'e')) { // three digits in the exponent
        const int power = atoi(e + 1);
        const bool point = memchr(text, '.', static_cast<size_t>(e - text));
        n = static_cast<int>(e - text) + snprintf(e, sizeof text - static_cast<size_t>(e - text), "%se%c%03d", point ? "" : ".", power < 0 ? '-' : '+', abs(power));
    }
    return static_cast<size_t>(n) < room ? memcpy(out, text, static_cast<size_t>(n) + 1), 0 : (*out = 0, crt_fail(kOutOfRange));
}
char* g_digits(double v, int count, char* out) { return g_digits_to(out, 400, v, count) ? nullptr : out; }
template <class T> int number_from(T* out, const char* s) { // 3: too large, 4: too small
    static const auto read = windows<double, const char*, char**>("strtod");
    const int was = crt_now().error;
    crt_now().error = 0;
    const double v = read(s, nullptr);
    const int e = crt_now().error;
    crt_now().error = was;
    if constexpr (sizeof(T) > 8) memcpy(out, &static_cast<const long double&>(v), 10); // the ten bytes of an x87 number
    else *out = static_cast<T>(v);
    const bool large = __builtin_isinf(v) || (sizeof(T) == 4 && __builtin_isinf(static_cast<float>(v)));
    return e != kOutOfRange && !(sizeof(T) == 4 && large) ? 0 : large ? 3 : 4;
}

void* copy_until(void* to, const void* from, int c, uint32_t n) {
    uint8_t* out = static_cast<uint8_t*>(to);
    for (const uint8_t* in = static_cast<const uint8_t*>(from); n; n--) if ((*out++ = *in++) == static_cast<uint8_t>(c)) return out;
    return nullptr;
}
void swap_bytes(const char* from, char* to, int n) { for (; n > 1; n -= 2, from += 2, to += 2) { const char a = from[0], b = from[1]; to[0] = b, to[1] = a; } }
int move_wide(wchar_t* to, uint64_t room, const wchar_t* from, uint64_t n) { return n == 0 ? 0 : !to || !from ? crt_fail(kInvalid) : n > room ? crt_fail(kOutOfRange) : (memmove(to, from, n * sizeof *to), 0); }
template <class C> C* set_most(C* s, int c, uint64_t n) { for (C* p = s; n && *p; p++, n--) *p = static_cast<C>(c); return s; }
template <class C> int set_all_checked(C* s, uint64_t room, int c) { return s && length(s, room) < room ? set_most(s, c, room), 0 : crt_fail(kInvalid); }
template <class C> int set_most_checked(C* s, uint64_t room, int c, uint64_t n) { return s && length(s, room) < room ? set_most(s, c, n), 0 : crt_fail(kInvalid); }

struct Asks { void *fn, *extra; bool more; bool operator()(const void* a, const void* b) const { return !(more ? reinterpret_cast<MsFn<int, void*, const void*, const void*>>(fn)(extra, a, b) : reinterpret_cast<MsFn<int, const void*, const void*>>(fn)(a, b)); } };
void* seek(const void* key, void* p, uint32_t* n, uint64_t size, const Asks& same, bool adds) {
    uint8_t* at = static_cast<uint8_t*>(p);
    if (!key || !n || !same.fn || !size) return crt_fail(kInvalid), nullptr;
    for (uint32_t i = 0; i < *n; i++, at += size) if (same(key, at)) return at;
    return adds ? ++*n, memcpy(at, key, size) : nullptr;
}
void* c_lfind(const void* key, void* p, uint32_t* n, uint32_t size, void* fn) { return seek(key, p, n, size, {fn, nullptr, false}, false); }
void* c_lsearch(const void* key, void* p, uint32_t* n, uint32_t size, void* fn) { return seek(key, p, n, size, {fn, nullptr, false}, true); }
void* c_lfind_s(const void* key, void* p, uint32_t* n, uint64_t size, void* fn, void* extra) { return seek(key, p, n, size, {fn, extra, true}, false); }
void* c_lsearch_s(const void* key, void* p, uint32_t* n, uint64_t size, void* fn, void* extra) { return seek(key, p, n, size, {fn, extra, true}, true); }

using N = char;
using W = wchar_t;
#define BOTH(n, w, f) VP_ROW_AS(n, f<N>), VP_ROW_AS(w, f<W>)
const Row kRows[] = {
    VP_ROW_AS("mbrtoc16", read16), VP_ROW_AS("mbrtowc", read16), VP_ROW_AS("mbrtoc32", read32), VP_ROW_AS("mbrlen", read_length), VP_ROW_AS("c16rtomb", write16), VP_ROW_AS("wcrtomb", write16), VP_ROW_AS("c32rtomb", write32), VP_ROW_AS("wcrtomb_s", write_checked),
    VP_ROW_AS("mbsrtowcs", read_text), VP_ROW_AS("wcsrtombs", write_text), VP_ROW_AS("mbsrtowcs_s", (text_checked<wchar_t, char, read_text>)), VP_ROW_AS("wcsrtombs_s", (text_checked<char, wchar_t, write_text>)),
    VP_ROW_AS("_mbsinc", byte_next), VP_ROW_AS("_mbsdec", byte_before), VP_ROW_AS("_mbsnextc", byte_at), VP_ROW_AS("_mbsninc", bytes_on), VP_ROW_AS("_mbsnbcnt", bytes_in), VP_ROW_AS("_mbsnccnt", bytes_in), VP_ROW_AS("__strncnt", bytes_in), VP_ROW_AS("__wcsncnt", units_in),
    VP_ROW_AS("_mbstrnlen", letters_in), VP_ROW_AS("_mbsspnp", behind), VP_ROW_AS("_mbclen", always<1>), VP_ROW_AS("_mbccpy", copy_byte), VP_ROW_AS("_mbccpy_s", copy_byte_checked), VP_ROW_AS("_mbbtype", kind_of_byte), VP_ROW_AS("_mbsbtype", kind_in_text),
    VP_ROW_AS("_mbctolower", tolower_byte), VP_ROW_AS("_mbctoupper", toupper_byte), VP_ROW_AS("_mbctohira", same), VP_ROW_AS("_mbctokata", same), VP_ROW_AS("_mbcjistojms", same), VP_ROW_AS("_mbcjmstojis", same), VP_ROW_AS("_mbbtombc", same), VP_ROW_AS("_mbctombb", same),
    VP_ROW_AS("_ismbblead", zero), VP_ROW_AS("_ismbbtrail", zero), VP_ROW_AS("_ismbslead", zero), VP_ROW_AS("_ismbstrail", zero), VP_ROW_AS("_ismbclegal", zero), VP_ROW_AS("_ismbcsymbol", zero), VP_ROW_AS("_ismbchira", zero), VP_ROW_AS("_ismbckata", zero),
    VP_ROW_AS("_ismbcl0", zero), VP_ROW_AS("_ismbcl1", zero), VP_ROW_AS("_ismbcl2", zero), VP_ROW_AS("_ismbbkana", zero), VP_ROW_AS("_ismbbkalnum", zero), VP_ROW_AS("_ismbbkprint", zero), VP_ROW_AS("_ismbbkpunct", zero), VP_ROW_AS("isleadbyte", zero),
    VP_ROW_AS("__p__mbctype", always<&g_byte_kinds_at>), VP_ROW_AS("__p__mbcasemap", always<&g_byte_cases_at>), {"_mbctype", g_byte_kinds}, {"_mbcasemap", g_byte_cases},
    VP_ROW_AS("wctype", c_wctype), VP_ROW_AS("wctrans", c_wctrans), VP_ROW_AS("towctrans", c_towctrans), VP_ROW_AS("__toascii", to_ascii), VP_ROW_AS("iswascii", is_ascii), VP_ROW_AS("__iscsym", is_name<false>), VP_ROW_AS("__iscsymf", is_name<true>),
    VP_ROW_AS("__iswcsym", is_wide_name<false>), VP_ROW_AS("__iswcsymf", is_wide_name<true>), VP_ROW_AS("_iswcsym_l", is_wide_name<false>), VP_ROW_AS("_iswcsymf_l", is_wide_name<true>),
    VP_ROW_AS("_ecvt", e_digits), VP_ROW_AS("_fcvt", f_digits), VP_ROW_AS("_gcvt", g_digits), VP_ROW_AS("_ecvt_s", e_digits_to), VP_ROW_AS("_fcvt_s", f_digits_to), VP_ROW_AS("_gcvt_s", g_digits_to),
    VP_ROW_AS("_atodbl", number_from<double>), VP_ROW_AS("_atoflt", number_from<float>), VP_ROW_AS("_atoldbl", number_from<long double>),
    VP_ROW_AS("_memccpy", copy_until), VP_ROW_AS("_swab", swap_bytes), VP_ROW_AS("wmemmove_s", move_wide), BOTH("_strnset", "_wcsnset", set_most), BOTH("_strset_s", "_wcsset_s", set_all_checked), BOTH("_strnset_s", "_wcsnset_s", set_most_checked),
    VP_ROW_AS("_lfind", c_lfind), VP_ROW_AS("_lsearch", c_lsearch), VP_ROW_AS("_lfind_s", c_lfind_s), VP_ROW_AS("_lsearch_s", c_lsearch_s),
};
const Table kTable = table_of(kRows);

}

const Table* crt_bytes_table() { return &kTable; }

}
}
