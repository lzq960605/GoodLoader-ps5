// Radio stations on a made-up radio of the game's (runs on any computer):
//   c++ -std=c++17 -Wall -Wextra -o /tmp/radio_test tests/radio_test.cpp && /tmp/radio_test
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include "../host/core/radio.cpp"

using namespace vp;

namespace {
struct Fake { alignas(16) uint8_t bytes[0x1100]; };
Fake g_first, g_second;
uint8_t* g_manager;
alignas(16) uint8_t g_car[0x400];
uint8_t* g_radio = g_car;
int g_asked;

void* game_alloc(size_t n) { void* const p = malloc(n); memset(p, 0xCD, n); return p; }
void game_make(uint8_t* station, const Record* record) {
    memset(station, 0, 0x620);
    memcpy(station + kRecordAt, &record, 8);
}
uint8_t* game_radio(uint8_t*, int) { return g_radio; }
bool game_request(uint8_t* radio, const Request* r) {
    assert(r->source == 4 && r->stamp == -1 && r->flags == 0x59 && !r->state[0] && !r->state[1]);
    g_asked++;
    memcpy(radio + 0x1D0, &r->station, 8);  // wanted: the radio goes there at its next turn
    return true;
}
void turn() { memcpy(g_car + kRadioStation, g_car + 0x1D0, 8); }
uint32_t hears() { return name_of(at<uint8_t*>(g_car + kRadioStation)); }

Entry g_lists[2][3];
void start(Fake& f, int which) {
    memset(&f, 0, sizeof f);
    const uint32_t names[3] = {0x11, kSymphony, 0x33};
    for (int i = 0; i < 3; i++) {
        uint8_t* const s = static_cast<uint8_t*>(game_alloc(kStationSize));
        Record* const r = static_cast<Record*>(calloc(1, sizeof(Record)));
        r->name = names[i], r->order = 1000u * static_cast<uint32_t>(i + 1), r->flags = kShown;
        game_make(s, r);
        put(f.bytes + kStationsAt + i * 8, s);
        g_lists[which][i] = {names[i], names[i], 0xA0u + static_cast<uint64_t>(i), 7};
    }
    put(f.bytes + kStationCount, int32_t{3});
    put(f.bytes + kWheelAt, &g_lists[which][0]);
    put(f.bytes + kWheelCount, uint16_t{3}), put(f.bytes + kWheelRoom, uint16_t{3});
    g_manager = f.bytes;
}
int shown(uint32_t name) {
    int n = 0;
    for (int i = 0; i < count_of(g_manager); i++) {
        const uint8_t* const r = at<const uint8_t*>(at<uint8_t*>(g_manager + kStationsAt + i * 8) + kRecordAt);
        n += at<uint32_t>(r + 8) == name && (at<uint32_t>(r + 1) & 0x30) != 0x10;
    }
    return n;
}
}

int main() {
    radio_install({reinterpret_cast<uint64_t>(&g_manager), reinterpret_cast<uint64_t>(&game_alloc), reinterpret_cast<uint64_t>(&game_make),
                   reinterpret_cast<uint64_t>(&game_radio), reinterpret_cast<uint64_t>(&game_request)});
    const char a = 0, b = 0;
    assert(radio_add(0x77, 0x77) && !radio_remove(0x77));  // no radio yet
    start(g_first, 0);

    // on the wheel, once, beside Symphony FM, with its picture; the game's own list is left as it was
    assert(!radio_add(0x77, 0x99) && radio_add(0x77, 0x99) && radio_add(0x11, 0x11) && radio_add(0, 1));
    assert(shown(0x77) == 1 && count_of(g_manager) == 4 && g_manager[kSortAgain] == 1);
    const Entry* const line = entry_of(g_manager, 0x77);
    assert(line && line->label == 0x99 && line->picture == 0xA1 && line->more == 7 && at<uint16_t>(g_manager + kWheelCount) == 4);
    assert(entry_of(g_manager, 0x11) && line != &g_lists[0][0] + 3);
    uint8_t* const station = station_of(g_manager, 0x77);
    const Record* const record = at<const Record*>(station + kRecordAt);
    assert(record->type == 0x10 && record->order == 2001 && record->refs[0] == ~0u && !record->rest[2] && at<uint8_t*>(station) == station && station[kFreshAt] == 1);
    assert(radio_picture(0x77, 0x1234) && entry_of(g_manager, 0x77)->picture == 0x1234 && !radio_picture(0x11, 1));

    // tuned and given back, also before the game has acted; another one's tune stays unless a new one works
    put(g_car + kRadioStation, station_of(g_manager, 0x33)), put(g_car + 0x1D0, station_of(g_manager, 0x33));
    assert(!radio_tune(0x77, &a)), turn(), assert(hears() == 0x77);
    assert(!radio_tune(0, &b)), turn(), assert(hears() == 0x77);
    assert(radio_tune(0x55, &b)), turn(), assert(hears() == 0x77);
    assert(!radio_tune(0, &a)), turn(), assert(hears() == 0x33);
    assert(!radio_tune(0x77, &a) && !radio_tune(0, &a)), turn(), assert(hears() == 0x33);
    assert(!radio_tune(0x77, &a) && !radio_tune(0x11, &b)), turn(), assert(hears() == 0x11);
    assert(!radio_tune(0, &b)), turn(), assert(hears() == 0x33);
    // the player's own choice is left alone
    assert(!radio_tune(0x77, &a)), turn();
    put(g_car + kRadioStation, station_of(g_manager, 0x11)), g_asked = 0;
    assert(!radio_tune(0, &a) && !g_asked);
    g_radio = nullptr, assert(radio_tune(0x77, &a)), g_radio = g_car;

    // taken away while it is heard, and back in the same station with the first picture again
    put(g_car + kRadioStation, station);
    assert(radio_remove(0x77) && !radio_remove(0x77) && !shown(0x77)), turn(), assert(hears() == kSymphony);
    assert(radio_tune(0x77, &a));
    assert(!radio_add(0x77, 0x98) && shown(0x77) == 1 && count_of(g_manager) == 4 && station_of(g_manager, 0x77) == station);
    assert(entry_of(g_manager, 0x77)->label == 0x98 && entry_of(g_manager, 0x77)->picture == 0xA1);
    // removed while a mod has it tuned: back to the station from before
    put(g_car + kRadioStation, station_of(g_manager, 0x33));
    assert(!radio_tune(0x77, &a)), turn(), assert(radio_remove(0x77)), turn(), assert(hears() == 0x33 && !radio_add(0x77, 0x98));

    // another menu puts its own list in, without ours; later the game starts its radio anew
    put(g_manager + kWheelAt, &g_lists[0][0]), put(g_manager + kWheelCount, uint16_t{3});
    radio_look(), assert(entry_of(g_manager, 0x77) && entry_of(g_manager, 0x33) && at<uint16_t>(g_manager + kWheelCount) == 4);
    start(g_second, 1);
    radio_look(), assert(shown(0x77) == 1 && count_of(g_manager) == 4 && entry_of(g_manager, 0x77));
    // full
    int n = 1;
    while (!radio_add(0x1000u + static_cast<uint32_t>(n), 1)) n++;
    assert(n == kMostOurs);
    puts("radio: ok");
}
