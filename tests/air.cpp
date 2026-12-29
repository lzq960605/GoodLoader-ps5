// VISE's time cycle table over a small time cycle that blends as the PS5 game does (its function at 0x23AAF90 on 01.002.001). From the project folder, with O a folder for the result:
// S=$(xcrun --show-sdk-path); /opt/homebrew/opt/llvm@18/bin/clang++ -arch x86_64 -isysroot $S --sysroot=$S -std=c++17 -O1 -g -fshort-wchar -fdeclspec -Wall -Wno-ignored-attributes -Iport/win32 -Iport/pe -Iport/rt -Itests -Ihost/core -Iref/vise/sdk/include -o $O/air tests/air.cpp host/core/world_lists.cpp port/pe/vise_air.cpp port/pe/pauselayout.cpp && $O/air
#include "console.h"

#include <math.h>

#include <algorithm>
#include <vector>

#include "pauselayout.h"
#include "vicehook.h"
#include "vise_core.h"
#include "vise_tables.h"
#include "world_lists.h"

using namespace vp;
namespace vp {
namespace pe {
bool tick_thread() { return true; }
int vise_give_table(void* out, uint32_t room, const void* table, uint32_t size) { return memcpy(out, table, room < size ? room : size), 1; }
}
}
using namespace vp::pe;

// variables: number, name, normal value, two more, how it blends
struct Var { int32_t place; uint32_t name; float normal; uint32_t a, b, blend; };
static Var g_vars[] = {{0, 0, 1, 0, 0, 1}, {1, 0, 2, 0, 0, 2}, {2, 0, 3, 0, 0, 3}, {3, 0, 4, 0, 0, 4}, {4, 0, 5, 0, 0, 5}, {5, 0, 6, 0, 0, 6}, {6, 0xE23A8279, 0, 0, 0, 2}, {-1, 0, 0, 0, 0, 0}};
static const char* const kNames[] = {"v_set", "v_plain", "light_dir_mult", "v_between", "v_larger", "v_down"};
alignas(8) static uint8_t g_cycle[0x6000];
static float* const g_values = reinterpret_cast<float*>(g_cycle + 0x2480);
static const Var* g_rows_at = g_vars;
static std::vector<AirLine> g_line;
template <class T> static T& in(uint32_t at) { return *reinterpret_cast<T*>(g_cycle + at); }
static void push(const AirChange* c, float strength, int32_t priority) {
    if (strength <= 0 || c->flags & 0x40) return;
    g_line.push_back({c, strength, priority == -1 ? c->priority : priority, {}});
    in<const AirLine*>(0x16A0) = g_line.data(), in<uint16_t>(0x16A8) = static_cast<uint16_t>(g_line.size());
}
static void game_frame() { // new values, then the line in the order of its priorities
    for (int i = 0; i < 7; i++) g_values[i] = g_vars[i].normal;
    std::sort(g_line.begin(), g_line.end(), [](const AirLine& a, const AirLine& b) { return a.priority < b.priority; });
    for (const AirLine& l : g_line)
        for (int i = 0; i < l.change->count; i++) {
            const AirRow r = l.change->rows[i];
            const float s = l.strength * l.change->strength, cur = g_values[r.place], rest = cur * (1 - s);
            float& v = g_values[r.place];
            switch (g_vars[r.place].blend) {
            case 1: v = r.value; break;
            case 2: v = rest + s * r.value; break;
            case 3: v = cur + (r.value - cur) * s * r.second; break;
            case 4: if (r.value > cur) v = rest + s * r.value; else if (cur > r.second) v = rest + s * r.second; break;
            case 5: v = fmaxf(rest, s * r.value); break;
            case 6: v = rest + s * fminf(cur, r.value); break;
            }
        }
    g_line.clear(), in<uint16_t>(0x16A8) = 0;
}
static uint32_t g_ms = 1000;
static void frame(uint32_t ms = 16) { g_ms += ms, g_test_ms = g_ms, vise_air_frame(), air_frame(), game_frame(); }
static bool near(float a, float b) { return fabsf(a - b) <= 0.002f * (1 + fabsf(b)); }

static vise_timecycle_api_v1 t;
static vise_status_t over(uint64_t owner, const char* id, const char* name, float value, float alpha = 1, uint32_t mode = 0, float fade = 0, int32_t priority = 0) {
    vise_timecycle_var_override_v1 q = {};
    q.size = sizeof q, q.var_name = name, q.value = value, q.alpha = alpha, q.fade_seconds = fade, q.blend_mode = mode, q.priority = priority, strncpy(q.id, id, sizeof q.id - 1);
    return t.set_var_override(t.ctx, owner, &q);
}
static vise_status_t layer(uint64_t owner, const char* id, const char* name, float strength, float fade = 0, int32_t priority = -1) {
    vise_timecycle_modifier_push_v1 q = {};
    q.size = sizeof q, q.modifier_name = name, q.strength = strength, q.fade_seconds = fade, q.priority = priority, strncpy(q.id, id, sizeof q.id - 1);
    return t.push_modifier(t.ctx, owner, &q);
}
#define OK(...) CHECK((__VA_ARGS__) == VISE_OK)
#define IS(what, ...) CHECK((__VA_ARGS__) == VISE_ERR_##what)

int main() {
    for (int i = 0; i < 6; i++) g_vars[i].name = label_hash(kNames[i]);
    static const AirRow kNight[] = {{1, 20, 20}, {2, 30, 0.5f}};
    static AirChange night = air_change(kNight, 2, 1000), day = night;
    static const AirChange* changes[] = {&day, &night};
    night.name = label_hash("night"), day.name = label_hash("day"), day.flags = 0x40;
    in<const void*>(0x70) = changes, in<uint16_t>(0x78) = 2, in<int32_t>(0x68) = 1, in<uint32_t>(0x48) = label_hash("old_night"), in<uint32_t>(0x4C) = night.name;
    in<int32_t>(0x5244) = 1, in<float>(0x5248) = 0.5f, in<int32_t>(0x524C) = -1, in<float>(0x5244 + 0x31C) = 1;
    ListGame g = {};
    g.air_names = reinterpret_cast<uint64_t>(&g_rows_at), g.air = reinterpret_cast<uint64_t>(g_values), g.air_push = reinterpret_cast<uint64_t>(&push), g.air_cycle = reinterpret_cast<uint64_t>(g_cycle), g.air_state = g.air_cycle + 0x5244;
    lists_install(g), game_frame();
    CHECK(vise_air_table(&t, sizeof t) && t.version == VISE_TIMECYCLE_API_VERSION && t.is_available(t.ctx));

    // ViceHook's variables: each of the first five kinds is held at its value, 0 too. With the value as its own weight a light at 0 would stay as it is.
    for (int i = 0; i < 5; i++)
        for (float want : {0.f, 7.f}) {
            CHECK(air_set(g_vars[i].name, want)), frame();
            CHECK(near(g_values[i], want)), air_clear(0);
        }
    const AirRow old = {2, 0, 0};
    const AirChange wrong = air_change(&old, 1, kAirLast);
    push(&wrong, 1, -1), game_frame(), CHECK(g_values[2] == 3), frame(), CHECK(g_values[2] == 3 && g_values[1] == 2);

    // looking things up
    char text[16];
    vise_timecycle_modifier_info_v1 m = {}, all[4] = {};
    vise_timecycle_var_info_v1 v = {};
    vise_timecycle_script_state_v1 s = {};
    uint32_t n = 0;
    m.size = sizeof m, v.size = sizeof v, s.size = sizeof s;
    for (auto& a : all) a.size = sizeof a;
    OK(t.status(t.ctx, text, sizeof text)), CHECK(!strcmp(text, "ready")), OK(t.find_modifier(t.ctx, 0, "old_night", &m)), CHECK(m.index == 1 && m.name_hash == night.name && m.var_count == 2 && m.priority == 1000), IS(NOT_FOUND, t.find_modifier(t.ctx, 0, "x", &m));
    OK(t.list_modifiers(t.ctx, nullptr, 0, &n)), CHECK(n == 2), OK(t.list_modifiers(t.ctx, all, 1, &n)), CHECK(n == 1 && all[0].name_hash == day.name), OK(t.get_script_state(t.ctx, &s)), CHECK(s.script_modifier_hash == night.name && s.script_modifier_strength == 0.5f && !s.transition_modifier_hash && s.global_modifier_scale == 1);
    OK(t.get_var(t.ctx, 0, "exposure", &v)), CHECK(v.index == 6 && v.blend_type == 2 && !v.overridden), OK(t.get_var(t.ctx, 0, "v_plain", &v)), CHECK(v.default_value == 2 && v.game_value == 2), IS(NOT_FOUND, t.get_var(t.ctx, 0, "nothing", &v));

    // overrides, one over the other by their priority
    OK(over(1, "a", "v_plain", 10)), frame(), CHECK(near(g_values[1], 10)), OK(over(2, "b", "v_plain", 20, 0.5f, VISE_TC_BLEND_REPLACE, 0, 5)), frame(), CHECK(near(g_values[1], 15));
    OK(over(2, "c", "v_plain", 3, 1, VISE_TC_BLEND_ADD, 0, 6)), frame(), CHECK(near(g_values[1], 18)), OK(over(2, "d", "v_plain", 0.5f, 1, VISE_TC_BLEND_MULTIPLY, 0, 7)), frame(), CHECK(near(g_values[1], 9));
    OK(t.get_var(t.ctx, 0, "v_plain", &v)), CHECK(v.overridden && near(v.effective_value, 9)), OK(over(1, "a", "v_plain", 0)), frame(), CHECK(near(g_values[1], 6.5f)); // the first one keeps its place under the others
    OK(over(1, "a", "light_dir_mult", 0)), OK(over(1, "a", "v_between", 1)), OK(over(1, "a", "v_down", 2)), frame(), CHECK(near(g_values[2], 0) && near(g_values[3], 1) && near(g_values[5], 2));
    IS(NOT_SUPPORTED, over(1, "a", "v_down", 9)), IS(NOT_SUPPORTED, over(1, "x", "v_plain", 1, 1, VISE_TC_BLEND_MAX)), IS(NOT_SUPPORTED, over(1, "x", "v_plain", 2, 1, VISE_TC_BLEND_MULTIPLY)), IS(NOT_SUPPORTED, over(1, "x", "v_set", 2, 1, VISE_TC_BLEND_ADD)), IS(INVALID_ARG, over(1, "x", "v_plain", NAN)), IS(INVALID_ARG, over(1, "x", "v_plain", 1, 2)), IS(INVALID_ARG, over(1, "a b", "v_plain", 1)), IS(NOT_FOUND, over(1, "x", "nothing", 1));
    OK(t.remove_var_override(t.ctx, 1, "a", 0, "v_plain", 0)), IS(NOT_FOUND, t.remove_var_override(t.ctx, 1, "a", 0, "v_plain", 0)), CHECK(t.clear_owner(t.ctx, 2) == 3), OK(t.remove_var_override(t.ctx, 1, "a", 0, nullptr, 0)), frame();
    for (int i = 0; i < 6; i++) CHECK(g_values[i] == g_vars[i].normal);

    // the game's own modifiers, and fading: in over a second, out over half a second
    OK(layer(1, "n", "night", 1, 1)), IS(NOT_FOUND, t.remove_modifier(t.ctx, 2, "n", 0)), frame(0), CHECK(g_values[1] == 2);
    for (int i = 0; i < 5; i++) frame(100);
    CHECK(near(g_values[1], 11) && near(g_values[2], 3 + 27 * 0.25f));
    for (int i = 0; i < 6; i++) frame(100);
    CHECK(near(g_values[1], 20)), OK(t.remove_modifier(t.ctx, 1, "n", 0.5f)), frame(100), CHECK(near(g_values[1], 2 + 18 * 0.8f));
    vise_timecycle_stats_v1 st = {};
    st.size = sizeof st, OK(t.stats(t.ctx, &st)), CHECK(st.active_vise_modifiers == 1 && st.loaded_vars == 7 && st.loaded_modifiers == 2 && !st.active_var_overrides);
    for (int i = 0; i < 6; i++) frame(100);
    CHECK(g_values[1] == 2), OK(t.stats(t.ctx, &st)), CHECK(!st.active_vise_modifiers), OK(layer(1, "later", "not loaded yet", 1)), frame(), CHECK(g_values[1] == 2);
    vise_timecycle_active_entry_v1 line[4] = {};
    for (auto& l : line) l.size = sizeof l;
    OK(layer(1, "n", "night", 0.5f, 0, 5000)), g_ms += 16, g_test_ms = g_ms, vise_air_frame(), OK(t.list_active_modifiers(t.ctx, line, 4, &n)), CHECK(n == 1 && line[0].name_hash == night.name && line[0].modifier_index == 1 && line[0].priority == 5000 && line[0].is_vise_layer && line[0].pass == 1), game_frame();
    for (int i = 0; i < 300; i++) { char id[8]; snprintf(id, sizeof id, "%d", i); CHECK(over(7, id, "v_plain", 1) == (i < 254 ? VISE_OK : VISE_ERR_OUT_OF_MEMORY)); }
    CHECK(t.clear_owner(t.ctx, 7) == 254 && t.clear_owner(t.ctx, 1) == 2), frame(), CHECK(g_values[1] == 2);
    char why[64] = "";
    IS(NOT_SUPPORTED, t.apply_preset_json(t.ctx, 1, "{}", 2, 0, why, sizeof why)), CHECK(strstr(why, "JSON"));
    printf(failures() ? "%d wrong\n" : "air: all good\n", failures());
    return failures() != 0;
}
