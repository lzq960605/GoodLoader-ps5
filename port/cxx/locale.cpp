// Locales and their facets: letters, code conversion, numbers and time as text.
#include "std.h"

namespace std {

template <class C> locale::id numpunct<C>::id;
template <class C> locale::id collate<C>::id;

// ---- the locale itself
int locale::id::_Id_cnt;
locale::_Locimp* locale::_Locimp::_Clocptr;
static locale::_Locimp* g_now; // the one std::locale::global has set
alignas(locale) static char g_classic[sizeof(locale)];

locale::_Locimp::_Locimp(bool transparent) : facet(1), _Facetvec(nullptr), _Facetcount(0), _Catmask(0), _Xparent(transparent), _Name("*") {}
locale::_Locimp::_Locimp(const _Locimp& o) : facet(1), _Facetvec(nullptr) { take(o); }
void locale::_Locimp::take(const _Locimp& o) {
    _Facetcount = o._Facetcount, _Catmask = o._Catmask, _Xparent = o._Xparent, _Name = o._Name;
    if (!_Facetcount) return;
    _Facetvec = static_cast<facet**>(operator new(_Facetcount * sizeof *_Facetvec));
    for (size_t i = 0; i < _Facetcount; i++)
        if ((_Facetvec[i] = o._Facetvec[i])) _Facetvec[i]->_Incref();
}
locale::_Locimp::~_Locimp() noexcept { drop(); }
void locale::_Locimp::drop() {
    for (size_t i = 0; i < _Facetcount; i++)
        if (_Facetvec[i]) delete _Facetvec[i]->_Decref();
    free(_Facetvec), _Facetvec = nullptr, _Facetcount = 0;
}
void locale::_Locimp::_Locimp_Addfac(_Locimp* self, facet* f, size_t which) {
    if (which >= self->_Facetcount) {
        const size_t n = which < 40 ? 40 : which + 1;
        facet** const more = static_cast<facet**>(operator new(n * sizeof *more));
        memset(more, 0, n * sizeof *more);
        if (self->_Facetcount) memcpy(more, self->_Facetvec, self->_Facetcount * sizeof *more);
        free(self->_Facetvec);
        self->_Facetvec = more, self->_Facetcount = n;
    }
    f->_Incref();
    if (facet* const was = self->_Facetvec[which]) delete was->_Decref();
    self->_Facetvec[which] = f;
}
locale::_Locimp* locale::_Init(bool counted) {
    if (!g_now) {
        constexpr int kAll = 0x3f;
        g_now = _Locimp::_Clocptr = new _Locimp;
        g_now->_Catmask = kAll, g_now->_Name = "C";
        g_now->_Incref(), new (g_classic) locale(g_now); // that one stays for ever
    }
    if (counted) g_now->_Incref();
    return g_now;
}
locale::_Locimp* locale::_Getgloballocale() { return g_now; }
void locale::_Setgloballocale(void* p) { g_now = static_cast<_Locimp*>(p); }
const locale& locale::classic() { return _Init(), *reinterpret_cast<const locale*>(g_classic); }
locale locale::empty() { return locale(_Locimp::_New_Locimp(true)); }
locale locale::global(const locale& l) {
    locale was;
    if (g_now != l._Ptr) delete g_now->_Decref(), g_now = l._Ptr, g_now->_Incref();
    return was;
}

constexpr unsigned kUtf8 = 65001, kMostBytes = 4;
_Ctypevec _Locinfo::_Getctype() const { return {kUtf8, __pctype_func(), 0, nullptr}; }
_Cvtvec _Locinfo::_Getcvt() const { return {kUtf8, kMostBytes, 0, {}}; }

locale::id ctype<char>::id, codecvt<char, char, _Mbstatet>::id;
const size_t ctype<char>::table_size;

// ---- UTF-8 outside, UTF-16 or UTF-32 inside. Letters are taken whole; what stops in the middle of one is "partial".
static int letter_size(unsigned char c) { return c < 0x80 ? 1 : c < 0xc2 ? 0 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : c < 0xf5 ? 4 : 0; }
static int decode(const char* s, const char* end, char32_t& c) { // the size, 0 = no letter, -1 = goes on behind the end
    const int n = letter_size(static_cast<unsigned char>(*s));
    c = static_cast<unsigned char>(*s) & (n > 1 ? 0x7fu >> n : 0x7fu);
    for (int i = 1; i < n; i++) {
        if (s + i == end) return -1;
        if ((s[i] & 0xc0) != 0x80) return 0;
        c = c << 6 | (static_cast<unsigned char>(s[i]) & 0x3f);
    }
    return (n == 3 && (c < 0x800 || (c >= 0xd800 && c < 0xe000))) || (n == 4 && (c < 0x10000 || c > kLastLetter)) ? 0 : n;
}
static int encode(char32_t c, char* out) {
    if (c < 0x80) return *out = static_cast<char>(c), 1;
    const int n = c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
    for (int i = n - 1; i > 0; i--, c >>= 6) out[i] = static_cast<char>(0x80 | (c & 0x3f));
    return *out = static_cast<char>((0xf00u >> n & 0xff) | c), n;
}
constexpr char32_t kMark = 0xfeff; // at the beginning of a text
// File streams convert one unit at a time. Of a letter with two units in UTF-16 the second waits in the state, and with it the last byte of the letter in the file.
template <class C, class B, class S> int codecvt<C, B, S>::do_in(_Mbstatet& st, const char* s, const char* end, const char*& mid, C* to, C* to_end, C*& to_mid) const {
    int answer = ok;
    while (s != end && to != to_end) {
        char32_t c;
        if (st._Wchar) { *to++ = static_cast<C>(st._Wchar), st._Wchar = 0, s++; continue; }
        const int n = decode(s, end, c);
        if (n <= 0) { answer = n ? partial : error; break; }
        if (c > _How.most()) { answer = error; break; }
        const bool first = !st._State;
        st._State = 1, s += n;
        if (first && c == kMark && _How.mode() & _Consume_header) continue;
        if (sizeof(C) == 2 && c >= 0x10000) st._Wchar = 0xdc00 + (c & 0x3ff), c = 0xd7c0 + (c >> 10), s--;
        *to++ = static_cast<C>(c);
    }
    return mid = s, to_mid = to, answer == ok && s != end ? partial : answer;
}
template <class C, class B, class S> int codecvt<C, B, S>::do_out(_Mbstatet& st, const C* s, const C* end, const C*& mid, char* to, char* to_end, char*& to_mid) const {
    int answer = ok;
    if (s != end && !st._State && _How.mode() & _Generate_header) {
        if (to_end - to < 3) return mid = s, to_mid = to, partial;
        to += encode(kMark, to);
    }
    if (s != end) st._State = 1;
    for (; s != end; s++) {
        char32_t c = static_cast<char32_t>(*s);
        const bool high = sizeof(C) == 2 && c >= 0xd800 && c < 0xdc00, low = sizeof(C) == 2 && c >= 0xdc00 && c < 0xe000;
        if (low != (st._Wchar != 0)) { answer = error; break; }
        if (high) { st._Wchar = c; continue; }
        if (low) c = ((st._Wchar - 0xd7c0) << 10) + (c - 0xdc00);
        if (c > _How.most()) { answer = error; break; }
        char letter[4];
        const int n = encode(c, letter);
        if (to_end - to < n) { answer = partial; break; }
        memcpy(to, letter, static_cast<size_t>(n)), to += n, st._Wchar = 0;
    }
    return mid = s, to_mid = to, answer;
}
template <class C, class B, class S> int codecvt<C, B, S>::do_length(_Mbstatet&, const char* s, const char* end, size_t n) const {
    const char* const from = s;
    while (n && s != end) {
        char32_t c;
        const int size = decode(s, end, c);
        const size_t units = sizeof(C) == 2 && c >= 0x10000 ? 2 : 1;
        if (size <= 0 || n < units) break;
        s += size, n -= units;
    }
    return static_cast<int>(s - from);
}

// ---- numbers to text
static size_t print(char* out, size_t room, const char* f, const void* args) {
    constexpr uint64_t kStandard = 2;
    const int n = __stdio_common_vsprintf(kStandard, out, room, f, nullptr, args);
    return n < 0 ? 0 : smaller(static_cast<size_t>(n), room - 1);
}
// t holds n signs: `head` of them are a sign or 0x, up to `whole` are digits that may be grouped. Then the filling, where the stream wants it.
template <class C, class I> static I put_digits(I to, ios_base& s, C fill, const char* t, size_t n, size_t head, size_t whole) {
    const numpunct<C>& p = use_facet<numpunct<C>>(s.getloc());
    const text groups = p.grouping();
    constexpr size_t kMost = 1200;
    C out[kMost];
    size_t k = kMost;
    const auto put = [&](C c) { if (k) out[--k] = c; };
    const auto widen = [&](char c) { return c == '.' ? p.decimal_point() : static_cast<C>(static_cast<unsigned char>(c)); };
    for (size_t i = n; i > whole; i--) put(widen(t[i - 1])); // from the end, as the groups are counted
    size_t group = 0, left = groups.size() && groups.data()[0] > 0 ? static_cast<size_t>(groups.data()[0]) : ~size_t{0};
    for (size_t i = whole; i > head; i--) {
        if (!left) {
            put(p.thousands_sep());
            if (group + 1 < groups.size()) group++;
            left = groups.data()[group] > 0 && groups.data()[group] < 127 ? static_cast<size_t>(groups.data()[group]) : ~size_t{0};
        }
        put(static_cast<C>(static_cast<unsigned char>(t[i - 1]))), left--;
    }
    for (size_t i = head; i > 0; i--) put(static_cast<C>(static_cast<unsigned char>(t[i - 1])));
    const size_t size = kMost - k, width = s.width() > 0 ? static_cast<size_t>(s.width()) : 0;
    size_t gap = width > size ? width - size : 0, at = k;
    const int side = s.flags() & ios_base::adjustfield;
    s.width(0);
    if (side == ios_base::internal) for (size_t i = 0; i < head; i++) to.put(out[at++]);
    if (side != ios_base::left) for (; gap; gap--) to.put(fill);
    while (at < kMost) to.put(out[at++]);
    for (; gap; gap--) to.put(fill);
    return to;
}
static size_t head_of(const char* t, size_t n) { // a sign and 0x stand before the digits
    size_t head = n && (*t == '-' || *t == '+');
    return n > head + 1 && t[head] == '0' && (t[head + 1] | 32) == 'x' ? head + 2 : head;
}
template <class C, class I> I num_put<C, I>::_Iput(I to, ios_base& s, C fill, char* t, size_t n) const { return put_digits(to, s, fill, t, n, head_of(t, n), n); }
template <class C, class I> I num_put<C, I>::_Fput(I to, ios_base& s, C fill, const char* t, size_t n) const {
    const size_t head = head_of(t, n);
    size_t whole = head;
    while (whole < n && t[whole] >= '0' && t[whole] <= '9') whole++;
    return put_digits(to, s, fill, t, n, head, whole);
}
template <class C, class I> char* num_put<C, I>::_Ifmt(char* f, const char* kind, int flags) const { // kind: "ld", "llu" ..; the base in the flags takes the place of its last letter
    char* p = f;
    const int base = flags & ios_base::basefield;
    *p++ = '%';
    if (flags & ios_base::showpos) *p++ = '+';
    if (flags & ios_base::showbase) *p++ = '#';
    if (kind[0] != 'l' || kind[1] != 'l') *p++ = kind[0];
    else *p++ = 'l', *p++ = 'l', kind++;
    return *p++ = base == ios_base::oct ? 'o' : base != ios_base::hex ? kind[1] : flags & ios_base::uppercase ? 'X' : 'x', *p = 0, f;
}
template <class C, class I> char* num_put<C, I>::_Ffmt(char* f, char size, int flags) const {
    char* p = f;
    const int kind = flags & ios_base::floatfield;
    const bool up = flags & ios_base::uppercase;
    *p++ = '%';
    if (flags & ios_base::showpos) *p++ = '+';
    if (flags & ios_base::showpoint) *p++ = '#';
    *p++ = '.', *p++ = '*';
    if (size) *p++ = size;
    return *p++ = kind == ios_base::fixed ? (up ? 'F' : 'f') : kind == ios_base::scientific ? (up ? 'E' : 'e') : kind == ios_base::floatfield ? (up ? 'A' : 'a') : up ? 'G' : 'g', *p = 0, f;
}
template <class C, class I> I num_put<C, I>::do_put(I to, ios_base& s, C fill, bool v) const {
    if (!(s.flags() & ios_base::boolalpha)) return do_put(to, s, fill, static_cast<long>(v));
    const basic_text<C> name = use_facet<numpunct<C>>(s.getloc()).name_of(v);
    size_t gap = s.width() > static_cast<int64_t>(name.size()) ? static_cast<size_t>(s.width()) - name.size() : 0;
    s.width(0);
    if ((s.flags() & ios_base::adjustfield) != ios_base::left) for (; gap; gap--) to.put(fill);
    for (size_t i = 0; i < name.size(); i++) to.put(name.data()[i]);
    for (; gap; gap--) to.put(fill);
    return to;
}
#define WHOLE(V, kind) \
    template <class C, class I> I num_put<C, I>::do_put(I to, ios_base& s, C fill, V v) const { \
        char f[12], t[64]; \
        return _Iput(to, s, fill, t, print(t, sizeof t, _Ifmt(f, kind, s.flags()), &v)); \
    }
WHOLE(long, "ld") WHOLE(unsigned long, "lu") WHOLE(long long, "lld") WHOLE(unsigned long long, "llu")
#undef WHOLE
template <class C, class I> I num_put<C, I>::do_put(I to, ios_base& s, C fill, double v) const {
    char f[12], t[1100];
    const bool hexadecimal = (s.flags() & ios_base::floatfield) == ios_base::floatfield; // all of it, whatever the precision
    const struct { int64_t precision; double v; } args = {hexadecimal ? 13 : s.precision() < 700 ? s.precision() : 700, v};
    return _Fput(to, s, fill, t, print(t, sizeof t, _Ffmt(f, 0, s.flags()), &args));
}
template <class C, class I> I num_put<C, I>::do_put(I to, ios_base& s, C fill, long double v) const { return do_put(to, s, fill, static_cast<double>(v)); }
template <class C, class I> I num_put<C, I>::do_put(I to, ios_base& s, C fill, const void* v) const {
    char t[24];
    const size_t n = print(t, sizeof t, "%p", &v);
    return put_digits(to, s, fill, t, n, 0, 0);
}

// ---- text to numbers. What is taken from the stream is what can be a part of the number; a wrong one is 0 and failbit, one too large the largest.
template <class C, class I> static bool take(I& from, const I& end, char a, char b, char* out) {
    if (from.equal(end)) return false;
    const C c = *from;
    if (c != static_cast<C>(a) && c != static_cast<C>(b)) return false;
    return *out = static_cast<char>(c), ++from, true;
}
template <class C> static int place_in(const char* set, int n, C c) { while (n-- > 0) if (static_cast<C>(set[n]) == c) return n; return -1; } // -1 = not there
// A whole number as text: sign and digits without separators and without 0x; the base it is written in.
template <class C, class I> int num_get<C, I>::_Getifld(char* t, I& from, I& end, int flags, const locale& l) const {
    static const char _Src[] = "0123456789ABCDEFabcdef-+Xx";
    const numpunct<C>& p = use_facet<numpunct<C>>(l);
    const bool groups = p.grouping().size() != 0;
    const C comma = p.thousands_sep();
    const int asked = flags & ios_base::basefield;
    int base = asked == ios_base::oct ? 8 : asked == ios_base::hex ? 16 : asked == 0 ? 0 : 10;
    constexpr size_t kMost = 31; // as large as the room of the real one
    size_t n = take<C>(from, end, '-', '+', t);
    const size_t sign = n;
    bool any = false;
    char c;
    if ((base == 0 || base == 16) && take<C>(from, end, '0', '0', &c)) {
        if (take<C>(from, end, 'x', 'X', &c)) base = 16;
        else any = true, base = base ? base : 8;
    }
    if (base == 0) base = 10;
    for (; !from.equal(end); ++from) {
        const C u = *from;
        if (groups && any && u == comma) continue;
        const int at = place_in(_Src, 22, u), d = at > 15 ? at - 6 : at;
        if (d < 0 || d >= base) break;
        any = true;
        if (n == sign && !d) continue; // zeros in front
        if (n < kMost) t[n++] = static_cast<char>(u);
        else t[sign] = 'f', t[sign + 1] = 'f'; // far too large: stays so
    }
    if (any && n == sign) t[n++] = '0';
    return t[any ? n : 0] = 0, base;
}
template <class V> static void read_whole(const char* t, int base, int& state, V& v) {
    constexpr bool kSigned = V(-1) < V(1);
    constexpr uint64_t kMost = kSigned ? ~uint64_t{0} >> (65 - 8 * sizeof(V)) : ~uint64_t{0} >> (64 - 8 * sizeof(V));
    const bool minus = *t == '-';
    if (!*t) return v = 0, void(state |= ios_base::failbit);
    uint64_t sum = 0;
    bool over = false;
    for (t += minus || *t == '+'; *t; t++) {
        const uint64_t d = static_cast<uint64_t>(*t <= '9' ? *t - '0' : (*t | 32) - 'a' + 10);
        over = over || d >= static_cast<uint64_t>(base) || __builtin_mul_overflow(sum, static_cast<uint64_t>(base), &sum) || __builtin_add_overflow(sum, d, &sum);
    }
    const uint64_t limit = kMost + (kSigned && minus);
    if (over || sum > limit) v = static_cast<V>(kSigned && minus ? 0 - limit : limit), state |= ios_base::failbit;
    else v = static_cast<V>(minus ? 0 - sum : sum);
}
constexpr size_t kRealRoom = 800;
// A real as text, with a point for whatever the locale has; the answer is what stands behind the digits that did not fit, as a power of ten.
template <class C, class I> static int real_field(char* t, I& from, I& end, const locale& l, const char* set, int digits, const char* power) {
    const numpunct<C>& p = use_facet<numpunct<C>>(l);
    const bool groups = p.grouping().size() != 0;
    const C comma = p.thousands_sep(), point = p.decimal_point();
    size_t n = take<C>(from, end, '-', '+', t);
    int cut = 0;
    bool any = false;
    const auto read = [&](bool grouped) {
        for (int d; !from.equal(end); ++from) {
            if (grouped && groups && any && *from == comma) continue;
            if ((d = place_in(set, digits, *from)) < 0) return;
            any = true;
            if (n < kRealRoom - 32) t[n++] = set[d];
            else cut += grouped;
        }
    };
    if (digits > 10) { // with 0x in front or without
        char c;
        t[n++] = '0', t[n++] = 'x';
        any = take<C>(from, end, '0', '0', &c) && !take<C>(from, end, 'x', 'X', &c);
    }
    read(true);
    if (!from.equal(end) && *from == point) ++from, t[n++] = '.', read(false);
    if (any && take<C>(from, end, power[0], power[1], t + n)) {
        n++, any = false;
        n += take<C>(from, end, '-', '+', t + n);
        const size_t room = n + 8;
        for (int d; !from.equal(end) && (d = place_in(set, 10, *from)) >= 0; ++from) if (any = true; n < room) t[n++] = set[d];
    }
    return t[any ? n : 0] = 0, digits > 10 ? cut * 4 : cut;
}
template <class C, class I> int num_get<C, I>::_Getffld(char* t, I& from, I& end, ios_base& s, int* exponent) const {
    static const char _Src[] = "0123456789-+Ee";
    if ((s.flags() & ios_base::floatfield) == ios_base::floatfield) return _Getffldx(t, from, end, s, exponent);
    return real_field<C>(t, from, end, s.getloc(), _Src, 10, "eE");
}
template <class C, class I> int num_get<C, I>::_Getffldx(char* t, I& from, I& end, ios_base& s, int* exponent) const { // 0x1.8p+3
    static const char _Src[] = "0123456789ABCDEFabcdef-+XxPp";
    if (exponent) *exponent = 0; // stands in the text
    return real_field<C>(t, from, end, s.getloc(), _Src, 22, "pP");
}
template <class C, class I> static void note_end(const I& from, const I& end, int& state) { if (from.equal(end)) state |= ios_base::eofbit; }
template <class C, class I> I num_get<C, I>::do_get(I from, I end, ios_base& s, int& state, bool& v) const {
    if (!(s.flags() & ios_base::boolalpha)) {
        char t[40];
        long n = 0;
        read_whole(t, _Getifld(t, from, end, s.flags(), s.getloc()), state, n), note_end<C>(from, end, state);
        v = n != 0;
        if (n != 0 && n != 1) state |= ios_base::failbit;
        return from;
    }
    const numpunct<C>& p = use_facet<numpunct<C>>(s.getloc());
    const basic_text<C> names[] = {p.name_of(false), p.name_of(true)};
    bool may[] = {true, true};
    size_t n = 0;
    for (; !from.equal(end) && ((may[0] && n < names[0].size()) || (may[1] && n < names[1].size())); n++, ++from) {
        const C c = *from;
        bool fits = false;
        for (int i = 0; i < 2; i++) may[i] = may[i] && n < names[i].size() && names[i].data()[n] == c, fits = fits || may[i];
        if (!fits) break;
    }
    v = may[1] && n == names[1].size();
    if (from.equal(end)) state |= ios_base::eofbit;
    if (!v && !(may[0] && n == names[0].size())) state |= ios_base::failbit;
    return from;
}
#define WHOLE(V) \
    template <class C, class I> I num_get<C, I>::do_get(I from, I end, ios_base& s, int& state, V& v) const { \
        char t[40]; \
        return read_whole(t, _Getifld(t, from, end, s.flags(), s.getloc()), state, v), note_end<C>(from, end, state), from; \
    }
WHOLE(unsigned short) WHOLE(unsigned int) WHOLE(long) WHOLE(unsigned long) WHOLE(long long) WHOLE(unsigned long long)
#undef WHOLE
template <class C, class I> I num_get<C, I>::do_get(I from, I end, ios_base& s, int& state, double& v) const {
    char t[kRealRoom], *stop;
    const int cut = _Getffld(t, from, end, s, nullptr);
    v = *t ? strtod(t, &stop) : 0;
    const double each = (s.flags() & ios_base::floatfield) == ios_base::floatfield ? 2 : 10;
    for (int i = 0; i < cut && v < 1e300 && v > -1e300; i++) v *= each;
    if (!*t || v == __builtin_inf() || v == -__builtin_inf()) state |= ios_base::failbit;
    return note_end<C>(from, end, state), from;
}
#define REAL(V) template <class C, class I> I num_get<C, I>::do_get(I from, I end, ios_base& s, int& state, V& v) const { double d = 0; return from = do_get(from, end, s, state, d), v = static_cast<V>(d), from; }
REAL(float) REAL(long double)
#undef REAL
template <class C, class I> I num_get<C, I>::do_get(I from, I end, ios_base& s, int& state, void*& v) const {
    char t[40];
    unsigned long long n = 0;
    read_whole(t, _Getifld(t, from, end, ios_base::hex, s.getloc()), state, n), note_end<C>(from, end, state);
    return v = reinterpret_cast<void*>(n), from;
}

// ---- time to text
template <class C, class I> I time_put<C, I>::put(I to, ios_base& s, C fill, const tm* t, const C* f, const C* end) const {
    for (; f != end; f++) {
        if (*f != '%' || f + 1 == end) { to.put(*f); continue; }
        char how = 0, what = static_cast<char>(*++f);
        if ((what == 'E' || what == 'O' || what == '#') && f + 1 != end) how = what, what = static_cast<char>(*++f);
        to = do_put(to, s, fill, t, what, how);
    }
    return to;
}
template <class C, class I> I time_put<C, I>::do_put(I to, ios_base&, C, const tm* t, char what, char how) const {
    const char f[] = {'%', how ? how : what, how ? what : char(0), 0};
    char out[256];
    wchar_t wide[256];
    const size_t n = strftime(out, sizeof out, f, t);
    if constexpr (sizeof(C) == 1) for (size_t i = 0; i < n; i++) to.put(out[i]);
    else for (int i = 0, k = n ? MultiByteToWideChar(kUtf8, 0, out, static_cast<int>(n), wide, 256) : 0; i < k; i++) to.put(static_cast<C>(wide[i]));
    return to;
}

// ---- text to time
template <class C, class I> static void skip_spaces(I& from, const I& end, const ctype<C>& letters) { while (!from.equal(end) && letters.is(ctype_base::space, *from)) ++from; }
template <class C, class I> int time_get<C, I>::_Getint(I& from, I& end, int low, int high, int& v, const ctype<C>& letters) const {
    int digits = 1, sum = 0;
    for (int h = high; h >= 10; h /= 10) digits++;
    char c;
    const bool minus = take<C>(from, end, '-', '+', &c) && c == '-';
    bool any = false;
    for (; digits && !from.equal(end); digits--, ++from) {
        const char d = letters.narrow(*from);
        if (d < '0' || d > '9') break;
        sum = sum * 10 + (d - '0'), any = true;
    }
    if (minus) sum = -sum;
    const int state = from.equal(end) ? ios_base::eofbit : ios_base::goodbit;
    if (!any || sum < low || sum > high) return state | ios_base::failbit;
    return v = sum, state;
}
// ":Sun:Sunday:Mon:.." : the number of the name that stands there, the longest that fits, any case; -1 = none
template <class C, class I> static int find_name(I& from, const I& end, const char* names, const ctype<C>& letters) {
    struct Name { const char* at; int which; bool open; } list[24];
    int count = 0, found = -1;
    for (const char* s = names; *s; s++) if (*s == ':' && count < 24) list[count] = {s + 1, count / 2, true}, count++;
    for (int k = 0;; k++, ++from) {
        for (int i = 0; i < count; i++) if (list[i].open && (list[i].at[k] == ':' || !list[i].at[k])) found = list[i].which, list[i].open = false;
        if (from.equal(end)) return found;
        const char c = static_cast<char>(letters.narrow(letters.tolower(*from)));
        bool any = false;
        for (int i = 0; i < count; i++) list[i].open = list[i].open && tolower(list[i].at[k]) == c, any = any || list[i].open;
        if (!any) return found;
    }
}
template <class C, class I> I time_get<C, I>::do_get_weekday(I from, I end, ios_base& s, int& state, tm* t) const {
    const int n = find_name(from, end, _Locinfo()._Getdays(), use_facet<ctype<C>>(s.getloc()));
    return n < 0 ? void(state |= ios_base::failbit) : void(t->tm_wday = n), note_end<C>(from, end, state), from;
}
template <class C, class I> I time_get<C, I>::do_get_monthname(I from, I end, ios_base& s, int& state, tm* t) const {
    const int n = find_name(from, end, _Locinfo()._Getmonths(), use_facet<ctype<C>>(s.getloc()));
    return n < 0 ? void(state |= ios_base::failbit) : void(t->tm_mon = n), note_end<C>(from, end, state), from;
}
static int year_of(int y) { return y < 69 ? y + 100 : y < 100 ? y : y - 1900; } // 70 is 1970, 26 is 2026, 1999 is 1999
template <class C, class I> I time_get<C, I>::do_get_year(I from, I end, ios_base& s, int& state, tm* t) const {
    int y = 0;
    const int read = _Getint(from, end, 0, 2035, y, use_facet<ctype<C>>(s.getloc()));
    state |= read;
    if (!(read & ios_base::failbit)) t->tm_year = year_of(y);
    return from;
}
template <class C, class I> I time_get<C, I>::do_get_date(I from, I end, ios_base& s, int& state, tm* t) const {
    const ctype<C>& letters = use_facet<ctype<C>>(s.getloc());
    const dateorder order = date_order() == no_order ? mdy : date_order();
    static const char kFields[][4] = {"", "dmy", "mdy", "ymd", "ydm"};
    for (int i = 0; i < 3 && !(state & ios_base::failbit); i++) {
        skip_spaces(from, end, letters);
        char c;
        if (i && (take<C>(from, end, '/', ',', &c) || take<C>(from, end, '-', '.', &c))) skip_spaces(from, end, letters);
        const char what = kFields[order][i];
        if (from.equal(end)) { state |= ios_base::failbit | ios_base::eofbit; break; }
        if (what == 'm' && letters.is(ctype_base::alpha, *from)) from = do_get_monthname(from, end, s, state, t);
        else if (what == 'y') from = do_get_year(from, end, s, state, t);
        else from = do_get(from, end, s, state, t, what, 0);
    }
    return from;
}
template <class C, class I> I time_get<C, I>::_Getfmt(I from, I end, ios_base& s, int& state, tm* t, const char* f) const {
    const ctype<C>& letters = use_facet<ctype<C>>(s.getloc());
    for (; *f && !(state & ios_base::failbit); f++) {
        if (*f == '%') { from = do_get(from, end, s, state, t, *++f, 0); continue; }
        if (*f == ' ') { skip_spaces(from, end, letters); continue; }
        if (from.equal(end) || letters.narrow(*from) != *f) { state |= ios_base::failbit; break; }
        ++from;
    }
    return note_end<C>(from, end, state), from;
}
template <class C, class I> I time_get<C, I>::get(I from, I end, ios_base& s, int& state, tm* t, const C* f, const C* f_end) const {
    const ctype<C>& letters = use_facet<ctype<C>>(s.getloc());
    state = ios_base::goodbit;
    for (; f != f_end && !(state & ios_base::failbit); f++) {
        if (letters.is(ctype_base::space, *f)) { skip_spaces(from, end, letters); continue; }
        if (from.equal(end)) { state |= ios_base::failbit | ios_base::eofbit; break; }
        if (letters.narrow(*f) != '%') {
            if (letters.tolower(*from) != letters.tolower(*f)) { state |= ios_base::failbit; break; }
            ++from;
            continue;
        }
        if (++f == f_end) { state |= ios_base::failbit; break; }
        char what = letters.narrow(*f), how = 0;
        if ((what == 'E' || what == 'O' || what == 'Q' || what == '#') && f + 1 != f_end) how = what, what = letters.narrow(*++f);
        from = do_get(from, end, s, state, t, what, how);
    }
    return note_end<C>(from, end, state), from;
}
template <class C, class I> I time_get<C, I>::do_get(I from, I end, ios_base& s, int& state, tm* t, char what, char) const {
    const ctype<C>& letters = use_facet<ctype<C>>(s.getloc());
    int v = 0;
    const auto number = [&](int low, int high, int& to, int less = 0) {
        skip_spaces(from, end, letters);
        const int read = _Getint(from, end, low, high, v, letters);
        if (!(read & ios_base::failbit)) to = v - less;
        state |= read;
    };
    switch (what) {
    case 'a': case 'A': return do_get_weekday(from, end, s, state, t);
    case 'b': case 'B': case 'h': return do_get_monthname(from, end, s, state, t);
    case 'c': return _Getfmt(from, end, s, state, t, "%b %d %H : %M : %S %Y");
    case 'C': { int c = 0; number(0, 99, c); if (!(state & ios_base::failbit)) t->tm_year = c * 100 - 1900; break; }
    case 'd': case 'e': number(1, 31, t->tm_mday); break;
    case 'D': return _Getfmt(from, end, s, state, t, "%m / %d / %y");
    case 'F': return _Getfmt(from, end, s, state, t, "%Y - %m - %d");
    case 'H': number(0, 23, t->tm_hour); break;
    case 'I': { int h = 0; number(1, 12, h); if (!(state & ios_base::failbit)) t->tm_hour = h == 12 ? 0 : h; break; }
    case 'j': number(1, 366, t->tm_yday, 1); break;
    case 'm': number(1, 12, t->tm_mon, 1); break;
    case 'M': number(0, 59, t->tm_min); break;
    case 'n': case 't': skip_spaces(from, end, letters); break;
    case 'p': {
        const int n = find_name(from, end, ":am:am:pm:pm", letters);
        if (n < 0) state |= ios_base::failbit;
        else if (n == 1) t->tm_hour += 12;
        break;
    }
    case 'r': return _Getfmt(from, end, s, state, t, "%I : %M : %S %p");
    case 'R': return _Getfmt(from, end, s, state, t, "%H : %M");
    case 'S': number(0, 60, t->tm_sec); break;
    case 'T': case 'X': return _Getfmt(from, end, s, state, t, "%H : %M : %S");
    case 'U': case 'W': number(0, 53, v); break;
    case 'w': number(0, 6, t->tm_wday); break;
    case 'x': return _Getfmt(from, end, s, state, t, "%d / %m / %y");
    case 'y': { int y = 0; number(0, 99, y); if (!(state & ios_base::failbit)) t->tm_year = y < 69 ? y + 100 : y; break; }
    case 'Y': number(0, 9999, t->tm_year, 1900); break;
    case '%': if (from.equal(end) || letters.narrow(*from) != '%') state |= ios_base::failbit; else ++from; break;
    default: state |= ios_base::failbit;
    }
    return note_end<C>(from, end, state), from;
}

#define FACETS(C) \
    template class numpunct<C>; \
    template class collate<C>; \
    template class API _Yarn<C>; \
    template class API num_put<C>; \
    template class API num_get<C>; \
    template class API time_put<C>; \
    template class API time_get<C>;
FACETS(char) FACETS(wchar_t)
template class API ctype<wchar_t>;
template class API codecvt<wchar_t, char, _Mbstatet>;
template class API codecvt<char16_t, char, _Mbstatet>;
template class API codecvt<char32_t, char, _Mbstatet>;

}

// ---- the same for the parts of the library that are compiled into the mods
template <class C> static int compare(const C* a, const C* a_end, const C* b, const C* b_end) {
    for (; a != a_end && b != b_end; a++, b++)
        if (*a != *b) return *a < *b ? -1 : 1;
    return (a != a_end) - (b != b_end);
}
template <class C> static size_t copy(C* to, const C* to_end, const C* s, const C* end) {
    if (to_end - to >= end - s) memcpy(to, s, static_cast<size_t>(end - s) * sizeof(C));
    return static_cast<size_t>(end - s);
}
extern "C" {
API int _Strcoll(const char* a, const char* a_end, const char* b, const char* b_end, const _Collvec*) { return compare(a, a_end, b, b_end); }
API int _Wcscoll(const wchar_t* a, const wchar_t* a_end, const wchar_t* b, const wchar_t* b_end, const _Collvec*) { return compare(a, a_end, b, b_end); }
API size_t _Strxfrm(char* to, char* to_end, const char* s, const char* end, const _Collvec*) { return copy(to, to_end, s, end); }
API size_t _Wcsxfrm(wchar_t* to, wchar_t* to_end, const wchar_t* s, const wchar_t* end, const _Collvec*) { return copy(to, to_end, s, end); }
API int _Tolower(int c, const _Ctypevec*) { return tolower(c); }
API int _Toupper(int c, const _Ctypevec*) { return toupper(c); }
API wchar_t _Towlower(wchar_t c, const _Ctypevec*) { return towlower(c); }
API wchar_t _Towupper(wchar_t c, const _Ctypevec*) { return towupper(c); }
API short _Getwctype(wchar_t c, const _Ctypevec*) { return static_cast<short>(_iswctype_l(c, 0x1ff, nullptr)); }
API const wchar_t* _Getwctypes(const wchar_t* s, const wchar_t* end, short* out, const _Ctypevec* t) { for (; s != end; s++) *out++ = _Getwctype(*s, t); return s; }
}
extern "C" API int _Getdateorder() { return std::_Locinfo()._Getdateorder(); }
extern "C" API _Collvec _Getcoll() { return {}; }
extern "C" API _Ctypevec _Getctype() { return std::_Locinfo()._Getctype(); }
extern "C" API _Cvtvec _Getcvt() { return std::_Locinfo()._Getcvt(); }
extern "C" API int _Mbrtowc(wchar_t* out, const char* s, size_t n, _Mbstatet*, const _Cvtvec*) {
    if (!s || !n) return 0;
    const int size = std::letter_size(static_cast<unsigned char>(*s));
    if (!size) return -1;
    if (static_cast<size_t>(size) > n) return -2;
    wchar_t w[2];
    MultiByteToWideChar(std::kUtf8, 0, s, size, w, 2);
    if (out) *out = size == 4 ? 0xfffd : w[0];
    return *s ? size : 0;
}
extern "C" API int _Wcrtomb(char* out, wchar_t c, _Mbstatet*, const _Cvtvec*) { return std::encode(c, out); }
extern "C" API int __Wcrtomb_lk(char* out, wchar_t c, _Mbstatet*, const _Cvtvec*) { return std::encode(c, out); }
