#include "runs.h"

#include <string.h>

#include "bc7.h"
#include "cells.h"
#include "drawn.h"
#include "faces.h"
#include "font.h"
#include "outside.h"
#include "strips.h"

namespace vp {
namespace ui {
namespace {

constexpr int kSide = kCellMost, kCanvas = 460000, kLetterMost = 1 << 17;
constexpr int kMostSorted = 640, kMostPieces = 1024, kMostGroups = 256, kPiecesOfText = 8;
constexpr uint32_t kStill = 4, kStillTogether = 8, kPause = 60, kNoRoom = 6, kNever = ~0u >> 1, kSeen = 4096, kTight = 8;
constexpr int kBlocksAFrame = 6000, kLettersAFrame = 64, kLearnAFrame = 64, kHurry = 3;  // hurry: that much more in a frame while the list is too short
constexpr uint32_t kUnknown = 1u << 24, kMixed = 2u << 24, kColours = 64;                   // of a picture: not looked at yet; several colours
constexpr float kFine = 2.f;                                    // cells for several things have the pixels of a 4K screen
constexpr float kLargest = 420000.f, kLoose = 4.f, kPerThing = 16000.f;  // pixels of a cell: at most, and so many times those of its things, and some for each
constexpr float kWide = 100.f;
constexpr int kMostArea = 2200000;                              // of the 4 million pixels of a sheet: the rest is for pictures, which cannot be drawn without a cell

enum class What : uint8_t { Other, Gradient, Text, Solid, Picture };  // from Text on: of one colour, so that several can share a cell

struct Unit {
    const Elem* e;
    What what;
    bool strips, dropped;
    uint8_t pieces;
    uint16_t level, at, count, cost;  // its place in the frame's list, and how many of it it is; the items it takes when it is drawn alone
    int16_t piece, group;  // the first of its pieces; the cell it shares, -1: none
    float x0, y0, x1, y1;  // pixels of the screen
    float rim;             // letters may reach out of that so far
    uint32_t rgb;          // what it is painted in, a picture's own colour included
    uint64_t look;         // the same for the same thing at another place or in another colour
};
struct Piece { uint8_t from, bytes; bool there; float at, wide; ImagePart cell; };  // of a text; at, wide: in its own measure
struct Group {
    uint32_t rgb;
    uint16_t level;
    CellIs is;
    bool column, drawn;  // column: wide rectangles above each other, painted a few pixels wide and drawn as wide as they are
    int count;
    float things;  // the pixels of what is in it
    float x0, y0, x1, y1, left, top;
    uint64_t look;
    CellKey key;
    ImagePart cell;
};
struct Seen { uint64_t look; uint32_t since, last, rgb; };

struct Work {
    Unit units[kMaxElems];
    uint16_t order[kMaxElems];
    Piece pieces[kMostPieces];
    Group groups[kMostGroups];
    Seen seen[kSeen];
    uint32_t colours[kColours];  // of pictures: what is as good as the same is the same
    struct { int at, part; } across[kSide];
    uint8_t canvas[kCanvas], letter[kLetterMost], row[kSide / 4 * 16];
};
Outside<Work> g_work;
int g_units, g_pieces, g_groups;
uint32_t g_now, g_rest, g_tight;
int g_blocks_left, g_letters_left, g_learn_left, g_area, g_area_before, g_too_large, g_colours;
enum class Doing : uint8_t { Nothing, Painting, Writing };
struct { Doing doing; CellKey key; uint32_t next, seen; } g_job;  // one cell at a time: its things are painted, then its rows are written
ScreenSize g_size;
const Elem* const* g_list;
const RunDraw* g_draw;
RunStats g_stats;

uint64_t mix(uint64_t h, uint64_t v) { return h = (h ^ v) * 0x9E3779B97F4A7C15ull, h ^ h >> 29; }
uint64_t mix(uint64_t h, float v) { uint32_t u; memcpy(&u, &v, sizeof u); return mix(h, uint64_t{u}); }
int up(float v) { const int n = static_cast<int>(v); return n + (static_cast<float>(n) < v); }
float least(float a, float b) { return a < b ? a : b; }
float most(float a, float b) { return a > b ? a : b; }
constexpr float kFar = 1e5f;
uint64_t eighths(float v) { return static_cast<uint64_t>(static_cast<int64_t>(v > -kFar && v < kFar ? v * 8.f + (v < 0 ? -0.5f : 0.5f) : kFar)); }
bool sane(const Unit& u) { return u.x0 > -kFar && u.y0 > -kFar && u.x1 < kFar && u.y1 < kFar && u.x1 > u.x0 && u.y1 > u.y0; }  // a mod may pass anything, even what is not a number
uint32_t rgb_of(const Elem& e) { return static_cast<uint32_t>(e.colour.r << 16 | e.colour.g << 8 | e.colour.b); }
bool number(char c) { return c >= '0' && c <= '9'; }

Seen& seen(uint64_t look) {
    Seen* s = &g_work->seen[look % kSeen];
    for (uint64_t i = 0; i < 8 && s->look != look && s->last && s->last + 1 >= g_now; i++) s = &g_work->seen[(look + i + 1) % kSeen];
    if (s->look != look || s->last + 1 < g_now) *s = {look, g_now, g_now, kUnknown};
    s->last = g_now;
    return *s;
}
bool still(uint64_t look, uint32_t frames) { return seen(look).since + (g_now < g_tight ? 1 : frames) <= g_now; }  // asked for in each of the last frames
void refuse(uint64_t look, uint32_t since) { seen(look).since = since; }

CellKey key_of(uint64_t look, int w, int h) {
    CellKey k = {INT32_MIN, 0, {}, 0.f, static_cast<uint16_t>(w < 0xffff ? w : 0xffff), static_cast<uint16_t>(h < 0xffff ? h : 0xffff), 0, 0};
    const uint64_t both[2] = {look, mix(look, uint64_t{1})};
    memcpy(k.part, both, sizeof both);
    return k;
}
int area(const CellKey& key) { return key.w * key.h; }
CellIs look(const CellKey& key, ImagePart* out) {
    const CellIs is = cell_look(key, out);
    if (is != CellIs::Missing) g_area += area(key);
    return is;
}
bool may_make(const CellKey& key) {
    return g_job.doing == Doing::Nothing && g_blocks_left > 0 && g_letters_left > 0 && (g_now >= g_rest || area(key) < g_too_large) && key.w <= kSide && key.h <= kSide && area(key) <= kCanvas && g_area_before + area(key) <= kMostArea;
}
void write_on() {  // some rows of the cell that lies on the canvas
    if (g_job.doing != Doing::Writing) return;
    const uint32_t w = g_job.key.w, h = g_job.key.h, bw = (w + 3) / 4, bh = (h + 3) / 4;
    for (; g_job.next < bh && g_blocks_left > 0; g_job.next++, g_blocks_left -= static_cast<int>(bw)) {
        for (uint32_t bx = 0; bx < bw; bx++) {
            uint8_t a[16] = {};
            for (uint32_t i = 0; i < 4 && g_job.next * 4 + i < h; i++) memcpy(a + 4 * i, &g_work->canvas[(g_job.next * 4 + i) * w + bx * 4], w - bx * 4 < 4 ? w - bx * 4 : 4);
            bc7_white(a, &g_work->row[bx * 16]);
        }
        if (!cell_put(g_job.key, g_job.next, g_work->row)) return static_cast<void>(g_job.doing = Doing::Nothing);
    }
    if (g_job.next == bh) cell_done(g_job.key), g_job.doing = Doing::Nothing, g_stats.made++;
}
void write(const CellKey& key) {
    g_job = {Doing::Nothing, key, 0, g_now};
    if (!cell_begin(key)) return static_cast<void>((g_rest = g_now + kNoRoom, g_too_large = area(key)));  // soon the other sheet can be emptied; smaller ones may fit
    g_area_before += area(key), g_job.doing = Doing::Writing;
    write_on();
}

// A text's own measure: the pixels of the usual letters on their sheet, whatever its size; for a face, which paints every size anew, pixels of the screen
struct Letters {
    const char* s;
    int font;
    float px;
    int glyph = 0;
    uint32_t code = 0;
    float advance = 0.f;
    FaceLetter box = {};
    Letters(const Elem& e, const char* from) : s(from), font(e.font), px(e.scale * static_cast<float>(g_size.h)) {}
    bool next() {
        if (!font) return (glyph = font_next(&s)) >= 0 && (advance = font_cell(glyph).advance, true);
        if (!(code = text_code(&s))) return false;
        return face_letter(font, code, px, &box), advance = box.advance, true;
    }
    bool seen() const { return font ? box.w > 0 : glyph != 0; }
};
struct Measure {
    float tx, ty;     // one of it in pixels of the screen
    float left, top;  // where a cell begins, seen from the pen
    int high, rim;    // a cell's height, and how much of it is empty at a side
    float x, y;       // the pen on the screen, in pixels
};
Measure measure(const Elem& e) {
    const float wide = static_cast<float>(g_size.w), high = static_cast<float>(g_size.h), aspect = wide / high;
    if (!e.font) {
        const GlyphCell c = font_cell(0);
        const float x = e.centre ? e.x - font_width(e.text, e.scale, aspect) * 0.5f : e.x;
        return {font_px(e.scale, aspect) * wide, e.scale * kLinePerScale / static_cast<float>(c.line) * high, -static_cast<float>(c.pad), 0.f, c.h, c.pad, x * wide, (e.y + font_rise(e.scale)) * high};
    }
    const float px = e.scale * high, above = face_up(e.font) * px;
    const int rim = up(px * 0.25f) + 1;
    return {1.f, 1.f, static_cast<float>(-rim), static_cast<float>(-up(above) - rim), up(face_line(e.font) * px) + 2 * rim, rim, e.x * wide, static_cast<float>(static_cast<int>(e.y * high + above + 0.5f))};
}
int letters_in(const Elem& e, const char* s, int bytes) {
    int n = 0;
    for (Letters l(e, s); l.s < s + bytes && l.next();) n += l.seen();
    return n;
}
int cut(const Elem& e, const char* s, float room, bool numbers, float* wide) {  // how much of it fits into one cell; NUMBERS: one number, or what stands before the next one
    Letters l(e, s);
    const char *end = s, *space = nullptr;
    float w = 0.f, to_space = 0.f;
    while (!numbers || number(*end) == number(*s)) {
        if (!l.next()) {
            if (!*l.s) end = l.s;  // what nobody sees at the end of a text belongs to it
            break;
        }
        if (w + l.advance > room) {
            if (space) end = space, w = to_space;
            break;
        }
        w += l.advance, end = l.s;
        if (end[-1] == ' ') space = end, to_space = w;
    }
    return *wide = w, static_cast<int>(end - s);
}

void solid(float x, float y, float w, float h, int alpha, int cw, int ch) {
    const int x0 = up(most(x - 0.5f, 0.f)), x1 = up(least(x + w - 0.5f, static_cast<float>(cw))), y0 = up(most(y - 0.5f, 0.f)), y1 = up(least(y + h - 0.5f, static_cast<float>(ch)));
    for (int v = y0; v < y1; v++)
        for (int u = x0; u < x1; u++) {
            uint8_t& to = g_work->canvas[v * cw + u];
            to = static_cast<uint8_t>(alpha + to - alpha * to / 255);
        }
}
// The FW x FH pixels in work.letter as the graphics chip would draw them at that place of the canvas
void blit(int fw, int fh, float x, float y, float w, float h, int alpha, int cw, int ch) {
    const uint8_t* const from = g_work->letter;
    auto& across = g_work->across;
    const int x0 = up(most(x - 0.5f, 0.f)), x1 = up(least(x + w - 0.5f, static_cast<float>(cw))), y0 = up(most(y - 0.5f, 0.f)), y1 = up(least(y + h - 0.5f, static_cast<float>(ch))), solidity = alpha + (alpha >> 7);
    const auto place = [](int p, float start, float size, int n, int* at, int* part) {
        const float last = static_cast<float>(n - 1), t = most(0.f, least(last, (static_cast<float>(p) + 0.5f - start) / size * static_cast<float>(n) - 0.5f));
        *at = static_cast<int>(t), *part = static_cast<int>((t - static_cast<float>(*at)) * 256.f);
        if (*at == n - 1 && n > 1) *at = n - 2, *part = 256;
    };
    for (int u = x0; u < x1; u++) place(u, x, w, fw, &across[u].at, &across[u].part);
    for (int v = y0; v < y1; v++) {
        int at, down;
        place(v, y, h, fh, &at, &down);
        const uint8_t *const a = from + at * fw, *const b = fh > 1 ? a + fw : a;
        uint8_t* const to = &g_work->canvas[v * cw];
        for (int u = x0; u < x1; u++) {
            const int i = across[u].at, p = across[u].part, j = fw > 1 ? i + 1 : i;
            const int c = (((a[i] * (256 - p) + a[j] * p) * (256 - down) + (b[i] * (256 - p) + b[j] * p) * down) >> 16) * solidity >> 8;
            if (c) to[u] = static_cast<uint8_t>(c + to[u] - c * to[u] / 255);
        }
    }
}
// Its pen stands at (x, y), one of its measure is tx by ty pixels of the canvas. WHOLE: letters begin on whole pixels, as sharp as they are on their sheet
bool paint_text(const Elem& e, const Measure& m, const char* s, int bytes, float x, float y, float tx, float ty, bool whole, int alpha, const CellKey& key) {
    float pen = 0.f;
    for (Letters l(e, s); l.s < s + bytes && l.next(); pen += l.advance) {
        if (!l.seen()) continue;
        int w, h, box_w = l.box.w, box_h = l.box.h;
        ImagePart p;
        if (e.font) {
            uint32_t unused;
            if (!face_cell(e.font, l.code, l.px, l.box, &p) || !cell_flat(p, g_work->letter, kLetterMost, &w, &h, &unused)) return false;
        } else {
            const GlyphCell c = font_cell(l.glyph);
            w = box_w = c.w, h = box_h = c.h;
            for (int i = 0; i < w * h; i++) g_work->letter[i] = font_alpha(l.glyph, i % w, i / w);
        }
        const float at = x + (pen + (e.font ? static_cast<float>(l.box.x) : m.left)) * tx;
        blit(w, h, whole ? static_cast<float>(static_cast<int>(at + 0.5f)) : at, y + (e.font ? static_cast<float>(l.box.y) : 0.f) * ty, static_cast<float>(box_w) * tx, static_cast<float>(box_h) * ty, alpha, key.w, key.h);
        g_letters_left--;
    }
    return true;
}

void cut_text(Unit* u) {  // a text that is drawn alone: which of it is in cells
    constexpr int kTwice = 2;  // across, so that letters stand where they stand when each one is drawn
    const Elem& e = *u->e;
    if (!sane(*u)) return static_cast<void>(u->cost = static_cast<uint16_t>(letters_in(e, e.text, static_cast<int>(strlen(e.text)))));
    const Measure m = measure(e);
    uint64_t kind = mix(0x7e87, uint64_t{e.font});
    if (e.font) kind = mix(kind, e.scale * static_cast<float>(g_size.h));
    bool coming = false, has_number = false;
    for (const char* c = e.text; *c; c++) has_number |= number(*c);
    for (int turn = 0; turn < 2; turn++) {  // all of it; if that is not there, what stands between its numbers
        const bool numbers = turn == 1;
        const char* s = e.text;
        float at = 0.f;
        bool there = true;
        u->piece = static_cast<int16_t>(g_pieces), u->pieces = 0, u->cost = 0;
        while (*s && u->piece + u->pieces < kMostPieces && u->pieces < kPiecesOfText) {
            Piece& p = g_work->pieces[u->piece + u->pieces];
            const int bytes = cut(e, s, static_cast<float>(kSide / kTwice - 2 * m.rim - 1), numbers, &p.wide), letters = letters_in(e, s, bytes);
            if (!bytes) break;
            p.from = static_cast<uint8_t>(s - e.text), p.bytes = static_cast<uint8_t>(bytes), p.at = at, p.there = false;
            if (letters > 1 && !(numbers && number(*s))) {
                uint64_t words = kind;
                for (int i = 0; i < bytes; i++) words = mix(words, uint64_t{static_cast<uint8_t>(s[i])});
                const CellKey key = key_of(words, kTwice * (up(p.wide) + 2 * m.rim), m.high);
                const bool stays = still(words, kStill);
                const CellIs is = look(key, &p.cell);
                p.there = is == CellIs::There, there &= p.there, coming |= !numbers && stays;
                if (is == CellIs::Missing && stays && !(numbers && coming) && may_make(key)) {
                    memset(g_work->canvas, 0, static_cast<size_t>(area(key)));
                    if (paint_text(e, m, s, bytes, -m.left * kTwice, e.font ? -m.top : 0.f, kTwice, 1.f, true, 255, key)) write(key);
                    else refuse(words, g_now + kPause);
                }
            }
            u->cost = static_cast<uint16_t>(u->cost + (p.there ? 1 : letters));
            s += bytes, at += p.wide, u->pieces++;
        }
        if (*s) u->pieces = 0, u->cost = static_cast<uint16_t>(letters_in(e, e.text, static_cast<int>(strlen(e.text))));
        if (there || !has_number) break;
    }
    g_pieces += u->pieces;
}

uint32_t as_known(uint32_t rgb) {  // of letters painted in one colour each cell has it a little differently
    constexpr int kNear = 4;
    uint32_t* const all = g_work->colours;
    if (!g_colours) all[0] = 0xffffffu, all[1] = 0, g_colours = 2;
    for (int i = 0; i < g_colours; i++) {
        bool near = true;
        for (int s = 0; s < 24; s += 8) {
            const int d = static_cast<int>(all[i] >> s & 255) - static_cast<int>(rgb >> s & 255);
            near &= d <= kNear && d >= -kNear;
        }
        if (near) return all[i];
    }
    return g_colours < static_cast<int>(kColours) ? all[g_colours++] = rgb : rgb;
}
uint32_t picture_rgb(const Elem& e, uint64_t look) {  // a letter that comes as a picture has one colour, times the one it is drawn with; kUnknown and more: it stays alone
    Seen& s = seen(look);
    ImagePart p;
    int w, h;
    uint32_t rgb, out = 0;
    if (s.rgb == kUnknown && g_learn_left > 0 && g_draw->image(e, g_size, &p)) g_learn_left--, s.rgb = cell_flat(p, g_work->letter, kLetterMost, &w, &h, &rgb) ? as_known(rgb) : kMixed;
    if (s.rgb >= kUnknown) return s.rgb;
    for (int c = 0; c < 24; c += 8) out |= ((s.rgb >> c & 255) * (rgb_of(e) >> c & 255) + 127) / 255 << c;
    return out;
}

uint64_t picture_look(const Elem& e) {
    DrawnAs as;
    memcpy(&as, e.text, sizeof as);
    uint64_t look = mix(mix(mix(mix(0x1e77, static_cast<uint64_t>(e.image)), uint64_t{drawn_version(e.image)}), eighths(e.w * static_cast<float>(g_size.w))), eighths(e.h * static_cast<float>(g_size.h)));
    look = mix(look, as.spread);
    for (const float v : as.part) look = mix(look, v);
    return look;
}
size_t add_letters(size_t at, size_t n, Unit* u) {  // letters that come as pictures and stand side by side are one thing, as a text is
    constexpr float kApart = 0.3f, kLine = (kSide - 4) / kFine;
    const float wide = static_cast<float>(g_size.w), high = static_cast<float>(g_size.h), first = u->y0;
    const Elem& a = *g_list[at];
    float x0 = u->x0, x1 = u->x1;
    size_t k = 1;
    for (; at + k < n; k++) {
        const Elem& b = *g_list[at + k];
        const float l = b.x * wide, r = (b.x + b.w) * wide, t = b.y * high, d = (b.y + b.h) * high;
        if (b.kind != Kind::Image || b.image != a.image || b.colour.a != a.colour.a || a.cut || b.cut) break;
        if (!(l > x0 + (x1 - x0) * kApart) || l > x1 + (u->y1 - u->y0) || t >= u->y1 || d <= u->y0 || r - u->x0 > kLine) break;
        const uint64_t look = picture_look(b);
        if (picture_rgb(b, look) != u->rgb) break;
        u->look = mix(mix(mix(u->look, look), eighths(l - u->x0)), eighths(t - first));
        x0 = l, x1 = r, u->x1 = most(u->x1, r), u->y0 = least(u->y0, t), u->y1 = most(u->y1, d);
    }
    return u->count = u->cost = static_cast<uint16_t>(k);
}

size_t add_unit(size_t at, size_t n) {
    const Elem* const* const e = g_list;
    const Elem& a = *e[at];
    const float wide = static_cast<float>(g_size.w), high = static_cast<float>(g_size.h);
    Unit& u = g_work->units[g_units++];
    u = {&a, What::Other, false, false, 0, 0, static_cast<uint16_t>(at), 1, 1, 0, -1, a.x * wide, a.y * high, (a.x + a.w) * wide, (a.y + a.h) * high, 0.f, rgb_of(a), 0};
    Gradient g;
    GradientLayer layers[kGradientLayers];
    if (const size_t run = g_draw->ramps ? gradient_at(e + at, n - at, g_size, &g) : 0) {
        u.what = What::Gradient, u.cost = static_cast<uint16_t>(gradient_layers(g, layers));
        u.x0 = g.x * wide, u.y0 = g.y * high, u.x1 = (g.x + g.w) * wide, u.y1 = (g.y + g.h) * high;
        return run;
    }
    if (a.kind == Kind::Text) {
        const Measure m = measure(a);
        u.what = What::Text, u.rim = static_cast<float>(m.rim) * m.tx, u.look = mix(mix(0x7e88, uint64_t{a.font}), a.scale);
        for (const char* c = a.text; *c; c++) u.look = mix(u.look, uint64_t{static_cast<uint8_t>(*c)});
        u.x0 = m.x, u.x1 = m.x + (a.font ? face_width(a.font, a.text, a.scale * high) : font_width(a.text, a.scale, wide / high) * wide);
        u.y0 = m.y + (a.font ? m.top + static_cast<float>(m.rim) : 0.f), u.y1 = u.y0 + static_cast<float>(m.high - (a.font ? 2 * m.rim : 0)) * m.ty;
    } else if (a.kind == Kind::Image) {
        if (!drawn_is(a.image)) return 1;
        u.look = picture_look(a);
        const uint32_t rgb = picture_rgb(a, u.look);
        if (rgb < kUnknown) return u.what = What::Picture, u.rgb = rgb, add_letters(at, n, &u);
    } else if (a.turn == 0.f) {
        u.what = What::Solid, u.look = mix(mix(0x501d, eighths(a.w * wide)), eighths(a.h * high));
    } else {  // turned about its middle
        const float x = (u.x0 + u.x1) * 0.5f, y = (u.y0 + u.y1) * 0.5f, w = u.x1 - u.x0, h = u.y1 - u.y0, r = __builtin_sqrtf(w * w + h * h) * 0.5f;
        u.x0 = x - r, u.x1 = x + r, u.y0 = y - r, u.y1 = y + r;
    }
    return 1;
}

// What covers something of another colour gets a higher level than that. Things of one level may be drawn in any order, and so may those of one colour, how clear they are does not matter
void find_levels() {
    constexpr float kTouch = 0.5f;
    Unit* const u = g_work->units;
    int highest = 0, n = 0;
    for (int i = 0; i < g_units; i++) {
        int level = 0;
        for (int k = i; k-- > 0;) {
            if (u[k].level < level || u[k].x1 - kTouch <= u[i].x0 || u[i].x1 - kTouch <= u[k].x0 || u[k].y1 - kTouch <= u[i].y0 || u[i].y1 - kTouch <= u[k].y0) continue;
            level = u[k].level + !(u[k].what > What::Gradient && u[i].what > What::Gradient && u[k].rgb == u[i].rgb);
        }
        u[i].level = static_cast<uint16_t>(level);
        highest = level > highest ? level : highest;
    }
    for (int level = 0; level <= highest; level++)
        for (int i = 0; i < g_units; i++)
            if (u[i].level == level) g_work->order[n++] = static_cast<uint16_t>(i);
}
uint64_t place_look(const Unit& u) { return mix(mix(mix(mix(u.look, eighths(u.x0)), eighths(u.y0)), uint64_t{u.rgb}), uint64_t{u.e->colour.a}); }
bool may_share(const Unit& u) {
    const float wide = static_cast<float>(g_size.w), high = static_cast<float>(g_size.h);
    const Elem& e = *u.e;
    if (u.what <= What::Gradient || !sane(u) || (e.cut && (e.clip.x0 * wide > u.x0 || e.clip.y0 * high > u.y0 || e.clip.x1 * wide < u.x1 || e.clip.y1 * high < u.y1))) return false;
    return still(place_look(u), kStillTogether);
}
void find_groups() {
    constexpr float kSame = 0.05f, kRoom = (kSide - 4) / kFine;
    for (int n = 0; n < g_units; n++) {
        Unit& u = g_work->units[g_work->order[n]];
        if (!may_share(u)) continue;
        const bool column = u.what == What::Solid && u.x1 - u.x0 > kWide;
        const float x0 = u.x0 - u.rim, y0 = u.y0 - u.rim, x1 = u.x1 + u.rim, y1 = u.y1 + u.rim;
        Group* to = nullptr;
        for (int i = 0; i < g_groups && !to; i++) {
            Group& g = g_work->groups[i];
            if (g.level != u.level || g.rgb != u.rgb || g.column != column) continue;
            const float w = most(g.x1, x1) - least(g.x0, x0), h = most(g.y1, y1) - least(g.y0, y0), pixels = w * h * kFine * kFine;
            const float things = g.things + (x1 - x0) * (y1 - y0) * kFine * kFine;
            if (h > kRoom || (column ? g.x0 - x0 > kSame || x0 - g.x0 > kSame || g.x1 - x1 > kSame || x1 - g.x1 > kSame : w > kRoom || pixels > kLargest || pixels > kLoose * things + kPerThing * static_cast<float>(g.count + 1))) continue;
            to = &g;
        }
        if (!to) {
            if (g_groups == kMostGroups) break;
            to = &g_work->groups[g_groups++];
            *to = {u.rgb, u.level, CellIs::Missing, column, false, 0, 0.f, x0, y0, x1, y1, 0.f, 0.f, 0x6207, {}, {}};
        }
        to->x0 = least(to->x0, x0), to->y0 = least(to->y0, y0), to->x1 = most(to->x1, x1), to->y1 = most(to->y1, y1);
        to->count++, to->things += (x1 - x0) * (y1 - y0) * kFine * kFine, u.group = static_cast<int16_t>(to - g_work->groups);
    }
    const auto edge = [](float v) { return static_cast<float>(static_cast<int>(v * kFine + 4096.02f) - 4096 - 1) / kFine; };  // a pixel of a 4K screen: nothing is blurred
    for (int i = 0; i < g_groups; i++) g_work->groups[i].left = edge(g_work->groups[i].x0), g_work->groups[i].top = edge(g_work->groups[i].y0);
    for (int n = 0; n < g_units; n++) {
        const Unit& u = g_work->units[g_work->order[n]];
        if (u.group < 0) continue;
        Group& g = g_work->groups[u.group];
        g.look = mix(mix(mix(mix(g.look, u.look), eighths((u.x0 - g.left) * kFine)), eighths((u.y0 - g.top) * kFine)), uint64_t{u.e->colour.a});
    }
    for (int i = 0; i < g_groups; i++) {
        Group& g = g_work->groups[i];
        g.key = key_of(g.look, g.column ? 4 : up((g.x1 - g.left) * kFine) + 1, up((g.y1 - g.top) * kFine) + 1);
        if (g.count > 1) g.is = look(g.key, &g.cell);
    }
}
// Pixel (LEFT, TOP) of the screen is the canvas' corner. COLUMN: across the whole of it
bool paint_unit(const Unit& u, float left, float top, bool column, int alpha, const CellKey& key) {
    const auto across = [left](float v) { return (v - left) * kFine; };
    const auto down = [top](float v) { return (v - top) * kFine; };
    if (u.what == What::Solid) return solid(column ? 0.f : across(u.x0), down(u.y0), column ? static_cast<float>(key.w) : (u.x1 - u.x0) * kFine, (u.y1 - u.y0) * kFine, alpha, key.w, key.h), true;
    if (u.what == What::Text) {
        const Measure m = measure(*u.e);
        return paint_text(*u.e, m, u.e->text, static_cast<int>(strlen(u.e->text)), across(m.x), down(m.y), m.tx * kFine, m.ty * kFine, false, alpha, key);
    }
    for (int i = 0; i < u.count; i++) {
        const Elem& e = *g_list[u.at + i];
        const float x = e.x * static_cast<float>(g_size.w), y = e.y * static_cast<float>(g_size.h), wide = e.w * static_cast<float>(g_size.w), high = e.h * static_cast<float>(g_size.h);
        ImagePart p;
        int w, h;
        uint32_t unused;
        if (!g_draw->image(e, g_size, &p) || !cell_flat(p, g_work->letter, kLetterMost, &w, &h, &unused)) return false;
        blit(w, h, across(x + p.x * wide), down(y + p.y * high), p.w * wide * kFine, p.h * high * kFine, alpha, key.w, key.h);
        g_letters_left--;
    }
    return true;
}
constexpr float kMargin = 1.f / kFine;  // round a line of letters: one pixel of its cell
void find_line(Unit* u) {  // several letters that come as pictures: they are in one cell, or get one
    if (u->count < 2 || g_pieces == kMostPieces || !sane(*u)) return;
    Piece& p = g_work->pieces[g_pieces];
    const CellKey key = key_of(mix(0x11e, u->look), up((u->x1 - u->x0 + 2 * kMargin) * kFine), up((u->y1 - u->y0 + 2 * kMargin) * kFine));
    const CellIs is = look(key, &p.cell);
    if (is == CellIs::There) u->piece = static_cast<int16_t>(g_pieces++), u->pieces = 1, u->cost = 1;
    if (is != CellIs::Missing || !still(mix(0x11e, u->look), kStill) || !may_make(key)) return;
    memset(g_work->canvas, 0, static_cast<size_t>(area(key)));
    if (paint_unit(*u, u->x0 - kMargin, u->y0 - kMargin, false, 255, key)) write(key);
}
void paint_groups() {
    for (int i = 0; i < g_groups; i++) {
        const Group& g = g_work->groups[i];
        if (g.count < 2 || g.is != CellIs::Missing) continue;
        ImagePart unused;
        const bool ready = still(g.look, kStill);
        if (g_job.doing != Doing::Painting || memcmp(&g_job.key, &g.key, sizeof g.key)) {
            if (!ready || !may_make(g.key) || cell_look(g.key, &unused) != CellIs::Missing) continue;  // the same shapes in another colour have just got it
            g_job = {Doing::Painting, g.key, 0, g_now};
            memset(g_work->canvas, 0, static_cast<size_t>(area(g.key)));
        }
        g_job.seen = g_now;
        uint32_t member = 0;  // counted within the group, whose key says they are the same as in the last frame; around it things come and go
        for (int n = 0; n < g_units && g_letters_left > 0; n++) {
            const Unit& u = g_work->units[g_work->order[n]];
            if (u.group != i || member++ < g_job.next) continue;
            if (paint_unit(u, g.left, g.top, g.column, u.e->colour.a, g.key)) { g_job.next++; continue; }
            refuse(place_look(u), kNever);  // it is not there any more: it is drawn alone from now on
            g_job.doing = Doing::Nothing;
            break;
        }
        if (g_job.doing == Doing::Painting && g_job.next == static_cast<uint32_t>(g.count)) write(g.key);
    }
    if (g_job.doing == Doing::Painting && g_job.seen != g_now) g_job.doing = Doing::Nothing;
}

bool alone(const Unit& u) { return !u.dropped && (u.group < 0 || g_work->groups[u.group].is != CellIs::There); }
bool is_shadow(const Elem& a, const Elem& b) {
    constexpr float kFar = 4.f;
    const float dx = (a.x - b.x) * static_cast<float>(g_size.w), dy = (a.y - b.y) * static_cast<float>(g_size.h);
    return a.kind == Kind::Text && b.kind == Kind::Text && a.scale == b.scale && dx * dx + dy * dy < kFar * kFar && !strcmp(a.text, b.text);
}
int in_strips(const Elem& e) {
    const char* s = e.text;
    Strip piece;
    int n = 0;
    while (strip_take(&s, &piece)) n++;
    return n + letters_in(e, s, static_cast<int>(strlen(s)));
}
void fit(int room) {  // more than there is room for: small texts coarser, then shadows go, then what the mods in the back draw, their texts first
    Unit* const u = g_work->units;
    int over = -room, front = -1;
    for (int i = 0; i < g_units; i++) {
        over += alone(u[i]) ? u[i].cost : 0;
        if (u[i].e->owner != kOurOwn && u[i].e->owner > front) front = u[i].e->owner;
    }
    for (int i = 0; i < g_groups; i++) over += g_work->groups[i].is == CellIs::There;
    if (over > 0) g_tight = g_now + kTight;
    while (over > 0) {
        Unit* smallest = nullptr;
        for (int i = 0; i < g_units; i++)
            if (u[i].what == What::Text && !u[i].e->font && !u[i].strips && u[i].cost > 3 && alone(u[i]) && (!smallest || u[i].e->scale < smallest->e->scale)) smallest = &u[i];
        if (!smallest) break;
        const int cost = in_strips(*smallest->e);
        smallest->strips = true;
        if (cost < smallest->cost) over -= smallest->cost - cost, smallest->cost = static_cast<uint16_t>(cost), smallest->pieces = 0;
    }
    const auto drop = [&](Unit& one) { over -= one.cost, one.dropped = true, g_stats.dropped++; };
    for (int i = 0; i + 1 < g_units && over > 0; i++)
        if (alone(u[i]) && is_shadow(*u[i].e, *u[i + 1].e)) drop(u[i]);
    for (int turn = 0; turn < 2; turn++)
        for (int i = 0; i < g_units && over > 0; i++)
            if (u[i].e->owner < front && alone(u[i]) && (turn == 1 || u[i].what == What::Text)) drop(u[i]);
}

void draw_text(const Unit& u) {
    const Elem& e = *u.e;
    const Measure m = measure(e);
    const float wide = static_cast<float>(g_size.w), high = static_cast<float>(g_size.h);
    if (!u.pieces) return g_stats.letters += u.cost, g_draw->elem(e, g_size, u.strips);
    for (int i = 0; i < u.pieces; i++) {
        const Piece& p = g_work->pieces[u.piece + i];
        const float x = m.x + p.at * m.tx;
        if (p.there) {  // without the outermost half pixel all round, which is empty: beside it lies another cell
            const float w = static_cast<float>(up(p.wide) + 2 * m.rim) - 0.5f, h = static_cast<float>(m.high) - 1.f;
            g_draw->part(p.cell, (x + (m.left + 0.25f) * m.tx) / wide, (m.y + ((e.font ? m.top : 0.f) + 0.5f) * m.ty) / high, w * m.tx / wide, h * m.ty / high, e.colour, e.cut ? &e.clip : nullptr);
            g_stats.runs++;
            continue;
        }
        Elem some = e;
        memcpy(some.text, e.text + p.from, p.bytes), some.text[p.bytes] = 0;
        some.x = x / wide, some.centre = false;
        g_stats.letters += static_cast<uint32_t>(letters_in(e, some.text, p.bytes));
        g_draw->elem(some, g_size, false);
    }
}
Rgba painted_in(const Unit& u) { return {static_cast<uint8_t>(u.rgb >> 16), static_cast<uint8_t>(u.rgb >> 8), static_cast<uint8_t>(u.rgb), u.e->colour.a}; }
void draw_line(const Unit& u) {
    if (!u.pieces) {
        for (int i = 0; i < u.count; i++) g_draw->elem(*g_list[u.at + i], g_size, false);
        return;
    }
    const Piece& p = g_work->pieces[u.piece];
    const float wide = static_cast<float>(g_size.w), high = static_cast<float>(g_size.h), in = 0.5f / kFine;
    const float w = static_cast<float>(up((u.x1 - u.x0 + 2 * kMargin) * kFine)) - 1.f, h = static_cast<float>(up((u.y1 - u.y0 + 2 * kMargin) * kFine)) - 1.f;
    g_draw->part(p.cell, (u.x0 - kMargin + in) / wide, (u.y0 - kMargin + in) / high, w / kFine / wide, h / kFine / high, painted_in(u), nullptr);
    g_stats.runs++;
}
void draw_group(Group* g) {
    if (g->drawn) return;
    const float wide = static_cast<float>(g_size.w), high = static_cast<float>(g_size.h), in = 0.5f / kFine;
    const float x = g->column ? g->x0 : g->left + in, w = g->column ? g->x1 - g->x0 : (static_cast<float>(g->key.w) - 1.f) / kFine;
    g_draw->part(g->cell, x / wide, (g->top + in) / high, w / wide, (static_cast<float>(g->key.h) - 1.f) / kFine / high, {static_cast<uint8_t>(g->rgb >> 16), static_cast<uint8_t>(g->rgb >> 8), static_cast<uint8_t>(g->rgb), 255}, nullptr);
    g->drawn = true, g_stats.shared++, g_stats.items++;
}

}

void runs_draw(const Elem* const* e, size_t n, ScreenSize size, int room, const RunDraw& draw) {
    g_now++, g_size = size, g_draw = &draw, g_list = e;
    const int more = g_now < g_tight ? kHurry : 1;
    g_units = g_pieces = g_groups = 0, g_blocks_left = kBlocksAFrame * more, g_letters_left = kLettersAFrame * more, g_learn_left = kLearnAFrame, g_area_before = g_area, g_area = 0;
    g_stats = {0, 0, 0, 0, 0, g_stats.made, g_now};
    write_on();
    for (size_t at = 0; at < n;) at += add_unit(at, n);
    for (int i = 0; i < g_units; i++) g_work->order[i] = static_cast<uint16_t>(i);
    if (cells_ready() && g_units <= kMostSorted) find_levels(), find_groups();  // shortcut: so many things are drawn one by one, a frame of them would take too long to sort (every one is compared with every other)
    for (int i = 0; i < g_units; i++)
        if (Unit& u = g_work->units[i]; alone(u)) u.what == What::Text ? cut_text(&u) : u.what == What::Picture ? find_line(&u) : void();
    paint_groups();
    fit(room);
    for (int i = 0; i < g_units; i++) {
        const Unit& u = g_work->units[g_work->order[i]];
        if (u.dropped) continue;
        if (!alone(u)) { draw_group(&g_work->groups[u.group]); continue; }
        g_stats.items += u.cost;
        if (u.what == What::Text) { draw_text(u); continue; }
        if (u.what == What::Picture) { draw_line(u); continue; }
        if (u.what != What::Gradient) { draw.elem(*u.e, size, false); continue; }
        Gradient g;
        GradientLayer layers[kGradientLayers];
        gradient_at(e + u.at, n - u.at, size, &g);
        const int count = gradient_layers(g, layers);
        for (int k = 0; k < count; k++) draw.layer(layers[k], g.vertical);
    }
}

RunStats run_stats() { return g_stats; }
void runs_reset() { memset(static_cast<void*>(&*g_work), 0, sizeof(Work)), g_job = {}, g_now = g_rest = g_tight = 0, g_area = g_too_large = g_colours = 0, g_stats = {}; }

}
}
