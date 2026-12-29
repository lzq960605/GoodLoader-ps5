#include "settings_page.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hud_look.h"

namespace vp {
namespace pe {
namespace {
using namespace ui;

enum class Level : uint8_t { Page, Tab, Section, Row };
struct Node { int id, parent; Level level; bool changed; char label[kSetText], help[kSetText]; SetRow row; };
constexpr int kNodes = 512, kNothing = -1;
Node* g_nodes[kNodes];
int g_count, g_next = 1;

int g_page = kNothing, g_tab, g_row, g_first; // what is shown: the page (0: all), its tab, the row with the pad, and the first line that is seen
uint32_t g_before;
PadArrows g_arrows;

Node* node(int id, Level level) {
    for (int i = 0; i < g_count; i++)
        if (id && g_nodes[i]->id == id) return g_nodes[i]->level == level ? g_nodes[i] : nullptr;
    return nullptr;
}
void write(char to[kSetText], const char* s) { snprintf(to, kSetText, "%s", s ? s : ""); }
Node* add(Level level, int parent, const char* label) {
    if (g_count == kNodes || (level == Level::Section && !node(parent, Level::Tab)) || (level == Level::Row && !node(parent, Level::Section)) || (level == Level::Tab && parent && !node(parent, Level::Page))) return nullptr;
    Node* const n = static_cast<Node*>(malloc(sizeof(Node)));
    if (!n) return nullptr;
    memset(static_cast<void*>(n), 0, sizeof *n), n->id = g_next++, n->parent = parent, n->level = level, write(n->label, label);
    return g_nodes[g_count++] = n;
}
int id_of(const Node* n) { return n ? n->id : 0; }

bool in_view(const Node& tab) { return tab.level == Level::Tab && (!g_page || tab.parent == g_page); }
Node* tab_beside(int id, int step) { // the tab `step` further, round and round; step 0: this one, or the first
    Node* tabs[kNodes];
    int n = 0, at = -1;
    for (int i = 0; i < g_count; i++)
        if (in_view(*g_nodes[i])) at = g_nodes[i]->id == id ? n : at, tabs[n++] = g_nodes[i];
    return n ? tabs[at < 0 ? 0 : (at + step + n) % n] : nullptr;
}
struct Line { const Node* node; bool heading; };
int lines_of(int tab, Line* out) {
    int n = 0;
    for (int s = 0; s < g_count; s++) {
        if (g_nodes[s]->level != Level::Section || g_nodes[s]->parent != tab) continue;
        out[n++] = {g_nodes[s], true};
        for (int r = 0; r < g_count; r++)
            if (g_nodes[r]->level == Level::Row && g_nodes[r]->parent == g_nodes[s]->id) out[n++] = {g_nodes[r], false};
    }
    return n;
}

const char* option(const SetRow& r, int i, int* size) {
    const char* at = r.options ? r.options : "";
    for (; i > 0 && *at; at++) i -= *at == '\n';
    return *size = static_cast<int>(strcspn(at, "\n")), at;
}
void value_text(const SetRow& r, char* out, size_t room) {
    int size = 0;
    switch (r.kind) {
    case SetKind::Switch: snprintf(out, room, "%s", r.value ? "On" : "Off"); break;
    case SetKind::Number: snprintf(out, room, "%d", r.value); break;
    case SetKind::Real: snprintf(out, room, "%.2f", static_cast<double>(r.real)); break;
    case SetKind::List: { const char* const s = option(r, r.value, &size); snprintf(out, room, "%.*s", size, s); break; }
    default: *out = '\0';
    }
}
void change(Node& n, int by) {
    SetRow& r = n.row;
    const int was = r.value;
    const float real = r.real;
    if (r.kind == SetKind::Switch) set_put(&r, by ? !r.value : r.value, 0);
    else if (r.kind == SetKind::List) set_put(&r, by > 0 && r.value == r.max ? 0 : by < 0 && !r.value ? r.max : r.value + by, 0); // round and round
    else if (r.kind == SetKind::Number) { const int64_t v = int64_t{r.value} + int64_t{by} * r.step; set_put(&r, v < r.min ? r.min : v > r.max ? r.max : static_cast<int>(v), 0); }
    else if (r.kind == SetKind::Real) set_put(&r, 0, r.real + static_cast<float>(by) * r.real_step);
    n.changed = n.changed || r.value != was || r.real != real;
}

ui::TextStyle look(float size, uint32_t rgba, int align, int fit) { // without its shadow: nobody sees it on this panel, and it costs every letter a second time (the game takes 400 items in a frame)
    ui::TextStyle s = pe::look(size, rgba, align, fit);
    return s.shadow_rgba = 0, s;
}
constexpr float kX = 0.25f, kY = 0.12f, kW = 0.5f, kH = 0.76f, kTop = 0.14f, kLow = 0.125f, kRow = 0.044f, kIn = 0.02f;
constexpr int kSeen = static_cast<int>((kH - kTop - kLow) / kRow);
void draw(const Node& tab, const Line* lines, int count) {
    const Node* const page = node(tab.parent, Level::Page);
    host_rect(0.f, 0.f, 1.f, 1.f, 0x00000099);
    decor_gradient(kX, kY, kW, kH, kPanel | 0xF4, kPanel | 0xF4, false, 0.012f, 0.f);
    text_drawn(page ? page->label : "Mod settings", kX + kIn, kY + 0.022f, kW - 2 * kIn, 0.05f, look(0.034f, kGold, 0, kFitShrink));
    const bool more = tab_beside(tab.id, 1)->id != tab.id;
    text_drawn(tab.label, kX + kIn + (more ? 0.03f : 0), kY + 0.082f, kW - 2 * kIn - (more ? 0.06f : 0), 0.036f, look(0.025f, kWhite, 1, kFitShrink));
    if (more) host_text("L1", kX + kIn, kY + 0.084f, 0.022f, kGold, 0), host_text("R1", kX + kW - kIn - host_text_width("R1", 0.022f), kY + 0.084f, 0.022f, kGold, 0);
    const Node* chosen = nullptr;
    for (int i = g_first; i < count && i < g_first + kSeen; i++) {
        const Node& n = *lines[i].node;
        const float y = kY + kTop + kRow * static_cast<float>(i - g_first), text = y + 0.0105f, half = kW * 0.55f;
        if (lines[i].heading) {
            text_drawn(n.label, kX + kIn, text, kW - 2 * kIn, kRow - 0.012f, look(0.02f, kGold, 0, kFitShrink));
            continue;
        }
        const bool on = n.id == g_row;
        const uint32_t ink = on ? kInk : kDim;
        if (on) chosen = &n, decor_gradient(kX + 0.012f, y, kW - 0.024f, kRow - 0.005f, kChosen, kChosen, false, 0.006f, 0.f);
        ui::TextStyle plain = look(0.022f, ink, 0, kFitShrink);
        text_drawn(n.label, kX + kIn, text, n.row.kind == SetKind::Action ? kW - 2 * kIn : half, kRow - 0.012f, plain);
        if (n.row.kind == SetKind::Action) continue;
        char value[kSetText], shown[kSetText + 8];
        value_text(n.row, value, sizeof value), snprintf(shown, sizeof shown, on ? "<  %s  >" : "%s", value), plain.align = 2;
        text_drawn(shown, kX + half + 2 * kIn, text, kW - half - 3 * kIn, kRow - 0.012f, plain);
    }
    if (!count) text_drawn("Nothing to set here", kX + kIn, kY + kTop, kW - 2 * kIn, kRow, look(0.022f, kDim, 0, kFitShrink));
    if (g_first) host_text("...", kX + kW / 2, kY + kTop - 0.022f, 0.02f, kDim, 1);
    if (count > g_first + kSeen) host_text("...", kX + kW / 2, kY + kH - kLow - 0.008f, 0.02f, kDim, 1);
    if (chosen && chosen->help[0]) text_drawn(chosen->help, kX + kIn, kY + kH - kLow + 0.022f, kW - 2 * kIn, 0.055f, look(0.02f, kWhite, 0, kFitShrink));
    host_text(chosen && chosen->row.kind != SetKind::Action ? "X: change    Square: standard    Circle: back" : "X: choose    Circle: back", kX + kIn, kY + kH - 0.034f, 0.018f, kDim, 0);
}

}

int set_page(const char* title) { return id_of(add(Level::Page, 0, title)); }
int set_tab(int page, const char* label) { return id_of(add(Level::Tab, page, label)); }
int set_section(int tab, const char* label) { return id_of(add(Level::Section, tab, label)); }
int set_row(int section, const char* label, const char* help, const SetRow& row) {
    Node* const n = add(Level::Row, section, label);
    if (!n) return 0;
    n->row = row, write(n->help, help);
    set_put(&n->row, row.value, row.real);
    return n->id;
}
bool set_remove(int id) {
    int at = 0;
    while (at < g_count && g_nodes[at]->id != id) at++;
    if (!id || at == g_count) return false;
    Node* const gone = g_nodes[at];
    memmove(&g_nodes[at], &g_nodes[at + 1], static_cast<size_t>(--g_count - at) * sizeof(Node*));
    for (int i = 0; i < g_count;) g_nodes[i]->parent == id ? set_remove(g_nodes[i]->id), i = 0 : i++;
    if (gone->level == Level::Row) free(gone->row.options), free(gone->row.who);
    if (g_page == id) g_page = kNothing;
    return free(gone), true;
}
SetRow* set_row_at(int id) { Node* const n = node(id, Level::Row); return n ? &n->row : nullptr; }
void set_put(SetRow* r, int value, float real) {
    if (r->kind == SetKind::Switch) r->value = value != 0;
    else r->value = value < r->min ? r->min : value > r->max ? r->max : value;
    r->real = real < r->real_min ? r->real_min : real > r->real_max ? r->real_max : real;
}
bool set_help(int row, const char* help) { Node* const n = node(row, Level::Row); return n && (write(n->help, help), true); }
bool set_changed(int row) {
    Node* const n = node(row, Level::Row);
    const bool was = n && n->changed;
    if (n) n->changed = false;
    return was;
}
bool set_open(int id) {
    const Node* const tab = node(id, Level::Tab);
    if (id && !tab && !node(id, Level::Page)) return false;
    g_page = tab ? tab->parent : id, g_tab = tab ? id : 0, g_row = g_first = 0;
    g_before = ~0u; // what is held down now opened the page, and does nothing on it
    return host_allow_pause(), true;
}
void set_close() { g_page = kNothing; }
int set_shown() { return g_page; }
int set_tab_shown() { return g_page == kNothing ? 0 : g_tab; }
int set_focus() { return g_page == kNothing ? 0 : g_row; }
bool set_any() {
    for (int i = 0; i < g_count; i++)
        if (g_nodes[i]->level == Level::Row) return true;
    return false;
}

void set_frame() {
    if (g_page == kNothing) return;
    const uint32_t pad = host_pad(), fresh = pad & ~g_before, go = g_arrows.take(pad, fresh);
    g_before = pad;
    host_hide_pad(~0u);
    const Node* const tab = tab_beside(g_tab, fresh & kPadR1 ? 1 : fresh & kPadL1 ? -1 : 0);
    if (!tab || (fresh & kPadCircle)) { g_page = kNothing; return; }
    if (tab->id != g_tab) g_tab = tab->id, g_row = g_first = 0;

    static Line lines[kNodes];
    int count = lines_of(g_tab, lines), at = -1, first = -1, last = -1, before = -1, after = -1;
    for (int i = 0; i < count; i++) {
        if (lines[i].heading) continue;
        if (first < 0) first = i;
        if (lines[i].node->id == g_row) at = i;
        else if (at < 0) before = i;
        else if (after < 0) after = i;
        last = i;
    }
    if (at < 0) at = first;
    else if (go & kPadDown) at = after < 0 ? first : after;
    else if (go & kPadUp) at = before < 0 ? last : before;
    if (at >= 0) {
        g_row = lines[at].node->id;
        const int top = at == first ? 0 : at; // with the heading above the first one
        if (top < g_first) g_first = top;
        if (at >= g_first + kSeen) g_first = at - kSeen + 1;
        Node& n = *node(g_row, Level::Row);
        const int by = go & kPadRight ? 1 : go & kPadLeft ? -1 : 0;
        if (by || ((fresh & kPadCross) && (n.row.kind == SetKind::Switch || n.row.kind == SetKind::List))) change(n, by ? by : 1);
        if (fresh & kPadSquare) {
            const int was = n.row.value;
            const float real = n.row.real;
            set_put(&n.row, n.row.standard, n.row.real_standard), n.changed = n.changed || n.row.value != was || n.row.real != real;
        }
        if ((fresh & kPadCross) && n.row.kind == SetKind::Action) {
            n.changed = true;
            if (n.row.picked) n.row.picked(n.id, n.row.who); // this may close the page or take rows away
            if (g_page == kNothing) return;
            count = lines_of(g_tab, lines);
        }
    } else {
        g_row = 0;
    }
    if (const Node* const now = node(g_tab, Level::Tab)) draw(*now, lines, count);
}

}
}
