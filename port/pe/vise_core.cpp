#include "vise_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <initializer_list>

#include "guard.h"
#include "host_api.h"
#include "pc_code.h"
#include "pcimage.h"
#include "vise_natives.h"
#include "hud_look.h"
#include "pause_rows.h"
#include "settings_page.h"
#include "vise_paint.h"
#include "win.h"

namespace vp {
namespace pe {
const Table* vicehook_table();
void* vicehook_row(const char* name) { return find_row(*vicehook_table(), name); }

namespace {
constexpr int kPlugins = 16, kSlots = 320;
constexpr uint32_t kNativeReturns = 2;
constexpr size_t kTabNameMost = 128;
constexpr double kWaitMost = 60000;
constexpr int kQueueMost = 256;

enum class State : uint8_t { Starting, Running, Stopped };
struct Plugin {
    vise_host_api_v1 host;
    const Image* image;
    const char* name;
    State state;
};
enum class Use : uint8_t { None, Tick, Ui, Event, Script, Hud, Key, Hook, Pause };
struct Slot {
    Use use;
    uint32_t generation;
    Plugin* owner;
    void* fn;
    void* user;
    uint32_t last_ms;
    bool started;
    char name[VISE_EVENT_MAX_NAME_BYTES + 1]; // of the event, or the start of a pause entry's label
    int row;                                  // the pause entry's row in the menu (own_row), or on the settings page
    bool own_row;
    vise_pause_command_fn command;
};
struct Queued {
    Queued* next;
    const Plugin* skip;
    size_t name_size, payload_size;
    char text[1];
};
struct Line { uint64_t sequence; vise_log_level_t level; size_t size; char* text; };

Plugin g_plugins[kPlugins];
int g_plugin_count;
Slot g_slots[kSlots];
Queued *g_queue, **g_queue_end = &g_queue;
int g_queued;
Line g_lines[VISE_LOG_HISTORY_LINES];
uint64_t g_line_count;
int g_natives_off;
bool g_menu_open, g_scripts_menu;
uint64_t g_frames;
uint32_t g_watching;
bool g_in_turn;
struct Fiber { uint32_t slot, generation; };
Fiber* g_fiber;

struct Turn_ {
    const bool before = g_in_turn;
    Turn_() { g_in_turn = true; }
    ~Turn_() { g_in_turn = before; }
};
struct NoNatives {
    NoNatives() { g_natives_off++; }
    ~NoNatives() { g_natives_off--; }
};

bool alive(const Plugin* p) { return p->state != State::Stopped; }
uint32_t mod_of(const Plugin* p) { return guard_at(reinterpret_cast<uint64_t>(p->image->base)); }

void remember(vise_log_level_t level, const char* text, size_t size) {
    if (size > VISE_LOG_HISTORY_LINE_BYTES) size = VISE_LOG_HISTORY_LINE_BYTES;
    Line& l = g_lines[g_line_count % VISE_LOG_HISTORY_LINES];
    free(l.text);
    l = {++g_line_count, level, size, static_cast<char*>(malloc(size + 1))};
    if (!l.text) l.size = 0;
    else memcpy(l.text, text, size), l.text[size] = '\0';
}
void say(vise_log_level_t level, const char* text, size_t size) {
    static const char* const kNames[] = {"trace", "debug", "info", "warning", "error"};
    remember(level, text, size);
    logf("VISE %s: %.*s", kNames[level], static_cast<int>(size > 900 ? 900 : size), text);
}
VISE_CALL void host_log_line(void* ctx, vise_log_level_t level, vise_str_view_t m) {
    if ((!m.data && m.len) || level < VISE_LOG_TRACE || level > VISE_LOG_ERROR) return;
    const Inside in(ctx ? mod_of(static_cast<Plugin*>(ctx)) : 0, VP_DOES_SCRIPT);
    say(level, m.data ? m.data : "", m.len);
}
VISE_CALL vise_status_t read_log(void* ctx, uint64_t after, vise_log_line_fn fn, void* user, uint64_t* last) {
    if (last) *last = after;
    if (!ctx || !fn) return VISE_ERR_INVALID_ARG;
    const uint64_t end = g_line_count;
    uint64_t at = end > VISE_LOG_HISTORY_LINES ? end - VISE_LOG_HISTORY_LINES : 0;
    if (at < after) at = after;
    for (; at < end; at++) {
        const Line& l = g_lines[at % VISE_LOG_HISTORY_LINES];
        if (l.sequence != at + 1) continue;
        fn(user, l.sequence, l.level, {l.text, l.size});
        if (last) *last = at + 1;
    }
    return VISE_OK;
}

vise_status_t add(void* ctx, Use use, void* fn, void* user, vise_handle_t* out, Slot** made = nullptr) {
    for (Slot& s : g_slots) {
        if (s.use != Use::None) continue;
        const uint32_t generation = s.generation + 1;
        s = {};
        s.use = use, s.generation = generation ? generation : 1, s.owner = static_cast<Plugin*>(ctx), s.fn = fn, s.user = user;
        *out = {static_cast<uint32_t>(&s - g_slots) + 1, s.generation};
        if (made) *made = &s;
        return VISE_OK;
    }
    return VISE_ERR_OUT_OF_MEMORY;
}
Slot* find(const void* ctx, Use use, vise_handle_t h) {
    if (h.id < 1 || h.id > kSlots) return nullptr;
    Slot& s = g_slots[h.id - 1];
    return s.use == use && s.generation == h.generation && s.owner == ctx ? &s : nullptr;
}
vise_status_t drop(void* ctx, Use use, vise_handle_t h) {
    if (!ctx) return VISE_ERR_INVALID_ARG;
    Slot* const s = find(ctx, use, h);
    if (!s) return VISE_ERR_NOT_FOUND;
    s->use = Use::None;
    return VISE_OK;
}
vise_status_t start(void* ctx, const void* fn, vise_handle_t* out) {
    if (out) *out = {};
    if (!ctx || !fn || !out) return VISE_ERR_INVALID_ARG;
    return alive(static_cast<Plugin*>(ctx)) ? VISE_OK : VISE_ERR_UNAVAILABLE;
}
template <class F> VISE_CALL vise_status_t register_plain(void* ctx, F fn, void* user, vise_handle_t* out, Use use) {
    const vise_status_t s = start(ctx, reinterpret_cast<const void*>(fn), out);
    return s == VISE_OK ? add(ctx, use, reinterpret_cast<void*>(fn), user, out) : s;
}
VISE_CALL vise_status_t register_tick(void* ctx, vise_tick_fn fn, void* user, vise_handle_t* out) { return register_plain(ctx, fn, user, out, Use::Tick); }
VISE_CALL vise_status_t unregister_tick(void* ctx, vise_handle_t h) { return drop(ctx, Use::Tick, h); }
VISE_CALL vise_status_t register_hud(void* ctx, vise_hud_fn fn, void* user, vise_handle_t* out) { return register_plain(ctx, fn, user, out, Use::Hud); }
VISE_CALL vise_status_t unregister_hud(void* ctx, vise_handle_t h) { return drop(ctx, Use::Hud, h); }
VISE_CALL vise_status_t register_key(void* ctx, vise_key_fn fn, void* user, vise_handle_t* out) { return register_plain(ctx, fn, user, out, Use::Key); }
VISE_CALL vise_status_t unregister_key(void* ctx, vise_handle_t h) { return drop(ctx, Use::Key, h); }
VISE_CALL vise_status_t register_ui(void* ctx, vise_str_view_t tab, vise_ui_fn fn, void* user, vise_handle_t* out) {
    const vise_status_t s = start(ctx, reinterpret_cast<const void*>(fn), out);
    if (s != VISE_OK) return s;
    if (!tab.data || !tab.len || tab.len > kTabNameMost) return VISE_ERR_INVALID_ARG;
    return add(ctx, Use::Ui, reinterpret_cast<void*>(fn), user, out);
}
VISE_CALL vise_status_t unregister_ui(void* ctx, vise_handle_t h) { return drop(ctx, Use::Ui, h); }

VISE_CALL vise_status_t query_capability(void* ctx, vise_str_view_t name, int32_t* out) {
    if (out) *out = 0;
    if (!ctx || !out || (!name.data && name.len)) return VISE_ERR_INVALID_ARG;
    static const char* const kHave[] = {"script_tick", "events", "keyboard", "fibers", "overlay", "overlay_draw", "natives", "target_image", "log_read", "hooks", "pause_menu"};
    for (const char* const have : kHave) *out |= strlen(have) == name.len && !memcmp(have, name.data, name.len);
    return VISE_OK;
}

bool good_call(const vise_native_ctx_v1* c) { return c && c->size >= sizeof *c && c->arg_count <= VISE_NATIVE_MAX_ARGS && !c->flags; }
bool natives_allowed(const void* ctx) { return static_cast<const Plugin*>(ctx)->state == State::Running && g_in_turn && !g_natives_off; }
VISE_CALL vise_status_t invoke_native(void* ctx, uint64_t id, vise_native_ctx_v1* c) {
    if (!ctx || !good_call(c) || !id) return VISE_ERR_INVALID_ARG;
    if (!natives_allowed(ctx)) return VISE_ERR_UNAVAILABLE;
    static const auto exists = vicehook_fn<int, uint64_t>("nativeExists");
    static const auto init = vicehook_fn<void, uint64_t>("nativeInit"), push = vicehook_fn<void, uint64_t>("nativePush64");
    static const auto call = vicehook_fn<uint64_t*>("nativeCall");
    memset(c->returns, 0, sizeof c->returns);
    c->return_count = 0;
    vise_status_t own;
    if (vise_own_call(id, c, &own)) return own;
    if (!exists(id)) return VISE_ERR_NOT_FOUND;
    init(id);
    for (uint32_t i = 0; i < c->arg_count; i++) push(c->args[i]);
    const uint64_t* const r = call();
    if (!r) return VISE_ERR_UNAVAILABLE;
    memcpy(c->returns, r, kNativeReturns * sizeof *r);
    c->return_count = VISE_NATIVE_MAX_RETURNS;
    return VISE_OK;
}
VISE_CALL vise_status_t invoke_interface(void* ctx, uint32_t type, uint32_t, vise_native_ctx_v1* c) {
    if (!ctx || !good_call(c) || !type) return VISE_ERR_INVALID_ARG;
    memset(c->returns, 0, sizeof c->returns);
    c->return_count = 0;
    return VISE_ERR_NOT_FOUND;
}
VISE_CALL vise_status_t resolve_native_name(void* ctx, vise_str_view_t name, uint64_t* out) {
    if (out) *out = 0;
    if (!ctx || !out || !name.data || !name.len) return VISE_ERR_INVALID_ARG;
    if ((*out = vise_own_id(name)) != 0) return VISE_OK;
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < name.len; i++) h = (h ^ static_cast<uint8_t>(name.data[i])) * 0x100000001b3ull;
    int lo = 0, hi = vp_vise_native_count;
    while (lo < hi) {
        const int mid = (lo + hi) / 2;
        if (vp_vise_natives[mid].name < h) lo = mid + 1;
        else hi = mid;
    }
    if (lo == vp_vise_native_count || vp_vise_natives[lo].name != h) return VISE_ERR_NOT_FOUND;
    *out = vp_vise_natives[lo].id;
    return VISE_OK;
}

VISE_CALL vise_status_t is_menu_open(void* ctx, int32_t* out) {
    if (out) *out = 0;
    if (!ctx || !out) return VISE_ERR_INVALID_ARG;
    *out = host_menu_open() || g_menu_open || g_scripts_menu;
    return VISE_OK;
}
VISE_CALL vise_status_t target_image(void* ctx, vise_target_image_info_v1* out) {
    if (!ctx || !out || out->size < sizeof *out) return VISE_ERR_INVALID_ARG;
    static constexpr char kBuild[] = "1.0.2.1";
    out->coff_timestamp = kPcBuild, out->base_address = pc_base(), out->image_size = pc_size(), out->build = {kBuild, sizeof kBuild - 1};
    return VISE_OK;
}

bool good_name(vise_str_view_t n, bool all) {
    if (!n.data || !n.len || n.len > VISE_EVENT_MAX_NAME_BYTES || memchr(n.data, 0, n.len)) return false;
    return all || n.len != 1 || *n.data != '*';
}
VISE_CALL vise_status_t subscribe_event(void* ctx, vise_str_view_t name, vise_event_fn fn, void* user, vise_handle_t* out) {
    const vise_status_t s = start(ctx, reinterpret_cast<const void*>(fn), out);
    if (s != VISE_OK) return s;
    if (!good_name(name, true)) return VISE_ERR_INVALID_ARG;
    Slot* slot;
    const vise_status_t added = add(ctx, Use::Event, reinterpret_cast<void*>(fn), user, out, &slot);
    if (added == VISE_OK) memcpy(slot->name, name.data, name.len), slot->name[name.len] = '\0';
    return added;
}
VISE_CALL vise_status_t unsubscribe_event(void* ctx, vise_handle_t h) { return drop(ctx, Use::Event, h); }
void deliver(vise_str_view_t name, vise_str_view_t payload, const Plugin* skip) {
    const Turn_ turn;
    bool wants[kSlots];
    uint32_t generation[kSlots];
    for (int i = 0; i < kSlots; i++) {
        const Slot& s = g_slots[i];
        generation[i] = s.generation;
        wants[i] = s.use == Use::Event && s.owner != skip && ((s.name[0] == '*' && !s.name[1]) || (strlen(s.name) == name.len && !memcmp(s.name, name.data, name.len)));
    }
    for (int i = 0; i < kSlots; i++) {
        const Slot& s = g_slots[i];
        if (!wants[i] || s.use != Use::Event || s.generation != generation[i] || !alive(s.owner)) continue;
        const Inside in(mod_of(s.owner), VP_DOES_EVENT);
        reinterpret_cast<vise_event_fn>(s.fn)(s.user, name, payload);
    }
}
VISE_CALL vise_status_t emit_event(void* ctx, vise_str_view_t name, vise_str_view_t payload, uint32_t flags) {
    constexpr uint32_t kFlags = VISE_EVENT_EMIT_DEFERRED | VISE_EVENT_EMIT_EXCLUDE_SELF;
    if (!ctx || !good_name(name, false) || (!payload.data && payload.len) || payload.len > VISE_EVENT_MAX_PAYLOAD_BYTES || (flags & ~kFlags)) return VISE_ERR_INVALID_ARG;
    if (payload.len && memchr(payload.data, 0, payload.len)) return VISE_ERR_INVALID_ARG;
    const Plugin* const skip = flags & VISE_EVENT_EMIT_EXCLUDE_SELF ? static_cast<Plugin*>(ctx) : nullptr;
    if (g_in_turn && !g_natives_off && !(flags & VISE_EVENT_EMIT_DEFERRED)) return deliver(name, payload, skip), VISE_OK;
    Queued* const q = g_queued < kQueueMost ? static_cast<Queued*>(malloc(sizeof *q + name.len + payload.len)) : nullptr;
    if (!q) return VISE_ERR_OUT_OF_MEMORY;
    q->next = nullptr, q->skip = skip, q->name_size = name.len, q->payload_size = payload.len;
    memcpy(q->text, name.data, name.len);
    if (payload.len) memcpy(q->text + name.len, payload.data, payload.len);
    *g_queue_end = q, g_queue_end = &q->next, g_queued++;
    return VISE_OK;
}
void deliver_queued() {
    for (int left = g_queued; left > 0; left--) {
        Queued* const q = g_queue;
        g_queue = q->next, g_queued--;
        if (!g_queue) g_queue_end = &g_queue;
        deliver({q->text, q->name_size}, {q->payload_size ? q->text + q->name_size : nullptr, q->payload_size}, q->skip);
        free(q);
    }
}

void run_fiber() {
    for (Slot& s : g_slots) {
        if (s.use != Use::Script || s.started) continue;
        s.started = true;
        Fiber me{static_cast<uint32_t>(&s - g_slots), s.generation};
        if (!thread_enter(thread_game())) return;
        while (s.use == Use::Script && s.generation == me.generation && s.owner->state == State::Starting) thread_yield(0);
        if (s.use != Use::Script || s.generation != me.generation) return;
        g_fiber = &me;
        {
            const Turn_ turn;
            const Inside in(mod_of(s.owner), VP_DOES_SCRIPT);
            reinterpret_cast<vise_script_fn>(s.fn)(s.user);
        }
        g_fiber = nullptr;
        if (s.use == Use::Script && s.generation == me.generation) s.use = Use::None;
        return;
    }
}
VISE_CALL vise_status_t register_script(void* ctx, vise_script_fn fn, void* user, vise_handle_t* out) {
    const vise_status_t s = register_plain(ctx, fn, user, out, Use::Script);
    if (s != VISE_OK || host_start_script(&run_fiber)) return s;
    drop(ctx, Use::Script, *out);
    *out = {};
    return VISE_ERR_OUT_OF_MEMORY;
}
VISE_CALL vise_status_t unregister_script(void* ctx, vise_handle_t h) { return drop(ctx, Use::Script, h); }
VISE_CALL vise_status_t script_wait(void* ctx, double ms) {
    if (!ctx || !(ms >= 0 && ms <= kWaitMost)) return VISE_ERR_INVALID_ARG;
    Fiber* const me = g_fiber;
    if (!me) return VISE_ERR_UNAVAILABLE;
    const bool turn = g_in_turn;
    g_fiber = nullptr, g_in_turn = false;
    thread_yield(static_cast<uint32_t>(ms + 0.999));
    while (g_slots[me->slot].generation != me->generation || g_slots[me->slot].use != Use::Script) thread_yield(kForever / 2);
    g_fiber = me, g_in_turn = turn;
    return VISE_OK;
}

// Entries of the pause menu: a row of its own there, or one in the tab "VISE Plugins" of the settings page.
int g_entry_tab;
Slot* g_entry_page; // the entry whose own page is active: the plug-in draws it and gets Accept and Back
bool entry_picked(Slot* s) {
    if (!s || !thread_enter(thread_game())) return true;
    const NoNatives off;
    const Inside in(mod_of(s->owner), VP_DOES_KEY);
    return reinterpret_cast<vise_pause_select_fn>(s->fn)(s->user, {static_cast<uint32_t>(s - g_slots) + 1, s->generation}) != 0;
}
Slot* entry_of(int row, bool own_row) {
    for (Slot& s : g_slots)
        if (s.use == Use::Pause && s.row == row && s.own_row == own_row) return &s;
    return nullptr;
}
int entry_row(const char* label, bool own_row) {
    if (own_row) return pause_row_add(label, nullptr, [](int row, void*) { return entry_picked(entry_of(row, true)); }, nullptr);
    if (!g_entry_tab && (g_entry_tab = set_tab(0, "VISE Plugins"))) set_section(g_entry_tab, "Choose a plug-in");
    SetRow row = {};
    row.kind = SetKind::Action, row.picked = [](int id, void*) {
        Slot* const s = entry_of(id, false);
        set_close();
        if (s && !entry_picked(s)) hud_page(s->name, " ");
    };
    return set_row(g_entry_tab + 1, label, nullptr, row);
}
void forget_entry(Slot* s) {
    if (g_entry_page == s) g_entry_page = nullptr;
    s->own_row ? pause_row_remove(s->row) : set_remove(s->row), s->use = Use::None;
}
VISE_CALL vise_status_t register_pause_entry(void* ctx, const vise_pause_entry_desc_v1* d, vise_handle_t* out) {
    if (out) *out = {};
    if (!ctx || !d || !out || d->size < VISE_PAUSE_ENTRY_DESC_V15_SIZE || d->flags & ~uint32_t{VISE_PAUSE_ENTRY_FLAG_TOP_LEVEL} || !d->on_select || !d->label.data || !d->label.len || d->label.len > VISE_PAUSE_ENTRY_MAX_LABEL_BYTES) return VISE_ERR_INVALID_ARG;
    for (size_t i = 0; i < d->label.len; i++)
        if (static_cast<uint8_t>(d->label.data[i]) < 0x20 || d->label.data[i] == 0x7F) return VISE_ERR_INVALID_ARG;
    if (d->size >= VISE_PAUSE_ENTRY_DESC_ICON_SIZE) {
        if (d->icon_kind > VISE_PAUSE_ICON_KEY || (d->icon_kind == VISE_PAUSE_ICON_STOCK && d->icon_index > 6)) return VISE_ERR_INVALID_ARG;
        if (d->icon_kind == VISE_PAUSE_ICON_NONE || d->icon_kind == VISE_PAUSE_ICON_KEY) return VISE_ERR_NOT_SUPPORTED;
    }
    if (!alive(static_cast<Plugin*>(ctx))) return VISE_ERR_UNAVAILABLE;
    char label[VISE_PAUSE_ENTRY_MAX_LABEL_BYTES + 1];
    memcpy(label, d->label.data, d->label.len), label[d->label.len] = '\0';
    Slot* s;
    const vise_status_t room = add(ctx, Use::Pause, reinterpret_cast<void*>(d->on_select), d->user, out, &s);
    if (room != VISE_OK) return room;
    snprintf(s->name, sizeof s->name, "%s", label), s->command = d->on_command;
    s->own_row = d->flags & VISE_PAUSE_ENTRY_FLAG_TOP_LEVEL && (s->row = entry_row(label, true));
    if (!s->row && !(s->row = entry_row(label, false))) return s->use = Use::None, *out = {}, VISE_ERR_OUT_OF_MEMORY;
    return VISE_OK;
}
VISE_CALL vise_status_t unregister_pause_entry(void* ctx, vise_handle_t h) {
    if (!ctx) return VISE_ERR_INVALID_ARG;
    Slot* const s = find(ctx, Use::Pause, h);
    return s ? (forget_entry(s), VISE_OK) : VISE_ERR_NOT_FOUND;
}
VISE_CALL vise_status_t set_pause_page_active(void* ctx, vise_handle_t h, int32_t active) {
    if (!ctx) return VISE_ERR_INVALID_ARG;
    Slot* const s = find(ctx, Use::Pause, h);
    if (!s) return VISE_ERR_NOT_FOUND;
    if (active && g_entry_page && g_entry_page != s) return VISE_ERR_ALREADY_REGISTERED;
    if (active || g_entry_page == s) g_entry_page = active ? s : nullptr;
    return VISE_OK;
}
VISE_CALL vise_status_t return_to_pause_entry(void* ctx, vise_handle_t h) {
    const vise_status_t was = set_pause_page_active(ctx, h, 0);
    if (was == VISE_OK && !find(ctx, Use::Pause, h)->own_row) set_open(g_entry_tab);
    return was;
}
// shortcut: Accept and Back are all a page is told, and what it passes on does not reach the game; upgrade when the game's own menu events can be sent
void entry_page() {
    constexpr uint64_t kAcceptEvent = 0x6318190, kBackEvent = 0x6318170; // these events in the PC game, by which plug-ins tell them apart
    static uint32_t before;
    static const Slot* shown;
    const uint32_t pad = host_pad(), fresh = shown == g_entry_page ? pad & ~before : 0; // the press that opened the page is not one for it
    before = pad, shown = g_entry_page;
    if (!g_entry_page) return;
    host_hide_pad(kPadArrows | kPadCross | kPadCircle);
    for (const uint32_t button : {kPadCross, kPadCircle}) {
        Slot* const s = g_entry_page;
        if (!s || !(fresh & button)) continue;
        const vise_pause_command_v1 c = {sizeof c, button == kPadCross ? uint32_t{VISE_PAUSE_CMD_ACCEPT} : uint32_t{VISE_PAUSE_CMD_UNKNOWN}, button == kPadCross ? kAcceptEvent : kBackEvent, nullptr, nullptr};
        const NoNatives off;
        const Inside in(mod_of(s->owner), VP_DOES_KEY);
        const bool kept = s->command && s->command(s->user, {static_cast<uint32_t>(s - g_slots) + 1, s->generation}, &c);
        if (!kept && button == kPadCircle && g_entry_page == s) g_entry_page = nullptr;
    }
}
bool any_entry() {
    for (const Slot& s : g_slots)
        if (s.use == Use::Pause) return true;
    return false;
}

void unhook(Slot* s) { pc_unhook(reinterpret_cast<uint64_t>(s->user)), s->use = Use::None; }
VISE_CALL vise_status_t register_hook(void* ctx, const vise_hook_desc_v1* d, vise_handle_t* out) {
    if (out) *out = {};
    if (!ctx || !d || !out || d->size < sizeof *d || d->flags || d->reserved || !d->detour || d->expected_len > VISE_HOOK_MAX_EXPECTED_BYTES || (d->expected_len && !d->expected)) return VISE_ERR_INVALID_ARG;
    if (!alive(static_cast<Plugin*>(ctx))) return VISE_ERR_UNAVAILABLE;
    const vise_status_t room = add(ctx, Use::Hook, d->detour, reinterpret_cast<void*>(d->target_rva), out);
    if (room != VISE_OK) return room;
    uint64_t was = 0;
    const PcHook r = pc_hook(d->target_rva, reinterpret_cast<uint64_t>(d->detour), &was, d->expected, d->expected_len);
    const bool ok = r == PcHook::Ok;
    logf("VISE: %s %s function 0x%llx of the PC game%s", static_cast<Plugin*>(ctx)->name, ok ? "hooks" : "wants to hook", static_cast<unsigned long long>(d->target_rva),
         ok ? "" : r == PcHook::Unknown ? ": not possible here" : r == PcHook::Taken ? ": another one has it already" : ": it is not the one it expects");
    if (ok) return d->original ? (*d->original = reinterpret_cast<void*>(was), VISE_OK) : VISE_OK;
    drop(ctx, Use::Hook, *out), *out = {};
    return r == PcHook::Unknown ? VISE_ERR_NOT_SUPPORTED : r == PcHook::Taken ? VISE_ERR_ALREADY_REGISTERED : VISE_ERR_NOT_FOUND;
}
VISE_CALL vise_status_t unregister_hook(void* ctx, vise_handle_t h) {
    if (!ctx) return VISE_ERR_INVALID_ARG;
    Slot* const s = find(ctx, Use::Hook, h);
    return s ? (unhook(s), VISE_OK) : VISE_ERR_NOT_FOUND;
}

const vise_host_api_v1 kHost = {sizeof(vise_host_api_v1), VISE_ABI_MAJOR, VISE_ABI_MINOR, nullptr, host_log_line, register_tick, unregister_tick, query_capability,
                                register_ui, unregister_ui, invoke_native, invoke_interface, resolve_native_name, is_menu_open, target_image, subscribe_event,
                                unsubscribe_event, emit_event, register_script, unregister_script, script_wait, register_hud, unregister_hud, register_key, unregister_key,
                                register_pause_entry, unregister_pause_entry, set_pause_page_active, return_to_pause_entry, register_hook, unregister_hook, read_log};

void on_key(uint32_t vk, uint16_t, uint8_t, int, int alt, int was_down, int is_up) {
    const NoNatives off;
    const uint32_t mods = (alt ? VISE_KEY_MOD_ALT : 0u) | (was_down && !is_up ? VISE_KEY_MOD_REPEAT : 0u);
    for (Slot& s : g_slots) {
        if (s.use != Use::Key || s.owner->state != State::Running) continue;
        const Inside in(mod_of(s.owner), VP_DOES_KEY);
        reinterpret_cast<vise_key_fn>(s.fn)(s.user, vk, !is_up, mods);
    }
}
template <class F> F luau_export(const char* name) {
    for (int i = 0; i < g_plugin_count; i++)
        if (alive(&g_plugins[i]))
            if (void* const f = image_export(*g_plugins[i].image, name)) return reinterpret_cast<F>(f);
    return nullptr;
}
void ticks() {
    const Turn_ turn;
    const uint32_t now = clock_ms();
    for (Slot& s : g_slots) {
        if (s.use != Use::Tick || s.owner->state != State::Running) continue;
        const double dt = s.last_ms ? (now - s.last_ms) / 1000.0 : 0.0;
        s.last_ms = now ? now : 1;
        const Inside in(mod_of(s.owner), VP_DOES_TICK);
        reinterpret_cast<vise_tick_fn>(s.fn)(s.user, dt);
    }
}
void hud(MsFn<vise_status_t, int> luau_ui, MsFn<int, int> has_ui) {
    const NoNatives off;
    for (Slot& s : g_slots) {
        if (s.use != Use::Hud || s.owner->state != State::Running) continue;
        const Inside in(mod_of(s.owner), VP_DOES_DRAW);
        reinterpret_cast<vise_hud_fn>(s.fn)(s.user, vise_draw_begin());
    }
    const vise_draw_api_v1* const draw = vise_draw_begin();
    g_scripts_menu = vise_widgets_frame(luau_ui && has_ui && has_ui(1), draw->viewport_width, draw->viewport_height);
    for (Slot& s : g_slots) {
        if (!g_scripts_menu || s.use != Use::Ui || s.owner->state != State::Running) continue;
        const Inside in(mod_of(s.owner), VP_DOES_DRAW);
        reinterpret_cast<vise_ui_fn>(s.fn)(s.user);
    }
    const Inside in(luau_ui ? guard_at(luau_ui) : 0, VP_DOES_DRAW);
    if (luau_ui) luau_ui(g_scripts_menu);
}

bool init(Plugin& p) {
    using Entry = MsFn<vise_status_t, const vise_host_api_v1*, vise_plugin_info_v1*>;
    const Entry entry = reinterpret_cast<Entry>(image_export(*p.image, "vise_plugin_init"));
    const Inside in(mod_of(&p), VP_DOES_START);
    if (!entry) return logf("VISE: %s is not a VISE plug-in (it has no vise_plugin_init)", p.name), false;
    p.host = kHost;
    p.host.ctx = &p;
    vise_plugin_info_v1 info{};
    info.size = sizeof info;
    const vise_status_t s = entry(&p.host, &info);
    if (s != VISE_OK) return guard_failed(mod_of(&p), "VISE plug-in, its start says: %s", vise_status_name(s)), false;
    logf("VISE: %s runs: %.*s %.*s", p.name, static_cast<int>(info.name.data ? info.name.len : 0), info.name.data ? info.name.data : "",
         static_cast<int>(info.version.data ? info.version.len : 0), info.version.data ? info.version.data : "");
    return true;
}
void run() {
    if (!thread_enter(thread_game())) return logf("VISE does not start: gs: cannot be set");
    if (const auto keys = vicehook_fn<void, void*>("keyboardHandlerRegister")) keys(reinterpret_cast<void*>(&Ms<&on_key>::call));
    for (int i = 0; i < g_plugin_count; i++) {
        Plugin& p = g_plugins[i];
        p.state = init(p) ? State::Running : State::Stopped;
        if (p.state == State::Stopped)
            for (Slot& s : g_slots)
                if (s.owner == &p) s.use == Use::Hook ? unhook(&s) : s.use == Use::Pause ? forget_entry(&s) : void(s.use = Use::None);
    }
    const auto luau_ui = luau_export<MsFn<vise_status_t, int>>("vise_luau_dispatch_ui");
    const auto has_ui = luau_export<MsFn<int, int>>("vise_luau_has_ui_handlers");
    if (const auto bridge = luau_export<MsFn<vise_status_t, const void*>>("vise_luau_set_gameui_bridge")) logf("VISE: the scripts' game UI: %s", vise_status_name(bridge(vise_gameui_table())));
    if (const auto bridge = luau_export<MsFn<vise_status_t, const void*>>("vise_luau_set_ui_bridge")) bridge(vise_luau_bridge());
    if (const auto bridge = luau_export<MsFn<vise_status_t, const void*>>("vise_luau_set_anim_pose_bridge")) bridge(vise_pose_table());
    if (const auto watch = luau_export<MsFn<vise_status_t, vise_str_view_t>>("vise_luau_watch_directory")) {
        static constexpr char kScripts[] = "C:\\" APP_NAME "\\scripts";
        const vise_status_t s = watch({kScripts, sizeof kScripts - 1});
        g_watching = s == VISE_OK;
        logf("VISE: scripts in scripts/: %s", vise_status_name(s));
    }
    for (bool in_menu = false;; thread_yield(0), g_frames++) {
        if (!in_menu && any_entry()) in_menu = true, host_allow_pause(), host_runs_paused(); // their pages show while the game is paused
        if (!host_in_pause()) deliver_queued(), ticks(), vise_cars_frame(), vise_air_frame();
        entry_page();
        hud(luau_ui, has_ui);
    }
}

enum { kActive = 2 };
struct CoreStatus { uint32_t size; int32_t state; uint32_t loaded, failed; uint64_t image, ticks; uint32_t luau_watch, reserved; };
constexpr uint32_t kFirstStatus = 24;
int core_status(CoreStatus* out) {
    if (!out || out->size < kFirstStatus) return 0;
    CoreStatus now{out->size < sizeof now ? out->size : static_cast<uint32_t>(sizeof now), kActive, 0, 0, pc_base(), g_frames, g_watching, 0};
    for (int i = 0; i < g_plugin_count; i++) (alive(&g_plugins[i]) ? now.loaded : now.failed)++;
    memcpy(out, &now, now.size);
    return 1;
}
void core_menu(int32_t open) { g_menu_open = open != 0; }
int core_already(const void*) { return 1; }
void core_nothing() {}
int core_no_reload(const char*) { return 0; }
uint32_t core_no_reloadable() { return 0; }
int core_pad_fallback() { return 0; }
int core_no_startup() { return 0; }
int core_no_table(void*, uint32_t) { return 0; }
int core_gameui(void* out, uint32_t room) { return vise_give_table(out, room, vise_gameui_table(), *reinterpret_cast<const uint32_t*>(vise_gameui_table())); }
int core_ui_bridge(void* out, uint32_t room) { return vise_give_table(out, room, vise_luau_bridge(), sizeof(vise_luau_ui_bridge_v1)); }
const Row kCoreRows[] = {
    VP_ROW_AS("vise_core_bootstrap", core_already), VP_ROW_AS("vise_core_bootstrap_utf8", core_already), VP_ROW_AS("vise_core_shutdown", core_nothing),
    VP_ROW_AS("vise_core_get_status", core_status), VP_ROW_AS("vise_core_set_menu_open", core_menu), VP_ROW_AS("vise_core_reload_plugin", core_no_reload),
    VP_ROW_AS("vise_core_game_input_fallback_mode", core_pad_fallback), VP_ROW_AS("vise_core_note_game_input_fallback_suppressed", core_nothing),
    VP_ROW_AS("vise_core_set_input_capture", core_nothing), VP_ROW_AS("vise_core_set_game_image", core_nothing), VP_ROW_AS("vise_core_notify_phase2_v1", core_no_startup),
    VP_ROW_AS("vise_core_get_native_tracer_bridge", core_no_table),
    VP_ROW_AS("vise_core_get_reloadable_plugin_count", core_no_reloadable), VP_ROW_AS("vise_core_get_gameui_api", core_gameui),
    VP_ROW_AS("vise_core_get_ui_bridge", core_ui_bridge), VP_ROW_AS("vise_core_get_weapon_tuning_api_v1", vise_weapon_table),
    VP_ROW_AS("vise_core_get_vehicle_durability_api_v1", vise_cars_table), VP_ROW_AS("vise_core_get_timecycle_api_v1", vise_air_table),
    VP_ROW_AS("vise_core_get_story_script_api_v1", core_no_table), VP_ROW_AS("vise_core_get_modshop_api_v1", core_no_table),
};
const Table kCoreTable = table_of(kCoreRows);
}

const Table* vise_core_table() { return &kCoreTable; }

void vise_add(const Image* image, const char* name) {
    if (g_plugin_count < kPlugins) g_plugins[g_plugin_count++] = {{}, image, name, State::Starting};
    else logf("VISE: no room for more plug-ins: %s", name);
}
void vise_start() {
    if (!host_start_script(&run)) logf("VISE does not start: no room for more scripts");
}

}
}
