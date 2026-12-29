#include "phone.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "events.h"
#include "phone_ids.h"
#include "spawn.h"
#include "watch.h"

namespace vp {
namespace {

constexpr uint64_t kHeader = ~uint64_t{0} >> 8;
constexpr uint64_t kYoungSize = 2u << 20;
constexpr uint64_t kOldSize = 16u << 20;
constexpr int kCardShift = 9;
constexpr uint64_t kPage = 1u << 14;
constexpr uint64_t kNear = 256;
constexpr uint32_t kMaxRoom = 64;

constexpr uint64_t kTypeFields = 0x70;
constexpr uint64_t kTypeFlags = 0x6d;
constexpr uint8_t kNeedsConstructor = 0x40;
constexpr uint64_t kBoxFields = 8, kBoxFieldsMax = 32;

struct ListObject { uint64_t type, data; uint32_t count, version; };
struct ArrayObject { uint64_t type; uint32_t length, length2, stride, flags; uint64_t elem_hash, elem; };
struct BoxObject { uint64_t type, tile; };
struct TileObject { uint64_t type; uint32_t id, label; uint64_t icon, flags; };
static_assert(sizeof(ListObject) == 24 && sizeof(ArrayObject) == 0x28 && sizeof(TileObject) == 32, "forms of the game");

struct App {
    uint32_t id;
    uint64_t icon;
    int shown;
    bool badge, badge_waits;  // the red dot, and whether the phone that is open has yet to get it
    uint32_t label;
};

struct List {
    uint64_t at, data, last_tile, box_type, tile_type;
    uint32_t count, room, version, last_id;
    bool ours;
    uint32_t ids[kPhoneHomeMax], flags[kPhoneHomeMax], labels[kPhoneHomeMax];
};

PhoneGame g_game;
void (*g_log)(const char*);
PhoneStats g_stats;
bool g_started;

bool g_lock;
App g_apps[kPhoneApps];
int g_app_count;
uint32_t g_home_ids[kPhoneHomeMax], g_home_flags[kPhoneHomeMax], g_home_labels[kPhoneHomeMax];
int g_home_count;
uint64_t g_home_signature;
bool g_building;
bool g_said_first, g_said_room;

uint64_t g_list_type;
uint32_t g_badge_wait;  // frames the open phone's list is still looked for, for a dot that waits
PhoneReminder g_reminders[kPhoneReminders];
int g_reminder_count;

uint32_t g_generation, g_focus, g_last_focus, g_home_focus, g_quiet = kPhoneQuiet, g_exit_age;
bool g_active, g_exiting, g_select, g_select_home;
uint32_t g_select_focus, g_select_item;
bool g_was_open;

template <typename T> T load(const T& v) { return __atomic_load_n(&v, __ATOMIC_ACQUIRE); }
template <typename T, typename U> void store(T& v, U to) { __atomic_store_n(&v, static_cast<T>(to), __ATOMIC_RELEASE); }

struct Guard {
    static constexpr int kSpins = 1 << 16;
    bool held;
    Guard() {
        held = false;
        for (int i = 0; i < kSpins && !held; i++) held = !__atomic_exchange_n(&g_lock, true, __ATOMIC_ACQUIRE);
    }
    ~Guard() { if (held) store(g_lock, false); }
};

template <typename T> T at(uint64_t p) {
    T v;
    memcpy(&v, reinterpret_cast<const void*>(p), sizeof v);
    return v;
}
template <typename T> void put(uint64_t p, const T& v) { memcpy(reinterpret_cast<void*>(p), &v, sizeof v); }

uint64_t young() { return at<uint64_t>(g_game.young); }
uint64_t old() { return at<uint64_t>(g_game.old); }
bool inside(uint64_t p, uint64_t from, uint64_t size) { return from && p >= from && p - from < size; }
bool is_young(uint64_t p) { return inside(p, young(), kYoungSize); }

bool readable(uint64_t p, uint64_t n) {
    if (p % 8) return false;
    return (is_young(p) && is_young(p + n - 1)) || (inside(p, old(), kOldSize) && inside(p + n - 1, old(), kOldSize));
}

template <typename T> bool read(uint64_t p, T* out) {
    if (!readable(p, sizeof *out)) return false;
    *out = at<T>(p);
    return true;
}

void put_reference(uint64_t where, uint64_t object) {
    put(where, object);
    if (is_young(object) && inside(where, old(), kOldSize))
        *reinterpret_cast<volatile uint8_t*>(at<uint64_t>(g_game.cards) + ((where - old()) >> kCardShift)) = 1;
}

void problem(const char* why) {
    if (why && why != g_stats.problem && g_log) {
        char line[160];
        snprintf(line, sizeof line, "phone: %s", why);
        g_log(line);
    }
    g_stats.problem = why;
}

bool is_app(uint32_t id) {
    for (int i = 0; i < g_app_count; i++)
        if (g_apps[i].id == id) return true;
    return false;
}

bool parse(uint64_t p, List* out) {
    ListObject list;
    ArrayObject data;
    if (!read(p, &list) || !read(list.data, &data)) return false;
    if ((data.type & kHeader) != g_game.array_type || data.stride != sizeof(uint64_t)) return false;
    if (list.count < 1 || data.length > kMaxRoom || list.count > data.length) return false;
    *out = List{};
    out->at = p, out->data = list.data, out->count = list.count, out->room = data.length, out->version = list.version;
    for (uint32_t i = 0; i < list.count; i++) {
        uint64_t box_at;
        BoxObject box;
        TileObject tile;
        if (!read(list.data + sizeof data + i * 8, &box_at) || !read(box_at, &box) || !read(box.tile, &tile)) return false;
        const uint64_t box_type = box.type & kHeader, tile_type = tile.type & kHeader;
        if (i && (box_type != out->box_type || tile_type != out->tile_type)) return false;
        out->box_type = box_type, out->tile_type = tile_type, out->last_tile = box.tile, out->last_id = tile.id;
        out->ids[i] = tile.id, out->flags[i] = static_cast<uint32_t>(tile.flags), out->labels[i] = tile.label;
        out->ours = out->ours || is_app(tile.id);
    }
    return true;
}

// A list that is being built is young. One that a dot waits for may be older: then only one of its kind with our apps in it.
uint64_t find_list(uint64_t cell, List* out) {
    if (!readable(cell, 8)) return 0;
    uint64_t type;
    const auto older = [&](uint64_t v) { return g_badge_wait && g_list_type && read(v, &type) && (type & kHeader) == g_list_type && parse(v, out) && out->ours; };
    const uint64_t page = cell & ~(kPage - 1);
    const uint64_t from = cell - page < kNear ? page : cell - kNear;
    for (uint64_t p = from; p <= cell + kNear && p < page + kPage; p += 8) {
        uint64_t v;
        if (read(p, &v) && ((is_young(v) && parse(v, out)) || older(v))) return p;
    }
    return 0;
}

bool plain_type(uint64_t type, uint64_t fields) {
    return at<uint16_t>(type + kTypeFields) == fields && !(at<uint8_t>(type + kTypeFlags) & kNeedsConstructor);
}

bool plain_boxes(const List& s) {
    const uint64_t fields = at<uint16_t>(s.box_type + kTypeFields);
    if (fields < kBoxFields || fields > kBoxFieldsMax || fields % 8 || !plain_type(s.box_type, fields)) return false;
    for (uint32_t i = 0; i < s.count; i++) {
        uint64_t box, extra;
        if (!read(s.data + sizeof(ArrayObject) + i * 8ull, &box)) return false;
        for (uint64_t k = sizeof(BoxObject); k < 8 + fields; k += 8)
            if (!read(box + k, &extra) || extra != 0) return false;
    }
    return true;
}

uint64_t new_object(uint64_t type) {
    return reinterpret_cast<uint64_t (*)(uint64_t, uint64_t)>(g_game.new_object)(type, 0);
}

bool make_room(const ScriptHold& list_hold, const List& before, uint32_t wanted) {
    if (!g_game.new_array) return false;
    const uint64_t bigger = reinterpret_cast<uint64_t (*)(uint64_t, uint32_t)>(g_game.new_array)(before.box_type, wanted);
    List now;
    if (!bigger || !readable(bigger, sizeof(ArrayObject) + wanted * 8ull) || !parse(script_held(list_hold), &now)) return false;
    if (now.count != before.count || now.box_type != before.box_type || now.tile_type != before.tile_type) return false;
    const ArrayObject was = at<ArrayObject>(now.data), is = at<ArrayObject>(bigger);
    if ((is.type & kHeader) != (was.type & kHeader) || is.length != wanted || is.stride != was.stride ||
        (is.flags & 0xff) != (was.flags & 0xff) || is.elem_hash != was.elem_hash || is.elem != was.elem)
        return false;
    const auto place = [](uint64_t data, uint32_t i) { return data + sizeof(ArrayObject) + i * 8ull; };
    for (uint32_t i = 0; i < wanted; i++)
        if (at<uint64_t>(place(bigger, i)) != 0) return false;
    for (uint32_t i = 0; i < now.count; i++) put_reference(place(bigger, i), at<uint64_t>(place(now.data, i)));
    put_reference(now.at + offsetof(ListObject, data), bigger);
    return true;
}

const char* add_tile(const ScriptHold& list_hold, const App& app, uint64_t box_type, uint64_t tile_type, uint32_t expect) {
    uint64_t tile = new_object(tile_type);
    ScriptHold tile_hold{};
    if (!tile || !script_hold(tile, &tile_hold)) return "could not create the sheet";
    const uint64_t box = new_object(box_type);
    tile = script_held(tile_hold);
    script_drop(&tile_hold);
    List now;
    if (!box || !readable(box, sizeof(BoxObject)) || !readable(tile, sizeof(TileObject))) return "could not create the box";
    if (!parse(script_held(list_hold), &now) || now.count != expect || now.box_type != box_type || now.tile_type != tile_type)
        return "the list changed while the sheet was made";
    if (now.count >= now.room) return "no room for more apps in the list";
    const TileObject last = at<TileObject>(now.last_tile);
    put(tile + offsetof(TileObject, id), app.id);
    put(tile + offsetof(TileObject, label), app.label);
    put(tile + offsetof(TileObject, icon), app.icon);
    put(tile + offsetof(TileObject, flags), (last.flags & ~uint64_t{1}) | app.badge);
    put_reference(box + offsetof(BoxObject, tile), tile);
    put_reference(now.data + sizeof(ArrayObject) + now.count * 8ull, box);
    put(now.at + offsetof(ListObject, count), uint64_t{now.version + 1} << 32 | (now.count + 1));
    return nullptr;
}

uint64_t add_apps(const List& s, const App* apps, int count) {
    if (!plain_boxes(s) || !plain_type(s.tile_type, sizeof(TileObject) - 8)) {
        problem("the game's sheet does not have the expected form");
        return 0;
    }
    ScriptHold hold{};
    if (!script_hold(s.at, &hold)) {
        problem("could not hold the list");
        return 0;
    }
    int added = 0;
    const char* why = nullptr;
    const uint32_t seen = s.count < kPhoneVisible ? kPhoneVisible - s.count : 0;
    if (static_cast<uint32_t>(count) > seen) count = static_cast<int>(seen);
    const uint32_t wanted = s.count + static_cast<uint32_t>(count);
    if (wanted > s.room) {
        const bool grown = make_room(hold, s, wanted);
        if (!g_said_room && g_log) g_log(grown ? "phone: list enlarged" : "phone: could not enlarge the list, only the ones that fit are shown");
        g_said_room = true;
    }
    for (int i = 0; i < count; i++) {
        why = add_tile(hold, apps[i], s.box_type, s.tile_type, s.count + static_cast<uint32_t>(added));
        if (why) break;
        for (App& a : g_apps)
            if (a.id == apps[i].id) __atomic_add_fetch(&a.shown, 1, __ATOMIC_ACQ_REL);
        added++;
    }
    const uint64_t now = script_held(hold);
    script_drop(&hold);
    problem(why);
    g_stats.added += static_cast<uint64_t>(added);
    return added > 0 ? now : 0;
}

void remember_home(const List& s) {
    uint64_t sign = s.at;
    g_home_count = 0;
    for (uint32_t i = 0; i < s.count; i++) {
        if (is_app(s.ids[i])) continue;
        g_home_ids[g_home_count] = s.ids[i];
        g_home_labels[g_home_count] = s.labels[i];
        g_home_flags[g_home_count++] = s.flags[i];
        sign = sign * 31 + s.ids[i] + (uint64_t{s.flags[i]} << 32);
    }
    if (sign == g_home_signature) return;
    g_home_signature = sign;
    __atomic_add_fetch(&g_generation, 1, __ATOMIC_ACQ_REL);
}

constexpr uint64_t kIdentity = 0x10;  // in a type's record: the same number in every version
constexpr uint64_t kReminderList = 0x55DF1EBC096FA077ull, kReminderNode = 0xF01BB5A624D7087Aull, kReminderItem = 0xBEC03CD7F9EF99A4ull;
constexpr uint64_t kReminderText = 0x3656CF6A2E116706ull, kReminderSocial = 0x7F9823C73700F193ull;
struct ReminderObject { uint64_t type; uint32_t source, none, title, none2[3], action, none3[3]; uint64_t kind; };
static_assert(offsetof(ReminderObject, title) == 0x10 && offsetof(ReminderObject, action) == 0x20 && offsetof(ReminderObject, kind) == 0x30, "the game's own shape");
bool is_kind(uint64_t type, uint64_t identity) {
    const uint64_t record = type & kHeader;
    return record > 0xFFFF && record % 8 == 0 && !(record >> 47) && at<uint64_t>(record + kIdentity) == identity;
}
// The card "Reminders" of the home screen is the list beside the apps'. The game drops it when the phone closes, so it is copied.
void remember_reminders(uint64_t field) {
    uint64_t list_at, node_at;
    ListObject list;
    ArrayObject data;
    if (!read(field + 8, &list_at) || !read(list_at, &list) || !read(list.data, &data)) return;
    if ((data.type & kHeader) != g_game.array_type || data.stride != sizeof(uint64_t) || !is_kind(list.type, kReminderList)) return;
    if (list.count > data.length || list.count > kPhoneReminders) return;
    PhoneReminder seen[kPhoneReminders];
    for (uint32_t i = 0; i < list.count; i++) {
        BoxObject node;
        ReminderObject item;
        if (!read(list.data + sizeof data + i * 8ull, &node_at) || !read(node_at, &node) || !is_kind(node.type, kReminderNode)) return;
        if (!read(node.tile, &item) || !is_kind(item.type, kReminderItem)) return;
        seen[i] = {item.source, item.title, item.action, item.kind == kReminderText ? kPhoneReminderText : item.kind == kReminderSocial ? kPhoneReminderSocial : item.kind == 0 ? kPhoneReminderNews : 0};
    }
    memcpy(g_reminders, seen, sizeof(PhoneReminder) * list.count);
    g_reminder_count = static_cast<int>(list.count);
}

// The dots that wait go on the tiles of the open phone's list; CELLS gets what has to be announced.
int put_badges(const List& s, uint64_t cells[kPhoneApps]) {
    int n = 0;
    for (int a = 0; g_badge_wait && s.ours && a < g_app_count; a++) {
        App& app = g_apps[a];
        for (uint32_t i = s.count; app.badge_waits && i-- > 0;) {  // ours stand after the game's
            uint64_t box, tile;
            if (s.ids[i] != app.id || !read(s.data + sizeof(ArrayObject) + i * 8ull, &box) || !read(box + offsetof(BoxObject, tile), &tile)) continue;
            put(tile + offsetof(TileObject, flags), static_cast<uint8_t>((s.flags[i] & 0xFE) | app.badge));
            cells[n++] = tile + offsetof(TileObject, flags), app.badge_waits = false;
        }
    }
    return n;
}

int look(uint64_t cell, uint64_t* field, List* s, App apps[kPhoneApps], uint64_t cells[kPhoneApps], int* cell_count) {
    const Guard guard;
    if (!guard.held) return 0;
    g_stats.notices++;
    *field = find_list(cell, s);
    if (!*field) return 0;
    g_stats.lists++;
    if (!g_said_first && g_log) g_log("phone: found the list of apps");
    g_said_first = true;
    if (s->ours || s->last_id == kSettingsApp) remember_home(*s);
    store(g_active, true);
    store(g_exiting, false);
    g_list_type = at<uint64_t>(s->at) & kHeader;
    remember_reminders(*field);
    *cell_count = put_badges(*s, cells);
    if (s->last_id != kSettingsApp) g_building = true;
    if (!g_app_count || !g_building || s->ours || s->last_id != kSettingsApp) return 0;
    g_building = false;
    memcpy(apps, g_apps, sizeof g_apps);
    return g_app_count;
}

void on_field(NativeCtx* ctx, uint64_t original) {
    if (ctx->argc < 1 || !g_game.young || !readable(ctx->args[0], 8)) return;
    uint64_t field = 0, cells[kPhoneApps];
    List s;
    App apps[kPhoneApps];
    int cell_count = 0;
    const auto announce = [&](uint64_t what) {
        uint64_t args[1] = {what}, ret[4] = {};
        NativeCtx again{args, ret, 1, ctx->slot};
        vp_invoke_aligned(original, &again);
    };
    const int count = look(ctx->args[0], &field, &s, apps, cells, &cell_count);
    for (int i = 0; original && i < cell_count; i++) announce(cells[i]);
    const uint64_t list = count ? add_apps(s, apps, count) : 0;
    uint64_t held;
    if (list && original && read(field, &held) && held == list) announce(field);
}

void on_peek(NativeCtx* ctx, uint64_t) {
    if (ctx->argc < 2 || static_cast<uint32_t>(ctx->args[0]) != kCellphone) return;
    store(g_quiet, 0u);
    if (!(ctx->ret[0] & 0xff) || !ctx->args[1]) return;
    const uint32_t event = at<uint32_t>(ctx->args[1]), param = at<uint32_t>(ctx->args[1] + 8);
    if (event != kItemFocused && event != kItemSelected) return;
    __atomic_add_fetch(&g_stats.messages, 1, __ATOMIC_RELAXED);
    if (event == kItemFocused) {
        bool home = false, theirs = false;
        {
            const Guard guard;
            for (int i = 0; guard.held && i < g_home_count; i++) theirs = theirs || g_home_ids[i] == param;
            home = theirs || (guard.held && is_app(param));
        }
        store(g_last_focus, param);
        if (home) store(g_focus, param);
        store(g_home_focus, theirs ? param : 0u);
        store(g_exiting, false);
        store(g_active, true);
        return;
    }
    if (param == kTempExitScreen) {
        store(g_exit_age, 0u);
        store(g_exiting, true);
    }
    store(g_home_focus, 0u);
    store(g_select_focus, load(g_focus));
    store(g_select_item, param);
    store(g_select_home, load(g_last_focus) == load(g_focus));
    store(g_select, true);
}

bool start() {
    if (g_game.young == 0) return false;
    if (!g_started) g_started = watch_add_inner(kFieldChanged, on_field) && watch_add_inner(kPeekMessage, on_peek);
    return g_started;
}

}

void phone_install(const PhoneGame& game, void (*log)(const char*)) {
    g_game = game;
    g_log = log;
}

bool phone_app_add(uint32_t id, uint64_t icon) {
    if (id == 0 || !start()) return false;
    const Guard guard;
    if (!guard.held) return false;
    for (int i = 0; i < g_app_count; i++) {
        if (g_apps[i].id != id) continue;
        g_apps[i].icon = icon;
        return true;
    }
    if (g_app_count == kPhoneApps) return false;
    g_apps[g_app_count++] = {id, icon, 0, false, false, 0};
    return true;
}

bool phone_app_label(uint32_t id, uint32_t label) {
    const Guard guard;
    for (int i = 0; guard.held && i < g_app_count; i++)
        if (g_apps[i].id == id) return g_apps[i].label = label, true;
    return false;
}
bool phone_app_badge(uint32_t id, bool on) {
    constexpr uint32_t kWait = 3600;
    const Guard guard;
    for (int i = 0; guard.held && i < g_app_count; i++) {
        if (g_apps[i].id != id) continue;
        if (g_apps[i].badge != on) g_apps[i].badge = on, g_apps[i].badge_waits = true, g_badge_wait = kWait;
        return true;
    }
    return false;
}

int phone_reminders(PhoneReminder* out, int cap) {
    if (cap < 0 || !start()) return -1;
    const Guard guard;
    if (!guard.held) return -1;
    for (int i = 0; i < g_reminder_count && i < cap; i++) out[i] = g_reminders[i];
    return g_reminder_count;
}

bool phone_app_remove(uint32_t id) {
    const Guard guard;
    if (!guard.held) return false;
    for (int i = 0; i < g_app_count; i++) {
        if (g_apps[i].id != id) continue;
        for (int k = i + 1; k < g_app_count; k++) g_apps[k - 1] = g_apps[k];
        g_app_count--;
        return true;
    }
    return false;
}

int phone_app_shown(uint32_t id) {
    const Guard guard;
    if (!guard.held) return -1;
    for (int i = 0; i < g_app_count; i++)
        if (g_apps[i].id == id) return g_apps[i].shown;
    return -1;
}

int phone_home(uint32_t* ids, uint32_t* flags, int cap) {
    if (cap < 0 || !start()) return -1;
    const Guard guard;
    if (!guard.held) return -1;
    for (int i = 0; i < g_home_count && i < cap; i++) {
        if (ids) ids[i] = g_home_ids[i];
        if (flags) flags[i] = g_home_flags[i];
    }
    return g_home_count;
}

int phone_home_generation() { return start() ? static_cast<int>(load(g_generation)) : -1; }
uint32_t phone_focused() { return start() ? load(g_focus) : 0; }
uint32_t phone_last_focus() { return start() ? load(g_last_focus) : 0; }
uint32_t phone_home_focus() { return start() ? load(g_home_focus) : 0; }
bool phone_tile_name(uint32_t id, char* out, int cap) {
    if (!out || cap < 2 || !id || !g_game.label_text) return false;
    uint32_t label = 0;
    {
        const Guard guard;
        for (int i = 0; guard.held && i < g_home_count; i++)
            if (g_home_ids[i] == id) label = g_home_labels[i];
    }
    const char* text = label ? reinterpret_cast<const char* (*)(uint32_t, uint32_t)>(g_game.label_text)(label, 0) : nullptr;
    if (!text || !*text) return false;
    int n = 0;
    while (n < cap - 1 && text[n]) out[n] = text[n], n++;
    while (text[n] && n > 0 && (text[n] & 0xc0) == 0x80) n--;
    out[n] = 0;
    return n > 0;
}
bool phone_open() { return start() && load(g_active) && load(g_quiet) < kPhoneQuiet; }

void phone_frame() {
    if (g_badge_wait && --g_badge_wait == 0) {
        const Guard guard;
        for (App& a : g_apps) a.badge_waits = false;  // the next phone that opens shows it: its tile is made with it
    }
    if (load(g_quiet) < kPhoneQuiet && __atomic_add_fetch(&g_quiet, 1, __ATOMIC_ACQ_REL) >= kPhoneQuiet) store(g_active, false);
    if (load(g_exiting) && __atomic_add_fetch(&g_exit_age, 1, __ATOMIC_ACQ_REL) >= kPhoneExit) {
        store(g_exiting, false);
        store(g_active, false);
    }
    const bool open = load(g_active) && load(g_quiet) < kPhoneQuiet;
    if (open != g_was_open && g_log) g_log(open ? "phone: open" : "phone: closed");
    if (g_was_open && !open) store(g_home_focus, 0u);
    g_was_open = open;
    if (!__atomic_exchange_n(&g_select, false, __ATOMIC_ACQ_REL)) return;
    char json[96];
    snprintf(json, sizeof json, "{\"focused\":%u,\"item\":%u,\"home\":%s}", load(g_select_focus), load(g_select_item),
             load(g_select_home) ? "true" : "false");
    event_emit("phone_select", json);
}

PhoneStats phone_stats() { return g_stats; }

void phone_reset() {
    g_game = PhoneGame{};
    g_log = nullptr;
    g_stats = PhoneStats{};
    g_app_count = g_home_count = g_reminder_count = 0;
    g_list_type = g_badge_wait = 0;
    g_home_signature = 0;
    g_building = g_said_first = g_said_room = g_active = g_exiting = g_select = g_select_home = g_was_open = false;
    g_generation = g_focus = g_last_focus = g_home_focus = g_exit_age = g_select_focus = g_select_item = 0;
    g_quiet = kPhoneQuiet;
    g_started = false;
}

}
