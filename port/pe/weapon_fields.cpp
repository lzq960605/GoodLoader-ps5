#include "weapon_fields.h"

#include <stdlib.h>
#include <string.h>

#include "../../host/core/tuning.h"
#include "vicehook.h"

namespace vp {
namespace pe {
namespace {

// The offsets are those of the PC game. Its data blocks are laid out as those of the PS5 game (the tables of members of both agree); the blocks hang 8 bytes lower at a weapon's definition here,
// and the accuracy block begins 4 bytes earlier. VISE's names are kept as they are: what it calls time_between_shots and cooldown_time are SpinTime and SpinDownTime in the game's own words, on the PC too.
constexpr WeaponField kFields[kWeaponFields] = {
    {"damage", Mode, Real, 0x18, 0, 100000}, {"damage_falloff_range_scale", Info, Real, 0x28, 0.01, 100}, {"clip_size", Clip, Whole, 0x10, 0, 10000},
    {"bullets_in_batch", Shot, Count, 0x4C, 1, 64}, {"max_penetrations", Shot, Count, 0x48, 0, 32}, {"batch_spread", Spec, Real, 0x130, 0, 45},
    {"time_between_shots", Spec, Real, 0x170, 0, 30}, {"cooldown_time", Spec, Real, 0x174, 0, 30}, {"lock_on_range", Ranges, Real, 0x0, 0, 5000},
    {"lock_on_range_in_vehicle", Ranges, Real, 0x4, 0, 5000}, {"weapon_range", Ranges, Real, 0x10, 0, 10000}, {"vehicle_weapon_range", Ranges, Real, 0x1C, 0, 10000},
    {"accuracy_spread", Accuracy, Real, 0x24, 0, 90}, {"run_and_gun_accuracy_modifier", Accuracy, Real, 0x3C, 0, 20},
    {"accuracy_falloff_range_start", Accuracy, Real, 0x74, 0, 5000}, {"accuracy_falloff_range_end", Accuracy, Real, 0x78, 0, 5000},
    {"accuracy_falloff_min", Accuracy, Real, 0x7C, 0, 10}, {"recoil_accuracy_min", Accuracy, Real, 0x4C, 0, 90}, {"recoil_accuracy_max", Accuracy, Real, 0x50, 0, 90},
    {"recoil_error_time", Accuracy, Real, 0x54, 0, 60}, {"recoil_recovery_rate", Accuracy, Real, 0x58, 0, 100}, {"recoil_accuracy_headshot_ai", Accuracy, Real, 0x60, 0, 100},
    {"recoil_accuracy_headshot_player", Accuracy, Real, 0x64, 0, 100}, {"force", Force, Real, 0x4, 0, 100000}, {"force_falloff_range_start", Force, Real, 0x24, 0, 5000},
    {"force_falloff_range_end", Force, Real, 0x28, 0, 5000}, {"force_falloff_min", Force, Real, 0x2C, 0, 1}, {"force_max_strength_mult", Force, Real, 0x30, 0, 10000},
    {"ammo_force_modifier", Mode, Real, 0x8C, -1, 100}, {"ballistics_force_modifier", Shot, Real, 0x24, 0, 100}, {"vehicle_impact_force", Spec, Real, 0x114, 0, 100000},
    {"fire_type", Mode, Count, 0x1C, 0, 4}, {"weapon_flags", Spec, Count, 0x348, 0, 4294967295},
};
constexpr uint32_t kSpecAt = 0x10, kClipsAt = 0xE0, kModesAt = 0x108, kModeCountAt = 0x110, kModeOf = 0x10, kShotOf = 0x30;
constexpr uint32_t kRangesOfMode = 0xE8, kForceOfMode = 0x100, kRangesOfSpec = 0x194, kForceOfSpec = 0xD0;

uint64_t follow(uint64_t at) { // the pointer that stands there
    if (!host_readable(at, sizeof(uint64_t))) return 0;
    const uint64_t p = *reinterpret_cast<const uint64_t*>(at);
    return p > 0xffff && !(p & 3) ? p : 0;
}
uint64_t first_of(uint64_t list, uint64_t count) { return list && host_readable(count, 2) && *reinterpret_cast<const uint16_t*>(count) ? follow(list) : 0; }
uint64_t block_of(uint32_t weapon, uint64_t about, WeaponBlock block) {
    const uint64_t spec = follow(about + kSpecAt), modes = first_of(follow(about + kModesAt), about + kModeCountAt), mode = modes ? follow(modes + kModeOf) : 0;
    switch (block) {
    case Spec: return spec;
    case Accuracy: { const uint64_t sheet = tuning_weapon(weapon); return sheet ? sheet - 4 : 0; }
    case Clip: { const uint64_t clips = follow(about + kClipsAt); return clips ? first_of(clips, clips + 8) : 0; }
    case Mode: return mode;
    case Shot: { const uint64_t shot = modes ? follow(modes + kShotOf) : 0; return shot ? follow(shot + 0x10) : 0; }
    case Ranges: { const uint64_t own = mode ? follow(mode + kRangesOfMode) : 0; return own ? own : spec ? spec + kRangesOfSpec : 0; }
    case Force: { const uint64_t own = mode ? follow(mode + kForceOfMode) : 0; return own ? own : spec ? spec + kForceOfSpec : 0; }
    case Info: return 0; // damage_falloff_range_scale: nobody has found where the PS5 game keeps it
    }
    return 0;
}
Tuned place_of(uint32_t weapon, int id, uint32_t** at) {
    if (id < 1 || id > kWeaponFields) return Tuned::NoPlace;
    if (!tick_thread() || !tuning_weapons(nullptr, 0)) return Tuned::NoGame;
    const uint64_t about = tuning_about(weapon), block = about ? block_of(weapon, about, kFields[id - 1].block) : 0, place = block + kFields[id - 1].at;
    if (!about) return Tuned::NoWeapon;
    if (!block || !host_readable(place, 4)) return Tuned::NoPlace;
    *at = reinterpret_cast<uint32_t*>(place);
    return Tuned::Ok;
}

// Oldest first. The same number can belong to more than one weapon, so the game's own value goes by its place, not by the weapon it was asked for.
struct Change { uint64_t owner; uint32_t weapon; int id; uint32_t bits, was; uint32_t* at; };
Change* g_changes;
int g_count, g_room;

const Change* newest(const uint32_t* at) {
    for (int i = g_count; i-- > 0;)
        if (g_changes[i].at == at) return &g_changes[i];
    return nullptr;
}
void take_out(int i) { memmove(g_changes + i, g_changes + i + 1, static_cast<size_t>(--g_count - i) * sizeof *g_changes); }
void put(uint32_t* at, uint32_t bits) { if (host_writable(reinterpret_cast<uint64_t>(at), sizeof bits)) *at = bits; }

}

const WeaponField& weapon_field(int id) { return kFields[id - 1]; }

Tuned weapon_get(uint32_t weapon, int id, uint32_t* bits, bool the_games_own) {
    uint32_t* at;
    const Tuned found = place_of(weapon, id, &at);
    if (found != Tuned::Ok) return found;
    const Change* const c = the_games_own ? newest(at) : nullptr;
    return *bits = c ? c->was : *at, Tuned::Ok;
}
Tuned weapon_set(uint64_t owner, uint32_t weapon, int id, uint32_t bits) {
    uint32_t* at;
    const Tuned found = place_of(weapon, id, &at);
    if (found != Tuned::Ok) return found;
    if (!host_writable(reinterpret_cast<uint64_t>(at), sizeof bits)) return Tuned::NoPlace;
    if (g_count == g_room) {
        const int room = g_room ? g_room * 2 : 64;
        Change* const more = static_cast<Change*>(malloc(static_cast<size_t>(room) * sizeof *more)); // (the game's heap has no realloc for us)
        if (!more) return Tuned::NoRoom;
        if (g_count) memcpy(more, g_changes, static_cast<size_t>(g_count) * sizeof *more);
        free(g_changes);
        g_changes = more, g_room = room;
    }
    const Change* const c = newest(at);
    const uint32_t was = c ? c->was : *at;
    for (int i = g_count; i-- > 0;)
        if (g_changes[i].owner == owner && g_changes[i].weapon == weapon && g_changes[i].id == id) take_out(i);
    g_changes[g_count++] = {owner, weapon, id, bits, was, at};
    return *at = bits, Tuned::Ok;
}
int weapon_let_go(uint64_t owner, uint32_t weapon, int id) {
    int gone = 0;
    for (int i = g_count; tick_thread() && i-- > 0;) {
        const Change c = g_changes[i];
        if ((owner && c.owner != owner) || (weapon && c.weapon != weapon) || (id && c.id != id)) continue;
        const bool counts = newest(c.at) == &g_changes[i];
        take_out(i), gone++;
        uint32_t* at;
        if (!counts || place_of(c.weapon, c.id, &at) != Tuned::Ok || at != c.at) continue; // the game has loaded its data anew since: its own number stands there
        const Change* const under = newest(at);
        put(at, under ? under->bits : c.was);
    }
    return gone;
}
WeaponCount weapon_changes() {
    WeaponCount n = {g_count, 0, 0};
    for (int i = 0; i < g_count; i++) {
        bool owner = true, place = true;
        for (int j = 0; j < i; j++) owner = owner && g_changes[j].owner != g_changes[i].owner, place = place && g_changes[j].at != g_changes[i].at;
        n.owners += owner, n.places += place;
    }
    return n;
}

}
}
