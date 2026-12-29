// The story's flow in a made-up script memory (runs on any computer; see tests/radio_test.cpp for how).
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../host/core/storyflow.cpp"

using namespace vp;

namespace {
constexpr uint64_t kArrayType = 0x7770, kSize = 1u << 20;
alignas(16) uint8_t g_memory[kSize], g_records[kTypes + 1][0x88];
uint64_t g_slots[8] = {0xFF00000001, 0xFF00000002, 0xFF00000004, 0xFF00000006, 0x100, 0x200, 0x300, 0x400};
uint32_t g_ms = 10000;
int g_moves;
bool g_types = true, g_is_running = true, g_calls_work = true;
uint64_t g_runner, g_controller, g_next = 0x100;
uint64_t to(const void* p) { return reinterpret_cast<uint64_t>(p); }
template <class T> void set(uint64_t p, T v) { memcpy(reinterpret_cast<void*>(p), &v, sizeof v); }
uint64_t record(int kind) { return to(g_records[kind]); }
uint64_t room(uint64_t n) { const uint64_t p = to(g_memory) + g_next; return g_next += (n + 23) & ~uint64_t{15}, p; }
uint64_t object(int kind) { const uint64_t p = room(8 + kTypeOf[kind].size); return set(p, record(kind) | uint64_t{3} << 56), p; }
struct Entry { int32_t hash, next; uint32_t key, pad; uint64_t value; };
uint64_t dictionary_of(const Entry* e, uint32_t n) {
    const uint64_t d = room(0x30), a = room(0x28 + sizeof(Entry) * (n + 2));
    set(a, kArrayType), set(a + 8, n + 2), set(a + 0x10, uint32_t{sizeof(Entry)});
    memcpy(reinterpret_cast<void*>(a + 0x28), e, sizeof(Entry) * n);
    return set(d, record(kTypes)), set(d + 0x10, a), set(d + 0x18, n), d;
}
uint64_t runner_of(uint64_t active, uint64_t finished) {
    const uint64_t r = object(kRunner), s = object(kState);
    return set(r + 8, s), set(r + 0x20, uint8_t{1}), set(s + 0x10, object(kProvider)), set(s + 0x18, active), set(s + 0x20, finished), r;
}
}
namespace vp {
uint32_t clock_ms() { return g_ms; }
uint64_t scripts_type(const ScriptType& t) {
    for (int k = 0; k < kTypes; k++)
        if (g_types && kTypeOf[k].type.identity == t.identity) return record(k);
    return 0;
}
bool scripts_heap(ScriptHeap* out) { return *out = {to(g_memory), to(g_memory) + kSize, 1}, true; }
bool scripts_still(const ScriptHeap&) { return !(g_moves && g_moves--); }
bool scripts_object(const ScriptHeap& h, uint64_t p, uint64_t type, uint32_t size) { return p % 8 == 0 && p >= h.begin && p < h.end && h.end - p >= 8ull + size && type && (at<uint64_t>(p) & kScriptHeader) == type; }
bool scripts_array(const ScriptHeap& h, uint64_t p, uint64_t, uint32_t size, ScriptArray* out) {
    if (!scripts_object(h, p, kArrayType, 0x20) || at<uint32_t>(p + 0x10) != size) return false;
    return *out = {reinterpret_cast<const uint8_t*>(p + 0x28), at<uint32_t>(p + 8)}, uint64_t{out->length} * size <= h.end - p - 0x28;
}
const char* scripts_call(uint32_t program, uint32_t offset, const uint64_t* args, int argc, uint64_t* ret, int) {
    assert(program == kShared && argc == 1 && args[0] == g_controller);
    if (!g_calls_work) return "the script we run in doesn't use that program";
    if (offset == 0x300) return ret[0] = g_is_running, nullptr;
    assert(offset == 0x100 || offset == 0x200);
    g_is_running = offset == 0x100;
    return set(g_runner + 0x20, static_cast<uint8_t>(g_is_running)), nullptr;
}
}

int main() {
    StoryFlow now;
    uint32_t ids[4];
    g_types = false, assert(!storyflow_state(&now) && strstr(storyflow_why(), "aren't running"));
    g_types = true, assert(!storyflow_state(&now) && strstr(storyflow_why(), "isn't in"));

    set(record(kTypes) + 0x34, 0x8000004Au);
    set(record(kController) + 0x58, to(g_slots)), set(record(kController) + 0x7E, uint16_t{8});
    const Entry few[1] = {{5, -1, 0x55, 0, 0}}, many[4] = {{1, -1, 0xA1, 0, 0}, {-1, 0, 0xDEAD, 0, 0}, {2, -1, 0xA2, 0, 0}, {3, -1, 0xA3, 0, 0}};
    runner_of(dictionary_of(few, 1), dictionary_of(nullptr, 0));
    g_runner = runner_of(dictionary_of(many, 4), dictionary_of(few, 1));
    const uint64_t other = object(kController);
    g_controller = object(kController);
    set(other + 0x10, uint64_t{0});
    set(g_controller + 0x08, object(kFace)), set(g_controller + 0x10, g_runner), set(g_controller + 0x20, object(kStore));

    // the flow with the most nodes at work, a free place in its list left out
    assert(storyflow_state(&now) && now.running && now.ticking && !now.busy && now.nodes == 3 && !*storyflow_why());
    assert(storyflow_nodes(false, ids, 2) == 3 && ids[0] == 0xA1 && ids[1] == 0xA2 && storyflow_nodes(false, nullptr, 0) == 3);
    assert(storyflow_nodes(true, ids, 4) == 1 && ids[0] == 0x55);
    g_moves = 2, assert(storyflow_nodes(false, nullptr, 0) == 3);
    g_moves = 3, assert(storyflow_nodes(false, nullptr, 0) == -1 && strstr(storyflow_why(), "tidying"));
    g_calls_work = false, assert(!storyflow_state(&now) && !now.nodes && !storyflow_run(false) && g_is_running), g_calls_work = true;

    // it is running already; stopped and started again here
    assert(storyflow_run(true) && storyflow_run(false) && !g_is_running && storyflow_run(false) && storyflow_run(true) && g_is_running);
    // stopped by somebody else, or while a mission holds the runner: not started
    g_is_running = false, set(g_runner + 0x20, uint8_t{0});
    assert(!storyflow_run(true) && !g_is_running && strstr(storyflow_why(), "mission"));
    g_is_running = true;
    assert(storyflow_run(false) && !storyflow_run(true) && !g_is_running);
    // under a jump: neither
    g_is_running = true, set(g_runner + 0x20, uint8_t{1}), set(g_controller + 0x38, uint8_t{1});
    assert(!storyflow_run(false) && g_is_running && strstr(storyflow_why(), "jumping") && storyflow_state(&now) && now.busy);
    // the runner went elsewhere: looked for again
    set(g_controller + 0x38, uint8_t{0}), set(g_runner, uint64_t{0}), g_ms += 1;
    assert(!storyflow_state(&now));
    puts("story flow: ok");
}
