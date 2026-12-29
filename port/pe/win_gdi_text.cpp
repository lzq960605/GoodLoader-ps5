// GDI text (TextOut, DrawText, fonts) with the letters the GDI+ part draws. As on Windows it writes colours only and leaves the alpha byte at 0:
// mods that show a DIB in a layered window work the alpha out of the colours themselves.
#include <math.h>
#include <stdlib.h>

#include "../web/font.h"
#include "gdip.h"
#include "win.h"

namespace vp {
namespace pe {
namespace {

constexpr float kNarrow = 0.78f, kUsual = 16;
constexpr float kCell = web::kFontUp + web::kFontDown;
GdiFont g_stock{kGdiFont, kUsual / kCell, 400, false, false, false, false};

web::Style style_of(const GdiFont& f) {
    web::Style s;
    s.font = f.size, s.weight = f.weight, s.italic = f.italic, s.mono = f.mono;
    return s;
}
const GdiFont& font_of(const DcText& t) { return t.font && gdi_font(t.font) ? *t.font : g_stock; }
int high(const GdiFont& f) { return static_cast<int>(ceilf(f.size * kCell)); }
int up(const GdiFont& f) { return static_cast<int>(floorf(f.size * web::kFontUp + 0.5f)); }
uint32_t next(const wchar_t* s, int n, int* i) {
    const uint32_t c = static_cast<uint16_t>(s[(*i)++]);
    if (c - 0xd800 < 0x400 && *i < n && static_cast<uint16_t>(s[*i]) - 0xdc00u < 0x400) return 0x10000 + ((c - 0xd800) << 10) + (static_cast<uint16_t>(s[(*i)++]) - 0xdc00);
    return c;
}
float wide(uint32_t c, const GdiFont& f, const web::Style& s) { return web::char_width(c, s) * (f.narrow ? kNarrow : 1.f); }
float width_of(const wchar_t* s, int n, const GdiFont& f) {
    const web::Style style = style_of(f);
    float w = 0;
    for (int i = 0; i < n;) w += wide(next(s, n, &i), f, style);
    return w;
}

uint32_t rgb(uint32_t c) { return (c & 0xff) << 16 | (c & 0xff00) | (c >> 16 & 0xff); }  // COLORREF is 0x00BBGGRR
uint32_t mixed(uint32_t under, uint32_t over, uint32_t k) {
    uint32_t out = 0;
    for (int shift = 0; shift < 24; shift += 8) out |= ((under >> shift & 0xff) * (255 - k) + (over >> shift & 0xff) * k + 127) / 255 << shift;
    return out;
}
struct Clip { int x0, y0, x1, y1; };
void put_letter(const Bits& to, const web::Mask& m, int x, int y, uint32_t color, bool hard, const Clip& clip) {
    for (int j = 0; j < m.h; j++) {
        const int row = y + m.y + j;
        if (row < clip.y0 || row >= clip.y1) continue;
        for (int i = 0; i < m.w; i++) {
            const int at = x + m.x + i;
            const uint32_t cover = m.cover[static_cast<size_t>(j) * static_cast<size_t>(m.w) + static_cast<size_t>(i)], k = hard ? (cover > 127 ? 255 : 0) : cover;
            if (!k || at < clip.x0 || at >= clip.x1) continue;
            uint32_t& px = to.px[static_cast<int64_t>(row) * to.stride + at];
            px = mixed(px, color, k);
        }
    }
}
Clip whole(const Bits& b) { return {0, 0, b.w, b.h}; }
void line_out(const Bits& to, const DcText& t, float x, int top, const wchar_t* s, int n, const Clip& clip) {
    const GdiFont& f = font_of(t);
    const web::Style style = style_of(f);
    if (t.opaque) {
        const int right = static_cast<int>(ceilf(x + width_of(s, n, f))), low = top + high(f);
        for (int row = top > clip.y0 ? top : clip.y0; row < low && row < clip.y1; row++)
            for (int at = x > static_cast<float>(clip.x0) ? static_cast<int>(floorf(x)) : clip.x0; at < right && at < clip.x1; at++) to.px[static_cast<int64_t>(row) * to.stride + at] = rgb(t.back);
    }
    web::fonts_trim();
    for (int i = 0; i < n;) {
        const uint32_t c = next(s, n, &i);
        if (const web::Mask* const letter = web::glyph(c, style, f.narrow ? kNarrow : 1.f, 1.f, x)) put_letter(to, *letter, static_cast<int>(floorf(x)), top + up(f), rgb(t.color), f.hard, clip);
        x += wide(c, f, style);
        thread_breathe();
    }
}

bool has(const wchar_t* name, const char* what) {
    for (; name && *name; name++) {
        int i = 0;
        while (what[i] && (name[i] | 32) == what[i]) i++;
        if (!what[i]) return true;
    }
    return false;
}
void* CreateFontW(int height, int, int, int, int weight, uint32_t italic, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t quality, uint32_t, const wchar_t* face) {
    constexpr uint32_t kHardEdges = 3;
    GdiFont* const f = static_cast<GdiFont*>(malloc(sizeof(GdiFont)));
    if (!f) return set_error(kErrNoMemory), nullptr;
    const float size = height < 0 ? static_cast<float>(-height) : height > 0 ? static_cast<float>(height) / kCell : kUsual / kCell;
    *f = {kGdiFont, size, static_cast<uint16_t>(weight >= 650 || has(face, "bold") || has(face, "impact") ? 700 : weight >= 550 || has(face, "semi") ? 600 : 400), italic != 0,
          has(face, "consol") || has(face, "mono") || has(face, "courier"), has(face, "condensed") || has(face, "narrow") || has(face, "impact"), quality == kHardEdges};
    return f;
}
template <class C> struct LogFont { int32_t height, width, turn, lean, weight; uint8_t italic, underline, strike, charset, out, clip, quality, pitch; C face[32]; };
static_assert(sizeof(LogFont<wchar_t>) == 92 && sizeof(LogFont<char>) == 60, "LOGFONT");
template <class C> void* CreateFontIndirect(const LogFont<C>* l) {
    if (!l) return set_error(kErrBadParameter), nullptr;
    wchar_t face[33] = {};
    for (int i = 0; i < 32 && l->face[i]; i++) face[i] = static_cast<wchar_t>(l->face[i]);
    return CreateFontW(l->height, 0, 0, 0, l->weight, l->italic, 0, 0, 0, 0, 0, l->quality, 0, face);
}
void* GetStockObject(int which) { return which >= 10 && which <= 17 && which != 15 ? &g_stock : nullptr; }  // the stock fonts

bool ready(void* dc, DcText** t, Bits* bits) {
    gdip::letters_ready();
    return (*t = dc_text(dc)) && (!bits || dc_bits(dc, bits));
}
int TextOutW(void* dc, int x, int y, const wchar_t* s, int n) {
    enum { kRight = 2, kCenter = 6, kBottom = 8, kBaseline = 24 };
    DcText* t;
    Bits b;
    if (!ready(dc, &t, &b) || (!s && n)) return 0;
    const GdiFont& f = font_of(*t);
    const float w = width_of(s, n, f), across = static_cast<float>(x) - ((t->align & kCenter) == kCenter ? w / 2 : t->align & kRight ? w : 0);
    const uint32_t down = t->align & kBaseline;
    line_out(b, *t, across, y - (down == kBaseline ? up(f) : down == kBottom ? high(f) : 0), s, n, whole(b));
    return 1;
}
struct Rect { int32_t left, top, right, bottom; };
int ExtTextOutW(void* dc, int x, int y, uint32_t, const Rect*, const wchar_t* s, uint32_t n, const int*) { return TextOutW(dc, x, y, s, static_cast<int>(n)); }
int GetTextExtentPoint32W(void* dc, const wchar_t* s, int n, int32_t* out) {
    DcText* t;
    if (!ready(dc, &t, nullptr) || !out || (!s && n)) return 0;
    const GdiFont& f = font_of(*t);
    return out[0] = static_cast<int32_t>(ceilf(width_of(s, n, f))), out[1] = high(f), 1;
}

int DrawTextW(void* dc, const wchar_t* s, int n, Rect* r, uint32_t how) {
    enum : uint32_t { kCenter = 1, kRight = 2, kMiddle = 4, kBottom = 8, kWrap = 0x10, kOneLine = 0x20, kNoClip = 0x100, kMeasure = 0x400, kNoPrefix = 0x800 };
    constexpr int kLines = 64, kMost = 2048;
    DcText* t;
    Bits b{};
    if (!ready(dc, &t, how & kMeasure ? nullptr : &b) || !s || !r) return 0;
    if (n < 0) for (n = 0; s[n];) n++;
    wchar_t* const text = static_cast<wchar_t*>(malloc(kMost * sizeof *text));
    if (!text) return 0;
    int size = 0;
    for (int i = 0; i < n && size < kMost; i++) {
        if (s[i] == '\r' || (s[i] == '&' && !(how & kNoPrefix) && ++i >= n)) continue;
        text[size++] = how & kOneLine && s[i] == '\n' ? L' ' : s[i];
    }
    const GdiFont& f = font_of(*t);
    const web::Style style = style_of(f);
    struct Line { int from, to; float w; } lines[kLines];
    const float room = static_cast<float>(r->right - r->left);
    int count = 0;
    float most = 0;
    for (int at = 0; at < size && count < kLines;) {
        Line l{at, at, 0};
        int space = -1, i = at;
        float before = 0;
        while (i < size && text[i] != '\n') {
            const int here = i;
            const uint32_t c = next(text, size, &i);
            const float w = wide(c, f, style);
            if (c == ' ') space = here, before = l.w;
            if (how & kWrap && l.w + w > room && here > at && c != ' ') { if (space > at) l.to = space, l.w = before, i = space + 1; else i = here; break; }
            l.w += w, l.to = i;
        }
        lines[count++] = l, most = fmaxf(most, l.w);
        at = i < size && text[i] == '\n' ? i + 1 : i;
    }
    const int tall = count * high(f);
    if (how & kMeasure) r->right = r->left + static_cast<int32_t>(ceilf(most)), r->bottom = r->top + tall;
    const int top = how & kOneLine && how & kMiddle ? (r->top + r->bottom - tall) / 2 : how & kOneLine && how & kBottom ? r->bottom - tall : r->top;
    Clip clip = whole(b);
    if (!(how & kNoClip)) clip = {clip.x0 > r->left ? clip.x0 : r->left, clip.y0 > r->top ? clip.y0 : r->top, clip.x1 < r->right ? clip.x1 : r->right, clip.y1 < r->bottom ? clip.y1 : r->bottom};
    for (int i = 0; i < count && !(how & kMeasure); i++) {
        const float left = static_cast<float>(r->left), x = how & kCenter ? left + (room - lines[i].w) / 2 : how & kRight ? left + room - lines[i].w : left;
        line_out(b, *t, x, top + i * high(f), text + lines[i].from, lines[i].to - lines[i].from, clip);
    }
    return free(text), tall;
}

template <class C> struct Metrics { int32_t height, up, down, inside, outside, average, widest, weight, overhang, x, y; C first, last, unknown, space; uint8_t italic, underline, strike, pitch, charset; };
static_assert(sizeof(Metrics<wchar_t>) == 60 && sizeof(Metrics<uint8_t>) == 56, "TEXTMETRIC");
template <class C> int GetTextMetrics(void* dc, Metrics<C>* out) {
    DcText* t;
    if (!ready(dc, &t, nullptr) || !out) return 0;
    const GdiFont& f = font_of(*t);
    const web::Style style = style_of(f);
    *out = {high(f), up(f), high(f) - up(f), high(f) - static_cast<int32_t>(f.size), 0, static_cast<int32_t>(ceilf(wide('x', f, style))), static_cast<int32_t>(ceilf(wide('W', f, style))), f.weight, 0, 96, 96,
            32, static_cast<C>(0xff), '?', ' ', f.italic, 0, 0, static_cast<uint8_t>(f.mono ? 0 : 1), 0};
    return 1;
}

template <uint32_t DcText::*What> uint32_t change(void* dc, uint32_t v) {
    DcText* const t = dc_text(dc);
    if (!t) return ~0u;
    const uint32_t before = t->*What;
    return t->*What = v, before;
}
template <uint32_t DcText::*What> uint32_t current(void* dc) { const DcText* const t = dc_text(dc); return t ? t->*What : ~0u; }
int GetBkMode(void* dc) { const DcText* const t = dc_text(dc); return !t ? 0 : t->opaque ? 2 : 1; }
int SetBkMode(void* dc, int mode) {
    const int before = GetBkMode(dc);
    if (before) dc_text(dc)->opaque = mode != 1;
    return before;
}

template <class R, R (*Wide)(void*, int, int, const wchar_t*, int)> R text_out(void* dc, int x, int y, const char* s, int n) {
    wchar_t* const w = static_cast<wchar_t*>(malloc(static_cast<size_t>(n > 0 ? n : 1) * sizeof(wchar_t)));
    const R r = w ? Wide(dc, x, y, w, n > 0 ? MultiByteToWideChar(CP_UTF8, 0, s, n, w, n) : 0) : R{};
    return free(w), r;
}
int GetTextExtentPoint32A(void* dc, const char* s, int n, int32_t* out) {
    wchar_t* const w = static_cast<wchar_t*>(malloc(static_cast<size_t>(n > 0 ? n : 1) * sizeof(wchar_t)));
    const int ok = w && GetTextExtentPoint32W(dc, w, n > 0 ? MultiByteToWideChar(CP_UTF8, 0, s, n, w, n) : 0, out);
    return free(w), ok;
}
int DrawTextA(void* dc, const char* s, int n, Rect* r, uint32_t how) {
    if (!s) return 0;
    if (n < 0) n = static_cast<int>(strlen(s));
    wchar_t* const w = static_cast<wchar_t*>(malloc(static_cast<size_t>(n + 1) * sizeof(wchar_t)));
    const int tall = w ? DrawTextW(dc, w, n ? MultiByteToWideChar(CP_UTF8, 0, s, n, w, n) : 0, r, how) : 0;
    return free(w), tall;
}
int no_font_file() { return 0; }

const Row kRows[] = {
    VP_ROW(CreateFontW), VP_ROW_AS("CreateFontIndirectW", CreateFontIndirect<wchar_t>), VP_ROW_AS("CreateFontIndirectA", CreateFontIndirect<char>), VP_ROW(GetStockObject), VP_ROW(TextOutW), VP_ROW_AS("TextOutA", (text_out<int, TextOutW>)),
    VP_ROW(ExtTextOutW), VP_ROW(GetTextExtentPoint32W), VP_ROW(GetTextExtentPoint32A), VP_ROW(DrawTextW), VP_ROW(DrawTextA), VP_ROW_AS("GetTextMetricsW", GetTextMetrics<wchar_t>), VP_ROW_AS("GetTextMetricsA", GetTextMetrics<uint8_t>),
    VP_ROW_AS("SetTextColor", change<&DcText::color>), VP_ROW_AS("GetTextColor", current<&DcText::color>), VP_ROW_AS("SetBkColor", change<&DcText::back>), VP_ROW_AS("GetBkColor", current<&DcText::back>),
    VP_ROW_AS("SetTextAlign", change<&DcText::align>), VP_ROW_AS("GetTextAlign", current<&DcText::align>), VP_ROW(SetBkMode), VP_ROW(GetBkMode), VP_ROW_AS("AddFontResourceExW", no_font_file), VP_ROW_AS("AddFontMemResourceEx", no_font_file),
};
const Table kTable = table_of(kRows);

}

const Table* gdi_text_table() { return &kTable; }
GdiFont* gdi_stock_font() { return &g_stock; }

}
}
