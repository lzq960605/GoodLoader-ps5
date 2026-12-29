// The time cycle table of VISE (vise/timecycle.hpp, MIT, (c) 2026 letilav0). On the PC a hook writes behind the game; here the layers are changes of the game's own kind, put in line in every frame,
// and the game blends them. So a layer is gone in the frame after it is let go, and what the game's blending cannot do (the smaller or the larger of two values, raising by a factor) is NOT_SUPPORTED.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../host/core/world_lists.h"
#include "pauselayout.h"
#include "vicehook.h"
#include "vise_core.h"
#include "vise_tables.h"

namespace vp {
namespace pe {
namespace {

using Status = vise_status_t;
constexpr int kMost = 256, kModifiers = 64;
constexpr float kMostStrength = 10.f, kMostSeconds = 3600.f, kThin = 0.001f;
struct Name { const char* name; uint32_t hash; };
constexpr Name kFriendly[] = {
    {"sun_col_r", 0xEB32E536}, {"sun_col_g", 0x53D5B682}, {"sun_col_b", 0x0E172B06}, {"sun_intensity", 0x83C772E2}, {"moon_intensity", 0x08193ED8},
    {"ambient_sky", 0x33C35214}, {"sun_illuminance", 0xA9C33D4F}, {"sun_scatter_mult", 0xF00B26BB}, {"moon_illuminance", 0xEE616637}, {"sun_scatter_r", 0x7ABB393D},
    {"sun_scatter_g", 0x0E1BE000}, {"sun_scatter_b", 0xA9439651}, {"sky_scatter_r", 0xE5187337}, {"sky_scatter_g", 0xA6977632}, {"sky_scatter_b", 0xCA05BD0E},
    {"sun_disc_size", 0xCC8171FC}, {"fog_density", 0x1FB58908}, {"fog_height", 0x6BBDA9C6}, {"fog_falloff", 0x367C09A2}, {"fog_density_layer_1", 0x55CD3591},
    {"fog_volume_mult", 0xCBDCD988}, {"sky_col_r", 0x8C2A20CC}, {"sky_col_g", 0x9BE44044}, {"sky_col_b", 0xE4475109}, {"sky_intensity", 0x101842DD}, {"haze", 0x49344759},
    {"fog_shadow", 0xCB6558B5}, {"light_pollution", 0x810C9AF5}, {"light_pollution_r", 0x243C8A0C}, {"light_pollution_g", 0xF81431D8}, {"light_pollution_b", 0xB57BAC98},
    {"bloom", 0x5023E4B8}, {"desaturation", 0x66C4FCF2}, {"film_grain", 0xAA4D2860}, {"vignette", 0xC51C8494}, {"exposure", 0xE23A8279}, {"exposure_tweak", 0x34A0C760},
    {"chromatic_aberration", 0xB0709481}, {"contrast", 0xAD957EFF}, {"color_temp", 0x9130F059}, {"color_tint", 0x9C27E2F7}, {"wetness_max", 0x6BE7BF59},
};

struct Layer {
    uint64_t owner;
    char id[VISE_TIMECYCLE_ID_MAX];
    uint32_t name;
    bool used, var, leaving;
    float level, target, rate; // how strong it is, where that goes, and how fast in a second
    int32_t order, priority;   // among the layers; and the priority in the game's line, for a modifier
    uint32_t mode;
    float value, before;
    AirVar at;
    AirRow row;
    AirChange change; // the game holds on to it until the next frame, so a layer's place is never freed, only used again
};
Layer* g_layers;
int g_order[kMost], g_count;
uint32_t g_last;
uint64_t g_frames, g_pushed, g_written;

uint32_t hash_of(uint32_t hash, const char* name) { return hash ? hash : name && *name ? label_hash(name) : 0; }
uint32_t var_hash_of(uint32_t hash, const char* name) {
    for (const Name& n : kFriendly)
        if (!hash && name && !strcasecmp(name, n.name)) return n.hash;
    return hash_of(hash, name);
}
int find_change(uint32_t name) { // its place in the game's list, -1 when it has none of that name
    AirState s;
    const AirChange* const* all;
    for (int i = 0; air_state(&s) && i < s.others; i++)
        if (s.from[i] == name) { name = s.to[i]; break; }
    for (int i = 0, n = name ? air_changes(&all) : 0; i < n; i++)
        if (all[i] && all[i]->name == name) return i;
    return -1;
}
const AirChange* change_at(int i) {
    const AirChange* const* all;
    return i >= 0 && i < air_changes(&all) ? all[i] : nullptr;
}

bool plain(const AirVar& v) { return v.blend == 2 || v.blend == 3; } // goes to a value by the strength
bool can_do(const AirVar& v, uint32_t mode, float value) {
    switch (mode) {
    case VISE_TC_BLEND_REPLACE: return v.blend != 6 || value <= v.now;
    case VISE_TC_BLEND_ADD: return plain(v);
    case VISE_TC_BLEND_MULTIPLY: return plain(v) && value >= 0.f && value <= 1.f;
    default: return false;
    }
}
float as_row(Layer* l) { // the row and the strength with which the game's blending comes to what the layer wants
    switch (l->mode) {
    case VISE_TC_BLEND_ADD: return l->row = air_row(l->at, l->value * l->level / kThin), l->level > 0.f ? kThin : 0.f; // a little of a very large value: the value under it stays, but for a thousandth
    case VISE_TC_BLEND_MULTIPLY: return l->row = air_row(l->at, 0.f), (1.f - l->value) * l->level;                    // as far to nothing as the factor leaves away
    default: return l->row = air_row(l->at, l->value), l->level;
    }
}

void drop(int i) {
    g_layers[g_order[i]].used = false;
    memmove(g_order + i, g_order + i + 1, static_cast<size_t>(--g_count - i) * sizeof *g_order);
}
Layer* layer_of(uint64_t owner, const char* id, bool var, uint32_t name, int* at = nullptr) {
    for (int i = 0; i < g_count; i++) {
        Layer& l = g_layers[g_order[i]];
        if (l.owner == owner && l.var == var && !strcmp(l.id, id) && (!var || l.name == name)) return at ? *at = i : 0, &l;
    }
    return nullptr;
}
bool good_id(const char* id) {
    size_t n = 0;
    for (; id && n < VISE_TIMECYCLE_ID_MAX && id[n]; n++) {
        const char c = id[n];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == ':' || c == '.')) return false;
    }
    return n && n < VISE_TIMECYCLE_ID_MAX;
}
bool between(float v, float most) { return v >= 0.f && v <= most; }
// A layer in its place: a new one, or the one of that name with new numbers. Its strength goes on from where it is.
Status put(Layer want, float seconds) {
    if (!g_layers && !(g_layers = static_cast<Layer*>(calloc(kMost, sizeof *g_layers)))) return VISE_ERR_OUT_OF_MEMORY;
    int old = -1, kind = 0;
    if (const Layer* const l = layer_of(want.owner, want.id, want.var, want.name, &old)) want.level = l->level, want.before = l->before;
    for (int i = 0; i < g_count; i++) kind += g_layers[g_order[i]].var == want.var;
    if (old >= 0) drop(old);
    else if (g_count == kMost || (!want.var && kind == kModifiers)) return VISE_ERR_OUT_OF_MEMORY;
    if (seconds <= 0.f) want.level = want.target;
    want.rate = seconds > 0.f ? fabsf(want.target - want.level) / seconds : 0.f, want.used = true;
    int slot = 0, at = g_count;
    while (g_layers[slot].used) slot++;
    while (at > 0 && g_layers[g_order[at - 1]].order > want.order) g_order[at] = g_order[at - 1], at--;
    return g_layers[slot] = want, g_order[at] = slot, g_count++, VISE_OK;
}
Status let_go(uint64_t owner, const char* id, bool var, uint32_t name, float seconds) {
    if (!good_id(id) || !between(seconds, kMostSeconds)) return VISE_ERR_INVALID_ARG;
    if (!tick_thread()) return VISE_ERR_UNAVAILABLE;
    bool any = false;
    for (int i = g_count; i-- > 0;) {
        Layer& l = g_layers[g_order[i]];
        if (l.owner != owner || l.var != var || strcmp(l.id, id) || (var && name && l.name != name)) continue;
        any = true;
        if (seconds <= 0.f || l.level <= 0.f) drop(i);
        else l.target = 0.f, l.rate = l.level / seconds, l.leaving = true;
    }
    return any ? VISE_OK : VISE_ERR_NOT_FOUND;
}

VISE_CALL int32_t is_available(void*) { AirState s; return tick_thread() && air_state(&s); }
VISE_CALL Status status(void*, char* out, uint32_t cap) {
    if (!out || !cap) return VISE_ERR_INVALID_ARG;
    return snprintf(out, cap, "%s", !is_available(nullptr) ? "offline" : g_count ? "armed" : "ready"), VISE_OK;
}
uint32_t name_at(int i) { const AirChange* const c = change_at(i); return c ? c->name : 0; }
VISE_CALL Status script_state(void*, vise_timecycle_script_state_v1* out) {
    AirState s;
    if (!out || out->size < sizeof *out) return VISE_ERR_INVALID_ARG;
    if (!tick_thread() || !air_state(&s)) return VISE_ERR_UNAVAILABLE;
    return *out = {sizeof *out, s.script, name_at(s.script), s.script_strength, s.next, name_at(s.next), s.next_strength, s.next_rate, s.leaves, {}, s.inside, s.scale, 0}, VISE_OK;
}
void describe(int i, vise_timecycle_modifier_info_v1* out) {
    const AirChange& c = *change_at(i);
    *out = {sizeof *out, c.name, i, static_cast<uint32_t>(c.count), c.flags, c.priority, c.curve, c.strength, c.parts, 0, 0};
}
VISE_CALL Status find_modifier(void*, uint32_t hash, const char* name, vise_timecycle_modifier_info_v1* out) {
    if (!out || out->size < sizeof *out || !(hash = hash_of(hash, name))) return VISE_ERR_INVALID_ARG;
    if (!is_available(nullptr)) return VISE_ERR_UNAVAILABLE;
    const int i = find_change(hash);
    return i < 0 ? VISE_ERR_NOT_FOUND : (describe(i, out), VISE_OK);
}
template <class T, class F> Status hand_out(T* out, uint32_t cap, uint32_t* count, int all, F one) {
    uint32_t n = 0;
    for (uint32_t i = 0; cap && i < cap; i++)
        if (out[i].size < sizeof *out) return VISE_ERR_INVALID_ARG;
    for (int i = 0; i < all; i++)
        if (cap ? n < cap && one(i, out + n) : one(i, static_cast<T*>(nullptr))) n++;
    return *count = n, VISE_OK;
}
VISE_CALL Status list_modifiers(void*, vise_timecycle_modifier_info_v1* out, uint32_t cap, uint32_t* count) {
    if (!count || (cap && !out)) return VISE_ERR_INVALID_ARG;
    if (!is_available(nullptr)) return VISE_ERR_UNAVAILABLE;
    const AirChange* const* all;
    return hand_out(out, cap, count, air_changes(&all), [](int i, vise_timecycle_modifier_info_v1* to) {
        if (!change_at(i)) return false;
        if (to) describe(i, to);
        return true;
    });
}
VISE_CALL Status list_active(void*, vise_timecycle_active_entry_v1* out, uint32_t cap, uint32_t* count) { // what stands in the game's two lines now
    if (!count || (cap && !out)) return VISE_ERR_INVALID_ARG;
    if (!is_available(nullptr)) return VISE_ERR_UNAVAILABLE;
    const AirLine *more, *main;
    const int extra = air_line(false, &more), all = extra + air_line(true, &main);
    return hand_out(out, cap, count, all, [&](int i, vise_timecycle_active_entry_v1* to) {
        const AirLine& l = i < extra ? more[i] : main[i - extra];
        if (!l.change) return false;
        const char* const c = reinterpret_cast<const char*>(l.change);
        bool ours = g_layers && c >= reinterpret_cast<const char*>(g_layers) && c < reinterpret_cast<const char*>(g_layers + kMost);
        const int at = ours ? -1 : find_change(l.change->name);
        for (int j = 0; j < g_count; j++) ours = ours || (!g_layers[g_order[j]].var && g_layers[g_order[j]].name == l.change->name);
        if (to) *to = {sizeof *to, l.change->name, at, l.strength, l.priority, l.change->flags, i >= extra, ours, 0, 0};
        return true;
    });
}
VISE_CALL Status get_var(void*, uint32_t hash, const char* name, vise_timecycle_var_info_v1* out) {
    AirVar v;
    if (!out || out->size < sizeof *out || !(hash = var_hash_of(hash, name))) return VISE_ERR_INVALID_ARG;
    if (!is_available(nullptr)) return VISE_ERR_UNAVAILABLE;
    if (!air_var(hash, &v)) return VISE_ERR_NOT_FOUND;
    const Layer* over = nullptr;
    for (int i = 0; i < g_count; i++)
        if (const Layer& l = g_layers[g_order[i]]; l.var && l.name == hash) over = &l;
    return *out = {sizeof *out, hash, static_cast<uint32_t>(v.place), v.blend, v.normal, over ? over->before : v.now, v.now, over != nullptr, {}}, VISE_OK;
}
VISE_CALL Status push(void*, uint64_t owner, const vise_timecycle_modifier_push_v1* q) {
    if (!q || q->size < sizeof *q || !good_id(q->id) || !between(q->strength, kMostStrength) || !between(q->fade_seconds, kMostSeconds) || q->priority < -1) return VISE_ERR_INVALID_ARG;
    const uint32_t hash = hash_of(q->modifier_hash, q->modifier_name);
    if (!hash) return VISE_ERR_INVALID_ARG;
    if (!is_available(nullptr)) return VISE_ERR_UNAVAILABLE;
    Layer l = {};
    l.owner = owner, l.name = hash, l.target = q->strength, l.order = q->layer_order, l.priority = q->priority;
    return strcpy(l.id, q->id), put(l, q->fade_seconds); // the game may load a modifier of that name later: until then nothing is seen, as on the PC
}
VISE_CALL Status remove(void*, uint64_t owner, const char* id, float seconds) { return let_go(owner, id, false, 0, seconds); }
VISE_CALL Status set_var(void*, uint64_t owner, const vise_timecycle_var_override_v1* q) {
    if (!q || q->size < sizeof *q || !good_id(q->id) || !number(q->value) || !between(q->alpha, 1.f) || !between(q->fade_seconds, kMostSeconds) || q->blend_mode > VISE_TC_BLEND_MAX) return VISE_ERR_INVALID_ARG;
    const uint32_t hash = var_hash_of(q->var_hash, q->var_name);
    if (!hash) return VISE_ERR_INVALID_ARG;
    if (!is_available(nullptr)) return VISE_ERR_UNAVAILABLE;
    Layer l = {};
    if (!air_var(hash, &l.at)) return VISE_ERR_NOT_FOUND;
    if (!can_do(l.at, q->blend_mode, q->value)) return VISE_ERR_NOT_SUPPORTED;
    l.owner = owner, l.name = hash, l.var = true, l.target = q->alpha, l.order = q->priority, l.mode = q->blend_mode, l.value = q->value, l.before = l.at.now;
    return strcpy(l.id, q->id), put(l, q->fade_seconds);
}
VISE_CALL Status remove_var(void*, uint64_t owner, const char* id, uint32_t hash, const char* name, float seconds) { return let_go(owner, id, true, var_hash_of(hash, name), seconds); }
VISE_CALL Status preset(void*, uint64_t, const char* json, uint32_t, float, char* error, uint32_t cap) {
    if (error && cap) snprintf(error, cap, "time cycle presets in JSON are not read by this loader"); // shortcut: there is no JSON reader here yet; upgrade when a script brings a preset
    return json ? VISE_ERR_NOT_SUPPORTED : VISE_ERR_INVALID_ARG;
}
VISE_CALL uint32_t clear_owner(void*, uint64_t owner) {
    uint32_t n = 0;
    for (int i = tick_thread() ? g_count : 0; i-- > 0;)
        if (g_layers[g_order[i]].owner == owner) drop(i), n++;
    return n;
}
VISE_CALL Status stats(void*, vise_timecycle_stats_v1* out) {
    if (!out || out->size < sizeof *out) return VISE_ERR_INVALID_ARG;
    const AirChange* const* all;
    const AirLine* line;
    AirVar last = {};
    uint32_t vars = 0, layers = 0;
    for (int i = 0; i < g_count; i++) layers += !g_layers[g_order[i]].var;
    const bool here = is_available(nullptr);
    for (int i = 0; here && air_var_at(i, &last); i++) vars++;
    return *out = {sizeof *out, here ? static_cast<uint32_t>(air_changes(&all)) : 0, vars, here ? static_cast<uint32_t>(air_line(false, &line) + air_line(true, &line)) : 0, layers,
                   static_cast<uint32_t>(g_count) - layers, 0, 0, g_frames, g_pushed, g_written, 0}, VISE_OK;
}

int g_ctx;
const vise_timecycle_api_v1 kAir = {sizeof kAir, VISE_TIMECYCLE_API_VERSION, &g_ctx, is_available, status, script_state, find_modifier, list_modifiers, list_active, get_var, push, remove, set_var, remove_var, preset, clear_owner, stats};

}

void vise_air_frame() {
    constexpr float kLongest = 0.25f;
    const uint32_t now = host_ms();
    const float seconds = fminf(static_cast<float>(now - g_last) / 1000.f, kLongest);
    g_last = now;
    if (!g_count) return;
    g_frames++;
    for (int i = 0; i < g_count;) {
        Layer& l = g_layers[g_order[i]];
        const float step = l.rate * seconds;
        l.level = l.rate <= 0.f || fabsf(l.target - l.level) <= step ? l.target : l.level + (l.target > l.level ? step : -step);
        if (l.leaving && l.level <= 0.f) { drop(i); continue; }
        if (l.var) {
            const float strength = as_row(&l);
            l.change = air_change(&l.row, 1, kAirLast + 100 + i);
            if (strength > 0.f) air_put(&l.change, strength, -1), g_written++;
        } else if (const AirChange* const c = l.level > 0.f ? change_at(find_change(l.name)) : nullptr) air_put(c, l.level, l.priority), g_pushed++;
        i++;
    }
}
int vise_air_table(void* out, uint32_t room) { return vise_give_table(out, room, &kAir, sizeof kAir); }

}
}
