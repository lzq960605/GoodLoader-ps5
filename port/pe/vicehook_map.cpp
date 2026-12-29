#include "host_blips.h"
#include "vicehook.h"

namespace vp {
namespace pe {
namespace {

constexpr uint64_t kAdd = 0x09692FFDAAB262ACull, kMove = 0x1DC2B631B0098B0Aull, kRemove = 0xB8555AB50D3C3625ull, kWhere = 0x6C660BB25792A0F9ull,
                   kLabel = 0xDDBB343E2839E45Eull, kSprite = 0xF812ADA38B08B2CDull, kColourOn = 0x40E921D099D2C9B5ull, kColourOff = 0xC2873E904FA62842ull;
constexpr uint32_t kWaypoint = 0x85C4987B;
struct Marker { int id; WorldRef on; uint32_t colour; float times, own[2], put[2]; };
constexpr int kMost = 256;
Marker g_markers[kMost];
int g_count;

// The game's own record of a marker; 0 when it has that marker no more.
constexpr uint32_t kStyleAt = 0x88, kSizeAt = 0xE8, kCategoryAt = 0x110, kSpriteAt = 0x128, kIdAt = 0x140, kGoneAt = 0x14A;
template <class T> T& at(uint64_t p) { return *reinterpret_cast<T*>(p); }
uint64_t record_of(int id) {
    constexpr uint32_t kSize = 0x150;
    struct Pool { uint64_t first; uint32_t size, count; };
    const Pool* const pool = at<const Pool*>(VP_BLIPS_POOL);
    const uint32_t i = static_cast<uint32_t>(id) >> 8;
    if (!id || !pool || !pool->first || pool->size != kSize || i >= pool->count) return 0;
    const uint64_t record = pool->first + uint64_t{i} * kSize;
    return at<int>(record + kIdAt) == id && !at<uint8_t>(record + kGoneAt) ? record : 0;
}

int find(int id) {
    for (int i = 0; id && tick_thread() && i < g_count; i++)
        if (g_markers[i].id == id) return i;
    return -1;
}
bool move_to(int id, const Vec3& to) {
    uint64_t cells[3] = {static_cast<uint32_t>(id), 0, 0};
    memcpy(&cells[1], &to, sizeof to);
    return native_run(kMove, cells, 3)[0] & 0xff;
}
bool place_of(const WorldRef& who, Vec3* out) {
    if (!entity_there(who)) return false;
    memcpy(out, ask(kWhere, who.a, who.b, 0), sizeof *out);
    return true;
}
int add(const Vec3& at, uint32_t style, const WorldRef& on) {
    if (g_count == kMost) return 0;
    uint64_t cells[3] = {style ? style : kWaypoint, 0, 0};
    memcpy(&cells[1], &at, sizeof at);
    const int id = static_cast<int>(native_run(kAdd, cells, 3)[0]);
    if (id) g_markers[g_count++] = {id, on, 0, 0.f, {}, {}};
    return id;
}

int marker_add(Vec3 at, uint32_t style) { return tick_thread() ? add(at, style, {}) : 0; }
int marker_on(WorldRef who, uint32_t style) {
    Vec3 at;
    return tick_thread() && place_of(who, &at) ? add(at, style, who) : 0;
}
int marker_move(int id, Vec3 to) {
    const int i = find(id);
    if (i < 0) return 0;
    g_markers[i].on = {};
    return move_to(id, to);
}
int marker_name(int id, uint32_t label) { return label && find(id) >= 0 ? ask(kLabel, id, label), 1 : 0; }
int marker_sprite(int id, uint32_t sprite) { return sprite && find(id) >= 0 ? ask(kSprite, id, sprite, 1), 1 : 0; }
// The size the map draws with stands in the record, across and down. The game writes the sprite's own there with every sprite, so a number that is not ours is a new one of its own.
bool resize(Marker& m) {
    const uint64_t record = record_of(m.id);
    if (!record) return false;
    float* const now = &at<float>(record + kSizeAt);
    float own[2];
    for (int i = 0; i < 2; i++) {
        own[i] = now[i] == m.put[i] ? m.own[i] : now[i];
        if (!(own[i] > 0.f && own[i] <= 100.f)) return false;
    }
    for (int i = 0; i < 2; i++) m.own[i] = own[i], now[i] = m.put[i] = own[i] * m.times;
    return true;
}
int marker_scale(int id, float scale) {
    const int i = scale > 0.f && scale <= 10.f ? find(id) : -1;
    if (i < 0) return 0;
    const float before = g_markers[i].times;
    g_markers[i].times = scale;
    if (resize(g_markers[i])) return 1;
    return g_markers[i].times = before, 0;
}
struct MarkerInfo { uint32_t style, sprite, category; float scale; };
int marker_info(int id, MarkerInfo* out) {
    const uint64_t record = out ? record_of(id) : 0, sprite = record ? at<uint64_t>(record + kSpriteAt) : 0;
    if (!record) return 0;
    return *out = {at<uint32_t>(record + kStyleAt), sprite ? at<uint32_t>(sprite + 8) : 0, at<uint32_t>(record + kCategoryAt), at<float>(record + kSizeAt)}, 1;
}
int marker_colour(int id, uint32_t colour) {
    const int i = find(id);
    if (i < 0) return 0;
    if (g_markers[i].colour) ask(kColourOff, id, g_markers[i].colour), g_markers[i].colour = 0;
    if (!colour) return 1;
    if (!(ask(kColourOn, id, colour)[0] & 0xff)) return 0;
    g_markers[i].colour = colour;
    return 1;
}
int marker_remove(int id) {
    const int i = find(id);
    if (i < 0) return 0;
    uint64_t cell = static_cast<uint32_t>(id);
    ask(kRemove, &cell);
    if (static_cast<uint32_t>(cell)) return 0;
    g_markers[i] = g_markers[--g_count];
    return 1;
}
void follow() {
    for (int i = 0; i < g_count; i++) {
        Marker& m = g_markers[i];
        Vec3 to;
        if (m.times > 0.f) resize(m);
        if (!(m.on.a || m.on.b)) continue;
        if (place_of(m.on, &to)) move_to(m.id, to);
        else m.on = {};
    }
}

const Row kRows[] = {
    VP_ROW_AS("mapMarkerAdd", marker_add), VP_ROW_AS("mapMarkerAddForEntity", marker_on), VP_ROW_AS("mapMarkerMove", marker_move),
    VP_ROW_AS("mapMarkerRemove", marker_remove), VP_ROW_AS("mapMarkerName", marker_name), VP_ROW_AS("mapMarkerSprite", marker_sprite),
    VP_ROW_AS("mapMarkerColour", marker_colour), VP_ROW_AS("mapMarkerScale", marker_scale), VP_ROW_AS("mapMarkerInfo", marker_info),
};
}

uint64_t marker_record(int id) { return record_of(id); }

const Family kMapFamily = {table_of(kRows), nullptr, &follow};

}
}
