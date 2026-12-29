// The windows and widgets of the scripts: vise.ui.window, text, button, checkbox, slider ... On PC Dear ImGui draws them and a mouse works them. Here the pad does: the arrows go from one
// widget to the next, Cross presses, left and right move a slider (L1 slower, R1 faster), Circle closes. Measures and colours are those of VISE's overlay; Insert opens it, as there.
// shortcut: windows cannot be moved, resized or folded, and a widget outside of a window is not drawn; upgrade when a script needs it.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../../host/ui/pad.h"
#include "host_api.h"
#include "vise_paint.h"
#include "win.h"

namespace vp {
namespace pe {
namespace {

constexpr float kTv = 1.25f; // read from a sofa, not from a desk
constexpr float kFont = 16, kPadX = 12, kPadY = 10, kFrameX = 8, kFrameY = 4, kGapX = 8, kGapY = 6, kInner = 4, kFrame = kFont + 2 * kFrameY, kEdge = 48, kBetween = 16;
constexpr int kWindows = 32, kItems = 256, kDeep = 4, kPushed = 64;

enum { kWindowBg, kText, kButton, kHover, kBorder, kTitle, kThemed }; // vise_luau_ui_color_target_t
constexpr Rgbaf kTheme[kThemed] = {{0.08f, 0.09f, 0.12f, 0.94f}, {0.93f, 0.95f, 0.98f, 1}, {0.18f, 0.28f, 0.44f, 0.9f}, {0.25f, 0.42f, 0.68f, 1}, {0.22f, 0.27f, 0.36f, 0.72f}, {0.11f, 0.15f, 0.22f, 1}};
constexpr Rgbaf kField = {0.14f, 0.17f, 0.23f, 1}, kFieldOn = {0.2f, 0.25f, 0.34f, 1}, kLine = {0.22f, 0.27f, 0.36f, 0.65f}, kMark = {0.38f, 0.68f, 1, 1}, kGrab = {0.32f, 0.56f, 0.9f, 1}, kPlate = {0.04f, 0.05f, 0.07f, 0.85f};

struct Window {
    uint32_t id, seen;     // seen: the frame it was last filled in
    float x, y, w, h;      // on the screen
    float need_w, need_h;  // what its content took, borders and all
    float scroll, scrolled; // where the pad wants it, and where this frame has it
    bool fixed, flows, hidden;
    Area view;             // where its content may be seen
    float left, at_x, at_y, line, before_x, before_y, before_line, right, low;
};
struct Item { uint32_t id; const Window* in; Area at; bool slides; };
struct Items { Item item[kItems]; int count; };
struct Pushed { uint32_t target; Rgbaf before; };

Window g_windows[kWindows];
Window* g_stack[kDeep];
int g_deep;
Items g_items[2]; // this frame's and the last one's
int g_now;
Rgbaf g_colour[kThemed];
Pushed g_pushed[kPushed];
int g_pushes;

uint32_t g_frame = 1, g_open_since, g_focus;
int g_focus_at, g_begun;
bool g_open, g_press;
int g_change;  // the slider that has the focus: -1 down, 1 up
float g_speed, g_scale = kTv, g_w = 1920, g_h = 1080, g_flow_x, g_flow_y, g_flow_wide, g_pan;

uint32_t hash(const char* s, uint32_t h) {
    for (; *s; s++) h = (h ^ static_cast<uint8_t>(*s)) * 16777619u;
    return h ? h : 1;
}
const char* text_of(const char* s) { return s ? s : ""; }
size_t shown(const char* label) { // what follows ## tells widgets apart and is not shown
    const char* const end = strstr(label, "##");
    return end ? static_cast<size_t>(end - label) : strlen(label);
}
const char* named(const char* label) { // what follows ### names the widget, whatever stands before it
    const char* const fixed = strstr(label, "###");
    return fixed ? fixed : label;
}
float wide(const char* s, size_t n) { return paint_width(s, n, kFont * g_scale); }

// The nearest widget that way; those of the same window come first, and a held button never leaves it.
int next(const Items& all, int from, int dx, int dy, bool leaves) {
    constexpr float kOther = 10000;
    const Item& here = all.item[from];
    const auto gap = [](float a0, float a1, float b0, float b1) { return fmaxf(0, fmaxf(b0 - a1, a0 - b1)); };
    int best = from;
    float least = 0;
    for (int i = 0; i < all.count; i++) {
        const Area &a = here.at, &b = all.item[i].at;
        const float along = dx > 0 ? b.x0 - a.x1 : dx < 0 ? a.x0 - b.x1 : dy > 0 ? b.y0 - a.y1 : a.y0 - b.y1; // it begins where this one ends
        if (i == from || along < -1 || (!leaves && all.item[i].in != here.in)) continue;
        const float far = along + 3 * (dx ? gap(a.y0, a.y1, b.y0, b.y1) : gap(a.x0, a.x1, b.x0, b.x1)) + (all.item[i].in == here.in ? 0 : kOther);
        if (best == from || far < least) best = i, least = far;
    }
    return best;
}

uint32_t arrows(uint32_t pad, uint32_t fresh) { // held: again and again
    constexpr uint32_t kFirstMs = 350, kThenMs = 70;
    static uint32_t held, when;
    const uint32_t now = pad & kPadArrows, ms = host_ms();
    if (now != held) return held = now, when = ms + kFirstMs, fresh & kPadArrows;
    if (!now || static_cast<int32_t>(ms - when) < 0) return 0;
    return when = ms + kThenMs, now;
}
void steer(uint32_t pad, uint32_t fresh) {
    const Items& last = g_items[g_now ^ 1];
    g_press = (fresh & kPadCross) != 0, g_change = 0, g_speed = pad & kPadL1 ? 0.1f : pad & kPadR1 ? 10.f : 1.f;
    if (!last.count) return;
    int at = 0;
    while (at < last.count && last.item[at].id != g_focus) at++;
    if (at == last.count) at = g_focus_at < last.count ? g_focus_at : last.count - 1; // its label has changed: the one in its place
    const uint32_t go = arrows(pad, fresh);
    const int dx = go & kPadRight ? 1 : go & kPadLeft ? -1 : 0, dy = go & kPadDown ? 1 : go & kPadUp ? -1 : 0;
    const bool leaves = (fresh & go) != 0;
    if (dy) at = next(last, at, 0, dy, leaves);
    else if (dx && last.item[at].slides) g_change = dx;
    else if (dx) at = next(last, at, dx, 0, leaves);
    g_focus = last.item[at].id, g_focus_at = at;
    const Window& w = *last.item[at].in;
    const float edge = kEdge * g_scale;
    if (w.flows && w.x + w.w > g_w - edge) g_pan += w.x + w.w - (g_w - edge);
    if (w.flows && w.x < edge) g_pan -= edge - w.x;
}
void help() {
    static constexpr char kHelp[] = "Arrows: go    X: choose    Left / Right: change a value    Circle: close";
    const float px = kFont * g_scale, w = wide(kHelp, sizeof kHelp - 1), x = (g_w - w) / 2, y = g_h - 2.2f * px;
    paint_box({x - px, y - px * 0.35f, x + w + px, y + px * 1.35f}, 6 * g_scale, kPlate);
    paint_text(x, y, kHelp, sizeof kHelp - 1, px, kTheme[kText]);
}

Window* window_of(uint32_t id) {
    Window* oldest = nullptr;
    for (Window& w : g_windows) {
        if (w.id == id) return &w;
        if (w.seen != g_frame && (!oldest || w.seen < oldest->seen)) oldest = &w;
    }
    if (oldest) *oldest = {}, oldest->id = id;
    return oldest;
}
Window* here() { return g_deep > 0 && g_deep <= kDeep ? g_stack[g_deep - 1] : nullptr; }

// A widget that sticks out of its window is cut there; what the script itself draws meanwhile is not.
template <class F> void inside(const Window& w, const Area& a, F paint) {
    const Area& v = w.view;
    if (w.hidden || a.x1 <= v.x0 || a.x0 >= v.x1 || a.y1 <= v.y0 || a.y0 >= v.y1) return;
    const bool cut = a.x0 < v.x0 || a.x1 > v.x1 || a.y0 < v.y0 || a.y1 > v.y1;
    if (cut) paint_clip(&v);
    paint();
    if (cut) paint_clip(nullptr);
}
Area room(Window& w, float wide, float high) {
    const Area a = {w.at_x, w.at_y, w.at_x + wide, w.at_y + high};
    w.line = fmaxf(w.line, high);
    w.before_x = a.x1, w.before_y = w.at_y, w.before_line = w.line;
    w.right = fmaxf(w.right, a.x1), w.low = fmaxf(w.low, w.at_y + w.line);
    w.at_x = w.left, w.at_y += w.line + kGapY * g_scale, w.line = 0;
    return a;
}
bool focused(Window& w, const char* label, const Area& a, bool slides) {
    Items& all = g_items[g_now];
    if (all.count == kItems) return false;
    uint32_t id = hash(named(label), w.id);
    for (int i = 0; i < all.count; i++)
        if (all.item[i].id == id) id++, i = -1; // a second one of that name
    all.item[all.count++] = {id, &w, a, slides};
    if (!g_open) return false;
    if (!g_focus) g_focus = id, g_focus_at = all.count - 1;
    if (g_focus != id) return false;
    const float around = 3 * kFrame * g_scale;
    if (a.y1 + around > w.view.y1) w.scroll += a.y1 + around - w.view.y1;
    if (a.y0 - around < w.view.y0) w.scroll -= w.view.y0 - a.y0 + around;
    return true;
}
void frame(const Area& a, bool on, const Rgbaf& usual, const Rgbaf& chosen) {
    const float s = g_scale;
    if (on) paint_box({a.x0 - 2 * s, a.y0 - 2 * s, a.x1 + 2 * s, a.y1 + 2 * s}, 5 * s, kMark);
    if (on && chosen.a < 1) paint_box(a, 4 * s, {kPlate.r, kPlate.g, kPlate.b, 1});
    paint_box(a, 4 * s, on ? chosen : usual);
}

// `at` is where the value stands between the two ends; answers where it goes.
double slider(Window& w, const char* label, double at, const char* value, float grab, double step, bool* on) {
    const float s = g_scale, high = kFrame * s, field = w.fixed ? (w.view.x1 - w.view.x0) * 0.65f : 16 * kFont * s;
    const size_t n = shown(label);
    const Area a = room(w, field + (n ? kInner * s + wide(label, n) : 0), high), bar = {a.x0, a.y0, a.x0 + field, a.y1};
    *on = focused(w, label, bar, true);
    if (*on && g_change) at += step * g_change;
    at = at < 0 ? 0 : at > 1 ? 1 : at;
    inside(w, a, [&] {
        const float in = 2 * s, size = fmaxf(12 * s, (field - 2 * in) * grab), x = bar.x0 + in + (field - 2 * in - size) * static_cast<float>(at), px = kFont * s;
        const size_t letters = strlen(value);
        frame(bar, *on, kField, kFieldOn);
        paint_box({x, bar.y0 + in, x + size, bar.y1 - in}, 3 * s, *on ? kMark : kGrab);
        paint_text(bar.x0 + (field - wide(value, letters)) / 2, bar.y0 + kFrameY * s, value, letters, px, g_colour[kText]);
        paint_text(bar.x1 + kInner * s, bar.y0 + kFrameY * s, label, n, px, g_colour[kText]);
    });
    return at;
}

}

bool vise_widgets_frame(bool scripts, float screen_w, float screen_h) {
    constexpr uint32_t kInsert = 0x2D;
    static uint32_t before;
    static bool key, told;
    if (scripts && !told) told = true, logf("the scripts' windows open with Insert (Touch+L3)"), vicehook_fn<void, const char*>("showNotification")("Script windows: Touch+L3");
    const uint32_t pad = host_pad(), fresh = pad & ~before;
    const bool was = key, empty = g_open && g_frame - g_open_since > 2 && !g_begun;
    before = pad, key = scripts && host_key_held(kInsert);
    if (key && !was) g_open = !g_open, g_open_since = g_frame, g_focus = 0, g_focus_at = 0, g_pan = 0;
    else if (empty) g_open = false, logf("no script has a window to show");
    else if (g_open && (!scripts || (fresh & kPadCircle))) g_open = false;

    g_frame++, g_now ^= 1, g_items[g_now].count = 0, g_begun = 0, g_deep = 0, g_pushes = 0;
    memcpy(g_colour, kTheme, sizeof g_colour);
    g_w = screen_w, g_h = screen_h, g_scale = kTv * screen_h / 1080.f;
    g_flow_x = g_flow_y = kEdge * g_scale, g_flow_wide = 0;
    if (!g_open) return g_press = false, g_change = 0, g_pan = 0, false;
    host_hide_pad(~0u);
    steer(pad, fresh);
    help();
    return true;
}

VISE_CALL int widget_window(void*, const char* title, float x, float y, float w, float h, uint32_t flags) {
    title = title ? title : "VISE";
    Window* const win = g_deep < kDeep ? window_of(hash(named(title), 2166136261u)) : nullptr;
    if (g_deep++ < kDeep) g_stack[g_deep - 1] = win;
    if (!win) return 0;
    g_begun++;
    if (win->seen == g_frame) return 1; // somebody adds to a window of this frame
    const float s = g_scale, edge = kEdge * s, bar = flags & VISE_LUAU_UI_WINDOW_NO_TITLE ? 0 : kFrame * s;
    const size_t n = shown(title);
    if (win->seen + 1 != g_frame) win->need_w = win->need_h = win->scroll = 0;
    win->seen = g_frame, win->fixed = w > 0 && h > 0 && !(flags & VISE_LUAU_UI_WINDOW_AUTO_RESIZE);
    win->w = win->fixed ? w * s : win->need_w, win->h = win->fixed ? h * s : fminf(win->need_h, g_h - 2 * edge);
    win->hidden = !(win->w > 0); // the first frame only measures
    win->flows = !(x >= 0 && y >= 0);
    if (win->flows) { // no place given: below each other, then in the next column
        if (g_flow_y > edge && g_flow_y + win->h > g_h - edge) g_flow_x += g_flow_wide + kBetween * s, g_flow_y = edge, g_flow_wide = 0;
        win->x = g_flow_x - g_pan, win->y = g_flow_y;
        if (!win->hidden) g_flow_y += win->h + kBetween * s, g_flow_wide = fmaxf(g_flow_wide, win->w);
    } else {
        win->x = fmaxf(0, fminf(x * s, g_w - win->w)), win->y = fmaxf(0, fminf(y * s, g_h - win->h));
    }
    const Area all = {win->x, win->y, win->x + win->w, win->y + win->h};
    win->view = {all.x0 + kPadX * s, all.y0 + bar + kPadY * s, all.x1 - kPadX * s, all.y1 - kPadY * s};
    if (win->hidden) win->view = {all.x0 + kPadX * s, all.y0 + bar + kPadY * s, g_w, g_h};
    win->scroll = fmaxf(0, fminf(win->scroll, win->need_h - win->h));
    win->left = win->at_x = win->view.x0, win->scrolled = win->scroll, win->at_y = win->view.y0 - win->scrolled, win->line = 0;
    win->before_x = win->at_x, win->before_y = win->at_y, win->before_line = 0;
    win->right = bar > 0 ? all.x0 + 2 * kFrameX * s + wide(title, n) : all.x0, win->low = win->at_y;
    if (win->hidden) return 1;
    if (!(flags & VISE_LUAU_UI_WINDOW_NO_BG)) paint_box({all.x0 - s, all.y0 - s, all.x1 + s, all.y1 + s}, 6 * s, g_colour[kBorder]), paint_box(all, 6 * s, g_colour[kWindowBg]);
    if (bar > 0) paint_box({all.x0, all.y0, all.x1, all.y0 + bar}, 6 * s, g_colour[kTitle]), paint_text(all.x0 + kFrameX * s, all.y0 + kFrameY * s, title, n, kFont * s, g_colour[kText]);
    return 1;
}
VISE_CALL void widget_window_end(void*) {
    if (Window* const w = here()) w->need_w = fmaxf(w->right + kPadX * g_scale - w->x, 0), w->need_h = w->low + w->scrolled + kPadY * g_scale - w->y;
    if (g_deep > 0) g_deep--;
}

VISE_CALL void widget_text(void*, const char* text) {
    Window* const w = here();
    if (!w) return;
    text = text_of(text);
    const float px = kFont * g_scale, drop = w->line >= kFrame * g_scale ? kFrameY * g_scale : 0; // beside a button: level with its label
    float most = 0;
    int lines = 0;
    for (const char* at = text;; lines++) {
        const size_t n = strcspn(at, "\n");
        most = fmaxf(most, wide(at, n));
        if (!at[n]) break;
        at += n + 1;
    }
    const Area a = room(*w, most, drop + px * static_cast<float>(lines + 1));
    inside(*w, a, [&] { paint_text(a.x0, a.y0 + drop, text, strlen(text), px, g_colour[kText]); });
}
VISE_CALL int widget_button(void*, const char* label) {
    Window* const w = here();
    if (!w) return 0;
    label = text_of(label);
    const float s = g_scale;
    const size_t n = shown(label);
    const Area a = room(*w, wide(label, n) + 2 * kFrameX * s, kFrame * s);
    const bool on = focused(*w, label, a, false);
    inside(*w, a, [&] { frame(a, on, g_colour[kButton], g_colour[kHover]), paint_text(a.x0 + kFrameX * s, a.y0 + kFrameY * s, label, n, kFont * s, g_colour[kText]); });
    return on && g_press;
}
VISE_CALL int widget_checkbox(void*, const char* label, int* value) {
    Window* const w = here();
    if (!w || !value) return 0;
    label = text_of(label);
    const float s = g_scale, side = kFrame * s, in = side / 5;
    const size_t n = shown(label);
    const Area a = room(*w, side + (n ? kInner * s + wide(label, n) : 0), side), box = {a.x0, a.y0, a.x0 + side, a.y1};
    const bool on = focused(*w, label, a, false), pressed = on && g_press;
    *value = (*value != 0) != pressed;
    inside(*w, a, [&] {
        frame(box, on, kField, kFieldOn);
        if (*value) paint_box({box.x0 + in, box.y0 + in, box.x1 - in, box.y1 - in}, 3 * s, kMark);
        paint_text(box.x1 + kInner * s, a.y0 + kFrameY * s, label, n, kFont * s, g_colour[kText]);
    });
    return pressed;
}
VISE_CALL int widget_slider_float(void*, const char* label, float* v, float min, float max) {
    Window* const w = here();
    if (!w || !v || !isfinite(*v)) return 0;
    const double span = static_cast<double>(max) - min, was = span != 0 ? (static_cast<double>(*v) - min) / span : 0;
    char text[48];
    snprintf(text, sizeof text, "%.3f", static_cast<double>(*v));
    bool on;
    const double now = slider(*w, text_of(label), was, text, 0, 0.01 * static_cast<double>(g_speed), &on);
    if (!on || !g_change || span == 0) return 0;
    const float before = *v;
    return *v = static_cast<float>(round((min + now * span) * 1000) / 1000), *v = now <= 0 ? min : now >= 1 ? max : *v, *v != before;
}
VISE_CALL int widget_slider_int(void*, const char* label, int* v, int min, int max) {
    Window* const w = here();
    if (!w || !v) return 0;
    const double span = static_cast<double>(max) - min, many = fabs(span);
    char text[16];
    snprintf(text, sizeof text, "%d", *v);
    // one by one up to a hundred values, a hundredth of the way beyond that
    const double one = many > 0 ? 1 / many : 0, step = many <= 100 || g_speed < 1 ? one * (g_speed > 1 ? 10 : 1) : fmax(one, 0.01 * static_cast<double>(g_speed));
    bool on;
    const double now = slider(*w, text_of(label), many > 0 ? (static_cast<double>(*v) - min) / span : 0, text, static_cast<float>(1 / (many + 1)), step, &on);
    if (!on || !g_change || many == 0) return 0;
    const int before = *v;
    return *v = static_cast<int>(round(min + now * span)), *v != before;
}
VISE_CALL void widget_separator(void*) {
    Window* const w = here();
    if (!w) return;
    const Area a = room(*w, 0, fmaxf(1, g_scale)), line = {w->view.x0, a.y0, w->view.x1, a.y1};
    inside(*w, line, [&] { paint_box(line, 0, kLine); });
}
VISE_CALL void widget_same_line(void*) {
    if (Window* const w = here()) w->at_x = w->before_x + kGapX * g_scale, w->at_y = w->before_y, w->line = w->before_line;
}
VISE_CALL void widget_colour(void*, uint32_t target, float r, float g, float b, float a) {
    if (target >= kThemed) target = kText;
    if (g_pushes < kPushed) g_pushed[g_pushes] = {target, g_colour[target]}, g_colour[target] = {r, g, b, a};
    g_pushes++;
}
VISE_CALL void widget_colour_pop(void*, int count) {
    for (; count > 0 && g_pushes > 0; count--)
        if (--g_pushes < kPushed) g_colour[g_pushed[g_pushes].target] = g_pushed[g_pushes].before;
}

}
}
