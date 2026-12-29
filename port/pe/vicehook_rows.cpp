#include "../../host/core/labels.h"
#include "../../host/core/menuhooks.h"
#include "guard.h"
#include "hud_look.h"
#include "pause_rows.h"
#include "pauselayout.h"
#include "settings_page.h"
#include "vicehook.h"

namespace vp {
namespace pe {
namespace {

bool plain(const char* s, size_t most, bool empty = false) {
    if (empty && (!s || !*s)) return true;
    if (!good_text(s, most)) return false;
    for (; *s; s++)
        if (static_cast<uint8_t>(*s) < 0x20 || *s == 0x7F) return false;
    return true;
}

// The rows: four of mods, and the last one opens the common settings page.
constexpr int kRows = 5, kSettings = kRows - 1;
constexpr size_t kRowLabel = 127, kRowText = 511;
constexpr const char* kNames[kRows] = {"GL_Row_1", "GL_Row_2", "GL_Row_3", "GL_Row_4", "GL_Row_5"};
constexpr const char* kTexts[kRows] = {"GL_ROW_TEXT_1", "GL_ROW_TEXT_2", "GL_ROW_TEXT_3", "GL_ROW_TEXT_4", "GL_ROW_TEXT_5"};
struct MenuRow {
    int id, opened, page;
    PausePicked picked;
    void* who;
    char label[2 * kRowLabel + 2], text[kRowText + 1];
    uint32_t used, settings, listed, chosen; // these four are read and written by the game's threads as well
};
MenuRow g_rows[kRows];
int g_next = 1;

uint32_t get(const uint32_t& v) { return __atomic_load_n(&v, __ATOMIC_ACQUIRE); }
void put(uint32_t& v, uint32_t to) { __atomic_store_n(&v, to, __ATOMIC_RELEASE); }
MenuRow* row_of(int id) {
    for (MenuRow& r : g_rows)
        if (id && r.id == id) return &r;
    return nullptr;
}
// While the game is paused only those scripts run that asked for it, and a mod may have none. The rows are for just that time, so they have one.
void stay_awake() {
    if (thread_enter(thread_game())) while (thread_yield(0)) {}
}
bool make(int slot, const char* label, const char* text, PausePicked picked, void* who) {
    MenuRow& r = g_rows[slot];
    if (!label_set(label_hash(kTexts[slot]), label, true)) return logf("pause menu: no room for the text \"%s\"", label), false;
    r = {g_next++, 0, 0, picked, who, {}, {}, 0, 0, 0, 0};
    strncpy(r.label, label, sizeof r.label - 1), strncpy(r.text, text ? text : "", kRowText);
    put(r.used, 1);
    static bool awake;
    if (!awake) awake = host_start_script(&stay_awake, true);
    return logf("pause menu: a new row, \"%s\"", label), true;
}
bool settings_picked(int, void*) { return set_open(0); }

void frame() {
    labels_frame();
    if (set_any() != (g_rows[kSettings].id != 0)) set_any() ? void(make(kSettings, "Mod settings", nullptr, &settings_picked, nullptr)) : void(pause_row_remove(g_rows[kSettings].id));
    for (MenuRow& r : g_rows) {
        if (!__atomic_exchange_n(&r.chosen, 0, __ATOMIC_ACQ_REL) || !r.id) continue;
        const int id = r.id;
        r.opened++;
        if ((r.picked && r.picked(id, r.who)) || r.id != id || get(r.settings)) continue;
        hud_page_close(r.page), r.page = hud_page(r.label, r.text[0] ? r.text : " ");
    }
    set_frame();
}

struct Call { MsFn<void, int, void*> fn; void* ctx; };
void run(int id, void* who) {
    const Call c = *static_cast<Call*>(who);
    const Inside in(guard_at(c.fn), VP_DOES_KEY);
    if (c.fn && thread_enter(thread_game())) c.fn(id, c.ctx);
}
Call* kept(MsFn<void, int, void*> fn, void* ctx) {
    Call* const c = static_cast<Call*>(malloc(sizeof(Call)));
    return c ? *c = {fn, ctx}, c : nullptr;
}

int row_add(const char* label, const char* text, MsFn<void, int, void*> fn, void* ctx) {
    Call* const c = plain(label, kRowLabel) && plain(text, kRowText, true) ? kept(fn, ctx) : nullptr;
    const int id = c ? pause_row_add(label, text, [](int row, void* who) { return run(row, who), false; }, c) : 0;
    if (!id) free(c);
    return id;
}
int row_remove(int id) {
    const MenuRow* const r = row_of(id);
    void* const who = r ? r->who : nullptr;
    return pause_row_remove(id) ? free(who), 1 : 0;
}
struct RowInfo { int ready, listed, focused, opened, page; };
int row_info(int id, RowInfo* out) {
    const MenuRow* const r = row_of(id);
    if (!r || !out) return 0;
    // shortcut: whether a row has the focus is known only while its page is open; upgrade when the menu's focus events are read
    const int up = hud_page_up(r->page);
    return *out = {pc_menu_on(), get(r->listed) != 0, up, r->opened, up}, 1;
}
// shortcut: the layout decides what a pick does in the game, so the change counts from the next time the game reads it; upgrade when the row's own link can be sent
int row_pass(int id, int pass) {
    MenuRow* const r = row_of(id);
    return r ? put(r->settings, pass != 0), 1 : 0;
}

constexpr size_t kSetLabel = 63;
int section_add(const char* label) {
    const int tab = plain(label, kSetLabel) ? set_tab(0, label) : 0;
    if (tab && !set_section(tab, label)) return set_remove(tab), 0;
    return tab;
}
int section_of(int tab) { return tab + 1; } // made right after its tab
int section_remove(int tab) { return tab > 0 && set_remove(tab); }
int setting_add(int tab, const char* label, MsFn<void, int, void*> fn, void* ctx) {
    Call* const c = tab > 0 && plain(label, kSetLabel) ? kept(fn, ctx) : nullptr;
    SetRow row = {};
    row.kind = SetKind::Action, row.picked = &run, row.who = c;
    const int id = c ? set_row(section_of(tab), label, nullptr, row) : 0;
    if (!id) free(c);
    return id;
}
int setting_remove(int id) { return set_row_at(id) && set_remove(id); }

int text_label_set(uint32_t label, const char* text) { return label_set(label, text); }

const Row kTable[] = {
    VP_ROW_AS("pauseRowAdd", row_add), VP_ROW_AS("pauseRowRemove", row_remove), VP_ROW_AS("pauseRowInfo", row_info), VP_ROW_AS("pauseRowPass", row_pass),
    VP_ROW_AS("settingsSectionAdd", section_add), VP_ROW_AS("settingsSectionRemove", section_remove), VP_ROW_AS("settingsRowAdd", setting_add), VP_ROW_AS("settingsRowRemove", setting_remove),
    VP_ROW_AS("textLabelSet", text_label_set), VP_ROW_AS("textLabelClear", label_clear),
};
bool can(const char* name) { return strncmp(name, "pauseRow", 8) || menuhooks_known(); }
}

int pause_row_add(const char* label, const char* text, PausePicked picked, void* who) {
    if (!menuhooks_known()) return 0;
    for (int i = 0; i < kSettings; i++)
        if (!g_rows[i].id) return make(i, label, text, picked, who) ? g_rows[i].id : 0;
    return logf("pause menu: no room for \"%s\", mods have %d rows", label, kSettings), 0;
}
bool pause_row_remove(int id) {
    MenuRow* const r = row_of(id);
    if (!r) return false;
    put(r->used, 0), hud_page_close(r->page), label_clear(label_hash(kTexts[r - g_rows]));
    return r->id = 0, true;
}
bool pause_rows_wanted() {
    for (const MenuRow& r : g_rows)
        if (get(r.used)) return true;
    return false;
}
uint8_t* pause_rows_layout(const void* data, uint32_t size, uint32_t* now) {
    static constexpr char kMark[] = "PREFAB_List_Item_Settings";
    const char *at = static_cast<const char*>(data), *const end = at + size;
    if (!pause_rows_wanted() || size < sizeof kMark || memcmp(at, "RBF0", 4)) return nullptr;
    while ((at = static_cast<const char*>(memchr(at, 'P', static_cast<size_t>(end - at)))) && (static_cast<size_t>(end - at) < sizeof kMark || memcmp(at, kMark, sizeof kMark))) at++;
    if (!at) return nullptr;
    PauseRow rows[kRows];
    int n = 0;
    for (int i = 0; i < kRows; i++)
        if (get(g_rows[i].used)) rows[n++] = {kNames[i], kTexts[i], get(g_rows[i].settings) != 0};
    uint8_t* const out = static_cast<uint8_t*>(malloc(size + static_cast<uint32_t>(n) * kPauseRowRoom));
    const char* why = "no memory";
    *now = out ? pause_layout(static_cast<const uint8_t*>(data), size, rows, n, out, &why) : 0;
    static uint32_t told;
    if (__atomic_fetch_add(&told, 1, __ATOMIC_RELAXED) < 6) *now ? logf("pause menu: %d rows of mods go into its layout, %u bytes make %u", n, size, *now) : logf("pause menu: its layout is left as it is, %s", why);
    if (!*now) return free(out), nullptr;
    for (MenuRow& r : g_rows) put(r.listed, get(r.used));
    return out;
}
bool pause_rows_event(uint32_t channel, uint32_t what, uint32_t who) {
    if (channel != kPauseChannel || what != kItemSelected) return false;
    for (int i = 0; i < kRows; i++)
        if (get(g_rows[i].used) && who == label_hash(kNames[i])) return put(g_rows[i].chosen, 1), true;
    return false;
}

const Family kRowsFamily = {table_of(kTable), &can, &frame, &frame};

}
}
