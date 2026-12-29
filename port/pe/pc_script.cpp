#include "pc_script.h"

#include <stddef.h>
#include <string.h>

#include "../../host/core/game_clock.h"
#include "../../host/core/native_bridge.h"
#include "../../host/core/script_types.h"
#include "../../host/core/spawn.h"
#include "../../host/core/tick.h"
#include "../win32/pcimage.h"
#include "abi.h"
#include "thread.h"

extern "C" void nativeInit(uint64_t id);

namespace vp {
namespace pe {
void logf(const char* format, ...) __attribute__((format(printf, 1, 2)));
namespace {

struct Context { uint64_t table; uint8_t rest[0xF8]; };
struct Heap { uint8_t unknown[0x1610]; uint64_t slots; uint32_t pad, stride; uint8_t rest[0x100]; };
struct Block { uint8_t unknown[0x1470]; uint64_t heap, context; uint8_t rest[0x100]; };
static_assert(offsetof(Heap, slots) == 0x1610 && offsetof(Heap, stride) == 0x161C, "heap");
static_assert(offsetof(Block, heap) == 0x1470 && offsetof(Block, context) == 0x1478, "block");
constexpr int kMethodProgram = 4;
Context g_context;
Heap g_heap;
Block g_block;

constexpr uint32_t kMostRanges = 64;
constexpr uint64_t kFirst[] = {kObjectTask, kPedTask, kVehicleTask};
constexpr uint32_t kFirstCount = sizeof kFirst / sizeof kFirst[0];
struct Module { uint8_t unknown[kModuleTypes]; uint64_t types; };
struct Program { uint8_t unknown[0x144]; uint32_t count; uint64_t ranges; uint8_t rest[0x40]; };
static_assert(offsetof(Program, count) == 0x144 && offsetof(Program, ranges) == 0x148 && offsetof(Module, types) == 0x30, "program");
struct View {
    uint64_t real;
    const TypeRange* from;
    uint32_t from_count;
    Program program;
    Module modules[kFirstCount];
    TypeRange ranges[kMostRanges];
    alignas(8) uint8_t types[kFirstCount][kTypeSize];
};
constexpr int kViews = 8;
View g_views[kViews];

void fill(View* v) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < kFirstCount; i++) {
        uint32_t token;
        const uint64_t type = script_type(v->real, kFirst[i], &token);
        if (!type) continue;
        memcpy(v->types[i], reinterpret_cast<const void*>(type), kTypeSize);
        v->modules[i].types = reinterpret_cast<uint64_t>(v->types[i]);
        v->ranges[n++] = {reinterpret_cast<uint64_t>(&v->modules[i]), 0, token, token + 1};
    }
    logf("script program %#llx: %u type tables; for making things, %u of %u", static_cast<unsigned long long>(v->real), v->from_count, n, kFirstCount);
    for (uint32_t i = 0; i < v->from_count && n < kMostRanges; i++) v->ranges[n++] = v->from[i];
    v->program.count = n;
    v->program.ranges = reinterpret_cast<uint64_t>(v->ranges);
}
uint64_t view_of(uint64_t real) {
    const TypeRange* from;
    const uint32_t count = script_ranges(real, &from);
    if (!count) return 0;
    for (View& v : g_views) {
        if (v.real && v.real != real) continue;
        if (!v.real || v.from != from || v.from_count != count) v.real = real, v.from = from, v.from_count = count, fill(&v);
        return reinterpret_cast<uint64_t>(&v.program);
    }
    return real;
}

constexpr int kHeld = 32;
struct Held {
    ScriptHold job;
    bool used, makes;
    bool let_go;
    uint32_t order;
    alignas(16) uint64_t words[8];
};
Held g_held[kHeld];
uint64_t g_slots[kHeld];
uint32_t g_order;
PcScriptStats g_stats;
const uint64_t g_error[8] = {};

constexpr uint32_t kStrong = 0x80000002u;
uint32_t handle_of(int i) { return kStrong | static_cast<uint32_t>(i) << 4; }
int index_of(uint32_t handle) {
    const uint32_t i = handle >> 4 & 0xffffff;
    return i < kHeld && handle == handle_of(static_cast<int>(i)) && g_held[i].used && !g_held[i].let_go ? static_cast<int>(i) : -1;
}
void clear(int i) { g_held[i].used = false, g_slots[i] = 0; }

void look(int i) {
    Held& h = g_held[i];
    const uint32_t status = script_task_look(&h.job, h.words);
    if (h.job.table) return;
    const bool good = status == kTaskDone && h.words[4] == 0;
    (good ? g_stats.done : g_stats.refused)++;
    if (h.makes && status != kTaskDone) {
        h.words[2] = (h.words[2] & ~(uint64_t{0xff} << 16)) | uint64_t{kTaskDone} << 16;
        h.words[4] = reinterpret_cast<uint64_t>(g_error), h.words[5] = h.words[6] = 0;
    }
    if (!good) logf("a task the mod asked for ended badly: state %u", status);
    else if (g_stats.done == 1 || g_stats.done % 10 == 0) logf("tasks of the mod finished: %u", g_stats.done);
    if (h.let_go) clear(i);
}
int place() {
    int best = -1;
    for (int i = 0; i < kHeld; i++) {
        if (!g_held[i].used) return i;
        if (!g_held[i].job.table && (best < 0 || static_cast<int32_t>(g_held[i].order - g_held[best].order) < 0)) best = i;
    }
    return best;
}

uint64_t g_given[kMaxScripts]; // the program that each script of a mod was given last
uint64_t program(uint64_t) {
    while (clock_stands_in()) {
        clock_keep_next();
        if (!thread_yield(0)) return 0;
    }
    const uint64_t real = script_program();
    if (!real || place() < 0 || spawn_slots_free() == 0) return 0;
    if (const int slot = script_slot(); slot >= 0) g_given[slot] = real;
    return view_of(real);
}
void pin(uint64_t* holder, uint64_t task) {
    if (!holder) return;
    *holder = 0;
    const int i = place();
    ScriptHold job;
    if (i < 0 || !script_hold(task, &job)) return;
    const uint64_t by = bridge_stats().last_id;
    Held& h = g_held[i];
    h = {job, true, by == kCreateObject || by == kCreatePed || by == kCreateVehicle, false, g_order++, {}};
    g_slots[i] = reinterpret_cast<uint64_t>(h.words) | uint64_t{1} << 56;
    *holder = handle_of(i);
    look(i);
}
void unpin(uint64_t* holder, uint64_t) {
    const int i = holder ? index_of(static_cast<uint32_t>(*holder)) : -1;
    if (i < 0) return;
    *holder = 0;
    if (g_held[i].job.table) g_held[i].let_go = true, g_slots[i] = 0;
    else clear(i);
}

}

// The natives that make an object of the scripts: those whose code comes to 0x36DB970 in 01.002.001, each followed from its first instruction. The last thing they are given is the number of its type in
// the program of the function that is running just then: in another program the same number is another type, and the game closes.
static bool makes(uint64_t id) {
    switch (id) {
    case 0xcb938a84ada7aa53ull: // _ADD_INVENTORY_ITEM_TO_PED
    case 0xa0a1cfbb9a79c349ull: // _CHANGE_PLAYER_PERSCHAR_ASYNC
    case 0xf6bf758c39719d5aull: // _CLONE_PED_ALT_ASYNC
    case 0x8028290cfd9e5c58ull: // _CLONE_PED_ASYNC
    case 0xc66e5c39d8f38065ull: // _CREATE_ASYNC_PED_INSIDE_VEHICLE
    case 0x38df8677f06e106cull: // _CREATE_KIT_OBJECT_ASYNC
    case 0x62d7f2a8ec299d67ull: // CREATE_OBJECT
    case 0xb5d931480f975ee7ull: // CREATE_OBJECT_NO_OFFSET
    case 0x0565f19b487129c6ull: // _CREATE_PED
    case 0xc3a8018f37c83a00ull: // _CREATE_PED_OUTFIT
    case 0x84fac91ed5fe7b56ull: // _CREATE_PED_OUTFIT_VARIANT
    case 0xcf902f3c2a90438dull: // _CREATE_PED_VARIANT
    case 0x5e25df8a99a4afa9ull: // _CREATE_PICKUP_OBJECT_ASYNC
    case 0xd726b338ce1546bfull: // _CREATE_VEHICLE_ASYNC
    case 0xe964952958def7b3ull: // _CREATE_VEHICLE_FROM_SETUP_ASYNC
    case 0x369b62e9f091ca37ull: // _CREATE_WEAPON_OBJECT_ASYNC
    case 0x60c8b2411c930723ull: // _DATABINDING_FETCH_DATA_ASYNC
    case 0x7cb2c44217ad78a0ull: // _FETCH_OUTFIT_COLLECTION_KITS_ASYNC
    case 0x28c06a9d385c0daeull: // _FILL_OUTFIT_COLLECTION_ASYNC
    case 0xa490361132b4e30aull: // _FILL_OUTFIT_COLLECTION_WITH_FILTER_ASYNC
    case 0xc362c39e29c959ceull: // _FIND_BEST_RESPAWN_POINT_ASYNC
    case 0x6938061dc7c7076cull: // _FORCE_SPAWN_PERSCHAR_ASYNC
    case 0xd4fdd90280068f62ull: // _GET_RESULT_OF_VEHICLE_QUERY_ASYNC
    case 0xcac8b3fe410db19eull: // GIVE_LOADOUT_TO_PED
    case 0xf6b90b9a3b4f8493ull: // _GIVE_WEAPON_TO_PED_WITH_OPTIONS
    case 0xeee1a7927bdbddfdull: // _INVENTORY_LOOKUP_ITEMS_ASYNC
    case 0x9f27cdc3b3f9ccbfull: // _LOAD_SCRIPT_MODULE_ASYNC
    case 0xbe0cd35cb9d2103dull: // _PARSEDDATA_REQUEST_FILE_ASYNC
    case 0xc1d326e309b1f532ull: // _REQUEST_TASK_BY_ID
    case 0xb776f68ab1521e6bull: // _SAVEGAME_AWAIT_PERSCHAR
    case 0x6616897e9c93c20cull: // _SAVEGAME_WAIT_FOR_PLAYER_PERSCHAR
    case 0xda34bb10f77b476cull: // _SCHEDULE_ASYNC_REQUEST
    case 0xde519674cf96b70dull: // _SYNC_WAIT_FOR_TAG_PED_ASYNC
    case 0xbae974aef471004cull: // _SYNC_WAIT_FOR_TAG_VEHICLE_ASYNC
    case 0x8ba8c1c246006184ull: // _TAG_UPDATE_SCOPE_ASYNC
    case 0x6321d48241f15cf0ull: // _TEXTURE_REQUEST_ASYNC
    case 0x42687ba33ec86a16ull: // _TEXT_BLOCK_REQUEST_ASYNC
        return true;
    default: return false;
    }
}
// On a PC a mod finds that number and makes the thing in one go. Here its turn may end in between, for a file or because its time is up, and the next one may be one that another script stands in for.
void pc_native_init(uint64_t id) {
    constexpr int kMostFrames = 300;
    if (makes(id)) {
        const int slot = script_slot();
        const uint64_t given = slot < 0 ? 0 : g_given[slot];
        const auto right = [given] {
            const uint64_t now = clock_stands_in() ? 0 : script_program(); // 0 too where no script of the game runs
            return now && (!given || now == given);
        };
        for (int i = 0; !right(); i++) {
            clock_keep_next();
            if (i < kMostFrames && thread_yield(0)) continue;
            logf("%016llx makes something with a type of script program %#llx, and that does not run: refused", static_cast<unsigned long long>(id), static_cast<unsigned long long>(given));
            id = 0; // nobody's: the call that follows answers nothing
            break;
        }
    }
    nativeInit(id);
}

void pc_script_frame() {
    for (int i = 0; i < kHeld; i++)
        if (g_held[i].used && g_held[i].job.table) look(i);
}

PcScriptStats pc_script_stats() {
    PcScriptStats s = g_stats;
    s.held = 0;
    for (const Held& h : g_held) s.held += h.used;
    return s;
}

void* pc_script_install(uint64_t image) {
    uint64_t table[kPcScriptMethods];
    for (uint64_t& method : table) method = image + kPcNothing;
    table[kMethodProgram] = image + kPcScriptProgram;
    memcpy(reinterpret_cast<void*>(image + kPcScriptTable), table, sizeof table);
    pc_known(kPcScriptTable, sizeof table);
    g_context.table = image + kPcScriptTable;
    g_heap.slots = reinterpret_cast<uint64_t>(g_slots), g_heap.stride = sizeof g_slots[0];
    g_block.heap = reinterpret_cast<uint64_t>(&g_heap), g_block.context = reinterpret_cast<uint64_t>(&g_context);
    return &g_block;
}

uint64_t pc_script_call(PcCall which) {
    switch (which) {
    case PcCall::ScriptProgram: return reinterpret_cast<uint64_t>(&Ms<&program>::call);
    case PcCall::Pin: return reinterpret_cast<uint64_t>(&Ms<&pin>::call);
    case PcCall::Unpin: return reinterpret_cast<uint64_t>(&Ms<&unpin>::call);
    default: return 0;
    }
}

}
}
