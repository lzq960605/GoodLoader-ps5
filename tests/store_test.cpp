// The reader of the game's picture store (port/pe/store): every tile is a shuffle that loses nothing. With AIRBOAT_STORE=<the game's ttdb_ui.ttpf> also the
// store itself: the vehicles' pictures are found by their names, pictures of every kind load, and no colour of a known one has moved.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include <map>
#include <set>

#include "../port/dll/game_names.h"
#include "../port/pe/store.h"

using namespace vp;
using namespace vp::pe;

static int64_t read_file(void* file, uint64_t at, void* out, uint32_t n) {
    FILE* const f = static_cast<FILE*>(file);
    return fseeko(f, static_cast<off_t>(at), SEEK_SET) ? -1 : static_cast<int64_t>(fread(out, 1, n, f));
}

int main() {
    for (const int block : {8, 16})
        for (const bool large : {false, true}) {
            const int blocks = (large ? 65536 : 4096) / block, across = large ? (block == 8 ? 128 : 64) : (block == 8 ? 32 : 16);
            std::set<uint32_t> places;
            for (int i = 0; i < blocks; i++) places.insert(static_cast<uint32_t>(tile_place(i % across, i / across, across, block, large)));
            assert(static_cast<int>(places.size()) == blocks && *places.rbegin() == static_cast<uint32_t>(blocks - 1));
        }
    puts("tiles: ok");
    const char* const path = getenv("AIRBOAT_STORE");
    FILE* const file = path ? fopen(path, "rb") : nullptr;
    if (!file) return puts("store: not looked at (AIRBOAT_STORE)"), 0;
    Store store;
    const std::string why = store.open(&read_file, file, nullptr);
    if (!why.empty()) return printf("store: %s\n", why.c_str()), 1;
    int cars = 0, with = 0, read = 0;
    for (const char *n = vehicle_names(), *end; *n; n = end + 1) {
        end = strchr(n, '\n');
        const std::string name(n, end);
        const char* const odd = odd_picture(name.c_str());
        const uint64_t key = name64(("GRID_SML_L_VEH_" + (odd ? std::string(odd) : name)).c_str());
        const StoreRow* const row = store.find(key);
        cars++, with += row != nullptr;
        assert(!odd || row);
        Blocks b;
        if (!row || cars % 9) continue;
        const std::string wrong = store.load(key, &b, nullptr);
        if (!wrong.empty()) printf("%s: %s\n", name.c_str(), wrong.c_str());
        assert(wrong.empty() && b.w == 512 && b.h == 256 && b.bytes.size() == 512 * 256), read++;
    }
    int count;
    const uint32_t* const items = shop_items(&count);
    for (int i = 1; i < count; i++) assert(items[i - 1] < items[i]);
    Blocks b;
    uint32_t px[16];
    assert(store.load(name64("GRID_SML_L_VEH_BANSHEE"), &b, nullptr).empty());
    b.read(75, 32, px);  // on its right front wing
    printf("store: %d of %d vehicles have a picture, %d loaded; the banshee is %06x\n", with, cars, read, px[0] & 0xffffff);
    assert(with > 270 && static_cast<int>(px[0] >> 16 & 255) - static_cast<int>(px[0] >> 8 & 255) > 90);  // it is a red car
    puts("store: ok");
}
