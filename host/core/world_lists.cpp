#include "world_lists.h"

#include <string.h>

namespace vp {
namespace {

constexpr uint32_t kSizeAt = 8, kRoomAt = 0xC, kSpotsAt = 0x20, kUsedAt = 0x28;
constexpr uint32_t kLeastSize = 0x40, kMostSize = 0x4000, kMostRoom = 65536;
constexpr uint32_t kTypeAt = 0x30;
constexpr uint8_t kTypes[kKinds] = {3, 0, 4};

constexpr uint32_t kAirRow = 24, kAirNameAt = 4, kAirRows = 4096;
constexpr uint32_t kAirNormalAt = 8, kAirBlendAt = 0x14, kAirFlags = 4;
constexpr uint32_t kAirOthersAt = 0x48, kAirOtherCountAt = 0x68, kAirListAt = 0x70, kAirListCountAt = 0x78, kAirMainAt = 0x16A0, kAirExtraAt = 0x16B0, kAirInsideAt = 0x308, kAirScaleAt = 0x31C;

ListGame g_game;
struct AirSet { uint32_t name; AirVar var; float value; };
AirSet g_air[kAirMost];
int g_air_count;
AirRow g_rows[kAirMost];
AirChange g_change;

template <class T> T at(uint64_t p) {
    T v;
    memcpy(&v, reinterpret_cast<const void*>(p), sizeof v);
    return v;
}
bool pointer(uint64_t p) { return p > 0xffff && !(p >> 47); }

using List = ListView;
bool list_of(Kind kind, List* out) {
    const uint64_t where = g_game.pools[static_cast<int>(kind)], it = where ? at<uint64_t>(where) : 0;
    if (!pointer(it)) return false;
    *out = {at<uint64_t>(it), at<uint64_t>(it + kSpotsAt), at<uint32_t>(it + kSizeAt), at<uint32_t>(it + kRoomAt), at<uint32_t>(it + kUsedAt)};
    return pointer(out->first) && pointer(out->spots) && out->size >= kLeastSize && out->size <= kMostSize && out->room && out->room <= kMostRoom && out->used;
}
bool taken(const List& l, uint32_t i) { return (at<uint32_t>(l.spots + i * 4ull) & l.used) == l.used; }

int air_place(uint32_t name) {
    const uint64_t rows = g_game.air_names && g_game.air ? at<uint64_t>(g_game.air_names) : 0;
    if (!pointer(rows) || !name) return -1;
    for (uint32_t i = 0; i < kAirRows && at<uint32_t>(rows + i * kAirRow) == i; i++)
        if (at<uint32_t>(rows + i * kAirRow + kAirNameAt) == name) return static_cast<int>(i);
    return -1;
}

}

void lists_install(const ListGame& game) { g_game = game, g_air_count = 0; }

bool list_size(Kind kind, int* used, int* room) {
    List l;
    if (!list_of(kind, &l)) return false;
    int n = 0;
    for (uint32_t i = 0; i < l.room; i++) n += taken(l, i);
    *used = n, *room = static_cast<int>(l.room);
    return true;
}

int list_all(Kind kind, WorldRef* out, int room) {
    List l;
    if (!g_game.name_of || !list_of(kind, &l)) return -1;
    const uint8_t type = kTypes[static_cast<int>(kind)];
    int n = 0;
    for (uint32_t i = 0; i < l.room; i++) {
        if (!taken(l, i)) continue;
        const uint64_t it = l.first + static_cast<uint64_t>(i) * l.size;
        if (type && at<uint8_t>(it + kTypeAt) != type) continue;
        alignas(16) WorldRef who = {};
        reinterpret_cast<void (*)(uint64_t, WorldRef*, uint32_t)>(g_game.name_of)(it, &who, 0);
        if (!who.a || !who.b || who.a == ~0ull || who.b == ~0ull) continue;
        if (n < room) out[n] = who;
        n++;
    }
    return n;
}

bool list_view(Kind kind, ListView* out) { return list_of(kind, out); }
bool list_handle(uint64_t object, uint32_t how, WorldRef* out) {
    List l;
    for (int k = 0; g_game.name_of && k < kKinds; k++) {
        if (!list_of(static_cast<Kind>(k), &l) || object < l.first || (object - l.first) % l.size || (object - l.first) / l.size >= l.room || !taken(l, static_cast<uint32_t>((object - l.first) / l.size))) continue;
        alignas(16) WorldRef who = {};
        reinterpret_cast<void (*)(uint64_t, WorldRef*, uint32_t)>(g_game.name_of)(object, &who, how);
        return *out = who, who.a || who.b;
    }
    return false;
}

const char* game_label(uint32_t label) {
    return label && g_game.label_text ? reinterpret_cast<const char* (*)(uint32_t, uint32_t)>(g_game.label_text)(label, 0) : nullptr;
}

bool air_known(uint32_t name) { return air_place(name) >= 0; }
bool air_get(uint32_t name, float* value) {
    const int place = air_place(name);
    if (place < 0) return false;
    *value = at<float>(g_game.air + static_cast<uint32_t>(place) * 4);
    return true;
}
bool air_var(uint32_t name, AirVar* out) { return air_var_at(air_place(name), out); }
bool air_var_at(int place, AirVar* out) {
    const uint64_t rows = place >= 0 && g_game.air_names && g_game.air ? at<uint64_t>(g_game.air_names) : 0, row = rows + static_cast<uint32_t>(place) * kAirRow;
    if (!pointer(rows) || static_cast<uint32_t>(place) >= kAirRows || at<int32_t>(row) != place) return false;
    *out = {place, at<uint32_t>(row + kAirBlendAt), at<float>(row + kAirNormalAt), at<float>(g_game.air + static_cast<uint32_t>(place) * 4)};
    return true;
}
AirRow air_row(const AirVar& var, float value) {
    constexpr uint32_t kWeighted = 3;
    return {var.place, value, var.blend == kWeighted ? 1.f : value};
}
AirChange air_change(const AirRow* rows, int count, int32_t priority) { return {1, count, rows, {}, 0, {}, 0, {}, kAirFlags, 0, priority, -1, 1.f, 0.f}; }
void air_put(const AirChange* change, float strength, int32_t priority) {
    if (g_game.air_push) reinterpret_cast<void (*)(const AirChange*, float, int32_t)>(g_game.air_push)(change, strength, priority);
}
int air_changes(const AirChange* const** out) {
    const uint64_t list = g_game.air_cycle ? at<uint64_t>(g_game.air_cycle + kAirListAt) : 0;
    return pointer(list) ? *out = reinterpret_cast<const AirChange* const*>(list), at<uint16_t>(g_game.air_cycle + kAirListCountAt) : 0;
}
int air_line(bool main, const AirLine** out) {
    const uint64_t line = g_game.air_cycle ? g_game.air_cycle + (main ? kAirMainAt : kAirExtraAt) : 0, first = line ? at<uint64_t>(line) : 0;
    return pointer(first) ? *out = reinterpret_cast<const AirLine*>(first), at<uint16_t>(line + 8) : 0;
}
bool air_state(AirState* out) {
    if (!g_game.air_state) return false;
    const uint64_t s = g_game.air_state, others = g_game.air_cycle + kAirOthersAt;
    *out = {at<int32_t>(s), at<float>(s + 4), at<int32_t>(s + 8), at<float>(s + 0xC), at<float>(s + 0x10), at<uint8_t>(s + 0x14), at<float>(s + kAirInsideAt), at<float>(s + kAirScaleAt), {}, {}, at<int32_t>(g_game.air_cycle + kAirOtherCountAt)};
    if (out->others < 0 || out->others > 4) out->others = 0;
    for (int i = 0; i < out->others; i++) out->from[i] = at<uint32_t>(others + static_cast<uint32_t>(i) * 8), out->to[i] = at<uint32_t>(others + static_cast<uint32_t>(i) * 8 + 4);
    return true;
}
bool air_set(uint32_t name, float value) {
    AirVar var;
    if (!g_game.air_push || !air_var(name, &var)) return false;
    for (int i = 0; i < g_air_count; i++)
        if (g_air[i].name == name) return g_air[i].value = value, true;
    if (g_air_count == kAirMost) return false;
    g_air[g_air_count++] = {name, var, value};
    return true;
}
void air_clear(uint32_t name) {
    int kept = 0;
    for (int i = 0; name && i < g_air_count; i++)
        if (g_air[i].name != name) g_air[kept++] = g_air[i];
    g_air_count = kept;
}
void air_frame() {
    if (!g_air_count) return;
    for (int i = 0; i < g_air_count; i++) g_rows[i] = air_row(g_air[i].var, g_air[i].value);
    g_change = air_change(g_rows, g_air_count, kAirLast), air_put(&g_change, 1.f, -1);
}

}
