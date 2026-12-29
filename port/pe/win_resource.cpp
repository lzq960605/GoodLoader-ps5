// The resources in a mod's own .rsrc: a tree of three levels, type, name and language.
#include <stdlib.h>

#include "win.h"
#include "win_resource.h"

namespace vp {
namespace pe {
namespace {

constexpr uint32_t kNoData = 1812, kNoType = 1813, kNoName = 1814, kNoLanguage = 1815, kHigh = 0x80000000u;
const wchar_t* const kString = reinterpret_cast<const wchar_t*>(6);

struct Entry { uint32_t name, to; };
struct Tree {
    const uint8_t *base, *at;
    size_t size, room; // of the image, of the resource part
};
template <class T> T read(const void* p) {
    T v;
    memcpy(&v, p, sizeof v);
    return v;
}
bool open(const uint8_t* base, size_t size, Tree* t) {
    if (!base || size < 0x40 || read<uint16_t>(base) != 0x5a4d) return false;
    const uint32_t pe = read<uint32_t>(base + 0x3c);
    constexpr uint32_t kOptional = 24, kCount = kOptional + 108, kResources = kOptional + 112 + 2 * 8;
    if (pe > size || size - pe < kResources + 8 || read<uint32_t>(base + pe + kCount) <= 2) return false;
    const uint32_t at = read<uint32_t>(base + pe + kResources), room = read<uint32_t>(base + pe + kResources + 4);
    if (!at || at >= size || room > size - at || room < 16) return false;
    *t = {base, base + at, size, room};
    return true;
}
// The entries of one directory; nullptr when it does not lie in the resource part.
const uint8_t* entries(const Tree& t, uint32_t dir, uint32_t* count) {
    if (dir > t.room - 16) return nullptr;
    const uint32_t n = uint32_t{read<uint16_t>(t.at + dir + 12)} + read<uint16_t>(t.at + dir + 14);
    if (n > (t.room - dir - 16) / sizeof(Entry)) return nullptr;
    return *count = n, t.at + dir + 16;
}
bool is_number(const wchar_t* s) { return reinterpret_cast<uint64_t>(s) < 0x10000; }
// shortcut: names are compared without regard to the case of A to Z only, as resource compilers write them in capitals.
uint16_t upper(uint16_t c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
bool same_name(const Tree& t, uint32_t at, const wchar_t* want) {
    if (at > t.room - 2) return false;
    const uint32_t n = read<uint16_t>(t.at + at);
    if (n * 2 > t.room - at - 2) return false;
    for (uint32_t i = 0; i < n; i++)
        if (!want[i] || upper(read<uint16_t>(t.at + at + 2 + 2 * i)) != upper(static_cast<uint16_t>(want[i]))) return false;
    return !want[n];
}
// The entry for one step of the way, or for "#123" the number.
bool step(const Tree& t, uint32_t dir, const wchar_t* want, uint32_t* to) {
    uint32_t n = 0;
    const uint8_t* const e = entries(t, dir, &n);
    uint64_t number = reinterpret_cast<uint64_t>(want);
    if (!is_number(want) && want[0] == '#') {
        number = 0;
        for (const wchar_t* p = want + 1; *p >= '0' && *p <= '9' && number < 0x10000; p++) number = number * 10 + static_cast<uint32_t>(*p - '0');
    }
    for (uint32_t i = 0; e && i < n; i++) {
        const Entry one = read<Entry>(e + i * sizeof(Entry));
        if (number < 0x10000 ? one.name == number : (one.name & kHigh) && same_name(t, one.name & ~kHigh, want)) return *to = one.to, true;
    }
    return false;
}

const Module* owner(void* module) {
    const Module* const m = module_at(module);
    return m && m->base == module && m->image ? m : nullptr;
}
const uint8_t* find(void* module, const wchar_t* type, const wchar_t* name, uint16_t language) {
    const Module* const m = owner(module);
    uint32_t error = kNoData;
    const uint8_t* const found = m ? resource_find(m->base, m->size, type, name, language, &error) : nullptr;
    return set_error(found ? kErrNone : error), found;
}

struct Wide {
    wchar_t text[256];
    const wchar_t* w = text;
    explicit Wide(const char* s) {
        if (reinterpret_cast<uint64_t>(s) < 0x10000) w = reinterpret_cast<const wchar_t*>(s);
        else if (MultiByteToWideChar(CP_UTF8, 0, s, -1, text, 256) <= 0) text[0] = 0;
    }
};

const void* FindResourceExW(void* m, const wchar_t* type, const wchar_t* name, uint16_t language) { return find(m, type, name, language); }
const void* FindResourceW(void* m, const wchar_t* name, const wchar_t* type) { return find(m, type, name, 0); }
const void* FindResourceExA(void* m, const char* type, const char* name, uint16_t language) { return find(m, Wide(type).w, Wide(name).w, language); }
const void* FindResourceA(void* m, const char* name, const char* type) { return find(m, Wide(type).w, Wide(name).w, 0); }
const void* LoadResource(void* module, const uint8_t* entry) {
    const Module* const m = owner(module);
    if (!m || !entry || entry < m->base || entry > m->base + m->size - 16) return set_error(kErrBadHandle), nullptr;
    const uint32_t at = read<uint32_t>(entry), size = read<uint32_t>(entry + 4);
    if (at > m->size || size > m->size - at) return set_error(kNoData), nullptr;
    return set_error(kErrNone), m->base + at;
}
const void* LockResource(const void* data) { return data; }
uint32_t SizeofResource(void* module, const uint8_t* entry) {
    const Module* const m = owner(module);
    if (!m || !entry || entry < m->base || entry > m->base + m->size - 16) return set_error(kErrBadHandle), 0;
    return set_error(kErrNone), read<uint32_t>(entry + 4);
}
int FreeResource(const void*) { return 0; }

// A string table holds sixteen texts, each a length and that many letters.
const uint8_t* string_at(void* module, uint32_t id, uint32_t* length) {
    const uint8_t* const entry = find(module, kString, reinterpret_cast<const wchar_t*>(uint64_t{(id >> 4) + 1}), 0);
    const uint8_t* p = entry ? static_cast<const uint8_t*>(LoadResource(module, entry)) : nullptr;
    if (!p) return nullptr;
    const uint8_t* const end = p + read<uint32_t>(entry + 4);
    for (uint32_t i = 0; end - p >= 2; i++) {
        const uint32_t n = read<uint16_t>(p);
        if (2 * n > static_cast<uint32_t>(end - p - 2)) break;
        if (i == (id & 15)) return n ? (*length = n, p + 2) : (set_error(kNoName), nullptr);
        p += 2 + 2 * n;
    }
    return set_error(kNoName), nullptr;
}
int LoadStringW(void* module, uint32_t id, wchar_t* out, int cap) {
    uint32_t n = 0;
    const uint8_t* const s = string_at(module, id, &n);
    if (!out) return answer(false, kErrBadParameter);
    if (!cap) { // the pointer into the resource itself
        if (s) memcpy(out, &s, sizeof s);
        return s ? static_cast<int>(n) : 0;
    }
    if (cap < 0) return answer(false, kErrBadParameter);
    if (!s) return out[0] = 0, 0;
    if (n > static_cast<uint32_t>(cap - 1)) n = static_cast<uint32_t>(cap - 1);
    memcpy(out, s, 2 * n);
    return out[n] = 0, static_cast<int>(n);
}
int LoadStringA(void* module, uint32_t id, char* out, int cap) {
    uint32_t n = 0;
    const uint8_t* const s = string_at(module, id, &n);
    if (!out || cap <= 0) return answer(false, kErrBadParameter);
    int got = 0;
    if (s) {
        wchar_t* const w = static_cast<wchar_t*>(malloc(2 * n));
        for (uint32_t k = w ? n : 0; k && !got; k--) { // cut at a whole letter
            memcpy(w, s, 2 * k);
            got = WideCharToMultiByte(CP_UTF8, 0, w, static_cast<int>(k), out, cap - 1, nullptr, nullptr);
        }
        free(w);
    }
    return out[got] = 0, got;
}

// What a callback gets for a name: the number, or a copy of the text that lives as long as the call.
template <class C> struct Name {
    C text[256];
    const C* give;
    Name(const Tree& t, uint32_t name) {
        if (!(name & kHigh)) { give = reinterpret_cast<const C*>(uint64_t{name}); return; }
        const uint32_t at = name & ~kHigh;
        uint32_t n = at <= t.room - 2 ? read<uint16_t>(t.at + at) : 0;
        if (n > 255 || (n && n * 2 > t.room - at - 2)) n = 0;
        wchar_t w[256];
        if (n) memcpy(w, t.at + at + 2, 2 * n);
        w[n] = 0;
        convert(w, text);
        give = text;
    }
    static void convert(const wchar_t* w, wchar_t* out) { memcpy(out, w, 256 * sizeof *w); }
    static void convert(const wchar_t* w, char* out) {
        if (WideCharToMultiByte(CP_UTF8, 0, w, -1, out, 256, nullptr, nullptr) <= 0) out[0] = 0;
    }
};
// Walks the directory reached by the steps in way[0..depth) and hands every entry to each().
template <class Each> int walk(void* module, const wchar_t* const* way, int depth, uint32_t missing, Each each) {
    const Module* const m = owner(module);
    Tree t;
    if (!m || !open(m->base, m->size, &t)) return answer(false, kNoData);
    uint32_t dir = 0, to = 0, n = 0;
    for (int i = 0; i < depth; i++) {
        if (!step(t, dir, way[i], &to) || !(to & kHigh)) return answer(false, i ? kNoName : missing);
        dir = to & ~kHigh;
    }
    const uint8_t* const e = entries(t, dir, &n);
    for (uint32_t i = 0; e && i < n; i++)
        if (!each(t, read<Entry>(e + i * sizeof(Entry)).name)) return 0;
    return answer(n != 0, missing);
}
template <class C> int EnumTypes(void* module, MsFn<int, void*, const C*, int64_t> each, int64_t user) {
    if (!each) return answer(false, kErrBadParameter);
    return walk(module, nullptr, 0, kNoType, [&](const Tree& t, uint32_t name) { return each(module, Name<C>(t, name).give, user) != 0; });
}
template <class C> int enum_names(void* module, const wchar_t* type, const C* told, MsFn<int, void*, const C*, const C*, int64_t> each, int64_t user) {
    if (!each) return answer(false, kErrBadParameter);
    return walk(module, &type, 1, kNoType, [&](const Tree& t, uint32_t name) { return each(module, told, Name<C>(t, name).give, user) != 0; });
}
int EnumResourceNamesW(void* m, const wchar_t* type, MsFn<int, void*, const wchar_t*, const wchar_t*, int64_t> each, int64_t user) { return enum_names(m, type, type, each, user); }
int EnumResourceNamesA(void* m, const char* type, MsFn<int, void*, const char*, const char*, int64_t> each, int64_t user) { return enum_names(m, Wide(type).w, type, each, user); }
template <class C> int enum_languages(void* module, const wchar_t* type, const wchar_t* name, const C* told_type, const C* told_name,
                                      MsFn<int, void*, const C*, const C*, uint16_t, int64_t> each, int64_t user) {
    if (!each) return answer(false, kErrBadParameter);
    const wchar_t* const way[] = {type, name};
    return walk(module, way, 2, kNoType, [&](const Tree&, uint32_t language) { return each(module, told_type, told_name, static_cast<uint16_t>(language), user) != 0; });
}
int EnumResourceLanguagesW(void* m, const wchar_t* type, const wchar_t* name, MsFn<int, void*, const wchar_t*, const wchar_t*, uint16_t, int64_t> each, int64_t user) {
    return enum_languages(m, type, name, type, name, each, user);
}
int EnumResourceLanguagesA(void* m, const char* type, const char* name, MsFn<int, void*, const char*, const char*, uint16_t, int64_t> each, int64_t user) {
    return enum_languages(m, Wide(type).w, Wide(name).w, type, name, each, user);
}

int FindStringOrdinal(uint32_t how, const wchar_t* source, int n, const wchar_t* value, int count, int ignore_case) {
    constexpr uint32_t kStarts = 0x00100000, kEnds = 0x00200000, kFromStart = 0x00400000, kFromEnd = 0x00800000, kErrBadFlags = 1004;
    if (!source || !value || n < -1 || count < -1) return set_error(kErrBadParameter), -1;
    if (how != kStarts && how != kEnds && how != kFromStart && how != kFromEnd) return set_error(kErrBadFlags), -1;
    const auto length = [](const wchar_t* s) { int i = 0; while (s[i]) i++; return i; };
    if (n < 0) n = length(source);
    if (count < 0) count = length(value);
    set_error(kErrNone);
    const auto here = [&](int at) {
        for (int i = 0; i < count; i++) {
            uint16_t a = static_cast<uint16_t>(source[at + i]), b = static_cast<uint16_t>(value[i]);
            if (ignore_case) a = upper(a), b = upper(b);
            if (a != b) return false;
        }
        return true;
    };
    const int last = n - count;
    if (last < 0) return -1;
    if (how == kStarts) return here(0) ? 0 : -1;
    if (how == kEnds) return here(last) ? last : -1;
    for (int i = 0; i <= last; i++) {
        const int at = how == kFromStart ? i : last - i;
        if (here(at)) return at;
    }
    return -1;
}

const Row kRows[] = {
    VP_ROW(FindResourceW), VP_ROW(FindResourceA), VP_ROW(FindResourceExW), VP_ROW(FindResourceExA), VP_ROW(LoadResource), VP_ROW(LockResource),
    VP_ROW(SizeofResource), VP_ROW(FreeResource), VP_ROW(LoadStringW), VP_ROW(LoadStringA), VP_ROW(FindStringOrdinal),
    VP_ROW_AS("EnumResourceTypesW", EnumTypes<wchar_t>), VP_ROW_AS("EnumResourceTypesA", EnumTypes<char>),
    VP_ROW(EnumResourceNamesW), VP_ROW(EnumResourceNamesA), VP_ROW(EnumResourceLanguagesW), VP_ROW(EnumResourceLanguagesA),
};
const Table kTable = table_of(kRows);

}

const uint8_t* resource_find(const uint8_t* base, size_t size, const wchar_t* type, const wchar_t* name, uint16_t language, uint32_t* error) {
    Tree t;
    uint32_t to = 0, n = 0;
    if (!open(base, size, &t)) return *error = kNoData, nullptr;
    if (!step(t, 0, type, &to) || !(to & kHigh)) return *error = kNoType, nullptr;
    if (!step(t, to & ~kHigh, name, &to) || !(to & kHigh)) return *error = kNoName, nullptr;
    const uint32_t dir = to & ~kHigh;
    // the language asked for; with none asked for: neutral, then en-US, then the first there is
    const uint16_t wanted[] = {language, 0, 0x409};
    bool found = false;
    for (uint16_t w : wanted)
        if ((found = step(t, dir, reinterpret_cast<const wchar_t*>(uint64_t{w}), &to))) break;
        else if (language) break;
    if (!found) {
        const uint8_t* const e = entries(t, dir, &n);
        if (language || !e || !n) return *error = kNoLanguage, nullptr;
        to = read<Entry>(e).to;
    }
    if ((to & kHigh) || to > t.room - 16) return *error = kNoData, nullptr;
    return t.at + to;
}
const Table* resource_table() { return &kTable; }

}
}
