// A mod makes a car: it is given the program of the game's script, finds the number of a type in it and hands that to the native, all in one go, as on a PC. Here its turn may end in between, and the next one
// may be in another script, in whose program the same number is another type: that closed the game (console, 29 Dec 2026, 00:36:07). port/pe/pc_script.cpp in such turns.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#include <string>
#include <vector>

#include "../port/pe/pc_script.cpp"

struct TurnOfMods { uint64_t program; bool guest; };
static const uint64_t kOurs = 0x80415000000, kBase = 0x80410000000, kOther = 0x80420000000;
static const TurnOfMods kInside = {kOurs, false}, kStoodIn = {kBase, true}, kElsewhere = {kOther, false}, kNowhere = {0, false}; // elsewhere: ours, but it asks from another module's function; nowhere: no script of the game runs, as in a callback
static std::vector<TurnOfMods> g_turns; // one a frame
static size_t g_at;
static bool g_can_wait;
static int g_kept; // how often a wait has kept the next frame for the right script
static struct { uint64_t id; size_t at; } g_begun;
static std::string g_logged;
static int g_slot; // which script of a mod runs
// the types of each program, one after the other from number 100 on
static uint64_t type_in(uint64_t program, uint32_t number) {
    static const uint64_t kTypes[3][5] = {{1, 2, vp::kVehicleTask, vp::kPedTask, vp::kObjectTask}, {1, 2, 3, 4, 5}, {vp::kVehicleTask, 6, vp::kObjectTask, vp::kPedTask, 7}};
    const int p = program == kOurs ? 0 : program == kBase ? 1 : 2;
    return number - 100 < 5 ? kTypes[p][number - 100] : 0;
}
namespace vp {
bool clock_stands_in() { return g_turns[g_at].guest; }
void clock_keep_next() { g_kept++; }
uint64_t script_program() { return g_turns[g_at].program; }
uint32_t script_ranges(uint64_t program, const TypeRange** out) {
    static TypeRange ranges[3];
    TypeRange& r = ranges[program == kOurs ? 0 : program == kBase ? 1 : 2];
    r = {program + 0x1000, 0, 100, 105}, *out = &r;
    return 1;
}
uint64_t script_type(uint64_t program, uint64_t hash, uint32_t* token) {
    alignas(8) static uint8_t record[kTypeSize];
    for (uint32_t n = 100; n < 105; n++) if (type_in(program, n) == hash) return *token = n, memcpy(record + kTypeHash, &hash, 8), reinterpret_cast<uint64_t>(record);
    return *token = 0, 0;
}
uint32_t spawn_slots_free() { return 5; }
int script_slot() { return g_slot; }
bool script_hold(uint64_t, ScriptHold*) { return false; }
uint32_t script_task_look(ScriptHold*, uint64_t*) { return 0; }
BridgeStats bridge_stats() { return {}; }
void pc_known(uint32_t, uint32_t) {}
namespace pe {
bool thread_yield(uint32_t) { return g_can_wait && g_at + 1 < g_turns.size() && ++g_at; }
void logf(const char* format, ...) {
    char line[400];
    va_list args;
    va_start(args, format), vsnprintf(line, sizeof line, format, args), va_end(args);
    g_logged += line, g_logged += '\n';
}
}
}
extern "C" void nativeInit(uint64_t id) { g_begun = {id, g_at}; }
using namespace vp;
using namespace vp::pe;

static int g_bad;
#define CHECK(what) ((what) ? void() : void((g_bad++, fprintf(stderr, "line %d: %s\n", __LINE__, #what))))
static void turns(std::vector<TurnOfMods> all) { g_turns = all, g_at = 0, g_can_wait = true, g_kept = 0, g_begun = {}, g_logged.clear(), g_slot = 0, memset(vp::pe::g_given, 0, sizeof vp::pe::g_given); }
static uint32_t number_of(uint64_t view, uint64_t hash) { // as mods look for it: through the tables of the program they were given
    const Program* const p = reinterpret_cast<const Program*>(view);
    const TypeRange* const r = reinterpret_cast<const TypeRange*>(p->ranges);
    for (uint32_t i = 0; i < p->count && i < 3; i++)
        for (uint32_t k = 0; k < r[i].end - r[i].first; k++) {
            uint64_t h;
            memcpy(&h, reinterpret_cast<const uint8_t*>(reinterpret_cast<const Module*>(r[i].module)->types) + k * kTypeSize + kTypeHash, 8);
            if (h == hash) return r[i].first + k;
        }
    return 0;
}
static void turn_ends() { CHECK(thread_yield(0)); } // the mod reads a file, or its time is up
static bool car_with(uint32_t number) { return type_in(script_program(), number) == kVehicleTask && !clock_stands_in(); }

int main() {
    constexpr uint64_t kCoords = 0x6C660BB25792A0F9;
    // as it happened: the number is found inside our script, and the native is called one frame later
    turns({kInside, kStoodIn, kStoodIn, kStoodIn, kInside, kInside});
    uint32_t number = number_of(program(0), kVehicleTask);
    CHECK(number == 102 && g_at == 0);
    turn_ends(), CHECK(!car_with(number)); // here the game closed
    pc_native_init(kCoords), CHECK(g_begun.id == kCoords && g_at == 1); // what makes nothing goes on at once
    pc_native_init(kCreateVehicle), CHECK(g_begun.id == kCreateVehicle && g_at == 4 && g_kept == 3 && car_with(number));
    // the program is asked for while another script stands in: that waits as well, and both are one step then
    turns({kStoodIn, kStoodIn, kInside}), number = number_of(program(0), kPedTask), CHECK(g_at == 2 && g_kept == 2 && number == 103), pc_native_init(kCreatePed), CHECK(g_begun.id == kCreatePed && g_at == 2);
    // inside our script, but the player is asked for by a function of another module: the number is another one there, too
    turns({kInside, kElsewhere, kStoodIn, kElsewhere, kInside}), number = number_of(program(0), kVehicleTask), turn_ends(), CHECK(!car_with(number));
    pc_native_init(kCreateVehicle), CHECK(g_at == 4 && car_with(number));
    // asked again in there, it is that one's number
    turns({kElsewhere, kInside}), number = number_of(program(0), kVehicleTask), CHECK(number == 100), pc_native_init(kCreateVehicle), CHECK(!g_at && car_with(number));
    // a mod that was never given a program: any turn inside the script
    turns({kStoodIn, kElsewhere}), pc_native_init(kCreateObject), CHECK(g_begun.id == kCreateObject && g_at == 1);
    turns({kNowhere, kInside}), pc_native_init(kCreateObject), CHECK(g_begun.id == kCreateObject && g_at == 1);
    turns({kNowhere, kInside}), g_slot = -1, g_can_wait = false, pc_native_init(kCreateObject), CHECK(!g_begun.id && !g_at);
    // two scripts of mods, each with the program it was given itself
    turns({kInside, kElsewhere, kInside}), number = number_of(program(0), kVehicleTask), turn_ends(), g_slot = 1, CHECK(number_of(program(0), kVehicleTask) == 100), g_slot = 0;
    pc_native_init(kCreateVehicle), CHECK(g_at == 2 && car_with(number));
    // the program does not come back, or the mod cannot wait where it is: the native is not called, and the log says so
    std::vector<TurnOfMods> gone(400, kElsewhere);
    gone[0] = kInside, turns(gone), number_of(program(0), kVehicleTask), turn_ends(), pc_native_init(kCreateVehicle), CHECK(!g_begun.id && g_at == 301 && g_logged.find("that does not run: refused") != std::string::npos);
    turns({kInside, kStoodIn, kInside}), number_of(program(0), kVehicleTask), turn_ends(), g_can_wait = false, pc_native_init(kCreateVehicle), CHECK(!g_begun.id && g_at == 1);
    printf("maker_test: %s\n", g_bad ? "BAD" : "ok");
    return g_bad != 0;
}
