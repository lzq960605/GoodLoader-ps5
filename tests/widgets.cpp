// The windows and widgets of the scripts, worked with a made-up pad. From the project folder, with O a folder for the results (O/widgets_*.bmp are pictures to look at):
// S=$(xcrun --show-sdk-path); /opt/homebrew/opt/llvm@18/bin/clang++ -arch x86_64 -isysroot $S --sysroot=$S -std=c++17 -O1 -g -fshort-wchar -fdeclspec -Wall -Wno-ignored-attributes -Iport/win32 -Iport/pe -Iport/rt -Itests -Iref/vise/sdk/include -o $O/widgets tests/widgets.cpp port/web/font.cpp port/web/raster.cpp port/web/base.cpp && $O/widgets $O
#include "console.h"

#include "../port/pe/vise_widgets.cpp"
#include "paint.h"

using namespace vp;
using namespace vp::pe;
constexpr int kW = kPaintW, kH = kPaintH;

namespace vp {
namespace pe {
VP_MS void notify(const char* s) { said().push_back(s); }
void* vicehook_row(const char*) { return reinterpret_cast<void*>(&notify); }
void logf(const char* format, ...) {
    char line[300];
    va_list a;
    va_start(a, format), vsnprintf(line, sizeof line, format, a), va_end(a);
    said().push_back(line);
}
void paint_box(const Area& a, float, const Rgbaf& c) { paint_area(a.x0, a.y0, a.x1, a.y1, &c.r); }
float paint_width(const char* s, size_t n, float px) { return paint_wide(s, n, px); }
void paint_text(float x, float y, const char* s, size_t n, float px, const Rgbaf& c) { paint_letters(x, y, s, n, px, &c.r); }
void paint_clip(const Area* a) { a ? g_cut.push_back({a->x0, a->y0, a->x1, a->y1}) : g_cut.pop_back(); }
}
}

static int g_presses, g_god, g_count = 3, g_preset, g_far, g_lines = 4;
static float g_speed_v = 1.f;

// What a script does in vise.ui.on_menu (menu) and vise.ui.on_hud.
static void script(bool menu) {
    if (menu) {
        widget_window(nullptr, "Super Powers", -1, -1, -1, -1, 0);
        widget_text(nullptr, "Preset: Hero | Status: ready"), widget_separator(nullptr);
        g_presses += widget_button(nullptr, "Jump"), widget_same_line(nullptr), g_presses += 10 * widget_button(nullptr, "Dash"), widget_same_line(nullptr), widget_text(nullptr, "beside");
        widget_checkbox(nullptr, "God mode##one", &g_god);
        widget_slider_float(nullptr, "Speed", &g_speed_v, 0.5f, 5.f), widget_slider_int(nullptr, "Count", &g_count, 0, 10);
        g_preset += widget_button(nullptr, g_preset ? "Preset: Villain" : "Preset: Hero");
        widget_window_end(nullptr);
        widget_window(nullptr, "World Director", -1, -1, -1, -1, 0);
        for (int i = 0; i < g_lines; i++) widget_text(nullptr, "Clock: 12:30  |  Weather: clear");
        widget_colour(nullptr, 2, 0.6f, 0.1f, 0.1f, 1), widget_button(nullptr, "Storm"), widget_colour_pop(nullptr, 1), widget_same_line(nullptr), widget_button(nullptr, "Storm");
        widget_window_end(nullptr);
        widget_window(nullptr, "Fixed", 840, 56, 390, 200, 0);
        for (int i = 0; i < 9; i++) { char name[24]; snprintf(name, sizeof name, "Warp to place %d", i); if (widget_button(nullptr, name)) g_far = i; }
        widget_text(nullptr, "a line that is much too long for this window, so it has to be cut at its right side"), widget_window_end(nullptr);
    }
    widget_window(nullptr, "hud", 40, 700, 0, 0, VISE_LUAU_UI_WINDOW_NO_TITLE | VISE_LUAU_UI_WINDOW_AUTO_RESIZE), widget_text(nullptr, "88 km/h\nsecond line"), widget_window_end(nullptr);
}
static bool turn(uint32_t pad = 0, uint32_t key = 0) {
    paint_new(0x4a6a8a);
    g_test_pad = pad, g_test_key = key, g_test_hidden = 0, g_test_ms += 16;
    const bool open = vise_widgets_frame(true, kW, kH);
    script(open);
    CHECK(g_cut.empty());
    return open;
}
static void tap(uint32_t pad) { turn(pad), turn(); }
static const char* focus() { static std::string name; name.clear(); for (int i = 0; i < g_items[g_now].count; i++) if (g_items[g_now].item[i].id == g_focus) name = std::to_string(i); return name.c_str(); }
static bool on(const char* index) { return !strcmp(focus(), index); }
int main(int argc, char** argv) {
    g_test_ms = 1000;
    // closed: only what the HUD shows, the pad belongs to the game, and the player is told how to open it
    CHECK(!turn() && !turn(kPadCross) && !turn() && wrote("88 km/h\nsecond line") && !wrote("Jump") && !g_test_hidden && !g_presses && was_said("Touch+L3"));
    // Insert opens; the first frame only measures; the first widget has the pad
    CHECK(turn(0, 0x2D) && !wrote("Jump") && turn(0, 0x2D) && wrote("Jump") && wrote("God mode") && g_test_hidden == ~0u && on("0"));
    turn();
    // items: 0 Jump 1 Dash 2 God mode 3 Speed 4 Count 5 Preset | 6 7 Storm | 8.. Warp
    tap(kPadCross), CHECK(g_presses == 1);
    tap(kPadRight), CHECK(on("1")), tap(kPadCross), CHECK(g_presses == 11);
    tap(kPadLeft), CHECK(on("0")), tap(kPadDown), CHECK(on("2"));
    tap(kPadCross), CHECK(g_god == 1), tap(kPadCross), CHECK(g_god == 0), tap(kPadCross);
    tap(kPadDown), CHECK(on("3")), tap(kPadRight), CHECK(fabsf(g_speed_v - 1.045f) < 0.0001f && on("3"));
    tap(kPadRight | kPadR1), CHECK(fabsf(g_speed_v - 1.495f) < 0.0001f);
    for (int i = 0; i < 30; i++) tap(kPadLeft | kPadR1);
    CHECK(g_speed_v == 0.5f);
    turn(kPadRight);
    for (int i = 0; i < 80; i++) turn(kPadRight);  // held: again and again
    CHECK(g_speed_v > 1.f && g_speed_v < 1.6f), turn();
    tap(kPadDown), CHECK(on("4")), tap(kPadRight), CHECK(g_count == 4);
    for (int i = 0; i < 12; i++) tap(kPadRight);
    CHECK(g_count == 10);
    // its label changes when it is pressed: the pad stays on it
    tap(kPadDown), CHECK(on("5")), tap(kPadCross), turn(), CHECK(g_preset == 1 && wrote("Preset: Villain") && on("5")), tap(kPadCross), CHECK(g_preset == 2);
    if (argc > 1) picture(std::string(argv[1]) + "/widgets_open.bmp");
    // two of the same name are two; on to the window beside, which scrolls after the pad
    tap(kPadDown), CHECK(on("6")), tap(kPadRight), CHECK(on("7"));
    tap(kPadRight), CHECK(atoi(focus()) >= 8);
    for (int i = 0; i < 100; i++) turn(kPadUp);
    turn(), CHECK(on("8") && wrote("Warp to place 0"));
    for (int i = 0; i < 100; i++) turn(kPadDown); // held: to the end of the window and no further
    turn(), CHECK(on("16")), tap(kPadCross), CHECK(g_far == 8 && wrote("Warp to place 8"));
    if (argc > 1) picture(std::string(argv[1]) + "/widgets_scrolled.bmp");
    for (int i = 0; i < 100; i++) turn(kPadUp);
    CHECK(on("8") && wrote("Warp to place 0")), turn();
    // a window is as high as its content, wherever the pad has been
    for (const Window& w : g_windows) CHECK(w.fixed || w.seen != g_frame || w.h < 400);
    // more lines than the screen has: the window stays on it
    g_lines = 60, turn(), turn();
    for (int i = 0; i < g_items[g_now].count; i++) CHECK(g_items[g_now].item[i].in->y >= 0 && g_items[g_now].item[i].in->y + g_items[g_now].item[i].in->h <= kH);
    g_lines = 4, turn();
    // Circle closes, and the script's values stay
    CHECK(!turn(kPadCircle) && !turn() && !wrote("Jump") && g_count == 10);
    CHECK(turn(0, 0x2D) && turn() && on("0") && !turn(0, 0x2D) && !turn());
    // limits: too deep, too many, nothing open, odd values
    turn(0, 0x2D), turn();
    vise_widgets_frame(true, kW, kH);
    for (int i = 0; i < 6; i++) widget_window(nullptr, "deep", -1, -1, -1, -1, 0);
    for (int i = 0; i < 8; i++) widget_window_end(nullptr);
    widget_button(nullptr, "outside"), widget_text(nullptr, nullptr), widget_same_line(nullptr), widget_colour_pop(nullptr, 5);
    for (int i = 0; i < 100; i++) widget_colour(nullptr, 99, 0, 0, 0, 0);
    widget_colour_pop(nullptr, 100), CHECK(g_colour[kText].r == kTheme[kText].r);
    for (int i = 0; i < 50; i++) { char name[24]; snprintf(name, sizeof name, "w%d", i); widget_window(nullptr, name, -1, -1, -1, -1, 0); for (int k = 0; k < 9; k++) widget_button(nullptr, "same"); widget_window_end(nullptr); }
    float f = NAN; int n = 5;
    widget_window(nullptr, nullptr, -1, -1, -1, -1, 0), CHECK(!widget_slider_float(nullptr, "x", &f, 0, 1) && !widget_slider_int(nullptr, nullptr, &n, 7, 7) && !widget_checkbox(nullptr, "x", nullptr)), widget_window_end(nullptr);
    CHECK(g_items[g_now].count == kItems && n == 5);
    printf(failures() ? "%d wrong\n" : "widgets: all good\n", failures());
    return failures() != 0;
}
