// The mods' streamed files going into the game (host/core/loose.cpp) against a made-up game: its raw file device, three stores with free places, the function that takes a new file. From the project's folder:
// xcrun clang++ -std=c++17 -Wall -Wextra -O1 -fsanitize=undefined -fno-sanitize-recover=all -Ihost/core -o /tmp/loose_test tests/loose_test.cpp host/core/loose.cpp && /tmp/loose_test
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include <map>
#include <string>
#include <vector>

#include "loose.h"

using namespace vp;
template <class T> static uint64_t address(T* p) { return reinterpret_cast<uint64_t>(p); }
template <class T> static void put(uint64_t at, T v) { memcpy(reinterpret_cast<void*>(at), &v, sizeof v); }
template <class T> static T get(uint64_t at) { T v; memcpy(&v, reinterpret_cast<void*>(at), sizeof v); return v; }

struct Row { uint32_t magic, flags; uint64_t pages, size, time; const char* path; uint64_t kind; };
static Row g_rows[1024];
static std::vector<std::string> g_paths(1, "none"), g_held;
static std::map<uint32_t, uint32_t> g_index; /* entry -> place in its store */
static uint8_t g_raw[0x2800], g_table[0x20 + 0x418], g_manager[503 * 0xA0 + 0x10000];
static uint32_t g_handles[4096], g_bits[128], g_asked[128];
static uint64_t g_modules[256];
struct Store {
    uint8_t is[0x100] = {}, table[0x20 + 0x100] = {};
    uint8_t slots[64 * 16] = {}, names[64 * 16] = {};
    uint32_t used = 0;
};
static Store g_models, g_types, g_odd;

static uint32_t kind_by(const char* path) {
    const char* const dot = strrchr(path, '.');
    return !dot || dot[1] != 'p' ? 0xFF : !strcmp(dot + 2, "dr") ? 2 : !strcmp(dot + 2, "typ") ? 74 : !strcmp(dot + 2, "map") ? 73 : 0xFF;
}
static uint32_t entry_of(uint64_t, const char* path, uint32_t, uint32_t) {
    for (size_t i = 1; i < g_paths.size(); i++) if (g_paths[i] == path) return static_cast<uint32_t>(i);
    g_paths.push_back(path), g_rows[g_paths.size() - 1].kind = 0xFF, put(address(g_raw) + 0x27A8, static_cast<uint32_t>(g_paths.size()));
    return static_cast<uint32_t>(g_paths.size() - 1);
}
static uint32_t hash32(uint64_t, uint32_t entry) { return entry * 3; }
static uint64_t hash64(uint64_t, uint32_t entry) { return uint64_t{entry} << 40 | 5; }
static uint32_t kind(uint64_t, uint32_t entry) { return kind_by(g_rows[entry].path); }
static uint32_t the_order(uint64_t, uint32_t) { return 9; }
static uint32_t find(uint64_t store, const void* key) { /* the key has to fit the store */
    const bool wide = store != address(g_types.is);
    const uint32_t what = get<uint32_t>(address(key));
    const uint64_t hash = get<uint64_t>(address(key) + 8);
    if (what != (wide ? 4u : 3u)) return ~0u;
    for (const auto& one : g_index) if (get<uint64_t>(address(&g_modules[kind_by(g_paths[one.first].c_str()) & 0xFF])) == store || g_paths[one.first].find(".z") != std::string::npos) if (hash == (wide ? hash64(0, one.first) : hash32(0, one.first))) return one.second;
    return ~0u;
}
static uint32_t add_model(uint64_t, uint32_t, uint64_t) { return 0; }
static uint32_t add_types(uint64_t, uint32_t, uint64_t) { return 1; }
static uint32_t add_odd(uint64_t, uint32_t, uint64_t) { return 2; }
static uint32_t enlist(uint32_t entry) { /* as the game does it: the next free place, and the file in it */
    Store& s = kind_by((std::string("m.p") + (strrchr(g_rows[entry].path, '.') + 2)).c_str()) == 74 ? g_types : g_models;
    const uint32_t place = s.used++, first = get<uint32_t>(address(s.is) + 8);
    g_index[entry] = place, g_handles[first + place] = entry, g_bits[(first + place) / 32] |= 1u << (first + place) % 32;
    return first + place;
}
static void hold(const char* path) { g_held.push_back(path); }

static void make(Store* s, uint32_t first, uint32_t version, uint64_t add, bool wide, uint32_t kinds) {
    const uint64_t is = address(s->is), table = address(s->table) + 0x20;
    s->table[0x20 - 0x15] = wide, put(table + 0x18, address(&find)), put(table + 0xE8, add), put(is, table);
    put(is + 8, first), put<uint32_t>(is + 0x10, 5000), put(is + 0x2C, version), put(is + 0x38, address(s->slots)), put<uint32_t>(is + 0x40, 16), put<uint32_t>(is + 0x50, 0), put(is + 0x78, address(s->names)), put<uint32_t>(is + 0x94, 0);
    for (uint32_t i = 0; i < 40; i++) put(address(s->slots) + 16 * i, i == 39 ? ~1u : i + 1), put(address(s->names) + (wide ? 16 * i + 12 : 12 * i + 8), i == 39 ? ~0u : i + 1);
    g_modules[kinds] = is;
}
static LooseFile file(const char* path, uint32_t system, uint32_t graphics) { return {path, 0x1F00 | (system & 15) << 4 | (graphics & 15), uint64_t{graphics} << 32 | system, 100, 0}; }

static int g_checks, g_bad;
#define CHECK(what) check(what, #what, __LINE__)
static void check(bool good, const char* text, int line) {
    g_checks++;
    if (!good) g_bad++, fprintf(stderr, "line %d: %s\n", line, text);
}

int main() {
    const uint64_t raw = address(g_raw), manager = address(g_manager), handles = address(g_handles), bits = address(g_bits), table = address(g_table) + 0x20;
    put(raw, table), put(raw + 0x25A8, address(g_rows)), put<uint32_t>(raw + 0x27A8, 1);
    put(table + 0x2A8, address(&hash32)), put(table + 0x2B0, address(&hash64)), put(table + 0x2B8, address(&kind)), put(table + 0x188, address(&the_order));
    for (uint32_t i = 0; i < 503; i++) put(manager + i * 0xA0 + 0x68, address(g_asked));
    static uint32_t loaded[256];
    put(manager + 0x16850, address(loaded));
    make(&g_models, 100, 0xB1, address(&add_model), true, 2), make(&g_types, 200, 0, address(&add_types), false, 74), make(&g_odd, 300, 0, address(&add_odd), true, 73);
    const LooseGame game = {address(&raw), address(&entry_of), address(g_modules), address(&manager), address(&handles), address(&bits), address(&the_order), 0, 0, 0, 0x1111, 0x2222, address(&enlist), address(&add_model), address(&add_types), 0x3333,
                            address(&hold)};
    static_assert(sizeof(Row) == 0x30, "row");
    loose_install(game);
    LooseFacts f;
    // a new model: only once the scripts run; then it has a place of its own
    const LooseFile model = file("/data/a/lamp.pdr", 0x10B, 0x101), types = file("/data/a/lamp.ztyp", 0x100, 0x3);
    CHECK(loose_put(model, &f, false) == Loose::NoSlot && !f.added);
    CHECK(loose_put(model, &f, true) == Loose::Done && f.added && f.index == 100 && !loose_is_types(f) && loose_holds(f));
    CHECK(loose_put(model, &f, true) == Loose::Done && !f.added); // again: it is there
    // its archetype: the store has no version, names of 32 bits, and the game has to hold the file
    CHECK(loose_put(types, &f, true) == Loose::Done && f.added && f.index == 200 && loose_is_types(f) && !loose_loaded(f));
    loose_hold_types(types.path);
    CHECK(g_held.size() == 1 && g_held[0] == types.path);
    loaded[200 / 32] |= 1u << 200 % 32;
    CHECK(loose_loaded(f));
    // of another version, of a store nobody knows how to add to, without a free place
    CHECK(loose_put(file("/data/a/old.pdr", 0x10A, 0x101), &f, true) == Loose::BadKind);
    CHECK(loose_put(file("/data/a/town.pmap", 0x100, 0x103), &f, true) == Loose::NoSlot);
    put(address(g_models.is) + 0x94, 30u);
    CHECK(loose_put(file("/data/a/more.pdr", 0x10B, 0x101), &f, true) == Loose::Full);
    put(address(g_models.is) + 0x10, 240u); // a small store keeps fewer places free
    CHECK(loose_put(file("/data/a/more.pdr", 0x10B, 0x101), &f, true) == Loose::Done && f.added);
    put(address(g_models.is) + 0x94, 0u);
    // files of the PC: what the chip reads has to come from the loader; everything else is the same on both
    CHECK(loose_put(file("/data/a/raw.zdr", 0x10B, 0x101), &f, true) == Loose::Graphics && loose_put(file("/data/a/raw.zbdr", 0x100, 0x106), &f, true) == Loose::Graphics);
    CHECK(loose_put(file("/data/a/raw.zdr", 0x10B, 0x1), &f, true) == Loose::Done && f.added);
    CHECK(loose_put(file("/data/a/town.zmap", 0x100, 0x103), &f, true) == Loose::NoSlot);
    CHECK(loose_put({"/data/a/x.pdr", 0x62, 0, 100, 0}, &f, true) == Loose::BadFile);
    fprintf(stderr, "%d checks, %d wrong\n", g_checks, g_bad);
    return g_bad != 0;
}
