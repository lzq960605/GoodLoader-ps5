#include "guns.h"

#include <string.h>

namespace vp {
namespace {

GunGame g_game;

template <class T> T at(uint64_t p) { T v; memcpy(&v, reinterpret_cast<const void*>(p), sizeof v); return v; }
uint64_t of(uint64_t function, uint32_t number) { return reinterpret_cast<uint64_t (*)(uint32_t)>(function)(number); }
bool pointer(uint64_t p) { return p >= 0x10000 && !(p >> 47) && !(p & 3); }

constexpr uint64_t kPlaces = 0x90, kPlaceSize = 0x28, kObjectRef = 0x18, kEntityNumber = 0x9C, kGun = 0x1F08;
constexpr uint32_t kIndex = 0x1FFFF, kTurn = 0x7FE0000;
uint32_t object_number(uint32_t ref) {
    const uint64_t pool = at<uint64_t>(g_game.objects);
    const uint32_t i = ref & kIndex;
    if (!pointer(pool) || i == kIndex || i >= at<uint32_t>(pool + 0xC)) return 0;
    const uint32_t state = at<uint32_t>(at<uint64_t>(pool + 0x20) + uint64_t{i} * 4), used = at<uint32_t>(pool + 0x28);
    return (state & used) == used && (state & kTurn) == (ref & ~kIndex) ? at<uint32_t>(at<uint64_t>(pool) + uint64_t{i} * at<uint32_t>(pool + 8) + kEntityNumber) : 0;
}

// A gun holds one record of 20 bytes for each way it can fire, and which of them is chosen.
constexpr uint64_t kAbout = 0x28, kName = 0x1C, kRecords = 0x328, kRecordCount = 0x330, kChosen = 0x338, kSize = 0x1190, kFlags = 0x11BB, kRounds = 0xC, kTotal = 0x10;
constexpr uint8_t kHasMagazine = 2;
constexpr int32_t kMost = 100000;
bool read(uint64_t gun, Gun* out) {
    const uint64_t about = at<uint64_t>(gun + kAbout), records = at<uint64_t>(gun + kRecords);
    const uint32_t chosen = at<uint32_t>(gun + kChosen);
    if (!pointer(about) || !pointer(records) || !(at<uint8_t>(gun + kFlags) & kHasMagazine) || chosen >= at<uint16_t>(gun + kRecordCount)) return false;
    const uint64_t record = records + uint64_t{chosen} * 20;
    *out = {at<uint32_t>(about + kName), at<int32_t>(gun + kSize), at<int32_t>(record + kRounds), at<int32_t>(record + kTotal), record};
    return out->weapon && out->size >= 0 && out->size <= kMost && out->rounds >= 0 && out->total >= out->rounds && out->total <= kMost;
}
bool swap(uint64_t where, int32_t was, int32_t now) { return __sync_bool_compare_and_swap(reinterpret_cast<int32_t*>(where), was, now); }
}

void guns_install(const GunGame& game) { g_game = game; }

int guns_on(uint32_t ped, Gun out[kMostGuns]) {
    const uint64_t places = g_game.on && ped ? of(g_game.on, ped) : 0;
    int n = 0;
    for (int i = 0; places && i < kMostGuns; i++) {
        const uint64_t held = at<uint64_t>(places + kPlaces + static_cast<uint64_t>(i) * kPlaceSize);
        const uint32_t object = pointer(held) ? object_number(at<uint32_t>(held + kObjectRef)) : 0;
        const uint64_t weapon = object ? of(g_game.in, object) : 0, gun = weapon ? at<uint64_t>(weapon + kGun) : 0;
        if (pointer(gun) && read(gun, &out[n])) n++;
    }
    return places ? n : -1;
}
// Never more in the magazine than there are, whichever way both go: a rising total first, a falling one last.
bool gun_write(const Gun& was, int32_t rounds, int32_t total) {
    const auto all = [&] { return swap(was.record + kTotal, was.total, total); };
    const auto loaded = [&] { return swap(was.record + kRounds, was.rounds, rounds); };
    return total >= was.total ? all() && loaded() : loaded() && all();
}

}
