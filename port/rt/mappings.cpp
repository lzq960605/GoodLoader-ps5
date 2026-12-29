// What mods hear about the memory of the process. On a PC VirtualQuery costs next to nothing and programs walk through everything with it, even in
// every frame. Here the kernel's answer about one address takes up to 2 ms inside the game (measured 28 Dec 2026: it waits for the lock of the
// memory map, and the game maps and unmaps all the time). So nothing is asked there: the loader lists the whole map from outside, about once a second
// (struct VpMapList in payload/head.h), and what we do to the memory ourselves comes on top at once.
// A list that is not young any more is not believed when it says that something is there: the place is tried out, with one byte.
#include "mappings.h"

#include <stdio.h>
#include <string.h>

#include "host_api.h"
#include "tick.h"
#include "turn_meter.h"
#include "who.h"

extern "C" {
int sceKernelVirtualQuery(const void* address, int flags, void* info, size_t size);
int gettimeofday(void* tv, void* zone);
void* __real_malloc(size_t n);
void* __wrap_malloc(size_t n);
__attribute__((visibility("hidden"))) VpMapList vp_map_list;
}

namespace vp {
namespace {
struct Region {
    uint64_t begin, end;
    int64_t offset;
    int32_t protection;
    int32_t type;
    uint8_t rest[40];
};
static_assert(sizeof(Region) == 72, "SceKernelVirtualQueryInfo");
constexpr uint32_t kCanRead = 1, kCanWrite = 2;
constexpr int kThisOrNext = 1;
constexpr uint64_t kPage = 0x4000;
constexpr int64_t kYoungMs = 1500, kSlackMs = 50; // slack: g_now is some ms old, and a change must not be lost
constexpr int kAFrame = 2, kASecond = 20;
constexpr uint32_t kLately = 15; // frames, half a second

Mappings g_map, g_before; // before: the list that this one has replaced
uint32_t g_busy;
uint64_t g_slice, g_frame;
int64_t g_now, g_made; // ms since 1970: now, and when the list was made
uint32_t g_frames;
int (*g_touch)(void* to, const void* from, uint64_t n); // memcpy that says 0 where a fault comes, once faults are caught

// What the kernel may still be asked for in this frame, and in this second
int g_calls;
int64_t g_call_at[kASecond];
uint32_t g_call_count;

struct Change { uint64_t from, to; uint32_t protection; bool there; int64_t at; };
constexpr uint32_t kChanges = 128, kNos = 16;
Change g_changes[kChanges]; // what the loader could not see yet when it made the list that comes next
uint32_t g_change_count;
struct No { uint64_t from, to; uint32_t frame; } g_nos[kNos]; // where the kernel has said no lately
uint32_t g_no_count;
constexpr uint32_t kLost = 8;
struct Lost { uint64_t from, to; int64_t at; } g_lost[kLost]; // what a list had called readable and was not, and when somebody last ran into it
uint32_t g_lost_count;

enum Why { kAfterNo, kOldList, kAlone, kWhys };
uint32_t g_calls_for[kWhys], g_questions, g_lists, g_own, g_tried;

int64_t wall_ms() {
    int64_t tv[2] = {};
    gettimeofday(tv, nullptr);
    return tv[0] * 1000 + static_cast<uint32_t>(tv[1]) / 1000;
}

// The table is for one thread at a time. Who cannot have it goes without.
class Map {
public:
    explicit Map(int spins = 40000) {
        for (int i = 0; i < spins && !(held_ = !__atomic_exchange_n(&g_busy, 1, __ATOMIC_ACQUIRE)); i++) __builtin_ia32_pause();
    }
    ~Map() { if (held_) __atomic_store_n(&g_busy, 0, __ATOMIC_RELEASE); }
    Map(const Map&) = delete;
    Map& operator=(const Map&) = delete;
    explicit operator bool() const { return held_; }

private:
    bool held_ = false;
};

// Everything from here on to the public functions: only with the table.

void now_moves() {
    const uint64_t slice = __builtin_ia32_rdtsc() >> 24, frame_now = frame() + vp_guard.beat; // some 5 to 10 ms; the second one goes on in a pause
    if (frame_now != g_frame) g_frame = frame_now, g_frames++, g_calls = 0;
    if (slice != g_slice) g_slice = slice, g_now = wall_ms(); // only now and then: that is a system call too
}
void take_news() { // the time, and the list the loader has put down
    now_moves();
    if (const uint32_t turn = __atomic_load_n(&vp_map_list.turn, __ATOMIC_ACQUIRE); turn != vp_map_list.taken) {
        g_before = g_map, g_map.take(vp_map_list.line, vp_map_list.count), g_made = static_cast<int64_t>(vp_map_list.made), g_lists++;
        __atomic_store_n(&vp_map_list.taken, turn, __ATOMIC_RELEASE); // from here on it is the loader's again
        for (uint32_t i = g_change_count > kChanges ? g_change_count - kChanges : 0; i < g_change_count; i++)
            if (const Change& c = g_changes[i % kChanges]; c.at >= g_made - kSlackMs && !(c.there && g_map.holds(c.from, c.to, c.protection))) g_map.set(c.from, c.to, c.protection, c.there);
    }
}
void look() { // before every answer
    take_news(), g_questions++;
    if (!vp_map_list.asked) __atomic_store_n(&vp_map_list.asked, 1, __ATOMIC_RELEASE);
}
bool lately(int64_t at, int64_t ms) { return g_now - at <= ms && at - g_now <= ms; } // both ways: the console's clock can be set back
bool young() { return lately(g_made, kYoungMs); } // not: this is the first question of all, or the loader is busy or gone

// The table says otherwise until the next list, and that one is put right too.
void change(uint64_t from, uint64_t to, uint32_t protection, bool there) {
    if (from >= to) return;
    const Mapping m = g_map.at(from);
    if (there ? m.begin == from && m.end == to && m.protection == protection : m.begin >= to) return; // it says so already
    g_map.set(from, to, protection, there);
    if (Change& c = g_changes[(g_change_count - 1) % kChanges]; g_change_count && there && c.there && c.protection == protection && from <= c.to && to >= c.from) { // a heap that grows
        c = {from < c.from ? from : c.from, to > c.to ? to : c.to, protection, true, g_now};
        return;
    }
    g_changes[g_change_count++ % kChanges] = {from, to, protection, there, g_now};
}

bool may_ask() { return g_calls < kAFrame && !lately(g_call_at[g_call_count % kASecond], 999); }
bool query(uint64_t at, int flags, Mapping* m) {
    Region r{};
    return !sceKernelVirtualQuery(reinterpret_cast<const void*>(at), flags, &r, sizeof r) && (*m = {r.begin, r.end, static_cast<uint32_t>(r.protection)}, r.end > at);
}
// The mapping that holds AT or else the next one behind it, from the kernel: slow.
Mapping ask_kernel(uint64_t at, Why why) {
    const Timed timed(kCostQuery);
    Mapping m = {kNoMapping, kNoMapping, 0};
    // tried once on memory we know: does that flag also give the mapping that holds the address, or only a later one?
    static const uint64_t here = reinterpret_cast<uint64_t>(&g_map) + sizeof g_map / 2;
    static const bool both = query(here, kThisOrNext, &m) && m.begin <= here && here < m.end;
    __atomic_fetch_add(&g_calls_for[why], 1, __ATOMIC_RELAXED);
    return (!both && query(at, 0, &m)) || query(at, kThisOrNext, &m) ? m : Mapping{kNoMapping, kNoMapping, 0};
}
Mapping learn(uint64_t at, Why why) {
    const Mapping m = ask_kernel(at, why);
    g_calls++, g_call_at[g_call_count++ % kASecond] = g_now;
    if (m.begin == kNoMapping) return m; // nothing there, or no answer at all: no reason to throw anything away
    return change(at & ~uint64_t{VP_MAP_RIGHTS}, m.begin, 0, false), change(m.begin, m.end, m.protection, true), m;
}

bool said_no(uint64_t at) {
    for (const No& n : g_nos)
        if (at >= n.from && at < n.to && g_frames - n.frame <= kLately) return true;
    return false;
}
// What the table says about AT. Where an old one cannot be tried out the kernel has to say the same, and when it cannot be asked now nothing may be done there.
Mapping word(uint64_t at) {
    Mapping m = g_map.at(at);
    if (young() || g_touch) return m;
    if (may_ask())
        if (const Mapping now = learn(at, kOldList); now.begin != kNoMapping) return now;
    if (m.begin <= at) m.protection = 0;
    return m;
}
// Without the table: a fault in here tells host_memory_fault().
bool is_there(uint64_t at) {
    char c;
    return g_touch(&c, reinterpret_cast<const void*>(at), 1) != 0;
}
// A "yes" of a young table counts, one of an old table is tried out page by page (by reading: whether something may be written there stays its word). When it
// says no something new may be there: then the kernel is asked, as often as a frame can bear.
bool allowed(uint64_t p, uint64_t n, uint32_t what) {
    if (n == 0 || p + n < p) return false;
    bool doubt = false;
    {
        const Map mine;
        if (mine) look(), doubt = g_touch && !young(), g_tried += doubt;
        for (uint64_t at = p; at < p + n;) {
            Mapping m = mine ? word(at) : ask_kernel(at, kAlone);
            const auto may = [&] { return m.begin <= at && (m.protection & what) == what; };
            if (!may()) {
                if (!mine || said_no(at) || !may_ask()) return false;
                if (m = learn(at, kAfterNo), !may()) return g_nos[g_no_count++ % kNos] = {at, m.begin > at ? m.begin : m.end, g_frames}, false;
            }
            at = m.end;
        }
    }
    for (uint64_t at = p; doubt && at < p + n; at = (at | (kPage - 1)) + 1)
        if (!is_there(at)) return false;
    return true;
}
}

bool host_readable(uint64_t p, uint64_t n) { return allowed(p, n, kCanRead); }
bool host_writable(uint64_t p, uint64_t n) { return allowed(p, n, kCanWrite); }
HostRegion host_region(uint64_t at) {
    Mapping m;
    bool doubt = false;
    {
        const Map mine;
        if (mine) look(), doubt = g_touch && !young(), g_tried += doubt;
        m = mine ? word(at) : ask_kernel(at, kAlone);
    }
    if (m.begin > at) return {at, m.begin, false, false, false};
    if (doubt && m.protection & kCanRead) { // shortcut: both ends are tried out, not every page between them; a hole in there is host_memory_fault()'s
        if (!is_there(at)) m.protection = 0;
        else if (!is_there(m.end - 1)) m.begin = at & ~(kPage - 1), m.end = m.begin + kPage;
    }
    return {m.begin, m.end, true, (m.protection & kCanRead) != 0, (m.protection & kCanWrite) != 0};
}
void host_memory_touch(int (*touch)(void*, const void*, uint64_t)) { g_touch = touch; }

void host_memory_frame() {
    const Map mine;
    if (!mine) return;
    take_news();
    static uint32_t frames;
    if (++frames % 300 == 0 && g_questions) {
        const uint32_t* const c = g_calls_for;
        char line[400];
        snprintf(line, sizeof line, "memory table: %d mappings, %u questions, %u lists from the loader%s; the kernel was asked %u times after a no, %u because the list was old, %u without the table; %u answers of an old list tried out, %u changes of our own",
                 g_map.count(), g_questions, g_lists, young() ? "" : " (the last one is old)", c[kAfterNo], c[kOldList], c[kAlone], g_tried, g_own), host_log(line);
        memset(g_calls_for, 0, sizeof g_calls_for), g_questions = g_lists = g_own = g_tried = 0;
    }
}

void host_memory_given(uint64_t at, uint64_t n) {
    const Map mine;
    if (!mine) return;
    take_news();
    if (g_map.holds(at, at + n, kCanRead | kCanWrite)) return;
    g_own++, change(at & ~(kPage - 1), (at + n + kPage - 1) & ~(kPage - 1), kCanRead | kCanWrite, true);
}
void host_memory_gone(uint64_t at, uint64_t n) {
    const Map mine;
    if (mine) take_news(), g_own++, change((at + kPage - 1) & ~(kPage - 1), (at + n) & ~(kPage - 1), 0, false);
}
bool host_memory_fault(uint64_t at, bool writing) {
    constexpr int kLong = 400000; // whoever has the table may be waiting for the kernel
    const Map mine(kLong);
    if (!mine) return false;
    take_news();
    const uint32_t what = writing ? kCanWrite : kCanRead;
    Mapping m = g_map.at(at);
    const auto said = [&] { return m.begin <= at && m.protection & what; };
    const bool now = said();
    if (const uint64_t page = at & ~(kPage - 1); now) g_own++, change(writing || page < m.begin ? m.begin : page, m.end, m.protection & ~kCanWrite, writing); // nobody hears that again
    if (writing) return false;
    for (Lost& l : g_lost)
        if (at >= l.from && at < l.to && lately(l.at, kYoungMs)) return l.at = g_now, true; // still on the way through it
    if (!now && (m = g_before.at(at), !said())) return false;
    return g_lost[g_lost_count++ % kLost] = {m.begin, m.end, g_now}, true;
}

}

// Every allocation, also those of the mods (payload/build_blob.sh): a new block may lie where nothing was.
void* __wrap_malloc(size_t n) {
    void* const p = __real_malloc(n);
    if (p) vp::host_memory_given(reinterpret_cast<uint64_t>(p), n ? n : 1);
    return p;
}
