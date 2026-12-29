// The game's script threads, programs and heap, on made-up ones (runs on any computer; see tests/radio_test.cpp for how).
#include <assert.h>
#include <stdio.h>

#if !defined __x86_64__
#define __builtin_ia32_pause() ((void)0)
#endif
#include "../host/core/scripts.cpp"

using namespace vp;

namespace {
alignas(16) uint8_t g_tls[0x400], g_threads[4][0x400], g_programs[2][0x200], g_types[8][kTypeSize], g_books[3][0x3A00], g_heap[0x400], g_context_block[0x100];
alignas(16) uint8_t g_statics[0x100], g_code[0x40];
template <class T> void set(uint8_t* p, uint64_t off, T v) { memcpy(p + off, &v, sizeof v); }
uint64_t to(const void* p) { return reinterpret_cast<uint64_t>(p); }
void write_op(uint32_t at_, uint32_t op, uint8_t first) {
    uint32_t raw = 0;
    while ((raw * kOpKey & 0xFFFF) != op) raw++;
    set(g_code, at_, static_cast<uint16_t>(raw));
    uint8_t b = 0;
    while (static_cast<uint8_t>((b ^ kFirstKey) * kByteKey) != first) b++;
    g_code[at_ + 2] = b;
}
int g_calls;
bool g_comes_back = true;
void game_call(uint64_t context, const Function* f, uint32_t argc, const uint64_t* args, uint64_t* ret, uint32_t retc) {
    assert(at<uint8_t>(context + kState) == kRunning && f->program == to(g_programs[1]));
    g_calls++;
    if (g_comes_back) set(reinterpret_cast<uint8_t*>(context), kState, kReturned);
    if (retc) ret[0] = argc ? args[0] + args[1] : f->offset;
}
}
uint64_t vp::thread_base() { return to(g_tls + 0x200); }

int main() {
    uint64_t pool[4], count = 4, heap_at = to(g_heap), heaps[3], list = to(pool);
    const uint32_t names[4] = {0xA, 0xB, 0xC, 0xD}, ids[4] = {5, 0, 7, 8};
    const uint8_t states[4] = {1, 0, 2, 5};
    for (int i = 0; i < 4; i++) {
        pool[i] = to(g_threads[i]);
        set(g_threads[i], kThreadId, ids[i]), set(g_threads[i], kThreadState, states[i]), set(g_threads[i], kThreadName, names[i]);
        set(g_threads[i], kThreadStatics, to(g_statics));
    }
    set(g_threads[0], kThreadRoot, to(g_programs[0])), set(g_threads[2], kThreadRoot, to(g_programs[0]));  // thread 7 carries another name than its program
    const Import lines[2] = {{0, 0, 0x10, 0, 8}, {to(g_programs[1]), 0xEE, 0x40, 8, 16}};
    set(g_programs[0], kProgramName, uint32_t{0xA}), set(g_programs[0], kImportCount, uint32_t{2}), set(g_programs[0], kImports, to(lines));
    set(g_programs[1], kProgramName, uint32_t{0xEE}), set(g_programs[1], kTypes, to(g_types)), set(g_programs[1], kTypeCount, uint32_t{8});
    set(g_programs[1], kCode, to(g_code)), set(g_programs[1], kCodeSize, uint32_t{sizeof g_code});
    for (int i = 0; i < 3; i++) heaps[i] = to(g_books[i]);
    set(g_tls, 0x200 - 0x180, to(g_context_block));
    set(g_context_block, kOwner, to(g_threads[2])), set(g_context_block, kRoot, to(g_programs[0])), set(g_context_block, kState, uint8_t{9});
    scripts_install({to(&list), to(&count), to(reinterpret_cast<void*>(&game_call)), to(&heap_at), sizeof g_heap, to(heaps), 0x7770});

    uint32_t a[4] = {}, b[4] = {};
    assert(scripts_running(a, b, 4) == 2 && a[0] == 5 && a[1] == 7 && b[0] == 0xA && b[1] == 0xC && scripts_running(nullptr, nullptr, 0) == 2 && scripts_running(a, nullptr, 1) == 2);
    assert(scripts_statics(5, 0) == g_statics + 0x10 && scripts_statics(5, 0xA) == g_statics + 0x10 && scripts_statics(5, 0xEE) == g_statics + 0x40);
    assert(!scripts_statics(5, 0x99) && !scripts_statics(0, 0) && !scripts_statics(8, 0) && !scripts_statics(7, 0));
    assert(scripts_program(0xEE) == to(g_programs[1]) && scripts_program(0xA) == to(g_programs[0]) && !scripts_program(0x99));

    // only what can be a function that takes that many arguments is called
    const uint64_t args[2] = {30, 12};
    uint64_t ret = 0;
    write_op(0, 131, 0x20), write_op(0x10, 398, 1), write_op(0x20, 8, 0);
    assert(!scripts_call(0xEE, 0, args, 2, &ret, 1) && ret == 42 && at<uint8_t>(to(g_context_block) + kState) == 9);
    assert(scripts_call(0xEE, 0, args, 1, &ret, 1) && scripts_call(0xEE, 4, args, 2, &ret, 1) && scripts_call(0xEE, 0x3C, args, 2, &ret, 1) && scripts_call(0x99, 0, args, 2, &ret, 1));
    assert(!scripts_call(0xEE, 0x20, nullptr, 0, &ret, 1) && ret == 0x20 && scripts_call(0xEE, 0x20, args, 1, &ret, 1) && !scripts_call(0xEE, 0x10, args, 1, nullptr, 0) && g_calls == 3);
    g_comes_back = false;
    assert(scripts_call(0xEE, 0x20, nullptr, 0, nullptr, 0) && (g_comes_back = true) && scripts_call(0xEE, 0x20, nullptr, 0, nullptr, 0) && g_calls == 4);

    assert(scripts_stand_for(5) && at<uint64_t>(to(g_context_block) + kOwner) == to(g_threads[0]));
    assert(!scripts_stand_for(0) && at<uint64_t>(to(g_context_block) + kOwner) == to(g_threads[2]) && !scripts_stand_for(99));
    assert(at<uint64_t>(to(g_context_block) + kOwner) == to(g_threads[2]));

    set(g_types[6], kTypeHash, uint64_t{0x1234});
    assert(scripts_type({0xEE, 3, 0x1234}) == to(g_types[6]) && scripts_type({0xEE, 7, 0x1234}) == to(g_types[6]) && scripts_type({0xEE, 100, 0x1234}) == 0 && !scripts_type({0xEE, 1, 0x99}));

    ScriptHeap heap;
    ScriptArray found;
    set(g_heap, 0x40, uint64_t{0x7770} | uint64_t{3} << 56), set(g_heap, 0x48, uint32_t{5}), set(g_heap, 0x50, uint32_t{8}), set(g_heap, 0x60, uint64_t{0x99});
    assert(scripts_heap(&heap) && heap.end - heap.begin == sizeof g_heap && scripts_still(heap));
    assert(scripts_array(heap, to(g_heap + 0x40), 0x99, 8, &found) && found.length == 5 && found.items == g_heap + 0x68);
    assert(!scripts_array(heap, to(g_heap + 0x40), 0x99, 4, &found) && !scripts_array(heap, to(g_heap + 0x40), 0x98, 8, &found) && !scripts_array(heap, to(g_heap + 0x44), 0x99, 8, &found) && !scripts_array(heap, 0, 0x99, 8, &found));
    set(g_heap, 0x48, uint32_t{500}), assert(!scripts_array(heap, to(g_heap + 0x40), 0x99, 8, &found));
    set(g_books[1], kTidied, uint64_t{1}), assert(!scripts_still(heap) && scripts_heap(&heap) && scripts_still(heap));
    g_books[2][kTidying] = 1, assert(!scripts_still(heap) && !scripts_heap(&heap));
    puts("scripts: ok");
}
