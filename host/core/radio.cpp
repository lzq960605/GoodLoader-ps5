// Radio stations of our own, made the way ViceHook does it on a PC (MIT, see THIRD-PARTY.md).
#include "radio.h"

#include <string.h>

namespace vp {
namespace {

constexpr uint32_t kWheelAt = 0x08, kWheelCount = 0x10, kWheelRoom = 0x12, kStationsAt = 0x40, kStationCount = 0x840, kSortAgain = 0x978;
constexpr int kMostStations = 256, kRoom = 96, kMostOurs = 48;
constexpr size_t kStationSize = 0x670;
constexpr uint32_t kSeedAt = 0x620, kFreshAt = 0x659, kRecordAt = 0x368;
constexpr uint32_t kRadioStation = 0x1C0;
constexpr uint32_t kSymphony = 0x52D5C2C4;  // radio_symphony_fm: ours stand beside it and borrow its picture

#pragma pack(push, 1)
struct Record {
    uint8_t type;
    uint32_t flags;
    uint8_t none[3];
    uint32_t name, order;
    float level;
    uint32_t refs[8];
    uint32_t rest[19];  // the counts of its lists of songs and what follows them: none
};
#pragma pack(pop)
static_assert(offsetof(Record, name) == 8 && offsetof(Record, refs) == 0x14 && sizeof(Record) == 0x80, "a station's record");
constexpr uint8_t kStationRecord = 0x10;
constexpr uint32_t kShown = 0xAAAAA002u, kHidden = 0xAAAAA012u;  // the flags of Symphony FM, and of a station the wheel leaves out

struct Entry { uint32_t name, label; uint64_t picture, more; };
static_assert(sizeof(Entry) == 0x18, "a line of the wheel's list");
struct Request {
    uint8_t* station;
    uint64_t records[3];
    uint32_t state[2];  // 0: on or off as it is
    int32_t source, stamp, more[2];
    uint32_t flags, pad;
};
static_assert(offsetof(Request, source) == 0x28 && offsetof(Request, flags) == 0x38, "a request of the wheel's");
constexpr int32_t kByPlayer = 4;
constexpr uint32_t kWheelFlags = 0x59;

struct Own { uint32_t name, label, order; uint64_t picture; uint8_t* station; Record* record; bool on; };
struct Tuned { uint8_t *radio, *station, *before; const void* who; };

RadioGame g_game;
Own g_own[kMostOurs];
Entry* g_wheel;  // the wheel's list with room for ours; the game's own has none
Tuned g_tuned;

template <class T> T at(const uint8_t* p) { T v; memcpy(&v, p, sizeof v); return v; }
template <class T> void put(uint8_t* p, T v) { __atomic_store_n(reinterpret_cast<T*>(p), v, __ATOMIC_RELEASE); }

uint8_t* manager() {
    uint8_t* const m = g_game.manager ? at<uint8_t*>(reinterpret_cast<const uint8_t*>(g_game.manager)) : nullptr;
    return m && at<int32_t>(m + kStationCount) > 0 ? m : nullptr;
}
int count_of(const uint8_t* m) {
    const int32_t n = at<int32_t>(m + kStationCount);
    return n < 0 ? 0 : n > kMostStations ? kMostStations : n;
}
uint32_t name_of(const uint8_t* station) {
    const uint8_t* const record = station ? at<const uint8_t*>(station + kRecordAt) : nullptr;
    return record ? at<uint32_t>(record + offsetof(Record, name)) : 0;
}
uint8_t* station_of(const uint8_t* m, uint32_t name) {
    for (int i = 0, n = count_of(m); name && i < n; i++)
        if (uint8_t* const s = at<uint8_t*>(m + kStationsAt + i * 8); name_of(s) == name) return s;
    return nullptr;
}
Entry* entry_of(const uint8_t* m, uint32_t name) {
    Entry* const list = at<Entry*>(m + kWheelAt);
    for (int i = 0, n = at<uint16_t>(m + kWheelCount); list && i < n; i++)
        if (list[i].name == name) return &list[i];
    return nullptr;
}
Own* own_of(uint32_t name) {
    for (Own& o : g_own)
        if (name && o.name == name) return &o;
    return nullptr;
}

// The game's own heap: what it points at has to outlive us, and the game may free it.
template <class T> T* from_game(int n = 1) { return reinterpret_cast<T* (*)(size_t)>(g_game.alloc)(sizeof(T) * static_cast<size_t>(n)); }

// A line for O in the wheel's list, which becomes ours when it isn't: whoever reads it meanwhile sees a whole list.
bool to_wheel(uint8_t* m, const Own& o) {
    const int n = at<uint16_t>(m + kWheelCount);
    const Entry* const lent = entry_of(m, kSymphony);
    if (Entry* const there = entry_of(m, o.name)) return there->label = o.label, there->picture = o.picture, true;
    if (!lent || n >= kRoom || (!g_wheel && !(g_wheel = from_game<Entry>(kRoom)))) return false;
    const Entry line = {o.name, o.label, o.picture, lent->more};
    if (const Entry* const list = at<Entry*>(m + kWheelAt); list != g_wheel) {
        memcpy(g_wheel, list, sizeof(Entry) * static_cast<size_t>(n));
        put(m + kWheelAt, g_wheel);
        put(m + kWheelRoom, static_cast<uint16_t>(kRoom));
    }
    g_wheel[n] = line;
    put(m + kWheelCount, static_cast<uint16_t>(n + 1));
    return true;
}

const char* make(uint8_t* m, Own& o) {
    struct Station { uint8_t bytes[kStationSize]; };
    const int count = count_of(m);
    if (count >= kMostStations) return "no room for another station";
    if (!o.record && !(o.record = from_game<Record>())) return "the game gave no memory for it";
    memset(static_cast<void*>(o.record), 0, sizeof *o.record);
    o.record->type = kStationRecord, o.record->flags = kHidden, o.record->name = o.name, o.record->order = o.order;
    for (int i = 0; i < 8; i++) o.record->refs[i] = ~0u;
    uint8_t* const station = reinterpret_cast<uint8_t*>(from_game<Station>());
    if (!station) return "the game gave no memory for it";
    reinterpret_cast<void (*)(uint8_t*, const Record*)>(g_game.make)(station, o.record);
    // what the start of the game's radio does to every station it has made
    put(station, reinterpret_cast<uint64_t>(station));
    put(station + kSeedAt, o.name & 0x7FFF7FFFu);
    station[kFreshAt] = 1;
    put(m + kStationsAt + count * 8, station);
    put(m + kStationCount, static_cast<int32_t>(count + 1));
    return o.station = station, nullptr;
}
const char* show(uint8_t* m, Own& o) {
    if (!o.station || station_of(m, o.name) != o.station)  // never made, or the game has started its radio anew
        if (const char* const why = make(m, o)) return why;
    if (!to_wheel(m, o)) return "no room for another station on the wheel";
    o.record->flags = kShown;
    m[kSortAgain] = 1;  // the game counts and sorts its stations again
    return nullptr;
}

uint8_t* radio_of_player(uint8_t* m, bool create) { return reinterpret_cast<uint8_t* (*)(uint8_t*, int)>(g_game.of_player)(m, create); }
void ask(uint8_t* radio, uint8_t* station) {
    const Request r = {station, {}, {}, kByPlayer, -1, {-1, -1}, kWheelFlags, 0};
    reinterpret_cast<bool (*)(uint8_t*, const Request*)>(g_game.request)(radio, &r);
}
// Back to the station from before, while the radio is the same and nobody chose another one since. That station, or null.
uint8_t* untune(uint8_t* m) {
    const Tuned t = g_tuned;
    g_tuned = {};
    if (!t.radio || !t.before || radio_of_player(m, false) != t.radio) return nullptr;
    uint8_t* const now = at<uint8_t*>(t.radio + kRadioStation);
    if (now != t.station && now != t.before) return nullptr;
    return ask(t.radio, t.before), t.before;
}

}

void radio_install(const RadioGame& game) { g_game = game; }

const char* radio_add(uint32_t name, uint32_t label) {
    uint8_t* const m = manager();
    if (!m) return "the radio isn't made yet";
    Own* o = own_of(name);
    if (!name || (o ? o->on : station_of(m, name) != nullptr)) return "there is a station of that name already";
    const uint8_t* const symphony = station_of(m, kSymphony);
    const Entry* const lent = entry_of(m, kSymphony);
    if (!symphony || !lent) return "Symphony FM's station isn't there";
    for (Own& free : g_own)
        if (!free.name && !o) o = &free;
    if (!o) return "no room for another station";
    o->name = name, o->label = label, o->picture = lent->picture;
    o->order = at<uint32_t>(at<const uint8_t*>(symphony + kRecordAt) + offsetof(Record, order)) + 1 + static_cast<uint32_t>(o - g_own);
    const char* const why = show(m, *o);
    if (why && !o->station) o->name = 0;
    return o->on = !why, why;
}

// Only hidden, like the hundred stations the game hides itself: a radio may still stand on it, so nothing is freed, and
// the same name comes back into the same station.
bool radio_remove(uint32_t name) {
    uint8_t* const m = manager();
    Own* const o = own_of(name);
    if (!m || !o || !o->on) return false;
    o->on = false;
    o->record->flags = kHidden;
    m[kSortAgain] = 1;
    if (g_tuned.station == o->station && untune(m)) return true;
    uint8_t* const radio = radio_of_player(m, false);
    if (radio && at<uint8_t*>(radio + kRadioStation) == o->station)
        if (uint8_t* const other = station_of(m, kSymphony)) ask(radio, other);
    return true;
}

bool radio_picture(uint32_t name, uint64_t picture) {
    uint8_t* const m = manager();
    Own* const o = own_of(name);
    return m && o && o->on && (o->picture = picture, to_wheel(m, *o));
}

const char* radio_tune(uint32_t name, const void* who) {
    uint8_t* const m = manager();
    if (!m) return "the radio isn't made yet";
    uint8_t* back = !g_tuned.who || g_tuned.who == who ? untune(m) : nullptr;
    if (!name) return nullptr;
    const Own* const o = own_of(name);
    uint8_t* const station = o && !o->on ? nullptr : station_of(m, name);
    if (!station) return "no such station";
    uint8_t* const radio = radio_of_player(m, true);
    if (!radio) return "no radio playing for the player";
    if (uint8_t* const theirs = untune(m)) back = theirs;
    g_tuned = {radio, station, back ? back : at<uint8_t*>(radio + kRadioStation), who};
    return ask(radio, station), nullptr;
}

void radio_look() {
    uint8_t* const m = manager();
    for (Own& o : g_own)
        if (m && o.on && (station_of(m, o.name) != o.station || !entry_of(m, o.name))) show(m, o);
}

}
