// The vehicle durability table of VISE (vise/vehicle_durability.hpp, MIT, (c) 2026 letilav0). On the PC five hooks in the game's code do its work. Here the dents follow the scale the game's own
// scripts give a car (8 for a strong one): VISE's "strength" is that number, and a share of the dents is the scale divided by the share. Crash-proof armoured glass has no such lever: UNAVAILABLE.
#include <math.h>
#include <string.h>

#include "../../host/core/cars.h"
#include "../../host/core/world_lists.h"
#include "vicehook.h"
#include "vise_core.h"

#include "vise_tables.h"

namespace vp {
namespace pe {
namespace {

using Status = vise_status_t;
constexpr uint64_t kSetScale = 0x900563B76B45FEF7ull;
constexpr uint32_t kCarBody = 1, kScaleAt = 0x274; // where the native keeps it, on both versions
constexpr float kNoDents = 0.0001f;                // the smallest share: a scale of 10000 leaves no dent
constexpr int kRules = 32, kOwn = 64, kHeld = 256;

struct Rule { uint64_t owner; float from, to, share; char id[VISE_DURABILITY_RULE_ID_MAX]; };
struct Own { WorldRef car; float share; };
struct Held { WorldRef car; float was, put; };
Rule g_rules[kRules];
Own g_own[kOwn];
Held g_held[kHeld];
int g_rule_count, g_own_count, g_held_count;
uint32_t g_turn;

const float* scale_of(const WorldRef& car) {
    const uint32_t number_of = world_vehicle(car);
    const uint64_t body = number_of == kNobody ? 0 : car_part(number_of, kCarBody);
    const float* const s = reinterpret_cast<const float*>(body + kScaleAt);
    return body && host_readable(body + kScaleAt, sizeof *s) && *s > 0.f && number(*s) ? s : nullptr;
}
float share_for(const WorldRef& car, float strength) { // as VISE: the car's own share first, then the first rule that fits
    for (int i = 0; i < g_own_count; i++)
        if (same_entity(g_own[i].car, car)) return g_own[i].share;
    for (int i = 0; i < g_rule_count; i++)
        if (strength >= g_rules[i].from && (g_rules[i].to == 0.f || strength < g_rules[i].to)) return g_rules[i].share;
    return 1.f;
}
void put(const WorldRef& car, float scale) { ask(kSetScale, car.a, car.b, scale); }
void look_at(const WorldRef& car, Held* h) { // h: what is held for that car, or null
    const float* const now = scale_of(car);
    if (!now) return;
    const float was = h && *now == h->put ? h->was : *now; // another number than ours: a script of the game has set it since
    const float share = share_for(car, was), want = share == 1.f ? was : was / fmaxf(share, kNoDents);
    if (!h && want != *now && g_held_count < kHeld) h = &g_held[g_held_count++], h->car = car;
    if (!h) return;
    if (want != *now) put(car, want);
    h->was = was, h->put = want;
}
void look() {
    for (int i = g_held_count; i-- > 0;) {
        look_at(g_held[i].car, &g_held[i]);
        if (g_held[i].put == g_held[i].was || !scale_of(g_held[i].car)) g_held[i] = g_held[--g_held_count];
    }
    static WorldRef cars[kHeld];
    const int n = g_rule_count || g_own_count ? list_all(vp::Kind::Car, cars, kHeld) : 0;
    for (int i = 0; i < n && i < kHeld; i++) {
        bool held = false;
        for (int j = 0; j < g_held_count; j++) held = held || same_entity(g_held[j].car, cars[i]);
        if (!held) look_at(cars[i], nullptr);
    }
}

bool good_id(const char* id) {
    size_t n = 0;
    for (; id && n < VISE_DURABILITY_RULE_ID_MAX && id[n]; n++) {
        const char c = id[n];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == ':' || c == '.')) return false;
    }
    return n && n < VISE_DURABILITY_RULE_ID_MAX;
}
VISE_CALL int32_t is_available(void*) { return tick_thread(); }
VISE_CALL Status rule_add(void*, uint64_t owner, const vise_crumple_rule_v1* r) {
    if (!r || r->size < sizeof *r || !good_id(r->id) || !number(r->min_strength) || !number(r->max_strength) || r->min_strength < 0 || r->max_strength < 0 ||
        (r->max_strength > 0 && r->max_strength <= r->min_strength) || !(r->dent_scale >= 0 && r->dent_scale <= 1)) return VISE_ERR_INVALID_ARG;
    if (!tick_thread()) return VISE_ERR_UNAVAILABLE;
    Rule* to = g_rule_count < kRules ? &g_rules[g_rule_count] : nullptr;
    for (int i = 0; i < g_rule_count; i++)
        if (!strcmp(g_rules[i].id, r->id)) {
            if (g_rules[i].owner != owner) return VISE_ERR_ALREADY_REGISTERED;
            to = &g_rules[i];
        }
    if (!to) return VISE_ERR_OUT_OF_MEMORY;
    if (to == &g_rules[g_rule_count]) g_rule_count++;
    *to = {owner, r->min_strength, r->max_strength, r->dent_scale, {}}, strcpy(to->id, r->id);
    return look(), VISE_OK;
}
uint32_t rules_out(uint64_t owner, const char* id) { // the rest keeps its order: the first that fits counts
    int n = 0;
    for (int i = 0; i < g_rule_count; i++)
        if (g_rules[i].owner != owner || (id && strcmp(g_rules[i].id, id))) g_rules[n++] = g_rules[i];
    const int gone = g_rule_count - n;
    g_rule_count = n;
    if (gone) look();
    return static_cast<uint32_t>(gone);
}
VISE_CALL Status rule_remove(void*, uint64_t owner, const char* id) {
    if (!good_id(id)) return VISE_ERR_INVALID_ARG;
    if (!tick_thread()) return VISE_ERR_UNAVAILABLE;
    return rules_out(owner, id) ? VISE_OK : VISE_ERR_NOT_FOUND;
}
VISE_CALL uint32_t rules_clear(void*, uint64_t owner) { return tick_thread() ? rules_out(owner, nullptr) : 0; }
VISE_CALL Status car_share(void*, uint64_t, uint64_t a, uint64_t b, float share) {
    if (!(share >= 0 && share <= 1) || !(a || b)) return VISE_ERR_INVALID_ARG;
    const WorldRef car = {a, b};
    if (!tick_thread()) return VISE_ERR_UNAVAILABLE;
    if (!scale_of(car)) return VISE_ERR_NOT_FOUND;
    int at = 0;
    for (int i = g_own_count; i-- > 0;)
        if (!scale_of(g_own[i].car)) g_own[i] = g_own[--g_own_count]; // gone from the world
    while (at < g_own_count && !same_entity(g_own[at].car, car)) at++;
    if (at == kOwn) return VISE_ERR_OUT_OF_MEMORY;
    if (share < 1.f) g_own[at] = {car, share}, g_own_count += at == g_own_count;
    else if (at < g_own_count) g_own[at] = g_own[--g_own_count];
    return look(), VISE_OK;
}
VISE_CALL Status no_glass(void*, uint64_t, int32_t on) { return on ? VISE_ERR_UNAVAILABLE : VISE_OK; }
VISE_CALL Status stats(void*, vise_durability_stats_v1* out) {
    if (!out || out->size < sizeof *out) return VISE_ERR_INVALID_ARG;
    memset(out, 0, sizeof *out);
    out->size = sizeof *out, out->rules = static_cast<uint32_t>(g_rule_count), out->hooks_mask = VISE_DURABILITY_HOOK_CRUMPLE;
    return VISE_OK;
}

int g_ctx;
const vise_vehicle_durability_api_v1 kCars = {sizeof kCars, VISE_VEHICLE_DURABILITY_API_VERSION, &g_ctx, is_available, rule_add, rule_remove, rules_clear, car_share, no_glass, no_glass, stats};

}

void vise_cars_frame() { // cars come and go, and a rule is for all of them
    if ((g_rule_count || g_own_count || g_held_count) && ++g_turn % 8 == 0) look();
}
int vise_cars_table(void* out, uint32_t room) { return vise_give_table(out, room, &kCars, sizeof kCars); }

}
}
