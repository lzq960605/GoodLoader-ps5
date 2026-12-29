// The pools of the PC game with a small crowd, walked through as a mod does it. From the project folder, with O a folder for the result:
// S=$(xcrun --show-sdk-path); /opt/homebrew/opt/llvm@18/bin/clang++ -arch x86_64 -isysroot $S --sysroot=$S -std=c++17 -O1 -g -fshort-wchar -fdeclspec -Wall -Wno-ignored-attributes -Iport/win32 -Iport/pe -Iport/rt -Itests -Ihost/core -Wl,-undefined,dynamic_lookup -Wl,-no_fixup_chains -o $O/pools tests/pools.cpp port/pe/pc_world.cpp host/core/world_lists.cpp && $O/pools
#include "console.h"

#include <sys/mman.h>

#include <vector>

#include "look.h"
#include "pc_world.h"
#include "shelf.h"
#include "vicehook.h"
#include "world_lists.h"

using namespace vp;
using namespace vp::pe;

// the console's game: three pools whose records begin with what a mod reads, and the function that names a record
struct Thing { uint8_t head[0x30], type, gap[0x6B]; uint32_t entity; uint8_t rest[0x60]; };
struct GamePool { Thing* first; uint32_t size, room; uint64_t other[2]; uint32_t* spots; uint32_t used; } g_pools[3];
static Thing g_things[3][8];
static uint32_t g_spots[3][8];
static GamePool* g_at[3] = {&g_pools[0], &g_pools[1], &g_pools[2]};
static uint32_t g_how;
static void name_of(uint64_t object, WorldRef* out, uint32_t how) { const Thing* const t = reinterpret_cast<const Thing*>(object); g_how = how, *out = {t->entity, 77}; }
static WorldRef g_me = {0x60000 + 5, 77};
static uint64_t g_cells[4];
extern "C" void nativeInit(uint64_t) {}
extern "C" uint64_t* nativeCall() { return g_cells[0] = g_me.a, g_cells[1] = g_me.b, g_cells; }
namespace vp {
uint64_t world_object(const WorldRef& who) {
    for (auto& kind : g_things)
        for (Thing& t : kind)
            if (t.entity && t.entity == who.a) return reinterpret_cast<uint64_t>(&t);
    return 0;
}
uint32_t world_entity(const WorldRef& who) { return world_object(who) ? static_cast<uint32_t>(who.a) : kNobody; }
uint64_t world_all_parts_id() { return 0; }
uint8_t* world_weather() { return nullptr; }
uint64_t world_script_heap() { return 0; }
uint64_t world_script_heap_size() { return 0; }
void shelf_memory(void* (*)(size_t), void (*)(void*)) {}
bool shelf_frame() { return false; }
}

// as mods read it: the pointer in the image, the pool's head, and every place whose mark says it is in use
struct PcPool { uint64_t items; uint32_t size, room; uint64_t other[3]; const uint32_t* lives; uint32_t mask; };
static uint64_t g_base;
static std::vector<uint64_t> walk(uint32_t rva, uint8_t type) {
    std::vector<uint64_t> out;
    const PcPool* const p = *reinterpret_cast<const PcPool* const*>(g_base + rva);
    for (uint32_t i = 0; p && i < p->room; i++)
        if (const uint64_t at = p->items + uint64_t{i} * p->size; (p->lives[i] & p->mask) == p->mask && *reinterpret_cast<const uint8_t*>(at + 0x30) == type) out.push_back(at);
    return out;
}
static WorldRef* (VP_MS* g_handle)(uint64_t, WorldRef*, uint32_t);
static bool named(uint64_t object, uint64_t entity, uint32_t how = 0) { WorldRef r = {1, 1}; return g_handle(object, &r, how) == &r && r.a == entity && r.b == (entity ? 77 : 0); }
static void put(int kind, int place, uint32_t entity) { g_things[kind][place].entity = entity, g_things[kind][place].type = entity >> 17 & 31, g_spots[kind][place] = entity ? 0x20001 : 0; }
static void later(uint32_t ms) { g_test_ms += ms, pc_world_frame(); }

int main() {
    for (int k = 0; k < 3; k++) g_pools[k] = {g_things[k], sizeof(Thing), 8, {}, g_spots[k], 1u << 17};
    ListGame g = {};
    for (int k = 0; k < 3; k++) g.pools[k] = reinterpret_cast<uint64_t>(&g_at[k]);
    g.name_of = reinterpret_cast<uint64_t>(&name_of), lists_install(g);
    g_base = reinterpret_cast<uint64_t>(mmap(nullptr, 0xB06D000, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE | MAP_NORESERVE, -1, 0));
    g_handle = reinterpret_cast<decltype(g_handle)>(pc_world_call(PcCall::HandleOfObject));
    pc_world_install(g_base), g_test_ms = 1000;
    uint32_t mine = 1;
    CHECK(!pc_world_player(&mine) && !mine); // nobody there yet

    put(0, 0, 0x60005), put(0, 2, 0x60021), put(0, 3, 0x60033), put(1, 4, 0x40044), put(1, 5, 0x40055), put(2, 1, 0x80011);
    later(16);
    auto people = walk(kPcPedPool, 3);
    CHECK(people.size() == 3 && people[0] == reinterpret_cast<uint64_t>(&g_things[0][0]) && named(people[1], 0x60021) && named(people[2], 0x60033)); // the game's own objects
    CHECK(pc_world_player(&mine) == people[0] && mine == 0x60005 && *reinterpret_cast<uint64_t*>(g_base + kPcPlayer) == people[0]);
    const auto cars = walk(kPcCarPool, 2), things = walk(kPcObjectPool, 4);
    CHECK(cars.size() == 2 && cars[0] == reinterpret_cast<uint64_t>(&g_things[1][4]) && named(cars[1], 0x40055, 2) && g_how == 2 && things.size() == 1 && named(things[0], 0x80011));
    CHECK(!g_handle(cars[0], nullptr, 0) && named(cars[0] + 1, 0) && named(g_base, 0) && named(reinterpret_cast<uint64_t>(&g_things[1][0]), 0)); // not an object, or a place nobody has

    put(0, 2, 0), put(0, 6, 0x60066), later(16), people = walk(kPcPedPool, 3);
    CHECK(people.size() == 3 && named(people[1], 0x60033) && named(people[2], 0x60066));
    WorldRef car = {0x40044, 77};
    const auto object_of = reinterpret_cast<uint64_t (VP_MS*)(const WorldRef*)>(pc_world_call(PcCall::EntityObject));
    CHECK(object_of(&car) == cars[0] && !object_of(nullptr) && (car.a = 0x40099, !object_of(&car)));
    // the game has no pools yet, or no more
    for (auto& p : g_at) p = nullptr;
    later(16), CHECK(!*reinterpret_cast<uint64_t*>(g_base + kPcCarPool) && walk(kPcCarPool, 2).empty() && walk(kPcPedPool, 3).empty());
    printf(failures() ? "%d wrong\n" : "pools: all good\n", failures());
    return failures() != 0;
}
