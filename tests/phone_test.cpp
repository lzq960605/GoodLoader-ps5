// The phone's home screen on made-up script memory: our tile with its red dot, and the reminders card (runs on any
// computer; see tests/radio_test.cpp for how).
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include "../host/core/phone.cpp"

using namespace vp;

namespace {
constexpr uint64_t kArrayType = 0x7700;
alignas(1 << 14) uint8_t g_memory[kOldSize];
uint64_t g_base = reinterpret_cast<uint64_t>(g_memory), g_young_next = g_base + 0x1000, g_old_next = g_base + kYoungSize + 0x8000;
alignas(16) uint8_t g_cards[kOldSize >> kCardShift], g_types[5][0x88];
uint64_t g_cards_at = reinterpret_cast<uint64_t>(g_cards);
InnerWatcher g_on_field;
uint64_t g_announced[8];
int g_told;

uint64_t type(int i) { return reinterpret_cast<uint64_t>(g_types[i]); }
uint64_t make(uint64_t* next, uint64_t t, uint64_t size) { const uint64_t p = *next; *next += (size + 23) & ~uint64_t{15}; put(p, t); return p; }
uint64_t new_thing(uint64_t t, uint64_t) { return make(&g_young_next, t, at<uint16_t>(t + kTypeFields)); }
uint64_t list_of(uint64_t* next, uint64_t t, const uint64_t* items, uint32_t n, uint32_t room) {
    const uint64_t a = make(next, kArrayType, sizeof(ArrayObject) + room * 8), l = make(next, t, 16);
    put(a + 8, room), put(a + 0x10, uint32_t{8});
    for (uint32_t i = 0; i < n; i++) put(a + sizeof(ArrayObject) + i * 8, items[i]);
    return put(l + 8, a), put(l + 16, uint64_t{n}), l;
}
uint64_t tile(uint32_t id, uint64_t flags) {
    const uint64_t t = new_thing(type(1), 0), b = new_thing(type(0), 0);
    return put(t + 8, id), put(t + 24, flags), put(b + 8, t), b;
}
void notice(uint64_t cell) {
    uint64_t args[1] = {cell}, ret[4] = {};
    NativeCtx ctx{args, ret, 1, 2};
    g_told = 0, g_on_field(&ctx, 0x1234);
}
TileObject tile_at(uint64_t list, uint32_t i) { return at<TileObject>(at<uint64_t>(at<uint64_t>(at<uint64_t>(list + 8) + sizeof(ArrayObject) + i * 8) + 8)); }
}
namespace vp {
bool watch_add_inner(uint64_t id, InnerWatcher w) { return (id == kFieldChanged ? g_on_field = w : w), true; }
bool script_hold(uint64_t object, ScriptHold* out) { return *out = {reinterpret_cast<void*>(object), 1}, true; }
uint64_t script_held(const ScriptHold& h) { return reinterpret_cast<uint64_t>(h.table); }
void script_drop(ScriptHold*) {}
bool event_emit(const char*, const char*) { return true; }
}
extern "C" uint64_t vp_invoke_aligned(uint64_t fn, void* ctx) {
    assert(fn == 0x1234);
    return g_announced[g_told++] = static_cast<NativeCtx*>(ctx)->args[0], 0;
}

int main() {
    const uint64_t kinds[3] = {kReminderList, kReminderNode, kReminderItem};
    for (int i = 0; i < 5; i++) put(type(i) + kTypeFields, static_cast<uint16_t>(i == 1 ? sizeof(TileObject) - 8 : 8));
    for (int i = 0; i < 3; i++) put(type(2 + i) + kIdentity, kinds[i]);
    phone_install({reinterpret_cast<uint64_t>(&new_thing), reinterpret_cast<uint64_t>(&g_base), reinterpret_cast<uint64_t>(&g_base), reinterpret_cast<uint64_t>(&g_cards_at), kArrayType, 0, 0}, nullptr);
    assert(phone_app_add(0x71, 0xABC) && !phone_app_badge(0x72, true) && phone_app_badge(0x71, true));

    PhoneReminder r[4];
    assert(phone_reminders(r, 4) == 0);
    uint64_t nodes[2];
    for (int i = 0; i < 2; i++) {
        const uint64_t item = make(&g_old_next, type(4), 0x50);
        put(item + 8, 0x10u + static_cast<uint32_t>(i)), put(item + 0x10, 0x20u), put(item + 0x20, 0x30u), put(item + 0x30, i ? uint64_t{0} : kReminderSocial);
        put(nodes[i] = make(&g_old_next, type(3), 8), type(3)), put(nodes[i] + 8, item);
    }
    const uint64_t home = make(&g_old_next, type(0), 0xF0), field = home + 0x40;
    uint64_t boxes[3] = {tile(1, 0x101), tile(2, 0x100)};
    const uint64_t apps = list_of(&g_young_next, 0x9900, boxes, 2, 16);
    put(field, apps), put(field + 8, list_of(&g_old_next, type(2), nodes, 2, 4));

    notice(field + 0x20);  // the list is still being made: the reminders are there already
    assert(phone_reminders(r, 1) == 2 && phone_reminders(r, 4) == 2 && r[0].source == 0x10 && r[0].title == 0x20 && r[0].action == 0x30 && r[0].kind == kPhoneReminderSocial && r[1].kind == kPhoneReminderNews);
    boxes[2] = tile(kSettingsApp, 0x101);
    put(at<uint64_t>(apps + 8) + sizeof(ArrayObject) + 16, boxes[2]), put(apps + 16, uint64_t{3});
    notice(field);
    assert(at<uint32_t>(apps + 16) == 4 && tile_at(apps, 3).id == 0x71 && tile_at(apps, 3).icon == 0xABC && tile_at(apps, 3).flags == 0x101 && g_told == 1 && g_announced[0] == field);
    uint32_t ids[8], flags[8];
    assert(phone_home(ids, flags, 8) == 3 && ids[2] == kSettingsApp && phone_app_shown(0x71) == 1);

    // the open phone's list has grown old: the dot goes on its tile, and only there
    const uint64_t old_type = at<uint64_t>(apps), old = list_of(&g_old_next, old_type, nullptr, 0, 16);
    memcpy(reinterpret_cast<void*>(at<uint64_t>(old + 8)), reinterpret_cast<const void*>(at<uint64_t>(apps + 8)), sizeof(ArrayObject) + 32);
    put(old + 16, uint64_t{4}), put(field, old);
    assert(phone_app_badge(0x71, false)), notice(field + 8);
    assert(tile_at(apps, 3).flags == 0x100 && tile_at(apps, 2).flags == 0x101 && g_told == 1 && at<uint8_t>(g_announced[0]) == 0);
    notice(field + 8), assert(!g_told && phone_app_badge(0x71, false));
    notice(field + 8), assert(!g_told && phone_app_badge(0x71, true));
    for (int i = 0; i < 3600; i++) phone_frame();
    notice(field + 8), assert(!g_told && tile_at(apps, 3).flags == 0x100);  // too long ago: the next opening shows it
    puts("phone: ok");
}
