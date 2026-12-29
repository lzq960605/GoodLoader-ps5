// Text and numbers in the C runtime: the printf and scanf families, strtol, strtod, _itoa and their kin, narrow and wide, with Microsoft's
// rules (long has 32 bits, %I64d, %ls, %S, what the _s functions do when a text does not fit).
#include <stdlib.h>

#include <type_traits>

#include "win_crt.h"

namespace vp {
namespace pe {
namespace {

template <class C> uint32_t unit(C c) { return sizeof(C) == 1 ? static_cast<uint8_t>(c) : static_cast<uint16_t>(c); }

enum class Size { Plain, Char, Short, Long, LongLong, Wide, Double };
template <class C> Size read_size(const C*& f) {
    switch (*f) {
    case 'h': return *++f == 'h' ? f++, Size::Char : Size::Short;
    case 'l': return *++f == 'l' ? f++, Size::LongLong : Size::Long;
    case 'L': return f++, Size::Double;
    case 'w': return f++, Size::Wide;
    case 'j': case 'z': case 't': return f++, Size::LongLong;
    case 'I':
        if (f[1] == '6' && f[2] == '4') return f += 3, Size::LongLong;
        if (f[1] == '3' && f[2] == '2') return f += 3, Size::Plain;
        return f++, Size::LongLong;
    default: return Size::Plain;
    }
}
void keep_integer(void* to, uint64_t v, Size size) { memcpy(to, &v, size == Size::LongLong ? 8 : size == Size::Char ? 1 : size == Size::Short ? 2 : 4); }
bool holds_wide(Size size, bool capital, bool wide_format) { return size == Size::Short ? false : size == Size::Long || size == Size::Wide ? true : capital != wide_format; }

struct Spec { bool left, plus, space, hash, zero; int width, precise; Size size; };
// "3$": the third argument, whatever came before
template <class C> bool read_place(const C*& f, const uint64_t* first, const uint64_t*& arg) {
    const C* p = f;
    uint32_t n = 0;
    while (*p >= '0' && *p <= '9' && n < 100) n = n * 10 + static_cast<uint32_t>(*p++ - '0');
    return n && *p == '$' && (f = p + 1, arg = first + n - 1, true);
}
template <class C> int read_count(const C*& f, const uint64_t* first, const uint64_t*& arg) {
    constexpr int kMost = 100000;
    if (*f == '*') {
        const uint64_t* from = nullptr;
        return read_place(++f, first, from) ? static_cast<int>(*from) : static_cast<int>(*arg++);
    }
    int v = 0;
    for (; *f >= '0' && *f <= '9'; f++) v = v < kMost ? v * 10 + (*f - '0') : v;
    return v;
}
template <class C> Spec read_spec(const C*& f, const uint64_t* first, const uint64_t*& arg) {
    Spec p{};
    p.precise = -1, read_place(f, first, arg);
    for (;; f++) {
        if (*f == '-') p.left = true;
        else if (*f == '+') p.plus = true;
        else if (*f == ' ') p.space = true;
        else if (*f == '#') p.hash = true;
        else if (*f == '0') p.zero = true;
        else break;
    }
    p.width = read_count(f, first, arg);
    if (p.width < 0) p.left = true, p.width = -p.width;
    if (*f == '.') f++, p.precise = read_count(f, first, arg);
    return p.size = read_size(f), p;
}

template <class C, class S> void put_text(Out<C>& out, const S* s, size_t n) {
    for (size_t i = 0; i < n;) {
        if constexpr (sizeof(C) == sizeof(S)) out.put(unit(s[i++]));
        else out.code(next_code(s, n, &i));
    }
}
template <class C, class S> void put_string(Out<C>& out, const S* s, size_t n, const Spec& p) {
    size_t units = n;
    if constexpr (sizeof(C) != sizeof(S)) { // the precision counts what is written, and no letter is cut in two
        Out<C> count{nullptr, 0, 0};
        const size_t all = n;
        for (size_t at = n = units = 0; at < all; n = at, units = count.n) {
            count.code(next_code(s, all, &at));
            if (p.precise >= 0 && count.n > static_cast<size_t>(p.precise)) break;
        }
    }
    const int64_t gap = p.width - static_cast<int64_t>(units);
    if (!p.left) out.fill(p.zero ? '0' : ' ', gap);
    put_text(out, s, n);
    if (p.left) out.fill(' ', gap);
}
template <class C, class S> void put_string(Out<C>& out, const S* s, const Spec& p) {
    if (!s) return put_string(out, "(null)", p);
    put_string(out, s, p.precise < 0 ? length(s) : length(s, static_cast<size_t>(p.precise)), p);
}
template <class C> void put_integer(Out<C>& out, uint64_t v, const char* sign, uint32_t base, bool capital, const Spec& p) {
    char digits[32], head[3] = {*sign, '\0', '\0'};
    int n = 0;
    const bool none = v == 0;
    for (; v || (!n && p.precise); v /= base) digits[n++] = (capital ? "0123456789ABCDEF" : "0123456789abcdef")[v % base];
    if (p.hash && base == 16 && !none) head[0] = '0', head[1] = capital ? 'X' : 'x';
    if (p.hash && base == 8 && !none && p.precise <= n) digits[n++] = '0';
    const int before = static_cast<int>(strlen(head));
    int zeros = p.precise > n ? p.precise - n : 0;
    if (p.zero && !p.left && p.precise < 0 && p.width > before + n) zeros = p.width - before - n;
    const int gap = p.width - before - zeros - n;
    if (!p.left) out.fill(' ', gap);
    for (const char* h = head; *h; h++) out.put(static_cast<uint8_t>(*h));
    out.fill('0', zeros);
    while (n) out.put(static_cast<uint8_t>(digits[--n]));
    if (p.left) out.fill(' ', gap);
}
// 1.5e+07 as msvcrt.dll writes it: 1.5e+007
void widen_exponent(char* text, int* n, const Spec& p) {
    char* e = text;
    while (*e && *e != 'e' && *e != 'E') e++;
    if (!*e || digit(e[2]) > 9 || digit(e[3]) > 9 || digit(e[4]) <= 9) return;
    memmove(e + 3, e + 2, strlen(e + 2) + 1), e[2] = '0', ++*n;
    if (*n <= p.width || (*n > p.width + 1)) return;
    if (*text == ' ') memmove(text, text + 1, static_cast<size_t>((*n)--));
    else if (text[*n - 1] == ' ') text[--*n] = '\0';
}
template <class C> void put_real(Out<C>& out, const uint64_t* bits, char how, const Spec& p, uint64_t options) {
    constexpr int kMostWidth = 400, kMostDigits = 340; // shortcut: a wider field or a longer fraction is cut to this
    char f[12] = "%", text[800];
    size_t at = 1;
    if (p.left) f[at++] = '-';
    if (p.plus) f[at++] = '+';
    if (p.space) f[at++] = ' ';
    if (p.hash) f[at++] = '#';
    if (p.zero) f[at++] = '0';
    memcpy(f + at, "*.*", 3), f[at + 3] = how, f[at + 4] = '\0';
    double v;
    memcpy(&v, bits, sizeof v);
    int n = snprintf(text, sizeof text, f, p.width < kMostWidth ? p.width : kMostWidth, p.precise < kMostDigits ? p.precise : kMostDigits, v);
    if (n < 0) return;
    if (n >= static_cast<int>(sizeof text) - 1) n = sizeof text - 2, text[n] = '\0';
    if (options & kThreeDigits && (how | 32) != 'a') widen_exponent(text, &n, p);
    put_text(out, text, static_cast<size_t>(n));
}
uint64_t cut(uint64_t v, Size size, bool sign) {
    const int away = size == Size::LongLong ? 0 : size == Size::Char ? 56 : size == Size::Short ? 48 : 32;
    return sign ? static_cast<uint64_t>(static_cast<int64_t>(v << away) >> away) : v << away >> away;
}

}

uint32_t next_code(const char* s, size_t n, size_t* at) {
    const uint8_t* const p = reinterpret_cast<const uint8_t*>(s) + *at;
    const size_t left = n - (*at)++;
    const uint32_t first = *p;
    const uint32_t more = first >= 0xc2 && first < 0xe0 ? 1 : first >= 0xe0 && first < 0xf0 ? 2 : first >= 0xf0 && first < 0xf5 ? 3 : 0;
    if (!more || more >= left) return first;
    uint32_t c = first & (0x3f >> more);
    for (uint32_t i = 1; i <= more; i++) {
        if ((p[i] & 0xc0) != 0x80) return first;
        c = c << 6 | (p[i] & 0x3f);
    }
    if ((more == 2 && (c < 0x800 || (c >= 0xd800 && c < 0xe000))) || (more == 3 && (c < 0x10000 || c > 0x10ffff))) return first;
    return *at += more, c;
}
uint32_t next_code(const wchar_t* s, size_t n, size_t* at) {
    const uint32_t c = unit(s[(*at)++]);
    if (c < 0xd800 || c >= 0xdc00 || *at == n || (unit(s[*at]) & 0xfc00) != 0xdc00) return c;
    return 0x10000 + ((c - 0xd800) << 10) + (unit(s[(*at)++]) - 0xdc00);
}

template <class C> void print(Out<C>& out, const C* f, const uint64_t* arg, uint64_t options) {
    constexpr bool kWideFormat = sizeof(C) > 1;
    const uint64_t* const first = arg;
    while (*f) {
        const C* const from = f;
        if (*f != '%') {
            while (*f && *f != '%') f++;
            put_text(out, from, static_cast<size_t>(f - from));
            continue;
        }
        const Spec p = read_spec(++f, first, arg);
        const uint32_t how = unit(*f);
        if (!how) return;
        f++;
        switch (how) {
        case '%': out.put('%'); break;
        case 'd': case 'i': {
            const int64_t v = static_cast<int64_t>(cut(*arg++, p.size, true));
            put_integer(out, v < 0 ? 0 - static_cast<uint64_t>(v) : static_cast<uint64_t>(v), v < 0 ? "-" : p.plus ? "+" : p.space ? " " : "", 10, false, p);
            break;
        }
        case 'u': put_integer(out, cut(*arg++, p.size, false), "", 10, false, p); break;
        case 'o': put_integer(out, cut(*arg++, p.size, false), "", 8, false, p); break;
        case 'x': case 'X': put_integer(out, cut(*arg++, p.size, false), "", 16, how == 'X', p); break;
        case 'p': put_integer(out, *arg++, "", 16, true, {p.left, false, false, false, false, p.width, 16, p.size}); break;
        case 'c': case 'C': {
            const uint64_t v = *arg++;
            const wchar_t wide = static_cast<wchar_t>(v);
            const char narrow = static_cast<char>(v);
            const Spec one = {p.left, false, false, false, false, p.width, -1, p.size};
            holds_wide(p.size, how == 'C', kWideFormat && options & kWideMeansWide) ? put_string(out, &wide, 1, one) : put_string(out, &narrow, 1, one);
            break;
        }
        case 's': case 'S': {
            const uint64_t v = *arg++;
            holds_wide(p.size, how == 'S', kWideFormat && options & kWideMeansWide) ? put_string(out, reinterpret_cast<const wchar_t*>(v), p) : put_string(out, reinterpret_cast<const char*>(v), p);
            break;
        }
        case 'Z': {
            const struct Counted { uint16_t bytes, room; const void* text; }* const s = reinterpret_cast<const Counted*>(*arg++);
            if (!s || !s->text) put_string(out, static_cast<const char*>(nullptr), p);
            else if (p.size == Size::Long || p.size == Size::Wide) put_string(out, static_cast<const wchar_t*>(s->text), s->bytes / 2u, p);
            else put_string(out, static_cast<const char*>(s->text), s->bytes, p);
            break;
        }
        case 'n': // refused, as on Windows, until the program allows it
            if (void* const to = crt_counts ? reinterpret_cast<void*>(*arg) : nullptr) keep_integer(to, out.n, p.size);
            arg++;
            break;
        case 'e': case 'E': case 'f': case 'F': case 'g': case 'G': case 'a': case 'A': put_real(out, arg++, static_cast<char>(how), p, options); break;
        default: put_text(out, from, static_cast<size_t>(f - from));
        }
    }
}
template <class C> int print_to(uint64_t options, C* out, size_t cap, const C* f, const uint64_t* args) {
    if (!f || (!out && cap)) return crt_fail(kInvalid), -1;
    Out<C> o{out, cap, 0};
    print(o, f, args, options);
    if (o.n > INT32_MAX) return -1;
    const int n = static_cast<int>(o.n);
    if (!out) return n;
    if (o.n < cap) out[n] = 0;
    else if (options & kStandard && cap) out[cap - 1] = 0;
    return o.n <= cap || options & kStandard ? n : -1;
}
template <class C> int print_checked(uint64_t options, C* out, size_t cap, size_t most, const C* f, const uint64_t* args) {
    if (!f || !out || !cap) return crt_fail(kInvalid), -1;
    Out<C> o{out, cap, 0};
    print(o, f, args, options);
    if (o.n < cap && o.n <= most) return out[o.n] = 0, static_cast<int>(o.n);
    if (most == kCutToFit || most < cap) return out[most < cap ? most : cap - 1] = 0, -1;
    return out[0] = 0, crt_fail(kOutOfRange), -1;
}

namespace {

template <class C> struct In {
    const C* s;
    size_t n, at;
    int32_t look() const { return at < n && s[at] ? static_cast<int32_t>(unit(s[at])) : -1; }
    void spaces() { while (is_space(look())) at++; }
};
struct Integer { uint64_t v; bool any, minus, over; };
// base 0 tells 0x10 and 010 apart from 10. Nothing is taken when there is no number.
template <class C> Integer read_integer(In<C>& in, uint32_t base, size_t most) {
    Integer r{};
    In<C> i = in;
    if (most < i.n - i.at) i.n = i.at + most;
    if (i.look() == '-' || i.look() == '+') r.minus = i.s[i.at++] == '-';
    if ((base == 0 || base == 16) && i.look() == '0' && i.n - i.at > 2 && (i.s[i.at + 1] | 32) == 'x' && digit(i.s[i.at + 2]) < 16) i.at += 2, base = 16;
    if (base == 0) base = i.look() == '0' ? 8 : 10;
    for (uint32_t d; i.look() >= 0 && (d = digit(i.look())) < base; i.at++, r.any = true) r.over = r.over || __builtin_mul_overflow(r.v, base, &r.v) || __builtin_add_overflow(r.v, d, &r.v);
    if (r.any) in.at = i.at;
    return r;
}
template <class R, class C> R to_integer(const C* s, C** end, int base) {
    if (!s || base < 0 || base == 1 || base > 36) return crt_fail(kInvalid), R{};
    constexpr bool kSigned = std::is_signed_v<R>;
    constexpr uint64_t kMost = kSigned ? ~0ull >> (65 - 8 * sizeof(R)) : ~0ull >> (64 - 8 * sizeof(R));
    In<C> in{s, kCutToFit, 0};
    in.spaces();
    const Integer i = read_integer(in, static_cast<uint32_t>(base), kCutToFit);
    if (end) *end = const_cast<C*>(i.any ? s + in.at : s);
    const uint64_t limit = kMost + (kSigned && i.minus);
    if (i.over || i.v > limit) return crt_fail(kOutOfRange), static_cast<R>(kSigned && i.minus ? 0 - limit : limit);
    return static_cast<R>(i.minus ? 0 - i.v : i.v);
}
template <class R, class C> R plain_integer(const C* s) { return to_integer<R, C>(s, nullptr, 10); }

// Too large or too small is told, for std::stod asks.
double checked(double v, const char* s) {
    while (is_space(*s) || *s == '-' || *s == '+') s++;
    const bool hexadecimal = *s == '0' && (s[1] | 32) == 'x';
    bool any = false;
    for (const char* p = s + 2 * hexadecimal; *p == '.' || digit(*p) < (hexadecimal ? 16u : 10u); p++) any = any || (*p != '0' && *p != '.');
    if (any && (v == 0 || __builtin_isinf(v))) crt_fail(kOutOfRange);
    return v;
}
double real_of(const char* s, char** end) { return checked(strtod(s, end), s); }
double real_of(const wchar_t* s, wchar_t** end) {
    char text[1200], *stop;
    size_t n = 0;
    for (; s[n] && unit(s[n]) < 128 && n + 1 < sizeof text; n++) text[n] = static_cast<char>(s[n]);
    text[n] = '\0';
    const double v = checked(strtod(text, &stop), text);
    if (end) *end = const_cast<wchar_t*>(s) + (stop - text);
    return v;
}
template <class C> double to_double(const C* s, C** end) { return real_of(s, end); }
float wide_strtof(const wchar_t* s, wchar_t** end) {
    const double v = real_of(s, end);
    const float f = static_cast<float>(v);
    if (__builtin_isinf(f) || (!(f < 0) && !(f > 0) && (v < 0 || v > 0))) crt_fail(kOutOfRange);
    return f;
}
float strtof_(const char* s, char** end) { const float v = strtof(s, end); return checked(static_cast<double>(v), s), v; }
template <class C> double plain_double(const C* s) { return real_of(s, nullptr); }

template <class T, class C> C* from_integer(T v, C* out, int base) {
    char digits[66];
    int n = 0;
    const bool minus = base == 10 && v < T(0);
    uint64_t left = minus ? 0 - static_cast<uint64_t>(v) : sizeof(T) == 4 ? static_cast<uint32_t>(v) : static_cast<uint64_t>(v);
    do digits[n++] = "0123456789abcdefghijklmnopqrstuvwxyz"[left % static_cast<uint32_t>(base)]; while (left /= static_cast<uint32_t>(base));
    if (minus) digits[n++] = '-';
    C* to = out;
    while (n) *to++ = static_cast<C>(digits[--n]);
    return *to = 0, out;
}
template <class T, class C> int from_integer_checked(T v, C* out, size_t cap, int base) {
    if (!out || !cap || base < 2 || base > 36) return crt_fail(kInvalid);
    C text[66];
    from_integer(v, text, base);
    const size_t n = length(text);
    if (n >= cap) return out[0] = 0, crt_fail(kOutOfRange);
    return memcpy(out, text, (n + 1) * sizeof *out), 0;
}

// [a-z^] of a format: from behind the bracket (and the ^) to the closing one
template <class C> bool in_set(const C* set, const C* end, int32_t c) {
    for (; set < end; set++) {
        if (set + 2 < end && set[1] == '-') {
            if (static_cast<uint32_t>(c) - unit(*set) <= unit(set[2]) - unit(*set)) return true;
            set += 2;
        } else if (static_cast<uint32_t>(c) == unit(*set)) return true;
    }
    return false;
}
void keep_unit(void* to, bool wide, size_t at, uint32_t c) { wide ? void(static_cast<wchar_t*>(to)[at] = static_cast<wchar_t>(c)) : void(static_cast<char*>(to)[at] = static_cast<char>(c)); }

}

template <class C> int scan(uint64_t options, const C* s, size_t n, const C* f, const uint64_t* arg, size_t* used) {
    if (!s || !f) return crt_fail(kInvalid), -1;
    In<C> in{s, n, 0};
    int got = 0;
    bool any = false;
    const auto finish = [&](bool at_end) { return used ? *used = in.at : 0, at_end && !any ? -1 : got; };
    while (*f) {
        if (is_space(unit(*f))) { in.spaces(), f++; continue; }
        if (*f != '%' || f[1] == '%') {
            if (*f == '%') f++, in.spaces();
            if (in.look() != static_cast<int32_t>(unit(*f))) return finish(in.look() < 0);
            in.at++, f++;
            continue;
        }
        const bool skip = *++f == '*';
        f += skip;
        size_t most = 0;
        for (; *f >= '0' && *f <= '9'; f++) most = most * 10 + static_cast<size_t>(*f - '0');
        const Size size = read_size(f);
        const uint32_t how = unit(*f);
        if (!how) break;
        f++;
        void* const to = skip ? nullptr : reinterpret_cast<void*>(*arg++);
        const bool one = how == 'c' || how == 'C', set = how == '[', text = one || set || how == 's' || how == 'S';
        const size_t room = text && to && options & kSizesGiven ? static_cast<uint32_t>(*arg++) : kCutToFit;
        if (how == 'n') { if (to) keep_integer(to, in.at, size); continue; }
        if (!one && !set) in.spaces();
        if (in.look() < 0) return finish(true);
        const size_t limit = most ? most : one ? 1 : kCutToFit;
        if (text) {
            const bool wide = holds_wide(size, how == 'C' || how == 'S', sizeof(C) > 1 && options & kScanWideMeansWide), others = set && *f == '^';
            const C *const first = f += others, *last = first;
            if (set) {
                last += *last == ']';
                while (*last && *last != ']') last++;
                f = *last ? last + 1 : last;
            }
            size_t k = 0, kept = 0; // units read, units written: they differ between UTF-8 and UTF-16
            for (int32_t c; k < limit && (c = in.look()) >= 0 && (one || (set ? in_set(first, last, c) != others : !is_space(c)));) {
                uint32_t units[4], n = 1;
                size_t next = in.at + 1;
                units[0] = static_cast<uint32_t>(c);
                if (wide != (sizeof(C) > 1)) {
                    const uint32_t code = next_code(in.s, in.n, &(next = in.at));
                    char b[4];
                    wchar_t w[4];
                    Out<char> narrow{b, 4, 0};
                    Out<wchar_t> broad{w, 4, 0};
                    wide ? broad.code(code) : narrow.code(code), n = static_cast<uint32_t>(wide ? broad.n : narrow.n);
                    for (uint32_t i = 0; i < n; i++) units[i] = wide ? unit(w[i]) : unit(b[i]);
                }
                k += next - in.at, in.at = next;
                if (!to) continue;
                if (kept + n - 1 + !one >= room) return room ? keep_unit(to, wide, 0, 0) : void(), finish(false); // too small, and the function knows it
                for (uint32_t i = 0; i < n; i++) keep_unit(to, wide, kept++, units[i]);
            }
            if (!k || (one && k < limit)) return finish(in.look() < 0 && !k);
            if (to && !one) keep_unit(to, wide, kept, 0);
        } else if (strchr("diuoxXp", static_cast<int>(how))) {
            const Integer i = read_integer(in, how == 'i' ? 0 : how == 'o' ? 8 : how == 'd' || how == 'u' ? 10 : 16, limit);
            if (!i.any) return finish(false);
            if (to) keep_integer(to, i.minus ? 0 - i.v : i.v, how == 'p' ? Size::LongLong : size);
        } else if (strchr("eEfFgGaA", static_cast<int>(how))) {
            char number[128], *end;
            size_t k = 0;
            for (; k + 1 < sizeof number && k < limit && in.at + k < in.n && unit(in.s[in.at + k]) > ' ' && unit(in.s[in.at + k]) < 127; k++) number[k] = static_cast<char>(in.s[in.at + k]);
            number[k] = '\0';
            const double v = strtod(number, &end);
            if (end == number) return finish(false);
            in.at += static_cast<size_t>(end - number);
            const float small = static_cast<float>(v);
            if (to) size == Size::Long || size == Size::Double ? memcpy(to, &v, sizeof v) : memcpy(to, &small, sizeof small);
        } else {
            return finish(false);
        }
        any = true, got += to != nullptr;
    }
    return finish(false);
}

template void print(Out<char>&, const char*, const uint64_t*, uint64_t);
template void print(Out<wchar_t>&, const wchar_t*, const uint64_t*, uint64_t);
template int print_to(uint64_t, char*, size_t, const char*, const uint64_t*);
template int print_to(uint64_t, wchar_t*, size_t, const wchar_t*, const uint64_t*);
template int print_checked(uint64_t, char*, size_t, size_t, const char*, const uint64_t*);
template int print_checked(uint64_t, wchar_t*, size_t, size_t, const wchar_t*, const uint64_t*);
template int scan(uint64_t, const char*, size_t, const char*, const uint64_t*, size_t*);
template int scan(uint64_t, const wchar_t*, size_t, const wchar_t*, const uint64_t*, size_t*);

namespace {

template <class C> int common_print(uint64_t options, C* out, uint64_t cap, const C* f, void*, const uint64_t* args) { return print_to(options, out, cap, f, args); }
template <class C> int common_print_s(uint64_t options, C* out, uint64_t cap, const C* f, void*, const uint64_t* args) { return print_checked(options, out, cap, cap, f, args); }
template <class C> int common_print_n(uint64_t options, C* out, uint64_t cap, uint64_t most, const C* f, void*, const uint64_t* args) { return print_checked(options, out, cap, most, f, args); }
template <class C> int common_scan(uint64_t options, const C* s, uint64_t n, const C* f, void*, const uint64_t* args) { return scan<C>(options, s, n, f, args, nullptr); }

using N = char;
using W = wchar_t;
const Row kRows[] = {
    VP_ROW_AS("__stdio_common_vsprintf", common_print<N>), VP_ROW_AS("__stdio_common_vswprintf", common_print<W>), VP_ROW_AS("__stdio_common_vsprintf_s", common_print_s<N>), VP_ROW_AS("__stdio_common_vswprintf_s", common_print_s<W>),
    VP_ROW_AS("__stdio_common_vsprintf_p", common_print_s<N>), VP_ROW_AS("__stdio_common_vswprintf_p", common_print_s<W>), VP_ROW_AS("__stdio_common_vsnprintf_s", common_print_n<N>), VP_ROW_AS("__stdio_common_vsnwprintf_s", common_print_n<W>),
    VP_ROW_AS("__stdio_common_vsscanf", common_scan<N>), VP_ROW_AS("__stdio_common_vswscanf", common_scan<W>),
#define BOTH(n, w, f, ...) VP_ROW_AS(n, (f<__VA_ARGS__, N>)), VP_ROW_AS(w, (f<__VA_ARGS__, W>))
    BOTH("strtol", "wcstol", to_integer, int32_t), BOTH("strtoul", "wcstoul", to_integer, uint32_t), BOTH("strtoll", "wcstoll", to_integer, int64_t), BOTH("strtoull", "wcstoull", to_integer, uint64_t),
    BOTH("strtoimax", "wcstoimax", to_integer, int64_t), BOTH("strtoumax", "wcstoumax", to_integer, uint64_t), BOTH("_strtoi64", "_wcstoi64", to_integer, int64_t), BOTH("_strtoui64", "_wcstoui64", to_integer, uint64_t),
    BOTH("atoi", "_wtoi", plain_integer, int32_t), BOTH("atol", "_wtol", plain_integer, int32_t), BOTH("atoll", "_wtoll", plain_integer, int64_t), BOTH("_atoi64", "_wtoi64", plain_integer, int64_t),
    VP_ROW_AS("strtod", to_double<N>), VP_ROW_AS("wcstod", to_double<W>), VP_ROW_AS("strtold", to_double<N>), VP_ROW_AS("wcstold", to_double<W>),
    VP_ROW_AS("strtof", strtof_), VP_ROW_AS("wcstof", wide_strtof),
    VP_ROW_AS("atof", plain_double<N>), VP_ROW_AS("_wtof", plain_double<W>),
    BOTH("_itoa", "_itow", from_integer, int32_t), BOTH("_ltoa", "_ltow", from_integer, int32_t), BOTH("_ultoa", "_ultow", from_integer, uint32_t), BOTH("_i64toa", "_i64tow", from_integer, int64_t), BOTH("_ui64toa", "_ui64tow", from_integer, uint64_t),
    BOTH("_itoa_s", "_itow_s", from_integer_checked, int32_t), BOTH("_ltoa_s", "_ltow_s", from_integer_checked, int32_t), BOTH("_ultoa_s", "_ultow_s", from_integer_checked, uint32_t),
    BOTH("_i64toa_s", "_i64tow_s", from_integer_checked, int64_t), BOTH("_ui64toa_s", "_ui64tow_s", from_integer_checked, uint64_t),
};
const Table kTable = table_of(kRows);

}

const Table* stdio_table() { return &kTable; }

}
}
