// The common settings page over a paused game: the real tick, overlay and page, and what comes out for the screen in each frame. Built and run by tests/pause.sh.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "guard.h"
#include "host_api.h"
#include "overlay.h"
#include "pad.h"
#include "pause_rows.h"
#include "pauselayout.h"
#include "settings_page.h"
#include "tick.h"
#include "ui.h"
#include "vicehook.h"

using namespace vp;
using namespace vp::pe;

static int g_wrong;
#define CHECK(...) ((__VA_ARGS__) ? void() : void((g_wrong++, printf("%s:%d: %s\n", __FILE__, __LINE__, #__VA_ARGS__))))

static bool g_paused;
static uint32_t g_ms = 1000, g_pad;
static const uint8_t g_connected = 1;
static uint64_t g_cell[4] = {1};
extern "C" uint64_t* nativeCall() { return g_cell; } // the pause menu is open
namespace vp {
bool label_set(uint32_t, const char*, bool) { return true; }
bool menuhooks_known() { return true; }
namespace pe {
bool pc_menu_on() { return true; }
Thread* thread_game() { return reinterpret_cast<Thread*>(g_cell); }
bool thread_enter(Thread*) { return true; }
bool thread_yield(uint32_t ms) { const bool go = host_wait(ms); return vicehook_frame(), go; } // as in thread.cpp
}
}

// what the screen gets: dimmed grounds, texts, and the texts themselves
static int g_grounds, g_texts, g_all;
static char g_words[2000];
static void list(const ui::Elem* const* e, size_t n, ui::ScreenSize, void*) {
    g_grounds = g_texts = 0, g_all = static_cast<int>(n), g_words[0] = 0;
    for (size_t i = 0; i < n; i++) {
        g_grounds += e[i]->kind == ui::Kind::Rect && e[i]->w > 0.99f;
        if (e[i]->kind != ui::Kind::Text) continue;
        g_texts++;
        if (strlen(g_words) + 70 < sizeof g_words) strncat(g_words, e[i]->text, 60), strcat(g_words, "|");
    }
}
static void one() { // one of the console's: the scripts' turn, then the painting
    static int ctx[8];
    g_grounds = g_texts = g_all = 0, g_words[0] = 0;
    g_ms += 16, tick_enter(ctx), vp_guard.beat++, tick_stalled_frame();
    if (!tick_paint_now([] { ui::ui_repaint(); })) CHECK(false);
}
static void tap(uint32_t button) { g_pad = button, one(), g_pad = 0, one(); }

int main(int argc, char**) {
    tick_set_clock([] { return g_ms; }), tick_set_gate([] { return !g_paused; }, nullptr), tick_set_stack_source([](size_t n) { return malloc(n); });
    pad_set_state({&g_pad, &g_connected});
    ui::Backend b = {};
    b.list = list, ui::ui_start(&b), ui::screen_set_repaint(true), ui::ui_set_late(true), tick_set_after([] { ui::ui_after_scripts(); });
    // a script of a mod, which stands still in the pause, and as many that go on as argc says: none, or more than one
    const auto other = [] { while (thread_yield(0)) {} };
    host_start_script(other);
    for (int i = 1; i < argc; i++) host_start_script(other, true);
    SetRow r = {};
    r.kind = SetKind::Number, r.value = 5, r.max = 9, r.step = 1;
    const int section = set_section(set_tab(0, "A mod"), "Numbers"), first = set_row(section, "First", "What it is for", r), second = set_row(section, "Second", "", r);
    for (int i = 0; i < 5; i++) one();
    CHECK(!g_grounds && !strstr(g_words, "First"));

    host_allow_pause(); // as pc_menu.cpp does while there are rows
    g_paused = true;
    for (int i = 0; i < 10; i++) one(); // the menu opens
    CHECK(!g_grounds), g_pad = kPadCross;
    CHECK(pause_rows_event(0x01C46AD2, 0xB841988C, label_hash("GL_Row_5"))), one(), one(), g_pad = 0, one(); // X on "Mod settings"
    const int whole = g_all, texts = g_texts;
    CHECK(g_grounds == 1 && strstr(g_words, "Mod settings") && strstr(g_words, "First") && strstr(g_words, "What it is for") && strstr(g_words, "Circle: back"));
    for (int i = 0; i < 100; i++) one(), CHECK(g_all == whole && g_texts == texts && g_grounds == 1); // one page in every frame, and all of it
    CHECK(set_row_at(first)->value == 5), tap(kPadRight), CHECK(set_row_at(first)->value == 6 && strstr(g_words, "<  6  >")), tap(kPadDown), CHECK(set_focus() == second), tap(kPadLeft), CHECK(set_row_at(second)->value == 4 && g_grounds == 1);
    tap(kPadCircle), CHECK(set_shown() < 0 && !g_grounds && !strstr(g_words, "First"));
    g_paused = false;
    for (int i = 0; i < 5; i++) one();
    CHECK(!g_grounds && !strstr(g_words, "Second"));
    static int ran;
    static bool suspended;
    host_start_script([] { do ran++; while (thread_yield(0)); }), tick_set_rest([] { return suspended; });
    for (int i = 0; i < 5; i++) one();
    const int before = ran;
    suspended = true;
    for (int i = 0; i < 50; i++) one();
    CHECK(before >= 4 && ran == before), suspended = false;
    for (int i = 0; i < 5; i++) one();
    CHECK(ran == before + 5);
    printf(g_wrong ? "%d wrong\n" : "pause: all good, %d things on the page\n", g_wrong ? g_wrong : whole);
    return g_wrong != 0;
}
