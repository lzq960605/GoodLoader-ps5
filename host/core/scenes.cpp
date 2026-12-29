// Based on ViceHook (MIT). See THIRD-PARTY.md.
#include "scenes.h"

#include <string.h>

#include "spawn.h"

namespace vp {
namespace {

constexpr int kCount = static_cast<int>(SceneDo::Count);
// The names of the methods, as the game's list has them. The last one is 0x8CECD385 in the scripts: the game has it under two names with the same code, and its list keeps a code once, by the first.
constexpr uint32_t kNames[kCount] = {0x903552FE, 0x152D01D0, 0xC5177966, 0xD1C980A8, 0x5EC0ED81, 0xD54B0BF6, 0x21CAE173, 0xB1F0B127,
                                     0x2678B63B, 0x44293574, 0x2DED4D7A, 0x990AC877, 0x9F72484A, 0x0267B6DB, 0x10A7CDD7, 0x867B6EEC};
SceneGame g_game;
uint64_t g_class;
uint32_t g_method[kCount];

template <class T> T at(uint64_t p) { T v; memcpy(&v, reinterpret_cast<const void*>(p), sizeof v); return v; }
bool pointer(uint64_t p) { return p >= 0x10000 && !(p >> 47) && !(p & 7); }

// The game keeps the methods its engine gives to scripts in one list. A class has a table of slots, and each slot says which one of that list stands in it.
constexpr uint64_t kSlots = 0x58, kSlotCount = 0x7E, kArgs = 0x15;
constexpr uint32_t kFromEngine = 0xFF, kInList = 0x80000, kIndex = 0x7FFFF, kRunFromList = 0xC0000000;
uint64_t method_record(uint32_t index) {
    const uint64_t list = at<uint64_t>(g_game.methods), record = pointer(list) && index < at<uint32_t>(g_game.methods - 4) ? at<uint64_t>(list + uint64_t{index} * 8) : 0;
    return pointer(record) ? record : 0;
}
bool learn(uint64_t about) {
    if (about == g_class) return true;
    uint32_t found[kCount] = {};
    const uint64_t slots = pointer(about) ? at<uint64_t>(about + kSlots) : 0;
    for (uint32_t i = 0, n = pointer(slots) ? at<uint16_t>(about + kSlotCount) : 0; i < n; i++) {
        const uint64_t slot = at<uint64_t>(slots + uint64_t{i} * 8);
        const uint32_t index = static_cast<uint32_t>(slot) & kIndex;
        const uint64_t record = slot >> 32 == kFromEngine && (slot & kInList) ? method_record(index) : 0;
        for (int k = 0; record && k < kCount; k++)
            if (at<uint32_t>(record) == kNames[k]) found[k] = kRunFromList | index;
    }
    for (const uint32_t f : found)
        if (!f) return false;
    memcpy(g_method, found, sizeof found);
    return g_class = about, true;
}
}

void scenes_install(const SceneGame& game) { g_game = game; }

// False when the object is not one of the game's scenes, or its method takes another number of values than COUNT.
bool scene_do(uint64_t object, SceneDo what, const uint64_t* args, int count, uint64_t result[2]) {
    constexpr uint32_t kAsManyAsItTakes = ~0u;
    const uint64_t context = script_context();
    if (!context || !pointer(object) || !learn(at<uint64_t>(object))) return false;
    const uint32_t method = g_method[static_cast<int>(what)];
    uint64_t cells[8] = {object}, out[4] = {};
    const uint64_t record = method_record(method & kIndex);
    if (!record || count > 7 || at<uint8_t>(record + kArgs) != count + 1) return false;
    if (count) memcpy(&cells[1], args, static_cast<size_t>(count) * sizeof cells[0]);
    reinterpret_cast<uint32_t (*)(uint64_t, uint32_t, const uint64_t*, uint64_t*, uint32_t)>(g_game.run)(context, method, cells, out, kAsManyAsItTakes);
    if (result) result[0] = out[0], result[1] = out[1];
    return true;
}

}
