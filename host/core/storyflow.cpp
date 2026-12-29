// Based on ViceHook (MIT). See THIRD-PARTY.md. How the story's flow lies in the script memory, and when it may be started
// and stopped, is its finding. The types are known by their identity here: the same in every version of the game.
#include "storyflow.h"

#include <string.h>

#include "game_clock.h"
#include "scripts.h"

namespace vp {
namespace {

constexpr uint32_t kShared = 0x08D17348, kStory = 0x17CA1D94;
enum { kRunner, kState, kProvider, kController, kFace, kStore, kTypes };
constexpr struct { ScriptType type; uint32_t size; } kTypeOf[kTypes] = {
    {{kShared, 15749, 0x8976664462BD8B56ull}, 0xE8}, {{kShared, 19552, 0xAB0BBFD339FD957Dull}, 0x28}, {{kShared, 14843, 0x823BF808CED048C0ull}, 0x20},
    {{kShared, 17881, 0x9CB094D4CC81587Dull}, 0x38}, {{kShared, 3830, 0x214DF13D9D1BFBF0ull}, 0x50},  {{kStory, 3869, 0x9EEFDE7EF99DC8C8ull}, 0x58}};
constexpr uint32_t kRunnerState = 0x08, kRunnerTicks = 0x20, kStateProvider = 0x10, kActive = 0x18, kFinished = 0x20;
constexpr uint32_t kControllerFace = 0x08, kControllerRunner = 0x10, kControllerStore = 0x20, kControllerBusy = 0x38;
// The controller's own functions, by their slot in its class.
constexpr uint32_t kClassSlots = 0x58, kClassSlotCount = 0x7E, kStart = 4, kStop = 5, kIsRunning = 6;

template <class T> T at(uint64_t p) { T v; memcpy(&v, reinterpret_cast<const void*>(p), sizeof v); return v; }

struct Found { uint64_t type[kTypes], runner, controller; };
Found g_found;
uint32_t g_looked_at;
bool g_looked;
const char* g_why = "";
bool no(const char* why) { return g_why = why, false; }

bool is(const ScriptHeap& heap, uint64_t p, int kind) { return scripts_object(heap, p, g_found.type[kind], kTypeOf[kind].size); }
bool runner_at(const ScriptHeap& heap, uint64_t p) {
    const uint64_t state = is(heap, p, kRunner) ? at<uint64_t>(p + kRunnerState) : 0;
    return state && is(heap, state, kState) && is(heap, at<uint64_t>(state + kStateProvider), kProvider);
}
bool controller_at(const ScriptHeap& heap, uint64_t p, uint64_t runner) {
    return is(heap, p, kController) && at<uint64_t>(p + kControllerRunner) == runner && is(heap, at<uint64_t>(p + kControllerFace), kFace) &&
           is(heap, at<uint64_t>(p + kControllerStore), kStore);
}

struct Line { int32_t hash, next; uint32_t key; };
struct Lines { const uint8_t* first; uint32_t count, size; };
bool dictionary(const ScriptHeap& heap, uint64_t p, Lines* out) {
    constexpr uint32_t kPattern = 0x34, kDictionary = 0x8000004A;
    if (p % 8 || p < heap.begin || p >= heap.end || heap.end - p < 0x30) return false;
    const uint64_t type = at<uint64_t>(p) & kScriptHeader, items = at<uint64_t>(p + 0x10);
    const uint32_t count = at<uint32_t>(p + 0x18);
    if (type < 0x10000 || type >> 47 || at<uint32_t>(type + kPattern) != kDictionary) return false;
    if (!count) return *out = {nullptr, 0, 0}, true;
    ScriptArray lines;
    const uint32_t size = items >= heap.begin && items < heap.end - kArrayItems ? at<uint32_t>(items + 0x10) : 0;
    if (size < 16 || size > 64 || !scripts_array(heap, items, 0, size, &lines) || count > lines.length) return false;
    return *out = {lines.items, count, size}, true;
}
int keys(const Lines& lines, uint32_t* out, int cap) {
    int n = 0;
    for (uint32_t i = 0; i < lines.count; i++) {
        Line l;
        memcpy(&l, lines.first + size_t{i} * lines.size, sizeof l);
        if (l.hash < 0) continue;  // a free place
        if (n < cap) out[n] = l.key;
        n++;
    }
    return n;
}
int nodes(const ScriptHeap& heap, uint64_t runner, uint32_t which, uint32_t* out, int cap) {
    Lines lines;
    return dictionary(heap, at<uint64_t>(at<uint64_t>(runner + kRunnerState) + which), &lines) ? keys(lines, out, cap) : -1;
}

// More than one flow can lie in the memory, and an old one from before a load too: the story's own has the most nodes at work.
void look(const ScriptHeap& heap) {
    constexpr int kMost = 16;
    uint64_t controllers[kMost];
    int count = 0, most = -1;
    g_found = {}, g_looked = false, g_looked_at = clock_ms();
    for (int k = 0; k < kTypes; k++)
        if (!(g_found.type[k] = scripts_type(kTypeOf[k].type))) return;
    for (uint64_t p = heap.begin; p < heap.end; p += 8) {
        const uint64_t type = at<uint64_t>(p) & kScriptHeader;
        if (type == g_found.type[kController] && count < kMost) controllers[count++] = p;
        if (type != g_found.type[kRunner] || !runner_at(heap, p)) continue;
        const int n = nodes(heap, p, kActive, nullptr, 0);
        if (n > most) most = n, g_found.runner = p;
    }
    for (int i = 0; i < count && !g_found.controller; i++)
        if (g_found.runner && controller_at(heap, controllers[i], g_found.runner)) g_found.controller = controllers[i];
    g_looked = true;
}

// Asks QUESTION of a memory that stands still, with the flow's objects where they are now.
template <class F> bool read(F question) {
    constexpr uint32_t kStaleMs = 2000;
    constexpr int kTries = 3;
    ScriptHeap heap;
    for (int i = 0; i < kTries; i++) {
        if (!scripts_heap(&heap)) return no("the scripts' memory isn't there, or is being tidied up");
        const auto there = [&] { return g_looked && runner_at(heap, g_found.runner) && controller_at(heap, g_found.controller, g_found.runner); };
        if (clock_ms() - g_looked_at > kStaleMs || !there()) look(heap);
        const char* const why = !g_looked ? "the story's scripts aren't running" : !there() ? "the story's flow isn't in the scripts' memory" : question(heap);
        if (scripts_still(heap)) return no(why), !*why;
    }
    return no("the game keeps tidying up the scripts' memory");
}

bool run_slot(uint32_t slot, uint64_t* result) {
    const uint64_t type = g_found.type[kController], slots = at<uint64_t>(type + kClassSlots);
    const uint64_t function = slot < at<uint16_t>(type + kClassSlotCount) ? at<uint64_t>(slots + slot * 8) : ~uint64_t{0};
    if (function >> 32) return no("the flow's controller isn't as expected");  // not a function of the program itself
    const char* const why = scripts_call(kShared, static_cast<uint32_t>(function), &g_found.controller, 1, result, result ? 1 : 0);
    return why ? no(why) : true;
}
}

const char* storyflow_why() { return g_why; }

bool storyflow_state(StoryFlow* out) {
    uint64_t running = 0;
    *out = {};
    const bool read_it = read([&](const ScriptHeap& heap) {
        *out = {false, at<uint8_t>(g_found.runner + kRunnerTicks) != 0, at<uint8_t>(g_found.controller + kControllerBusy) != 0, nodes(heap, g_found.runner, kActive, nullptr, 0)};
        return out->nodes < 0 ? "the story's active nodes aren't as expected" : "";
    });
    if (!read_it || !run_slot(kIsRunning, &running)) return *out = {}, false;
    return out->running = static_cast<uint8_t>(running) != 0, true;
}

int storyflow_nodes(bool finished, uint32_t* out, int cap) {
    int n = -1;
    const bool read_it = read([&](const ScriptHeap& heap) {
        return (n = nodes(heap, g_found.runner, finished ? kFinished : kActive, out, out ? cap : 0)) < 0 ? "the story's nodes aren't as expected" : "";
    });
    return read_it ? n : -1;
}

// Started while the game holds the runner, the flow would run on under the mission, and the game would stop saving by itself. A stop makes the runner
// stand still as well, so the one thing that may be started is what was stopped here while it ticked.
bool storyflow_run(bool run) {
    static bool stopped_here;
    StoryFlow now, after;
    if (!storyflow_state(&now)) return false;
    if (now.running) stopped_here = false;
    if (now.running == run) return true;
    if (now.busy) return no("refused: the story is jumping to another place");
    if (run && !now.ticking && !stopped_here) return no("refused: the game holds the story (a mission is probably in progress)");
    if (!run_slot(run ? kStart : kStop, nullptr) || !storyflow_state(&after)) return false;
    stopped_here = !run && !after.running && now.ticking;
    return after.running == run || no("the game took no notice");
}

}
