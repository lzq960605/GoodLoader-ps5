// The game's running scripts, their programs and their heap (what the PC's ViceHook reads there, MIT, see
// THIRD-PARTY.md). The places are the console's own, the scripts and what they keep are the same on both.
#include "scripts.h"

#include <string.h>

#include "spawn.h"

namespace vp {
namespace {

constexpr int64_t kContext = -0x180;
constexpr uint64_t kOwner = 0x08, kState = 0x10, kRoot = 0x20;
constexpr uint8_t kRunning = 1, kReturned = 2;
constexpr uint64_t kThreadRoot = 0x270, kThreadName = 0x2B8, kThreadStatics = 0x2C0, kThreadState = 0x34C, kThreadId = 0x350;
constexpr uint64_t kProgramName = 0x10, kTypeCount = 0x2C, kTypes = 0x30, kCode = 0xE8, kCodeSize = 0xF8, kImportCount = 0x144, kImports = 0x148;
constexpr uint32_t kMostThreads = 256, kMostImports = 512;
constexpr int kHeaps = 3, kPatience = 20000;
constexpr uint64_t kTidying = 0x38, kTidied = 0x39A0;  // in a heap's books: being tidied up now, and how often it was

struct Import { uint64_t program; uint32_t name, statics, first, end; };
static_assert(sizeof(Import) == sizeof(TypeRange), "a line of a program's imports");
struct Function { uint32_t offset, flags; uint64_t program; };

ScriptsGame g_game;
bool g_broken;           // a script function never came back: the thread's own books are no longer right
uint64_t g_context, g_was;

template <class T> T at(uint64_t p) { T v; memcpy(&v, reinterpret_cast<const void*>(p), sizeof v); return v; }
bool pointer(uint64_t p) { return p > 0xFFFF && !(p >> 47) && p % 8 == 0; }

template <class F> void each_thread(F f) {
    const uint64_t list = g_game.pool ? at<uint64_t>(g_game.pool) : 0;
    const uint32_t count = pointer(list) ? at<uint16_t>(g_game.count) : 0;
    for (uint32_t i = 0; i < count && i < kMostThreads; i++) {
        const uint64_t thread = at<uint64_t>(list + i * 8);
        const uint32_t id = pointer(thread) ? at<uint32_t>(thread + kThreadId) : 0;
        const uint8_t state = id ? at<uint8_t>(thread + kThreadState) : 0;
        if (id && !(state >= 4 && state <= 7) && f(thread, id)) return;  // 4 to 7: ending, or dead
    }
}
uint64_t thread_of(uint32_t id) {
    uint64_t found = 0;
    each_thread([&](uint64_t thread, uint32_t its) { return its == id && (found = thread); });
    return found;
}
// PROGRAM's line for NAME in its imports; the first one is the program itself.
bool import_of(uint64_t program, uint32_t name, Import* out) {
    const uint64_t list = pointer(program) ? at<uint64_t>(program + kImports) : 0;
    const uint32_t count = pointer(list) ? at<uint32_t>(program + kImportCount) : 0;
    for (uint32_t i = 0; i < count && i < kMostImports; i++) {
        *out = at<Import>(list + i * sizeof(Import));
        if (i == 0 && (!name || at<uint32_t>(program + kProgramName) == name)) return out->program = program, true;
        if (i && name && out->name == name) return pointer(out->program);
    }
    return false;
}
uint64_t root_of(uint64_t thread) {
    const uint64_t root = at<uint64_t>(thread + kThreadRoot);
    return pointer(root) && at<uint32_t>(root + kProgramName) == at<uint32_t>(thread + kThreadName) ? root : 0;
}
uint64_t context_here() { return at<uint64_t>(thread_base() + static_cast<uint64_t>(kContext)); }
// How often any of the heaps was tidied up, 0 while one is.
uint64_t turn_now() {
    uint64_t turn = 1;
    for (int i = 0; i < kHeaps; i++) {
        const uint64_t books = g_game.heaps ? at<uint64_t>(g_game.heaps + i * 8ull) : 0;
        if (!pointer(books) || __atomic_load_n(reinterpret_cast<const uint8_t*>(books + kTidying), __ATOMIC_ACQUIRE)) return 0;
        turn += __atomic_load_n(reinterpret_cast<const uint64_t*>(books + kTidied), __ATOMIC_ACQUIRE);
    }
    return turn;
}

// Script code is scrambled in memory: the game undoes it as it runs.
constexpr uint32_t kOpKey = 0x3315;
constexpr uint8_t kFirstKey = 0x85, kByteKey = 0x6D;
constexpr uint32_t kEnter = 131, kEnterAligned = 132, kEnterWide = 398;
// Whether a function that takes ARGC cells can begin there.
bool begins(uint64_t code, int argc) {
    const uint32_t op = at<uint16_t>(code) * kOpKey & 0xFFFF;
    const uint8_t first = static_cast<uint8_t>((at<uint8_t>(code + 2) ^ kFirstKey) * kByteKey);
    if (op == kEnter || op == kEnterAligned) return first >> 4 == argc;
    return op == kEnterWide ? first == argc : argc == 0;
}

}

void scripts_install(const ScriptsGame& game) { g_game = game; }

int scripts_running(uint32_t* ids, uint32_t* names, int cap) {
    int n = 0;
    each_thread([&](uint64_t thread, uint32_t id) {
        if (n < cap) ids[n] = id;
        if (n < cap && names) names[n] = at<uint32_t>(thread + kThreadName);
        return n++, false;
    });
    return n;
}

uint8_t* scripts_statics(uint32_t id, uint32_t program) {
    const uint64_t thread = id ? thread_of(id) : 0, root = thread ? root_of(thread) : 0, statics = root ? at<uint64_t>(thread + kThreadStatics) : 0;
    Import line;
    return pointer(statics) && import_of(root, program, &line) ? reinterpret_cast<uint8_t*>(statics + line.statics) : nullptr;
}

uint64_t scripts_program(uint32_t name) {
    uint64_t found = 0;
    each_thread([&](uint64_t thread, uint32_t) {
        Import line;
        return import_of(root_of(thread), name, &line) && (found = line.program);
    });
    return found;
}

const char* scripts_call(uint32_t program, uint32_t offset, const uint64_t* args, int argc, uint64_t* ret, int retc) {
    if (g_broken) return "refused: an earlier call never came back";
    const uint64_t context = context_here();
    Import line;
    if (!pointer(context) || !import_of(at<uint64_t>(context + kRoot), program, &line)) return "the script we run in doesn't use that program";
    const uint64_t code = at<uint64_t>(line.program + kCode);
    if (!pointer(code & ~uint64_t{7}) || offset + 8ull > at<uint32_t>(line.program + kCodeSize) || !begins(code + offset, argc)) return "no function with that many arguments begins there";
    const Function f = {offset, 0, line.program};
    uint64_t none[4] = {};
    uint8_t* const state = reinterpret_cast<uint8_t*>(context + kState);
    const uint8_t was = *state;
    *state = kRunning;
    reinterpret_cast<void (*)(uint64_t, const Function*, uint32_t, const uint64_t*, uint64_t*, uint32_t)>(g_game.call)(
        context, &f, static_cast<uint32_t>(argc), args ? args : none, ret ? ret : none, ret ? static_cast<uint32_t>(retc) : 0);
    const bool back = *state == kReturned;
    *state = was;
    return back ? nullptr : (g_broken = true, "it did not return");
}

bool scripts_stand_for(uint32_t id) {
    if (g_context) memcpy(reinterpret_cast<void*>(g_context + kOwner), &g_was, sizeof g_was), g_context = 0;
    const uint64_t thread = id ? thread_of(id) : 0, context = context_here();
    if (!thread || !pointer(context)) return false;
    g_context = context, g_was = at<uint64_t>(context + kOwner);
    return memcpy(reinterpret_cast<void*>(context + kOwner), &thread, sizeof thread), true;
}

uint64_t scripts_type(const ScriptType& type) {
    const uint64_t program = scripts_program(type.program), types = program ? at<uint64_t>(program + kTypes) : 0;
    const uint32_t count = pointer(types) ? at<uint32_t>(program + kTypeCount) : 0;
    const auto is = [&](uint32_t i) { return i < count && at<uint64_t>(types + i * kTypeSize + kTypeHash) == type.identity; };
    for (uint32_t d = 0; d < count; d++) {  // versions of the game move a type by a few places at most
        if (is(type.near_to + d)) return types + (type.near_to + d) * kTypeSize;
        if (is(type.near_to - d)) return types + (type.near_to - d) * kTypeSize;
    }
    return 0;
}

bool scripts_heap(ScriptHeap* out) {
    const uint64_t begin = g_game.heap ? at<uint64_t>(g_game.heap) : 0;
    if (!pointer(begin)) return false;
    *out = {begin, begin + g_game.heap_size, turn_now()};
    for (int i = 0; !out->turn && i < kPatience; i++) __builtin_ia32_pause(), out->turn = turn_now();
    return out->turn != 0;
}
bool scripts_still(const ScriptHeap& heap) { return turn_now() == heap.turn; }

bool scripts_object(const ScriptHeap& heap, uint64_t p, uint64_t type, uint32_t size) {
    return p % 8 == 0 && p >= heap.begin && p < heap.end && heap.end - p >= 8ull + size && type && (at<uint64_t>(p) & kScriptHeader) == type;
}
bool scripts_array(const ScriptHeap& heap, uint64_t p, uint64_t element, uint32_t size, ScriptArray* out) {
    if (!scripts_object(heap, p, g_game.array_type, kArrayItems - 8) || at<uint32_t>(p + 0x10) != size || (element && at<uint64_t>(p + kArrayElement) != element)) return false;
    *out = {reinterpret_cast<const uint8_t*>(p + kArrayItems), at<uint32_t>(p + 8)};
    return uint64_t{out->length} * size <= heap.end - p - kArrayItems;
}
uint64_t scripts_array_type() { return g_game.array_type; }

}
