// Strings, letters, paths as text, sorting and searching of the C runtime. Every function exists narrow and wide, from one template.
#include <stdlib.h>

#include "win_crt.h"

namespace vp {
namespace pe {
namespace {

template <class C> uint32_t unit(C c) { return sizeof(C) == 1 ? static_cast<uint8_t>(c) : static_cast<uint16_t>(c); }
// A byte above 0x7f is a part of a letter, so narrow text changes only A to Z.
template <class C> uint32_t low(C c) { const uint32_t u = unit(c); return (u >= 'A' && u <= 'Z') || (sizeof(C) > 1 && u >= 0xc0 && u <= 0xde && u != 0xd7) ? u + 32 : u; }
template <class C> uint32_t high(C c) { const uint32_t u = unit(c); return (u >= 'a' && u <= 'z') || (sizeof(C) > 1 && u >= 0xe0 && u <= 0xfe && u != 0xf7) ? u - 32 : u; }

template <class C> uint64_t s_length(const C* s) { return length(s); }
template <class C> uint64_t s_length_most(const C* s, uint64_t most) { return s ? length(s, most) : 0; }
template <class C> int compare(const C* a, const C* b, uint64_t n) {
    for (; n; n--, a++, b++)
        if (*a != *b || !*a) return static_cast<int>(unit(*a)) - static_cast<int>(unit(*b));
    return 0;
}
template <class C> int compare_low(const C* a, const C* b, uint64_t n) {
    for (; n; n--, a++, b++)
        if (low(*a) != low(*b) || !*a) return static_cast<int>(low(*a)) - static_cast<int>(low(*b));
    return 0;
}
template <class C> int compare_all(const C* a, const C* b) { return compare(a, b, ~0ull); }
template <class C> int compare_all_low(const C* a, const C* b) { return compare_low(a, b, ~0ull); }
int compare_bytes_low(const char* a, const char* b, uint64_t n) {
    for (; n; n--, a++, b++)
        if (low(*a) != low(*b)) return static_cast<int>(low(*a)) - static_cast<int>(low(*b));
    return 0;
}
template <class C> C* copy(C* to, const C* from) { return static_cast<C*>(memmove(to, from, (length(from) + 1) * sizeof(C))); }
template <class C> C* copy_most(C* to, const C* from, uint64_t n) {
    const size_t k = length(from, n);
    memmove(to, from, k * sizeof(C));
    return memset(to + k, 0, (n - k) * sizeof(C)), to;
}
template <class C> C* add(C* to, const C* from) { return copy(to + length(to), from), to; }
template <class C> C* add_most(C* to, const C* from, uint64_t n) {
    C* const end = to + length(to);
    const size_t k = length(from, n);
    memmove(end, from, k * sizeof(C));
    return end[k] = 0, to;
}
template <class C> const C* find(const C* s, int c) {
    for (;; s++) {
        if (unit(*s) == unit(static_cast<C>(c))) return s;
        if (!*s) return nullptr;
    }
}
template <class C> const C* find_last(const C* s, int c) {
    const C* found = nullptr;
    for (;; s++) {
        if (unit(*s) == unit(static_cast<C>(c))) found = s;
        if (!*s) return found;
    }
}
template <class C> const C* find_text(const C* s, const C* what) {
    const size_t n = length(what);
    for (; *s || !n; s++)
        if (!compare(s, what, n)) return s;
    return nullptr;
}
const void* find_byte(const void* p, int c, uint64_t n) { return memchr(p, c, n); }
template <class C, bool kIn> uint64_t span(const C* s, const C* set) {
    uint64_t n = 0;
    while (s[n] && (find(set, s[n]) != nullptr) == kIn) n++;
    return n;
}
template <class C> const C* find_any(const C* s, const C* set) { s += span<C, false>(s, set); return *s ? s : nullptr; }
template <class C> C* token(C* s, const C* set, C** next) {
    if (!s) s = *next;
    if (!s) return nullptr;
    s += span<C, true>(s, set);
    C* end = s + span<C, false>(s, set);
    const bool any = *s;
    if (*end) *end++ = 0;
    return *next = end, any ? s : nullptr;
}
template <class C> C* token_here(C* s, const C* set) { return token(s, set, reinterpret_cast<C**>(&crt_now().token[sizeof(C) > 1])); }
wchar_t* wide_token(wchar_t* s, const wchar_t* set, wchar_t** next) { return next ? token(s, set, next) : token_here(s, set); }
template <class C> C* twin(const C* s) {
    const size_t n = s ? (length(s) + 1) * sizeof(C) : 0;
    void* const p = s ? crt_alloc(n) : nullptr;
    return p ? static_cast<C*>(memcpy(p, s, n)) : nullptr;
}
template <class C> C* to_low(C* s) { for (C* p = s; *p; p++) *p = static_cast<C>(low(*p)); return s; }
template <class C> C* to_high(C* s) { for (C* p = s; *p; p++) *p = static_cast<C>(high(*p)); return s; }
template <class C, C* (*F)(C*)> int change_checked(C* s, uint64_t room) { return s && length(s, room) < room ? F(s), 0 : crt_fail(kInvalid); }
template <class C> C* backwards(C* s) {
    for (size_t i = 0, k = length(s); i + 1 < k; i++) { const C c = s[i]; s[i] = s[--k], s[k] = c; }
    return s;
}
template <class C> C* set_all(C* s, int c) { for (C* p = s; *p; p++) *p = static_cast<C>(c); return s; }

// The _s family. What does not fit leaves an empty string behind.
template <class C, bool kAdd> int copy_checked(C* to, uint64_t room, const C* from, uint64_t n) {
    const size_t at = to && room ? kAdd ? length(to, room) : 0 : 0;
    if (!to || !room) return crt_fail(kInvalid);
    if (!from || at == room) return *to = 0, crt_fail(kInvalid);
    size_t k = length(from, n);
    const bool cut = k >= room - at;
    if (cut && n != kCutToFit) return *to = 0, crt_fail(kOutOfRange);
    if (cut) k = room - at - 1;
    memmove(to + at, from, k * sizeof(C));
    return to[at + k] = 0, cut ? kCutOff : 0;
}
template <class C, bool kAdd> int copy_whole(C* to, uint64_t room, const C* from) { return copy_checked<C, kAdd>(to, room, from, kCutToFit - 1); }
template <size_t kEach> int copy_bytes(void* to, uint64_t room, const void* from, uint64_t n) {
    if (!n) return 0;
    if (!to) return crt_fail(kInvalid);
    if (!from || n > room) return memset(to, 0, room * kEach), crt_fail(from ? kOutOfRange : kInvalid);
    return memcpy(to, from, n * kEach), 0;
}
int move_bytes(void* to, uint64_t room, const void* from, uint64_t n) {
    if (!n) return 0;
    if (!to || !from) return crt_fail(kInvalid);
    return n > room ? crt_fail(kOutOfRange) : (memmove(to, from, n), 0);
}
template <class C> uint64_t sort_key(C* out, const C* s, uint64_t room) { // in the C locale a text is its own key
    const size_t n = length(s);
    if (n < room) copy(out, s);
    return n;
}

// What isalpha and its kin look at; the runtime's headers read the table themselves, from -1 (EOF) on.
enum : int { kUpper = 1, kLower = 2, kDigit = 4, kSpace = 8, kPunct = 0x10, kControl = 0x20, kBlank = 0x40, kHex = 0x80, kAlpha = 0x100, kLetter = kAlpha | kUpper | kLower };
struct Classes {
    uint16_t of[257];
    constexpr Classes() : of() {
        for (int c = 0; c < 128; c++) {
            const int l = c | 32;
            const bool digit = c >= '0' && c <= '9', letter = l >= 'a' && l <= 'z';
            int v = c < 32 || c == 127 ? kControl : 0;
            if (c == ' ' || (c >= 9 && c <= 13)) v |= kSpace;
            if (c == ' ' || c == '\t') v |= kBlank;
            if (letter) v |= kAlpha | (c == l ? kLower : kUpper);
            if (digit) v |= kDigit;
            if (digit || (l >= 'a' && l <= 'f')) v |= kHex;
            if (c > 32 && c < 127 && !digit && !letter) v |= kPunct;
            of[c + 1] = static_cast<uint16_t>(v);
        }
    }
};
constexpr Classes kClasses;
const uint16_t* g_classes_at = kClasses.of + 1; // msvcrt.dll's variable _pctype
const uint16_t* classes() { return g_classes_at; }
int class_of(int c, int what) { return c >= -1 && c < 256 ? kClasses.of[c + 1] & what : 0; }
int wide_class_of(uint16_t c, uint16_t what) { // shortcut: every unit from 0xc0 on counts as a letter
    if (c == 0xa0 || c == 0x3000) return what & (kSpace | kBlank);
    if (c < 0xc0) return class_of(c, what);
    return (what & kAlpha) | (low(static_cast<wchar_t>(c)) != c ? what & kUpper : high(static_cast<wchar_t>(c)) != c ? what & kLower : 0);
}
template <int kWhat> int is(int c) { return class_of(c, kWhat); }
template <int kWhat> int is_wide(uint16_t c) { return wide_class_of(c, kWhat); }
constexpr int kGraph = kLetter | kDigit | kPunct, kPrint = kGraph | kBlank;
int is_print(int c) { return c == '\t' ? 0 : class_of(c, kPrint); }
int is_wide_print(uint16_t c) { return c == '\t' ? 0 : wide_class_of(c, kPrint); }
int is_ascii(int c) { return c >= 0 && c < 128; }
int c_tolower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
int c_toupper(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
uint16_t wide_low(uint16_t c) { return static_cast<uint16_t>(low(static_cast<wchar_t>(c))); }
uint16_t wide_high(uint16_t c) { return static_cast<uint16_t>(high(static_cast<wchar_t>(c))); }

// Between UTF-8 and UTF-16.
template <class To, class From> uint64_t convert(To* out, const From* in, uint64_t room) {
    if (!in) return ~0ull;
    const size_t n = length(in);
    if (!out) return recode(in, n, static_cast<To*>(nullptr), 0);
    Out<To> o{out, room, 0};
    for (size_t i = 0; i < n && o.n < room;) o.code(next_code(in, n, &i));
    if (o.n < room) out[o.n] = 0;
    return o.n < room ? o.n : room;
}
// `most` counts units of the text for wide output, bytes of the result for narrow output; the answer counts the end.
template <class To, class From> int convert_checked(uint64_t* done, To* out, uint64_t room, const From* in, uint64_t most) {
    if (done) *done = 0;
    if (!in || (out && !room)) return crt_fail(kInvalid);
    const size_t n = sizeof(To) > 1 && most != kCutToFit ? length(in, most) : length(in);
    size_t need = recode(in, n, static_cast<To*>(nullptr), 0);
    if (sizeof(To) == 1 && most < need) need = most;
    if (done) *done = need + 1;
    if (!out) return 0;
    const bool cut = need >= room;
    if (cut && most != kCutToFit) return *out = 0, crt_fail(kOutOfRange);
    recode(in, n, out, cut ? room : need + 1);
    if (done && cut) *done = room;
    return cut ? kCutOff : 0;
}
uint64_t read_letter(wchar_t* out, const char* s, uint64_t n) {
    if (!s || !n) return 0;
    size_t at = 0;
    const uint32_t c = next_code(s, length(s, n < 4 ? n : 4), &at);
    if (!*s) at = 0;
    if (out) *out = static_cast<wchar_t>(c < 0x10000 ? c : 0xfffd);
    return at;
}
int read_letter_plain(wchar_t* out, const char* s, uint64_t n) { return static_cast<int>(read_letter(out, s, n)); }
uint64_t write_letter(char* out, wchar_t c) {
    char text[8];
    const size_t n = recode(&c, 1, text, sizeof text);
    return out ? memcpy(out, text, n), n : 1;
}
int write_letter_plain(char* out, wchar_t c) { return out ? static_cast<int>(write_letter(out, c)) : 0; }
int write_letter_checked(int* done, char* out, uint64_t room, wchar_t c) {
    char text[8];
    const size_t n = recode(&c, 1, text, sizeof text);
    if (done) *done = out ? static_cast<int>(n) : 0;
    if (out && n > room) return crt_fail(kOutOfRange);
    return out ? memcpy(out, text, n), 0 : 0;
}
int letter_length(const char* s, uint64_t n) { return static_cast<int>(read_letter(nullptr, s, n)); }
uint64_t letters_in(const char* s) { return recode(s, length(s), static_cast<wchar_t*>(nullptr), 0); }
int byte_to_wide(int c) { return is_ascii(c) ? c : 0xffff; }
int wide_to_byte(uint16_t c) { return is_ascii(c) ? c : -1; }

// c:\folder\name.ext in its four parts, the colon, the slashes and the dot included.
template <class C> int split_path(const C* path, C* drive, uint64_t drive_room, C* folder, uint64_t folder_room, C* name, uint64_t name_room, C* end, uint64_t end_room) {
    if (!path) return crt_fail(kInvalid);
    const C *const from = path[0] && path[1] == ':' ? path + 2 : path, *leaf = from, *dot = nullptr;
    for (const C* p = from; *p; p++) {
        if (*p == '\\' || *p == '/') leaf = p + 1, dot = nullptr;
        else if (*p == '.') dot = p;
    }
    const C* const stop = leaf + length(leaf);
    if (!dot) dot = stop;
    bool fits = true;
    const auto give = [&](C* out, uint64_t room, const C* part, const C* part_end) {
        size_t n = static_cast<size_t>(part_end - part);
        if (!out || !room) return;
        if (n >= room) n = 0, fits = false;
        memcpy(out, part, n * sizeof(C)), out[n] = 0;
    };
    give(drive, drive_room, path, from), give(folder, folder_room, from, leaf), give(name, name_room, leaf, dot), give(end, end_room, dot, stop);
    return fits ? 0 : crt_fail(kOutOfRange);
}
template <class C> void split_path_plain(const C* path, C* drive, C* folder, C* name, C* end) { split_path<C>(path, drive, 3, folder, 256, name, 256, end, 256); }
template <class C> int join_path(C* out, uint64_t room, const C* drive, const C* folder, const C* name, const C* end) {
    if (!out || !room) return crt_fail(kInvalid);
    Out<C> o{out, room, 0};
    const auto put = [&](const C* s) { for (; s && *s; s++) o.put(unit(*s)); };
    if (drive && *drive) o.put(unit(*drive)), o.put(':');
    put(folder);
    if (folder && *folder && folder[length(folder) - 1] != '\\' && folder[length(folder) - 1] != '/') o.put('\\');
    put(name);
    if (end && *end && *end != '.') o.put('.');
    put(end);
    if (o.n >= room) return *out = 0, crt_fail(kOutOfRange);
    return out[o.n] = 0, 0;
}
template <class C> void join_path_plain(C* out, const C* drive, const C* folder, const C* name, const C* end) { join_path<C>(out, 260, drive, folder, name, end); }

// Sorting without room of its own: a heap sort, so its time has a limit too. `Order` takes the mod's function with or without its extra argument.
struct Order {
    void *fn, *extra;
    bool more;
    int operator()(const void* a, const void* b) const {
        return more ? reinterpret_cast<MsFn<int, void*, const void*, const void*>>(fn)(extra, a, b) : reinterpret_cast<MsFn<int, const void*, const void*>>(fn)(a, b);
    }
};
void sink(uint8_t* items, uint64_t at, uint64_t n, uint64_t size, const Order& order) {
    for (uint64_t child; (child = 2 * at + 1) < n; at = child) {
        if (child + 1 < n && order(items + child * size, items + (child + 1) * size) < 0) child++;
        uint8_t *const a = items + at * size, *const b = items + child * size;
        if (order(a, b) >= 0) return;
        for (uint64_t i = 0; i < size; i++) { const uint8_t v = a[i]; a[i] = b[i], b[i] = v; }
    }
}
void sort(void* p, uint64_t n, uint64_t size, const Order& order) {
    uint8_t* const items = static_cast<uint8_t*>(p);
    if (!p || !size || !order.fn) return void(crt_fail(kInvalid));
    for (uint64_t i = n / 2; i-- > 0;) sink(items, i, n, size, order);
    while (n-- > 1) {
        for (uint64_t i = 0; i < size; i++) { const uint8_t v = items[i]; items[i] = items[n * size + i], items[n * size + i] = v; }
        sink(items, 0, n, size, order);
    }
}
void* look_up(const void* key, const void* p, uint64_t n, uint64_t size, const Order& order) {
    const uint8_t* items = static_cast<const uint8_t*>(p);
    while (n) {
        const uint8_t* const middle = items + n / 2 * size;
        const int c = order(key, middle);
        if (!c) return const_cast<uint8_t*>(middle);
        if (c > 0) items = middle + size, n--;
        n /= 2;
    }
    return nullptr;
}
void c_qsort(void* p, uint64_t n, uint64_t size, void* fn) { sort(p, n, size, {fn, nullptr, false}); }
void c_qsort_s(void* p, uint64_t n, uint64_t size, void* fn, void* extra) { sort(p, n, size, {fn, extra, true}); }
void* c_bsearch(const void* key, const void* p, uint64_t n, uint64_t size, void* fn) { return look_up(key, p, n, size, {fn, nullptr, false}); }
void* c_bsearch_s(const void* key, const void* p, uint64_t n, uint64_t size, void* fn, void* extra) { return look_up(key, p, n, size, {fn, extra, true}); }

using N = char;
using W = wchar_t;
#define BOTH(n, w, f) VP_ROW_AS(n, f<N>), VP_ROW_AS(w, f<W>)
#define ALIKE(n, w, f, ...) VP_ROW_AS(n, (f<N, __VA_ARGS__>)), VP_ROW_AS(w, (f<W, __VA_ARGS__>))
#define LETTER(n, f) VP_ROW_AS("is" n, f)
#define WIDE_LETTER(n, f) VP_ROW_AS("isw" n, f)
const Row kRows[] = {
    VP_ROW(memcmp), VP_ROW_AS("memchr", find_byte), VP_ROW_AS("_memicmp", compare_bytes_low), VP_ROW_AS("memcpy_s", copy_bytes<1>), VP_ROW_AS("wmemcpy_s", copy_bytes<2>), VP_ROW_AS("memmove_s", move_bytes),
    BOTH("strlen", "wcslen", s_length), BOTH("strnlen", "wcsnlen", s_length_most), BOTH("strcmp", "wcscmp", compare_all), BOTH("strncmp", "wcsncmp", compare), BOTH("strcoll", "wcscoll", compare_all),
    BOTH("_stricmp", "_wcsicmp", compare_all_low), BOTH("_strnicmp", "_wcsnicmp", compare_low), BOTH("_stricoll", "_wcsicoll", compare_all_low), BOTH("_strncoll", "_wcsncoll", compare), BOTH("_strnicoll", "_wcsnicoll", compare_low), VP_ROW_AS("_strcmpi", compare_all_low<N>),
    BOTH("strcpy", "wcscpy", copy), BOTH("strncpy", "wcsncpy", copy_most), BOTH("strcat", "wcscat", add), BOTH("strncat", "wcsncat", add_most), BOTH("strxfrm", "wcsxfrm", sort_key),
    ALIKE("strcpy_s", "wcscpy_s", copy_whole, false), ALIKE("strcat_s", "wcscat_s", copy_whole, true), ALIKE("strncpy_s", "wcsncpy_s", copy_checked, false), ALIKE("strncat_s", "wcsncat_s", copy_checked, true),
    BOTH("strchr", "wcschr", find), BOTH("strrchr", "wcsrchr", find_last), BOTH("strstr", "wcsstr", find_text), BOTH("strpbrk", "wcspbrk", find_any), ALIKE("strspn", "wcsspn", span, true), ALIKE("strcspn", "wcscspn", span, false),
    VP_ROW_AS("strtok", token_here<N>), VP_ROW_AS("wcstok", wide_token), BOTH("strtok_s", "wcstok_s", token), BOTH("_strdup", "_wcsdup", twin),
    BOTH("_strlwr", "_wcslwr", to_low), BOTH("_strupr", "_wcsupr", to_high), ALIKE("_strlwr_s", "_wcslwr_s", change_checked, to_low), ALIKE("_strupr_s", "_wcsupr_s", change_checked, to_high), BOTH("_strrev", "_wcsrev", backwards), BOTH("_strset", "_wcsset", set_all),
    LETTER("alpha", is<kLetter>), LETTER("upper", is<kUpper>), LETTER("lower", is<kLower>), LETTER("digit", is<kDigit>), LETTER("xdigit", is<kHex>), LETTER("space", is<kSpace>), LETTER("punct", is<kPunct>), LETTER("alnum", is<kLetter | kDigit>),
    LETTER("print", is_print), LETTER("graph", is<kGraph>), LETTER("cntrl", is<kControl>), LETTER("blank", is<kBlank>), VP_ROW_AS("__isascii", is_ascii), VP_ROW_AS("_isctype", class_of),
    WIDE_LETTER("alpha", is_wide<kLetter>), WIDE_LETTER("upper", is_wide<kUpper>), WIDE_LETTER("lower", is_wide<kLower>), WIDE_LETTER("digit", is_wide<kDigit>), WIDE_LETTER("xdigit", is_wide<kHex>), WIDE_LETTER("space", is_wide<kSpace>),
    WIDE_LETTER("punct", is_wide<kPunct>), WIDE_LETTER("alnum", is_wide<kLetter | kDigit>), WIDE_LETTER("print", is_wide_print), WIDE_LETTER("graph", is_wide<kGraph>), WIDE_LETTER("cntrl", is_wide<kControl>), WIDE_LETTER("blank", is_wide<kBlank>), VP_ROW_AS("iswctype", wide_class_of), VP_ROW_AS("is_wctype", wide_class_of), {"_wctype", const_cast<uint16_t*>(kClasses.of)}, {"_ctype", const_cast<uint16_t*>(kClasses.of)},
    VP_ROW_AS("tolower", c_tolower), VP_ROW_AS("toupper", c_toupper), VP_ROW_AS("_tolower", c_tolower), VP_ROW_AS("_toupper", c_toupper),
    VP_ROW_AS("towlower", wide_low), VP_ROW_AS("towupper", wide_high),
    {"_pctype", &g_classes_at}, {"_pwctype", &g_classes_at}, VP_ROW_AS("__pctype_func", classes), VP_ROW_AS("__pwctype_func", classes),
    VP_ROW_AS("mbstowcs", (convert<W, N>)), VP_ROW_AS("wcstombs", (convert<N, W>)),
    VP_ROW_AS("mbstowcs_s", (convert_checked<W, N>)), VP_ROW_AS("wcstombs_s", (convert_checked<N, W>)),
    VP_ROW_AS("mbtowc", read_letter_plain), VP_ROW_AS("wctomb", write_letter_plain), VP_ROW_AS("wctomb_s", write_letter_checked),
    VP_ROW_AS("mblen", letter_length), VP_ROW_AS("_mbstrlen", letters_in), VP_ROW_AS("btowc", byte_to_wide), VP_ROW_AS("wctob", wide_to_byte),
    BOTH("_splitpath", "_wsplitpath", split_path_plain), BOTH("_splitpath_s", "_wsplitpath_s", split_path), BOTH("_makepath", "_wmakepath", join_path_plain), BOTH("_makepath_s", "_wmakepath_s", join_path),
    VP_ROW_AS("qsort", c_qsort), VP_ROW_AS("qsort_s", c_qsort_s), VP_ROW_AS("bsearch", c_bsearch), VP_ROW_AS("bsearch_s", c_bsearch_s),
};
const Table kTable = table_of(kRows);

}

const Table* crt_text_table() { return &kTable; }

}
}
