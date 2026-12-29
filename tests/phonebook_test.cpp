// The phone's messages, contacts and calls in a made-up script memory (runs on any computer; see tests/radio_test.cpp for how).
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../host/core/phonebook.cpp"

using namespace vp;

namespace {
constexpr uint64_t kArrayType = 0x7770, kSize = 3u << 20;
alignas(16) uint8_t g_memory[kSize];
uint64_t g_turn = 1, g_types = 1;
uint32_t g_ms = 1000;
int g_walks, g_moves;  // how often the memory is to move under a reader
uint64_t base() { return reinterpret_cast<uint64_t>(g_memory); }
template <class T> void set(uint64_t p, T v) { memcpy(reinterpret_cast<void*>(p), &v, sizeof v); }
}
namespace vp {
uint32_t clock_ms() { return g_ms; }
uint64_t scripts_type(const ScriptType& t) { return g_types ? t.identity >> 16 : 0; }
uint64_t scripts_array_type() { return g_walks++, kArrayType; }
bool scripts_heap(ScriptHeap* out) { return *out = {base(), base() + kSize, g_turn}, true; }
bool scripts_still(const ScriptHeap& h) { return g_moves ? g_moves--, false : h.turn == g_turn; }
bool scripts_object(const ScriptHeap& h, uint64_t p, uint64_t type, uint32_t size) { return p % 8 == 0 && p >= h.begin && p < h.end && h.end - p >= 8ull + size && (at<uint64_t>(p) & kScriptHeader) == type; }
bool scripts_array(const ScriptHeap& h, uint64_t p, uint64_t element, uint32_t size, ScriptArray* out) {
    if (!scripts_object(h, p, kArrayType, 0x20) || at<uint32_t>(p + 0x10) != size || (element && at<uint64_t>(p + 0x20) != element)) return false;
    return *out = {reinterpret_cast<const uint8_t*>(p + 0x28), at<uint32_t>(p + 8)}, uint64_t{out->length} * size <= h.end - p - 0x28;
}
}

namespace {
uint64_t g_next = 0;
uint64_t room(uint64_t n) { const uint64_t p = base() + kNursery + 0x100 + g_next; g_next += (n + 23) & ~uint64_t{15}; return p; }
uint64_t type(const ScriptType& t) { return t.identity >> 16; }
uint64_t array(uint64_t element, uint32_t size, uint32_t length, const void* items, uint64_t where = 0) {
    const uint64_t p = where ? where : room(0x28 + uint64_t{size} * length);
    set(p, kArrayType | uint64_t{5} << 56), set(p + 8, length), set(p + 0x10, size), set(p + 0x20, element);
    if (items) memcpy(reinterpret_cast<void*>(p + 0x28), items, size_t{size} * length);
    return p;
}
uint64_t list(uint64_t kind, uint64_t element, const uint32_t* items, uint32_t n) {
    const uint64_t p = room(0x20), a = array(element, 4, n + 3, nullptr);
    memcpy(reinterpret_cast<void*>(a + 0x28), items, n * 4);
    return set(p, kind), set(p + 8, a), set(p + 0x10, n), p;
}
uint64_t object(int kind) { const uint64_t p = room(8 + kObjectOf[kind].size); return set(p, type(kObjectOf[kind].type)), p; }
}

int main() {
    PhoneThread t[4];
    PhoneContact c[4];
    PhoneSim s[4];
    uint32_t k[8];
    g_types = 0, assert(phonebook_threads(t, 4) == -1 && strstr(phonebook_why(), "story") && !g_walks);
    g_types = 1, assert(phonebook_threads(t, 4) == -1 && strstr(phonebook_why(), "threads") && phonebook_call(nullptr) == -1 && strstr(phonebook_why(), "call manager"));

    const uint32_t one[3] = {0x101, 0x102, 0x103}, two[1] = {0x201}, sim_threads[2] = {2, 1};
    const uint64_t messages = type(kObjectOf[kMessageList].type);
    const ListSlot threads[5] = {{1, -1, 1, 0, list(messages, 0x55, one, 3)}, {-1, 0, 9, 0, 0}, {2, -1, 2, 0, list(messages, 0x55, two, 1)}, {3, -1, 3, 0, list(messages, 0x55, nullptr, 0)}, {}};
    const uint64_t store = array(type(kArrayOf[kThreads].type), 24, 5, threads);
    const State states[4] = {{0x102, 0x401020}, {0x201, 0x1010}, {0x103, 0x2040}, {0, 0x1000}};
    array(type(kArrayOf[kStates].type), 8, 4, states);
    // the scripts use these three types for other things too: fuller ones that stand before the right ones
    const uint32_t strangers[6] = {1, 2, 50, 51, 52, 53}, few[1] = {1};
    array(type(kArrayOf[kOrder].type), 4, 6, strangers), array(type(kArrayOf[kOrder].type), 4, 1, few);
    const Slot numbers[4] = {{1, -1, 5, 100}, {2, -1, 6, 101}, {3, -1, 7, 102}, {4, -1, 8, 103}};
    array(type(kArrayOf[kLeads].type), 16, 4, numbers);
    const uint64_t other = list(type(kObjectOf[kThreadList].type), type(kPhoneList), strangers, 6);
    const ListSlot groups[4] = {{1, -1, 60, 0, other}, {2, -1, 61, 0, other}, {3, -1, 62, 0, other}, {4, -1, 63, 0, other}};
    array(type(kArrayOf[kSimLists].type), 24, 4, groups);
    const uint32_t order[4] = {2, 1, 0, 0};
    array(type(kArrayOf[kOrder].type), 4, 4, order);
    const Contact contacts[3] = {{0xC1, {11, 12, 13, 14, 15}, 5, 0}, {0, {}, 0, 0}, {0xC2, {11}, 1, 0}};
    array(type(kArrayOf[kContacts].type), 44, 3, contacts);
    const Sim sims[3] = {{11, {}, 2}, {12, {}, 0}, {0, {}, 0}};
    array(type(kArrayOf[kSims].type), 28, 3, sims);
    const Slot leads[2] = {{5, -1, 0xAA, 11}, {-1, -1, 0xBB, 12}};
    array(type(kArrayOf[kLeads].type), 16, 2, leads);
    const ListSlot lists[2] = {{1, -1, 11, 0, list(type(kObjectOf[kThreadList].type), type(kPhoneList), sim_threads, 2)}, {}};
    array(type(kArrayOf[kSimLists].type), 24, 2, lists);
    // an older and an emptier copy in the nursery: never the one that is read
    const ListSlot old[1] = {{1, -1, 77, 0, list(messages, 0x55, one, 3)}};
    array(type(kArrayOf[kThreads].type), 24, 1, old, base() + 0x400);

    assert(phonebook_threads(t, 4) == -1);  // not looked for again at once
    g_ms += kAgainMs;
    assert(phonebook_threads(nullptr, 0) == 3 && !*phonebook_why() && phonebook_threads(t, 4) == 3);
    assert(t[0].thread == 2 && t[0].messages == 1 && t[0].newest == 0x201 && t[0].unread == 1);
    assert(t[1].thread == 1 && t[1].messages == 3 && t[1].newest == 0x103 && t[1].unread == 1 && t[2].thread == 3 && !t[2].messages && !t[2].newest && !t[2].unread);
    assert(phonebook_messages(1, k, 2) == 3 && k[0] == 0x101 && k[1] == 0x102 && phonebook_messages(3, k, 8) == 0 && phonebook_messages(9, k, 8) == -1);
    assert(phonebook_message_state(0x102) == 0x401020 && phonebook_message_state(0x999) == -1 && phonebook_message_state(0) == -1);
    assert(phonebook_contacts(c, 1) == 2 && c[0].contact == 0xC1 && c[0].sim_count == 5 && c[0].sims[3] == 14 && phonebook_contacts(c, 4) == 2 && c[1].contact == 0xC2 && c[1].sims[1] == 0);
    assert(phonebook_sims(s, 4) == 2 && s[0].sim == 11 && s[0].lead == 0xAA && s[0].newest == 2 && s[1].lead == 0);
    assert(phonebook_sim_threads(11, k, 8) == 2 && k[0] == 2 && k[1] == 1 && phonebook_sim_threads(12, k, 8) == -1);

    assert(!*phonebook_why());

    // the memory moves while it is read: read again, also from another place
    const int walks = g_walks;
    g_moves = 2, assert(phonebook_threads(t, 4) == 3 && g_walks > walks);
    g_moves = 3, assert(phonebook_threads(t, 4) == -1 && strstr(phonebook_why(), "tidying"));
    const uint64_t moved = array(type(kArrayOf[kThreads].type), 24, 5, threads);
    set(store, uint64_t{0}), assert(phonebook_threads(t, 4) == 3 && g_found.at[kThreads] == moved);

    // calls: dialled first, then given a call, talked through, ended, and one that is never answered
    const uint64_t manager = object(kManager), calls = object(kCalls), listener = object(kListener), call = object(kCall);
    set(manager + 8, calls), set(listener + 8, manager);
    PhoneCall now;
    g_ms += kAgainMs, assert(phonebook_call(&now) == 0 && now.state == kCallNone && now.phase == -1);
    set(manager + 44, 0xC1u), assert(phonebook_call(&now) == 1 && now.state == kCallDialing && now.contact == 0xC1 && now.direction == kCallOutgoing && !now.handle && now.phase == -1);
    set(call + 8, 7), set(call + 20, 21u), set(call + 24, 22u), set(call + 40, 0xC1u), set(call + 48, uint8_t{1}), set(call + 97, int8_t{1}), set(calls + 24, call);
    assert(phonebook_call(&now) == 1 && now.state == kCallDialing && now.handle == 7 && now.conversation == 21 && now.set == 22);
    set(call + 97, int8_t{4}), phonebook_frame(), assert(g_watch.now.state == kCallTalking && phonebook_call(&now) == 1 && now.state == kCallTalking);
    set(call + 64, uint16_t{kToTheEnd}), set(calls + 24, uint64_t{0}), set(manager + 44, 0u);
    phonebook_frame(), assert(phonebook_call(&now) == 0 && now.state == kCallEnded && now.end == kCallHeard && now.contact == 0xC1);
    set(call + 8, 8), set(call + 48, uint8_t{0}), set(call + 64, uint16_t{0}), set(call + 97, int8_t{-1}), set(calls + 24, call);
    assert(phonebook_call(&now) == 0 && now.state == kCallEnded);  // queued only
    set(call + 97, int8_t{2}), assert(phonebook_call(&now) == 1 && now.state == kCallRinging && now.direction == kCallIncoming && now.handle == 8);
    set(call + 97, int8_t{7}), assert(phonebook_call(&now) == 0 && now.end == kCallNotAnswered);
    // two managers and nothing that says which is the living one: no answer
    const uint64_t copy = object(kManager), second = object(kListener);
    set(copy + 8, calls), set(second + 8, copy), g_ms += kStaleMs;
    assert(phonebook_call(&now) == -1 && strstr(phonebook_why(), "more than one"));
    puts("phonebook: ok");
}
