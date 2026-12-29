// VISE's weapon table over a made-up list of weapons with the layout of the PS5 game. From the project folder, with O a folder for the result:
// S=$(xcrun --show-sdk-path); /opt/homebrew/opt/llvm@18/bin/clang++ -arch x86_64 -isysroot $S --sysroot=$S -std=c++17 -O1 -g -fshort-wchar -fdeclspec -Wall -Wno-ignored-attributes -Iport/win32 -Iport/pe -Iport/rt -Itests -Ihost/core -Iref/vise/sdk/include -o $O/weapons tests/weapons.cpp host/core/tuning.cpp port/pe/weapon_fields.cpp port/pe/vise_weapon.cpp && $O/weapons
#include "console.h"

#include <math.h>

#include "tuning.h"
#include "vicehook.h"
#include "vise_core.h"
#include "vise_tables.h"

using namespace vp;
using namespace vp::pe;

static bool g_tick = true;
namespace vp {
namespace pe {
bool tick_thread() { return g_tick; }
int vise_give_table(void* out, uint32_t room, const void* table, uint32_t size) { return memcpy(out, table, room < size ? room : size), 1; }
}
}

// The game: a list of offsets into its heap, an entry for each weapon, and the blocks behind a definition. Every number in a block says where it stands.
enum { kSpec, kSheet, kEntry, kMode, kShot, kRange, kForce, kSheet2, kBlocks };
alignas(16) static uint8_t g_heap[0x10000], g_block[kBlocks][0x440], g_about[3][0x120], g_list[0x30], g_slot[0x40], g_shot_ref[0x20], g_clips[0x10];
static uint32_t g_offsets[4] = {0x100, 0x200, 0, 0x300};
static uint64_t g_list_at, g_heap_at;
template <class T> static T& in(void* p, uint32_t at) { return *reinterpret_cast<T*>(static_cast<uint8_t*>(p) + at); }
static float number_of(int block, uint32_t at) { return static_cast<float>(block * 1000 + at); }
static uint64_t weapon_of(uint32_t key) {
    for (uint32_t o : g_offsets)
        if (o && in<uint32_t>(g_heap, o + 0x1C) == key) return reinterpret_cast<uint64_t>(g_heap + o);
    return 0;
}
static void make_game() {
    for (int b = 0; b < kBlocks; b++)
        for (uint32_t at = 0; at < sizeof g_block[b]; at += 4) in<float>(g_block[b], at) = number_of(b, at);
    in<uint32_t>(g_list, 0x14) = 4, in<const void*>(g_list, 0x18) = g_offsets, g_list_at = reinterpret_cast<uint64_t>(g_list), g_heap_at = reinterpret_cast<uint64_t>(g_heap);
    for (int i = 0; i < 3; i++) { // the third is out of use
        void* const entry = g_heap + (i == 2 ? 0x300 : 0x100 * (i + 1));
        in<uint8_t>(entry, 0x19) = i != 2, in<uint32_t>(entry, 0x1C) = 0xA000 + static_cast<uint32_t>(i), in<void*>(entry, 0x28) = g_about[i];
        in<void*>(g_about[i], 0x10) = g_block[kSpec], in<void*>(g_about[i], 0x60) = g_block[kSheet];
    }
    static void* slots[] = {g_slot};
    in<void*>(g_clips, 0) = g_block[kEntry], in<uint16_t>(g_clips, 8) = 1;
    in<void*>(g_slot, 0x10) = g_block[kMode], in<void*>(g_slot, 0x30) = g_shot_ref, in<void*>(g_shot_ref, 0x10) = g_block[kShot];
    in<void*>(g_block[kMode], 0xE8) = g_block[kRange], in<void*>(g_block[kMode], 0x100) = nullptr;
    in<void*>(g_about[0], 0xE0) = g_clips, in<void*>(g_about[0], 0x108) = slots, in<uint16_t>(g_about[0], 0x110) = 1; // the second weapon has no ammunition
    tuning_install({0, reinterpret_cast<uint64_t>(&weapon_of), 0x60, 0x20, 0x4C, 0x54, 0x58, 0, reinterpret_cast<uint64_t>(&g_list_at), reinterpret_cast<uint64_t>(&g_heap_at)});
}

#define OK(...) CHECK((__VA_ARGS__) == VISE_OK)
#define IS(what, ...) CHECK((__VA_ARGS__) == VISE_ERR_##what)

int main() {
    make_game();
    static uint8_t before[sizeof g_block];
    memcpy(before, g_block, sizeof before);
    vise_weapon_tuning_api_v1 t;
    CHECK(vise_core_table != nullptr && vise_weapon_table(&t, sizeof t) == 1 && t.size == sizeof t && t.version == VISE_WEAPON_TUNING_API_VERSION && !vise_weapon_table(&t, 8));
    void* const c = t.ctx;
    constexpr uint32_t kGun = 0xA000, kKnife = 0xA001;
    uint32_t n = 0, keys[4] = {};
    CHECK(t.is_available(c)), OK(t.list_weapons(c, nullptr, 0, &n)), CHECK(n == 2), OK(t.list_weapons(c, keys, 1, &n)), CHECK(n == 1 && keys[0] == kGun && !keys[1]);

    vise_weapon_tuning_field_desc_v1 all[40] = {};
    for (auto& d : all) d.size = sizeof d;
    OK(t.list_fields(c, nullptr, 0, &n)), CHECK(n == 33), OK(t.list_fields(c, all, 40, &n)), CHECK(n == 33 && !strcmp(all[32].name, "weapon_flags") && all[32].flags == VISE_WEAPON_TUNING_DESC_FLAG_BITMASK && all[32].max_value == 4294967295.0);
    vise_weapon_tuning_field_desc_v1 one = {};
    one.size = sizeof one, OK(t.find_field(c, "Accuracy_Spread", &one)), CHECK(one.field_id == 13 && one.byte_offset == 0x24), OK(t.find_field(c, "fire_delay", &one)), CHECK(one.field_id == 7), IS(NOT_FOUND, t.find_field(c, "x", &one));

    // every field is read from its place: the block, and the offset of the PC game (4 less in the accuracy block)
    static const int kFrom[] = {-1, kSpec, kSheet, kEntry, kMode, kShot, kRange, kSpec};
    vise_weapon_tuning_value_v1 v = {};
    for (uint32_t id = 1; id <= 33; id++) {
        v.size = sizeof v;
        const auto& d = all[id - 1];
        if (d.target_block == VISE_WEAPON_TUNING_TARGET_WEAPON_INFO) { IS(NOT_SUPPORTED, t.get_field(c, kGun, id, &v)); continue; }
        const uint32_t at = d.byte_offset - (d.target_block == VISE_WEAPON_TUNING_TARGET_ACCURACY_INFO ? 4 : 0) + (d.target_block == VISE_WEAPON_TUNING_TARGET_FORCE_BLOCK ? 0xD0 : 0);
        OK(t.get_field(c, kGun, id, &v));
        const float want = number_of(kFrom[d.target_block], at);
        const uint32_t got = v.scalar_type == VISE_WEAPON_TUNING_SCALAR_F32 ? in<uint32_t>(&v.f32_value, 0) : v.scalar_type == VISE_WEAPON_TUNING_SCALAR_U32 ? v.u32_value : static_cast<uint32_t>(v.i32_value);
        CHECK(!memcmp(&got, &want, 4)), CHECK(v.scalar_type == d.scalar_type);
    }
    IS(NOT_SUPPORTED, t.get_field(c, kKnife, VISE_WEAPON_FIELD_DAMAGE, &v)), IS(NOT_SUPPORTED, t.get_field(c, kKnife, VISE_WEAPON_FIELD_CLIP_SIZE, &v)), IS(NOT_FOUND, t.get_field(c, 0xBEEF, 1, &v)), IS(INVALID_ARG, t.get_field(c, kGun, 34, &v));
    OK(t.get_field(c, kKnife, VISE_WEAPON_FIELD_WEAPON_RANGE, &v)), CHECK(v.f32_value == number_of(kSpec, 0x194 + 0x10)); // no block of its own: the one in the weapon's data

    // values: the kind has to fit, limits are kept or cut to
    const auto real = [](float f) { return vise_weapon_tuning_value_v1{sizeof(vise_weapon_tuning_value_v1), VISE_WEAPON_TUNING_SCALAR_F32, f, 0, 0, 0}; };
    float& spread = in<float>(g_block[kSheet], 0x20);
    const float own = spread;
    auto x = real(500);
    IS(INVALID_ARG, t.set_field(c, 1, kGun, 13, &x, 0)), OK(t.set_field(c, 1, kGun, 13, &x, VISE_WEAPON_TUNING_SET_CLAMP)), CHECK(spread == 90), x = real(NAN), IS(INVALID_ARG, t.set_field(c, 1, kGun, 13, &x, 1)), IS(INVALID_ARG, t.set_field(c, 1, kGun, 4, &x, 0)), IS(INVALID_ARG, t.set_field(c, 0, kGun, 13, &x, 0));
    vise_weapon_tuning_value_v1 whole = {sizeof whole, VISE_WEAPON_TUNING_SCALAR_I32, 0, 0, 7, 0}, count = {sizeof count, VISE_WEAPON_TUNING_SCALAR_U32, 0, 4294967295u, 0, 0};
    OK(t.set_field(c, 1, kGun, VISE_WEAPON_FIELD_CLIP_SIZE, &whole, 0)), CHECK(in<int32_t>(g_block[kEntry], 0x10) == 7), OK(t.set_field(c, 1, kGun, VISE_WEAPON_FIELD_WEAPON_FLAGS, &count, 0)), CHECK(in<uint32_t>(g_block[kSpec], 0x348) == 4294967295u);

    // two owners: the newest counts, the one below comes back, then the game's own
    x = real(1), OK(t.set_field(c, 1, kGun, 13, &x, 0)), x = real(2), OK(t.set_field(c, 2, kGun, 13, &x, 0)), CHECK(spread == 2), OK(t.get_original_field(c, kGun, 13, &v)), CHECK(v.f32_value == own);
    OK(t.reset_field(c, 1, kGun, 13)), CHECK(spread == 2), x = real(3), OK(t.set_field(c, 3, kGun, 13, &x, 0)), OK(t.reset_field(c, 3, kGun, 13)), CHECK(spread == 2), IS(NOT_FOUND, t.reset_field(c, 3, kGun, 13)), OK(t.reset_field(c, 2, kGun, 13)), CHECK(spread == own);
    // both weapons read the same accuracy block: the number that comes back is the game's, whatever the order
    x = real(4), OK(t.set_field(c, 1, kGun, 13, &x, 0)), x = real(5), OK(t.set_field(c, 1, kKnife, 13, &x, 0)), OK(t.get_original_field(c, kKnife, 13, &v)), CHECK(v.f32_value == own && spread == 5);
    vise_weapon_tuning_stats_v1 s = {};
    s.size = sizeof s, OK(t.stats(c, &s)), CHECK(s.available && s.weapons_discovered == 2 && s.active_overrides == 4 && s.tracked_slots == 3 && s.active_owners == 1);
    OK(t.reset_field(c, 1, kGun, 13)), CHECK(spread == 5), CHECK(t.clear_owner(c, 1) == 3 && spread == own && !t.clear_owner(c, 1));
    CHECK(!memcmp(before, g_block, sizeof before));

    // the game loads its data anew: nothing is written, neither to the new block nor to the old one
    x = real(6), OK(t.set_field(c, 1, kGun, 13, &x, 0)), in<void*>(g_about[0], 0x60) = g_block[kSheet2], CHECK(t.reset_all(c) == 1 && spread == 6 && in<float>(g_block[kSheet2], 0x20) == number_of(kSheet2, 0x20)), spread = own;
    CHECK(!memcmp(before, g_block, sizeof before));
    for (uint32_t i = 0; i < 200; i++) x = real(static_cast<float>(i % 50)), OK(t.set_field(c, 100 + i, i & 1 ? kGun : kKnife, 14 + i % 9, &x, VISE_WEAPON_TUNING_SET_CLAMP));
    CHECK(t.reset_all(c) == 200 && !memcmp(before, g_block, sizeof before));
    g_tick = false, x = real(1), IS(UNAVAILABLE, t.set_field(c, 1, kGun, 13, &x, 0)), IS(UNAVAILABLE, t.list_weapons(c, nullptr, 0, &n)), CHECK(!t.is_available(c));
    g_tick = true, g_list_at = 0, IS(UNAVAILABLE, t.get_field(c, kGun, 13, &v));
    printf(failures() ? "%d wrong\n" : "weapons: all good\n", failures());
    return failures() != 0;
}
