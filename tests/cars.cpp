// VISE's durability table over made-up cars. From the project folder, with O a folder for the result:
// S=$(xcrun --show-sdk-path); /opt/homebrew/opt/llvm@18/bin/clang++ -arch x86_64 -isysroot $S --sysroot=$S -std=c++17 -O1 -g -fshort-wchar -fdeclspec -Wall -Wno-ignored-attributes -Iport/win32 -Iport/pe -Iport/rt -Itests -Ihost/core -Iref/vise/sdk/include -o $O/cars tests/cars.cpp port/pe/vise_cars.cpp && $O/cars
#include "console.h"

#include <math.h>

#include "cars.h"
#include "vicehook.h"
#include "vise_core.h"
#include "world_lists.h"
#include "vise_tables.h"

using namespace vp;
using namespace vp::pe;

constexpr int kAll = 6;
static float g_scale[kAll][0x280 / 4];
static bool g_there[kAll];
static float& scale(int car) { return g_scale[car][0x274 / 4]; }
static int g_calls;
namespace vp {
uint32_t world_vehicle(const WorldRef& who) { return who.a >= 1 && who.a <= kAll && g_there[who.a - 1] ? static_cast<uint32_t>(who.a) : kNobody; }
uint64_t car_part(uint32_t car, uint32_t kind) { return kind == 1 ? reinterpret_cast<uint64_t>(g_scale[car - 1]) : 0; }
int list_all(Kind, WorldRef* out, int room) {
    int n = 0;
    for (int i = 0; i < kAll; i++)
        if (g_there[i] && n < room) out[n++] = {static_cast<uint64_t>(i) + 1, 7};
    return n;
}
namespace pe {
bool tick_thread() { return true; }
int vise_give_table(void* out, uint32_t room, const void* table, uint32_t size) { return memcpy(out, table, room < size ? room : size), 1; }
uint64_t* native_run(uint64_t id, const uint64_t* c, int n) { static uint64_t r[4]; CHECK(id == 0x900563B76B45FEF7ull && n == 3), g_calls++, memcpy(&scale(static_cast<int>(c[0]) - 1), &c[2], 4); return r; }
}
}
static vise_vehicle_durability_api_v1 t;
static vise_status_t rule(uint64_t owner, const char* id, float from, float to, float share) {
    vise_crumple_rule_v1 r = {sizeof r, from, to, share, {}};
    return strncpy(r.id, id, sizeof r.id - 1), t.add_crumple_rule(t.ctx, owner, &r);
}
static void frames() { for (int i = 0; i < 8; i++) vise_cars_frame(); }
static bool near(float a, float b) { return fabsf(a - b) < 0.001f * b; }
#define OK(...) CHECK((__VA_ARGS__) == VISE_OK)
#define IS(what, ...) CHECK((__VA_ARGS__) == VISE_ERR_##what)

int main() {
    CHECK(vise_cars_table(&t, sizeof t) && t.version == VISE_VEHICLE_DURABILITY_API_VERSION && t.is_available(t.ctx));
    for (int i = 0; i < 4; i++) g_there[i] = true, scale(i) = i == 1 ? 8.f : 1.f;
    // two rules: strong cars dent half as much, all the others a quarter; the first that fits counts
    OK(rule(1, "strong", 7, 0, 0.5f)), CHECK(scale(0) == 1 && near(scale(1), 16)), OK(rule(1, "all", 0, 0, 0.25f)), CHECK(near(scale(0), 4) && near(scale(1), 16));
    const int calls = g_calls;
    frames(), frames(), CHECK(g_calls == calls); // nothing is written twice
    IS(ALREADY_REGISTERED, rule(2, "all", 0, 0, 1)), OK(rule(1, "all", 0, 0, 0.5f)), CHECK(near(scale(0), 2)), IS(INVALID_ARG, rule(1, "bad id", 0, 0, 1)), IS(INVALID_ARG, rule(1, "x", 5, 4, 1)), IS(INVALID_ARG, rule(1, "x", 0, 0, 1.5f)), IS(INVALID_ARG, rule(1, "", 0, 0, 1));
    // a car that comes later gets it too; a script of the game that sets a number of its own keeps it, as the new strength
    g_there[4] = true, scale(4) = 1, frames(), CHECK(near(scale(4), 2)), scale(4) = 8, frames(), CHECK(near(scale(4), 16));
    // one car of its own: no dents at all, before any rule
    OK(t.set_vehicle_dent_scale(t.ctx, 9, 3, 7, 0)), CHECK(near(scale(2), 10000)), IS(NOT_FOUND, t.set_vehicle_dent_scale(t.ctx, 9, 6, 7, 0)), IS(INVALID_ARG, t.set_vehicle_dent_scale(t.ctx, 9, 3, 7, NAN));
    // a car that is gone is forgotten, and everything goes back
    g_there[3] = false;
    OK(t.remove_crumple_rule(t.ctx, 1, "strong")), IS(NOT_FOUND, t.remove_crumple_rule(t.ctx, 1, "strong")), CHECK(near(scale(1), 16)), CHECK(t.clear_owner_rules(t.ctx, 1) == 1 && scale(0) == 1 && scale(1) == 8 && scale(4) == 8 && near(scale(2), 10000));
    OK(t.set_vehicle_dent_scale(t.ctx, 9, 3, 7, 1)), CHECK(scale(2) == 1), IS(UNAVAILABLE, t.set_glass_crash_safe(t.ctx, 1, 1)), OK(t.set_windscreen_eject_safe(t.ctx, 1, 0));
    for (int i = 0; i < 40; i++) { char id[8]; snprintf(id, sizeof id, "r%d", i); CHECK(rule(3, id, 0, 0, 1) == (i < 32 ? VISE_OK : VISE_ERR_OUT_OF_MEMORY)); }
    vise_durability_stats_v1 s = {};
    s.size = sizeof s, OK(t.stats(t.ctx, &s)), CHECK(s.rules == 32 && s.hooks_mask == VISE_DURABILITY_HOOK_CRUMPLE && t.clear_owner_rules(t.ctx, 3) == 32);
    printf(failures() ? "%d wrong\n" : "cars: all good\n", failures());
    return failures() != 0;
}
