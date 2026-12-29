// What mods hear about the memory (port/rt/mappings.cpp), against a made-up kernel that counts the calls and a made-up loader that lists the map
// (the real one: tests/loader_test.c); tests/run.sh.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/time.h>

#include <atomic>
#include <thread>

static uint64_t g_clock = 1ull << 40, g_cost;  // in ticks, 1.6 million a ms; cost: how long a call to the kernel takes
static int64_t g_wall = 1798480000000;
static int made_up_time(void* tv, void*) { static_cast<int64_t*>(tv)[0] = g_wall / 1000, static_cast<int64_t*>(tv)[1] = g_wall % 1000 * 1000; return 0; }
#define __builtin_ia32_rdtsc() g_clock
#define gettimeofday(tv, zone) made_up_time(tv, zone)
#define MADE_UP
extern "C" int made_up_time(void*, void*);
#include "../port/rt/mappings.cpp"

VpGuard vp_guard;
uint64_t vp::thread_base() { return 1; }
void vp::host_log(const char* s) { if (getenv("SHOW")) puts(s); }
uint64_t vp::frame() { return 7; }  // the game is paused: only its drawing goes on

namespace {
constexpr uint64_t kSize = 0x4000, kLast = 0x7f0000000000;
struct Real { uint64_t begin, end; uint32_t protection; };
Real g_real[9000];
int g_count, g_calls;
uint64_t g_block;
bool g_loader = true;

void put_down(int64_t made) {  // the loader's side of struct VpMapList
    if (vp_map_list.taken != vp_map_list.turn) return;
    for (int i = 0; i < g_count; i++) vp_map_list.line[i] = {g_real[i].begin | g_real[i].protection, g_real[i].end};
    vp_map_list.count = static_cast<uint32_t>(g_count), vp_map_list.made = static_cast<uint64_t>(made), vp_map_list.turn++;
}
void loader() {  // it looks in every frame
    static int64_t made;
    if (g_loader && vp_map_list.asked && g_wall - made >= 1000) put_down(made = g_wall);
}
void time_goes(int ms) { g_clock += static_cast<uint64_t>(ms) * 1600000, g_wall += ms; }
void frame_begins() {  // 30 in a second
    time_goes(33), loader(), vp_guard.beat++;
    vp::host_memory_frame();
}
bool walk_sees_it() {  // a walk through everything with VirtualQuery: is what it hears what is there?
    int i = 0;
    for (uint64_t at = 0; at < kLast;) {
        const vp::HostRegion r = vp::host_region(at);
        if (r.exists) {
            if (i == g_count || g_real[i].begin != r.begin || g_real[i].end != r.end || r.readable != ((g_real[i].protection & 1) != 0) || r.writable != ((g_real[i].protection & 2) != 0)) return false;
            i++;
        } else if (r.end != (i < g_count ? g_real[i].begin : ~0ull)) return false;
        at = r.end;
    }
    return i == g_count;
}
void remove(int i) { memmove(&g_real[i], &g_real[i + 1], sizeof(Real) * static_cast<size_t>(g_count-- - i)); }
void insert(int i, Real r) { memmove(&g_real[i + 1], &g_real[i], sizeof(Real) * static_cast<size_t>(g_count++ - i)), g_real[i] = r; }
void make(int count) {
    uint64_t end = 0x400000;
    for (g_count = 0; g_count < count; g_count++) {
        const uint64_t begin = end + (rand() % 3 ? 0 : kSize * static_cast<uint64_t>(4 + rand() % 60));
        g_real[g_count] = {begin, end = begin + kSize * static_cast<uint64_t>(1 + rand() % 9), static_cast<uint32_t>(rand() % 4)};
    }
}
int hole_after(int i) { while (g_real[i].begin - g_real[i - 1].end < 4 * kSize) i++; return i; }
int real_at(uint64_t at) {
    for (int i = 0; i < g_count; i++)
        if (g_real[i].begin <= at && at < g_real[i].end) return i;
    return -1;
}
int g_touches, g_faults;
int touch(void*, const void* from, uint64_t n) {  // vp_pe_try_copy: a fault leads to host_memory_fault, and it says 0
    const uint64_t at = reinterpret_cast<uint64_t>(from);
    const int i = real_at(at);
    assert(n == 1 && !vp::g_busy), g_touches++;  // the handler of the fault wants the table
    if (i >= 0 && g_real[i].protection & 1) return 1;
    return g_faults++, vp::host_memory_fault(at, false), 0;
}
}
extern "C" int sceKernelVirtualQuery(const void* address, int flags, void* info, size_t size) {
    const uint64_t at = reinterpret_cast<uint64_t>(address);
    assert(size == 72);
    if (at >= reinterpret_cast<uint64_t>(&vp::g_map) && at < reinterpret_cast<uint64_t>(&vp::g_map + 1)) return *static_cast<vp::Region*>(info) = {at - 64, at + 64, 0, 3, 0, {}}, 0;
    g_calls++, g_clock += g_cost;
    for (int i = 0; i < g_count; i++)
        if (g_real[i].end > at && (flags || g_real[i].begin <= at)) return *static_cast<vp::Region*>(info) = {g_real[i].begin, g_real[i].end, 0, static_cast<int32_t>(g_real[i].protection), 0, {}}, 0;
    return -1;
}
extern "C" void* __real_malloc(size_t) { return reinterpret_cast<void*>(g_block); }

int main() {
    srand(3);
    // a list right before the mods start, then one a second: no walk ever costs a call
    make(5000), put_down(g_wall);
    int lists = -static_cast<int>(vp_map_list.turn);
    for (int i = 0; i < 1000; i++) frame_begins(), assert(walk_sees_it());
    lists += static_cast<int>(vp_map_list.turn);
    printf("5000 mappings, 1000 frames, a walk in each: %d calls to the kernel, %d lists\n", g_calls, lists);
    assert(!g_calls && lists >= 25 && lists <= 34);

    // whatever changes is seen by a walk after a second and a little, wherever it is
    make(3000), g_real[0].end += 0;
    for (int i = 0; i < 40; i++) frame_begins();
    int latest = 0;
    for (int round = 0; round < 200; round++) {
        walk_sees_it();
        const int i = 1 + rand() % (g_count - 1);
        Real& r = g_real[i];
        switch (rand() % 4) {
        case 0: r.protection ^= 1u + static_cast<uint32_t>(rand() % 3); break;
        case 1: remove(i); break;
        case 2: if (r.end - r.begin > kSize) r.end -= kSize; break;
        default: if (r.begin - g_real[i - 1].end >= 3 * kSize) insert(i, {r.begin - 2 * kSize, r.begin - kSize, 3});
        }
        int frames = 0;
        do frame_begins(), frames++; while (!walk_sees_it() && frames < 100);
        latest = frames > latest ? frames : latest;
    }
    printf("a change is seen after %d frames at the latest (30 are a second), %d calls\n", latest, g_calls);
    assert(latest <= 36 && !g_calls);

    // a question about one address: a "no" of the table is checked, so something new is there at once
    int hole = hole_after(1);
    uint64_t in = g_real[hole].begin - 2 * kSize;
    frame_begins(), insert(hole, {in, in + kSize, 3});
    assert(!vp::host_region(in + 8).exists && !g_calls);
    assert(vp::host_readable(in, 8) && g_calls == 1 && vp::host_writable(in, kSize) && vp::host_region(in + 8).begin == in && g_calls == 1);
    // at most twice a frame and twenty times a second, whatever is asked; after that the table's word counts
    int most = 0, second = 0, worst = 0, per[60] = {}, next = hole;
    for (int i = 0; i < 60; i++) {
        frame_begins(), g_calls = 0;
        for (int k = 0; k < 10; k++) next = hole_after(next % (g_count - 200) + 1), assert(!vp::host_readable(g_real[next].begin - kSize, 8));
        per[i] = g_calls, most = g_calls > most ? g_calls : most, second = 0;
        for (int k = i > 29 ? i - 29 : 0; k <= i; k++) second += per[k];
        worst = second > worst ? second : worst;
    }
    printf("ten other wrong addresses in every frame: at most %d calls a frame, %d a second\n", most, worst);
    assert(most == 2 && worst <= 20);
    for (int i = 0; i < 40; i++) frame_begins();
    g_calls = 0;
    for (int i = 0; i < 90; i++) frame_begins(), vp::host_readable(16, 8);  // the same one in every frame
    printf("one wrong address in every frame: %d calls in three seconds\n", g_calls);
    assert(g_calls <= 7);

    // what we do ourselves is seen at once and without a call, also when the next list was made before it
    for (int i = 0; i < 40; i++) frame_begins(), vp::host_region(0);
    g_calls = 0, hole = hole_after(hole + 2), in = g_real[hole].begin - 2 * kSize;
    const int64_t before = g_wall;
    assert(!vp::host_region(in).exists), g_block = in + 0x40;
    assert(__wrap_malloc(100) == reinterpret_cast<void*>(in + 0x40) && vp::host_readable(in + 0x40, 100) && vp::host_region(in).exists);
    vp_map_list.taken = vp_map_list.turn, put_down(before), assert(vp::host_writable(in + 0x40, 100) && vp_map_list.taken == vp_map_list.turn && vp::host_region(in + 0x50).end == in + kSize);
    vp::host_memory_gone(in + 0x40, 3 * kSize), assert(vp::host_region(in).exists && !vp::host_region(in + kSize).exists);  // whole pages only
    vp::host_memory_gone(in, kSize), put_down(before), assert(!vp::host_region(in).exists);
    const Real there = g_real[40] = {g_real[40].begin, g_real[40].end, 3};
    time_goes(1100), put_down(g_wall), time_goes(1100), assert(vp::host_writable(there.begin, 8));
    assert(!vp::host_memory_fault(there.begin + 8, true) && vp::host_region(there.begin).readable && !vp::host_region(there.begin).writable);
    // a read where the table says that it works: our mistake, also for the next reads on the way through that place, but not for ever
    assert(vp::host_memory_fault(there.begin + 8, false) && !vp::host_region(there.begin).exists && !g_calls);
    put_down(g_wall + 100), assert(vp::host_region(there.begin).writable);  // the next list was made after it: that one is right
    g_real[40].protection = 0, time_goes(1100), put_down(g_wall), assert(!vp::host_readable(there.begin, 8));
    for (int i = 0; i < 5; i++) assert(vp::host_memory_fault(there.begin + 8 * static_cast<uint64_t>(i), false)), time_goes(1000), put_down(g_wall);
    time_goes(1600), put_down(g_wall), assert(!vp::host_memory_fault(there.begin + 64, false) && !vp::host_memory_fault(16, false));
    // the same when the next list came between the answer and the read; what no list had for a while is the mod's own mistake
    g_real[40].protection = 3, time_goes(1100), put_down(g_wall), assert(vp::host_readable(there.begin, 8));
    g_real[40].protection = 0, time_goes(1100), put_down(g_wall), assert(!vp::host_region(there.begin).readable && vp::host_memory_fault(there.begin, false));
    for (int i = 0; i < 2; i++) time_goes(1600), put_down(g_wall), vp::host_region(0);
    assert(!vp::host_memory_fault(there.begin, false)), g_real[40].protection = 3, g_calls = 0;
    const int64_t then = g_wall;
    for (int i = 0; i < 3000; i++) g_block = 0x600000000000 + kSize * static_cast<uint64_t>(i), __wrap_malloc(kSize);  // a heap that grows a lot between two lists
    put_down(then), assert(vp::host_readable(0x600000000000, kSize * 3000) && !g_calls);

    insert(hole, {in - kSize, in + 2 * kSize, 3}), g_block = in, __wrap_malloc(kSize), put_down(g_wall);
    assert(vp::host_region(in).begin == in - kSize && vp::host_region(in).end == in + 2 * kSize);  // a list that knows our block already is not cut up by it
    remove(hole);

    // minutes without a list (nobody has asked yet, or the loader is busy), and then a question. Whatever is gone by then is not said to be there any more,
    // without a call to the kernel and without waiting; what is still there is there. New places are found by the next list
    for (Real& r : g_real) r.protection |= 1;
    for (int i = 0; i < 40; i++) frame_begins(), vp::host_region(0);
    vp::host_memory_touch(&touch), g_loader = false, time_goes(400000), g_calls = g_touches = g_faults = 0;
    static Real had[9000];
    const int had_count = g_count;
    memcpy(had, g_real, sizeof had);
    for (int i = 0; i < 300; i++) remove(1 + rand() % (g_count - 1));
    int wrong = 0;
    for (int i = 0; i < had_count; i++) {
        const uint64_t at = had[i].begin + kSize * static_cast<uint64_t>(rand() % static_cast<int>((had[i].end - had[i].begin) / kSize));
        const bool there_still = real_at(at) >= 0;
        wrong += vp::host_readable(at, 8) != there_still || (i % 2 && vp::host_region(at).readable != there_still);
    }
    printf("after a long break: %d questions about places that were there, 300 are gone: %d wrong answers, %d faults, %d calls\n", had_count, wrong, g_faults, g_calls);
    assert(!wrong && g_faults >= 300 && g_calls <= 20);
    g_calls = g_touches = 0, assert(vp::host_readable(g_real[7].begin, 8) && vp::host_readable(g_real[7].begin, 8) && g_touches == 2 && !g_calls);
    int whole = 1;
    while (g_real[whole].end - g_real[whole].begin < 3 * kSize) whole++;
    const Real cut = g_real[whole];
    g_real[whole].end -= kSize;  // it has lost its end: at first the answer reaches no further than the page that was asked about, and then to the new end
    assert(!vp::host_readable(cut.begin, cut.end - cut.begin) && vp::host_region(cut.begin + 8).end == cut.end - kSize && vp::host_readable(cut.begin, cut.end - kSize - cut.begin));
    g_real[whole].end -= kSize, assert(vp::host_region(cut.begin + 8).begin == cut.begin && vp::host_region(cut.begin + 8).end == g_real[whole].end && !vp::host_readable(g_real[whole].end, 8));
    g_loader = true, frame_begins(), frame_begins(), g_touches = g_calls = 0, assert(walk_sees_it() && !g_touches && !g_calls);  // and the list is there

    // the same where faults cannot be caught: the kernel confirms, twice a frame and twenty times a second; what it is not asked about may not be read
    vp::host_memory_touch(nullptr), g_loader = false, time_goes(400000), g_cost = 3200000, g_calls = 0, worst = most = 0;  // 2 ms
    for (int i = 0; i < 300; i++) remove(1 + rand() % (g_count - 1));
    int yes = 0;
    for (int i = 0; i < 60; i++) {
        const int before_it = g_calls;
        frame_begins();
        for (int k = 0; k < 40; k++) {
            const uint64_t at = had[rand() % had_count].begin;
            const bool says = k % 2 ? vp::host_readable(at, 8) : vp::host_region(at).readable;
            assert(!says || real_at(at) >= 0), yes += says;
        }
        per[i] = g_calls - before_it, most = per[i] > most ? per[i] : most, second = 0;
        for (int k = i > 29 ? i - 29 : 0; k <= i; k++) second += per[k];
        worst = second > worst ? second : worst;
    }
    printf(".. and where faults cannot be caught: %d of 2400 confirmed, at most %d calls a frame, %d a second\n", yes, most, worst);
    assert(yes && most <= 2 && worst <= 20), g_loader = true, g_cost = 0, frame_begins(), frame_begins(), g_calls = 0, assert(walk_sees_it() && !g_calls);

    // another thread has the table: the kernel answers
    vp::g_busy = 1, assert(vp::host_readable(g_real[7].begin, 8) == ((g_real[7].protection & 1) != 0) && g_calls == 1), vp::g_busy = 0;

    // a real loader's thread puts lists down as fast as it can: what is taken is always one of them, whole
    std::atomic<bool> stop{false};
    std::thread other([&] {
        for (uint32_t k = 1; !stop; k = k % 5000 + 1) {  // (a list from 10 s ahead would not be believed)
            while (__atomic_load_n(&vp_map_list.taken, __ATOMIC_ACQUIRE) != vp_map_list.turn && !stop) {}
            const uint32_t n = 1000 + k * 7 % 7000;
            for (uint32_t i = 0; i < n; i++) vp_map_list.line[i] = {(uint64_t{i} * 2 + 1) * kSize | (k & 7), (uint64_t{i} * 2 + 2) * kSize};
            vp_map_list.count = n, vp_map_list.made = static_cast<uint64_t>(g_wall) + 1000 + k;
            __atomic_store_n(&vp_map_list.turn, vp_map_list.turn + 1, __ATOMIC_RELEASE);
        }
    });
    uint32_t seen = 0;
    for (int i = 0; i < 20000 || seen < 200; i++) {
        const uint32_t had = vp_map_list.taken;
        vp::host_region(0);
        if (vp_map_list.taken == had) continue;
        const uint32_t k = static_cast<uint32_t>(vp::g_made - g_wall - 1000), n = 1000 + k * 7 % 7000;
        assert(vp::g_map.count() == static_cast<int>(n)), seen++;
        for (uint32_t j = 0; j < n; j++) { const vp::Mapping m = vp::g_map.at((uint64_t{j} * 2 + 1) * kSize); assert(m.begin == (uint64_t{j} * 2 + 1) * kSize && m.protection == (k & 7)); }
    }
    stop = true, other.join();
    printf("%u lists from another thread, each one whole\n", seen);
    puts("mappings: ok");
}
