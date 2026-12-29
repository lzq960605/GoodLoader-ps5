// The weapon table of VISE (vise/weapon_tuning.hpp, MIT, (c) 2026 letilav0): the numbers of weapon_fields.cpp with VISE's names, limits and answers.
#include <math.h>
#include <string.h>

#include "vicehook.h"
#include "vise_core.h"
#include "weapon_fields.h"
#include "../../host/core/tuning.h"

#include "vise_tables.h"

namespace vp {
namespace pe {
namespace {

using Status = vise_status_t;
using Value = vise_weapon_tuning_value_v1;
using Desc = vise_weapon_tuning_field_desc_v1;
static_assert(kWeaponFields == VISE_WEAPON_FIELD_COUNT && static_cast<int>(Force) == VISE_WEAPON_TUNING_TARGET_FORCE_BLOCK && static_cast<int>(Whole) == VISE_WEAPON_TUNING_SCALAR_I32, "the same numbers as in VISE");
uint64_t g_reads, g_writes, g_restores;

bool known(uint32_t id) { return id >= 1 && id <= kWeaponFields; }
Status told(Tuned t) {
    switch (t) {
    case Tuned::Ok: return VISE_OK;
    case Tuned::NoWeapon: case Tuned::NotHeld: return VISE_ERR_NOT_FOUND;
    case Tuned::NoPlace: return VISE_ERR_NOT_SUPPORTED;
    case Tuned::NoRoom: return VISE_ERR_OUT_OF_MEMORY;
    case Tuned::NoGame: break;
    }
    return VISE_ERR_UNAVAILABLE;
}
void describe(int id, Desc* out) {
    const WeaponField& f = weapon_field(id);
    memset(out, 0, sizeof *out);
    const bool spec = f.block == Info || f.block == Spec || f.block == Ranges || f.block == Force; // the other blocks a weapon may not have
    *out = {sizeof *out, static_cast<uint32_t>(id), f.type, f.block, f.at, id == VISE_WEAPON_FIELD_WEAPON_FLAGS ? VISE_WEAPON_TUNING_DESC_FLAG_BITMASK : spec ? 0u : VISE_WEAPON_TUNING_DESC_FLAG_OPTIONAL_SUBSTRUCT, f.low, f.high, {}};
    strcpy(out->name, f.name);
}
Status hand_out(Tuned found, int id, uint32_t bits, Value* out) {
    if (found != Tuned::Ok) return told(found);
    memset(out, 0, sizeof *out), out->size = sizeof *out, out->scalar_type = weapon_field(id).type, g_reads++;
    void* const to[] = {&out->f32_value, &out->u32_value, &out->i32_value};
    return memcpy(to[weapon_field(id).type], &bits, sizeof bits), VISE_OK;
}

VISE_CALL int32_t is_available(void*) { return tick_thread() && tuning_weapons(nullptr, 0) > 0; }
VISE_CALL Status list_fields(void*, Desc* out, uint32_t cap, uint32_t* count) {
    if (!count || (cap && !out)) return VISE_ERR_INVALID_ARG;
    const uint32_t n = cap && cap < kWeaponFields ? cap : kWeaponFields;
    for (uint32_t i = 0; cap && i < n; i++)
        if (out[i].size < sizeof *out) return VISE_ERR_INVALID_ARG;
    for (uint32_t i = 0; cap && i < n; i++) describe(static_cast<int>(i) + 1, out + i);
    return *count = n, VISE_OK;
}
VISE_CALL Status find_field(void*, const char* name, Desc* out) {
    static const struct { const char* name; int id; } kAlso[] = {{"range", 11}, {"spread", 13}, {"pellets", 4}, {"penetration", 5}, {"fire_delay", 7}, {"impulse", 24}, {"recoil_accuracy_to_allow_headshot_ai", 22},
        {"recoil_accuracy_to_allow_headshot_player", 23}, {"AccuracySpread", 13}, {"LockOnRange", 9}, {"BatchSpread", 6}};
    if (!out || out->size < sizeof *out || !name || !*name) return VISE_ERR_INVALID_ARG;
    for (int id = 1; id <= kWeaponFields; id++)
        if (!strcasecmp(name, weapon_field(id).name)) return describe(id, out), VISE_OK;
    for (const auto& a : kAlso)
        if (!strcasecmp(name, a.name)) return describe(a.id, out), VISE_OK;
    return VISE_ERR_NOT_FOUND;
}
VISE_CALL Status list_weapons(void*, uint32_t* out, uint32_t cap, uint32_t* count) {
    if (!count || (cap && !out)) return VISE_ERR_INVALID_ARG;
    const int all = tick_thread() ? tuning_weapons(out, static_cast<int>(cap < 4096 ? cap : 4096)) : 0;
    if (!all) return VISE_ERR_UNAVAILABLE;
    return *count = cap && cap < static_cast<uint32_t>(all) ? cap : static_cast<uint32_t>(all), VISE_OK;
}
Status read(uint32_t weapon, uint32_t id, Value* out, bool own) {
    if (!out || out->size < sizeof *out || !weapon || !known(id)) return VISE_ERR_INVALID_ARG;
    uint32_t bits = 0;
    const Tuned found = weapon_get(weapon, static_cast<int>(id), &bits, own);
    return hand_out(found, static_cast<int>(id), bits, out);
}
VISE_CALL Status get_field(void*, uint32_t weapon, uint32_t id, Value* out) { return read(weapon, id, out, false); }
VISE_CALL Status get_original(void*, uint32_t weapon, uint32_t id, Value* out) { return read(weapon, id, out, true); }
VISE_CALL Status set_field(void*, uint64_t owner, uint32_t weapon, uint32_t id, const Value* v, uint32_t flags) {
    if (!owner || !weapon || !known(id) || !v || v->size < sizeof *v || v->scalar_type != weapon_field(static_cast<int>(id)).type || flags & ~VISE_WEAPON_TUNING_SET_CLAMP) return VISE_ERR_INVALID_ARG;
    const WeaponField& f = weapon_field(static_cast<int>(id));
    double x = f.type == Real ? static_cast<double>(v->f32_value) : f.type == Count ? v->u32_value : v->i32_value;
    if (!isfinite(x) || (!(flags & VISE_WEAPON_TUNING_SET_CLAMP) && (x < f.low || x > f.high))) return VISE_ERR_INVALID_ARG;
    x = x < f.low ? f.low : x > f.high ? f.high : x;
    const float real = static_cast<float>(x);
    uint32_t bits = f.type == Count ? static_cast<uint32_t>(x) : static_cast<uint32_t>(static_cast<int32_t>(f.type == Whole ? x : 0));
    if (f.type == Real) memcpy(&bits, &real, sizeof bits);
    const Tuned done = weapon_set(owner, weapon, static_cast<int>(id), bits);
    return g_writes += done == Tuned::Ok, told(done);
}
int let_go(uint64_t owner, uint32_t weapon, uint32_t id) {
    const int n = weapon_let_go(owner, weapon, static_cast<int>(id));
    return g_restores += static_cast<uint64_t>(n), n;
}
VISE_CALL Status reset_field(void*, uint64_t owner, uint32_t weapon, uint32_t id) {
    if (!owner || !weapon || !known(id)) return VISE_ERR_INVALID_ARG;
    if (!tick_thread()) return VISE_ERR_UNAVAILABLE;
    return let_go(owner, weapon, id) ? VISE_OK : VISE_ERR_NOT_FOUND;
}
VISE_CALL uint32_t clear_owner(void*, uint64_t owner) { return owner ? static_cast<uint32_t>(let_go(owner, 0, 0)) : 0; }
VISE_CALL uint32_t reset_all(void*) { return static_cast<uint32_t>(let_go(0, 0, 0)); }
VISE_CALL Status stats(void*, vise_weapon_tuning_stats_v1* out) {
    if (!out || out->size < sizeof *out) return VISE_ERR_INVALID_ARG;
    const int weapons = tick_thread() ? tuning_weapons(nullptr, 0) : 0;
    const WeaponCount c = weapon_changes();
    return *out = {sizeof *out, weapons > 0, static_cast<uint32_t>(weapons), static_cast<uint32_t>(c.changes), static_cast<uint32_t>(c.places), static_cast<uint32_t>(c.owners), g_reads, g_writes, g_restores, 0}, VISE_OK;
}

int g_ctx;
const vise_weapon_tuning_api_v1 kWeapons = {sizeof kWeapons, VISE_WEAPON_TUNING_API_VERSION, &g_ctx, is_available, list_fields, find_field, list_weapons, get_field, get_original, set_field, reset_field, clear_owner, reset_all, stats};

}

int vise_weapon_table(void* out, uint32_t room) { return room < offsetof(vise_weapon_tuning_api_v1, is_available) ? 0 : vise_give_table(out, room, &kWeapons, sizeof kWeapons); }

}
}
