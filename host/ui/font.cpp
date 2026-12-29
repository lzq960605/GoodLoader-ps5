#include "font.h"

#include <string.h>

#include "host_font.h"
#include "texobj.h"

namespace vp {
namespace ui {
namespace {

constexpr uint32_t kBlocksAcross = VP_FONT_ATLAS / 4;
constexpr uint32_t kAlphaBytes = 8;
constexpr uint8_t kWhite[8] = {0xff, 0xff, 0xff, 0xff, 0, 0, 0, 0};

constexpr uint8_t kFormatBc3 = 77;

// Signs our font lacks: a pad's buttons as menus write them, pointers, ticks; the last one stands for every letter that is nowhere. They are not on the sheet, their shape is worked out;
// the pages of mods show the same ones (port/web/font.cpp).
enum class Shape : uint8_t { Cross, Round, Square, Up, Down, Left, Right, Tick, Nowhere };
struct Sign { uint16_t code; Shape shape; bool full; };
constexpr Sign kSigns[] = {{0x2715, Shape::Cross, false}, {0x2716, Shape::Cross, false}, {0x25cb, Shape::Round, false}, {0x25cf, Shape::Round, true}, {0x25a1, Shape::Square, false}, {0x25a0, Shape::Square, true},
                           {0x25b3, Shape::Up, false}, {0x25b2, Shape::Up, true}, {0x25bc, Shape::Down, true}, {0x25c0, Shape::Left, true}, {0x25c4, Shape::Left, true}, {0x25b6, Shape::Right, true}, {0x25ba, Shape::Right, true},
                           {0x2713, Shape::Tick, false}, {0x2714, Shape::Tick, false}, {0xfffd, Shape::Nowhere, false}};
constexpr int kSignCount = sizeof kSigns / sizeof *kSigns, kBase = 30;
static_assert(VP_FONT_GLYPHS + kSignCount <= 256, "strips keep a glyph in a byte");

float most(float a, float b) { return a > b ? a : b; }
float least(float a, float b) { return a < b ? a : b; }
float from_line(float x, float y, float ax, float ay, float bx, float by) {
    const float dx = bx - ax, dy = by - ay, t = ((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy), k = t < 0.f ? 0.f : t > 1.f ? 1.f : t, ex = x - ax - dx * k, ey = y - ay - dy * k;
    return __builtin_sqrtf(ex * ex + ey * ey);
}
float outside(const Sign& s, float x, float y) {  // how far from the sign's ink, less than 0 inside it; x, y: from its middle, in texels
    constexpr float kPen = 1.26f, kReach = 7.6f, kRadius = 9.8f, kHalf = 8.7f, kTip = 10.9f, kFoot = 8.1f, kLean = 0.8676f, kFall = 0.4977f, kBoxW = 4.6f, kBoxH = 8.4f, kThin = 0.8f;
    float d;
    switch (s.shape) {
    case Shape::Cross: return from_line(__builtin_fabsf(x), __builtin_fabsf(y), 0, 0, kReach, kReach) - kPen;
    case Shape::Tick: d = from_line(x, y, -7, 1, -2, 6); return least(d, from_line(x, y, -2, 6, 7, -6)) - kPen;
    case Shape::Nowhere: return __builtin_fabsf(most(__builtin_fabsf(x) - kBoxW, __builtin_fabsf(y - 1.f) - kBoxH) + kThin) - kThin;
    case Shape::Round: d = __builtin_sqrtf(x * x + y * y) - kRadius; break;
    case Shape::Square: d = most(__builtin_fabsf(x), __builtin_fabsf(y)) - kHalf; break;
    default: {
        const float across = s.shape == Shape::Up || s.shape == Shape::Down ? x : y, down = s.shape == Shape::Up ? y : s.shape == Shape::Down ? -y : s.shape == Shape::Left ? x : -x;
        d = most(down - kFoot, kLean * __builtin_fabsf(across) - kFall * (down + kTip));
    }
    }
    return s.full ? d : __builtin_fabsf(d + kPen) - kPen;
}

uint8_t* g_pixels;
FontStats g_stats;

uint8_t* block_at(uint8_t* pixels, uint32_t n) { return pixels + block16_offset(n % kBlocksAcross, n / kBlocksAcross, VP_FONT_ATLAS); }

void upload(uint8_t* pixels) {
    for (uint32_t n = 0; n < VP_FONT_BLOCKS; n++) {
        uint8_t* b = block_at(pixels, n);
        memcpy(b, vp_font_alpha[n], kAlphaBytes);
        memcpy(b + kAlphaBytes, kWhite, sizeof kWhite);
    }
    tex_publish(pixels, static_cast<size_t>(VP_FONT_ATLAS) * VP_FONT_ATLAS);
    g_stats.uploads++;
}

bool still_there(uint8_t* pixels) {
    constexpr uint32_t kProbe = 4 * kBlocksAcross;
    for (uint32_t n = kProbe; n < kProbe + 48; n++)
        if (memcmp(block_at(pixels, n), vp_font_alpha[n], kAlphaBytes) != 0) return false;
    return true;
}

bool is_expected(uint64_t obj) {
    return tex_field<uint16_t>(obj, kTexWidth) == VP_FONT_ATLAS && tex_field<uint16_t>(obj, kTexHeight) == VP_FONT_ATLAS &&
           tex_field<uint8_t>(obj, kTexMips) == 1 && tex_field<uint8_t>(obj, kTexFormat) == kFormatBc3 &&
           tex_field<uint64_t>(obj, kTexPixels) != 0;
}

}

bool font_sync(TexLookup lookup, uint64_t dict, uint32_t tex) {
    g_pixels = nullptr;
    const uint64_t obj = lookup(dict, tex);
    if (obj == 0) {
        g_stats.missing++;
        return false;
    }
    if (!is_expected(obj)) {
        g_stats.rejected++;
        return false;
    }
    uint8_t* pixels = reinterpret_cast<uint8_t*>(tex_field<uint64_t>(obj, kTexPixels));
    if (!still_there(pixels)) upload(pixels);
    g_pixels = pixels;
    return true;
}

bool font_ready() { return g_pixels != nullptr; }
uint8_t font_alpha(int glyph, int x, int y) {
    if (!font_on_sheet(glyph)) return static_cast<uint8_t>(font_ink(glyph, static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f, 1.f) * 255.f + 0.5f);
    x += vp_font_x[glyph], y += vp_font_row[glyph] * VP_FONT_CELL_H;
    uint64_t bits = 0;
    memcpy(&bits, vp_font_alpha[static_cast<uint32_t>(y / 4) * kBlocksAcross + static_cast<uint32_t>(x / 4)] + 2, 6);
    const int k = static_cast<int>(bits >> (3 * (y % 4 * 4 + x % 4)) & 7);
    return static_cast<uint8_t>(k == 0 ? 255 : k == 1 ? 0 : (8 - k) * 255 / 7);
}

GlyphCell font_cell(int glyph) {
    GlyphCell c = {0.f, 0, VP_FONT_CELL_H, VP_FONT_PAD, kBase, VP_FONT_LINE, VP_FONT_EM};
    if (font_on_sheet(glyph)) c.advance = static_cast<float>(vp_font_advance[glyph]) / 64.f, c.w = vp_font_w[glyph];
    else c.w = kSigns[glyph - VP_FONT_GLYPHS].shape == Shape::Nowhere ? 18 : 29, c.advance = static_cast<float>(c.w - 2 * c.pad);
    return c;
}
bool font_on_sheet(int glyph) { return glyph < VP_FONT_GLYPHS; }
float font_ink(int glyph, float x, float y, float pixel) {
    constexpr float kMiddle = 18.5f;
    const GlyphCell c = font_cell(glyph);
    if (x < 0.f || y < 0.f || x > static_cast<float>(c.w) || y > static_cast<float>(c.h)) return 0.f;
    if (!font_on_sheet(glyph)) {
        const float ink = 0.5f - outside(kSigns[glyph - VP_FONT_GLYPHS], x - static_cast<float>(c.w) * 0.5f, y - kMiddle) / pixel;
        return ink < 0.f ? 0.f : ink > 1.f ? 1.f : ink;
    }
    const float u = most(x - 0.5f, 0.f), v = most(y - 0.5f, 0.f);
    const int i = static_cast<int>(u), j = static_cast<int>(v), right = i + 1 < c.w ? i + 1 : i, below = j + 1 < c.h ? j + 1 : j;
    const float p = u - static_cast<float>(i), q = v - static_cast<float>(j);
    const auto at = [&](int tx, int ty) { return static_cast<float>(font_alpha(glyph, tx, ty)); };
    return ((at(i, j) * (1 - p) + at(right, j) * p) * (1 - q) + (at(i, below) * (1 - p) + at(right, below) * p) * q) / 255.f;
}

int font_glyph_at(float u, float v) {
    const float x = u * VP_FONT_ATLAS + 0.5f, y = v * VP_FONT_ATLAS + 0.5f;
    for (int g = 0; g < VP_FONT_GLYPHS; g++) {
        const float left = vp_font_x[g], top = vp_font_row[g] * VP_FONT_CELL_H;
        if (x >= left && x < left + vp_font_w[g] && y >= top && y < top + VP_FONT_CELL_H) return g;
    }
    return -1;
}
uint8_t* font_pixels() { return g_pixels; }

uint32_t text_code(const char** s) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(*s);
    uint32_t code;
    bool seen;
    do {
        if (!(code = *p)) break;
        p++;
        if (code >= 0xc0) {
            const int extra = code >= 0xf0 ? 3 : code >= 0xe0 ? 2 : 1;
            code &= 0x3fu >> extra;
            for (int i = 0; i < extra && (*p & 0xc0) == 0x80; i++, p++) code = code << 6 | (*p & 0x3f);
        }
        const auto within = [code](uint32_t from, uint32_t to) { return code >= from && code <= to; };
        seen = code == '\t' || !(within(0, 0x1f) || within(0x7f, 0x9f) || within(0x300, 0x36f) || within(0x200b, 0x200f) || within(0xfe00, 0xfe0f) || code == 0x2060 || code == 0xfeff);
    } while (!seen);
    *s = reinterpret_cast<const char*>(p);
    return code;
}

int font_glyph(uint32_t code) {
    constexpr uint32_t kHyphen = 0x2011, kMinus = 0x2212, kDash = 0x2013;
    if (code == '\t' || code == 0xa0 || (code >= 0x2000 && code <= 0x200a) || code == 0x202f || code == 0x3000) return 0;
    code = code == kHyphen ? '-' : code == kMinus ? kDash : code;
    if (code >= 0x20 && code < 0x7f) return static_cast<int>(code - 0x20);
    for (int i = 0x7f - 0x20; i < VP_FONT_GLYPHS; i++)
        if (vp_font_code[i] == code) return i;
    int k = 0;
    while (k < kSignCount - 1 && kSigns[k].code != code) k++;
    return VP_FONT_GLYPHS + k;
}
int font_next(const char** s) {
    const uint32_t code = text_code(s);
    return code ? font_glyph(code) : -1;
}

float font_px(float scale, float aspect) { return scale * kLinePerScale / VP_FONT_LINE / aspect; }
float font_scale_of(float size) { return size * VP_FONT_LINE / VP_FONT_EM / kLinePerScale; }
float font_rise(float scale) { return scale * kLinePerScale * VP_FONT_TOP / VP_FONT_LINE; }

float font_place(int glyph, float scale, float aspect, Glyph* out) {
    const GlyphCell c = font_cell(glyph);
    const float px = font_px(scale, aspect), w = static_cast<float>(c.w);
    *out = {-static_cast<float>(VP_FONT_PAD) * px, w * px, font_rise(scale), scale * kLinePerScale * VP_FONT_CELL_H / VP_FONT_LINE, 0.f, 0.f, 0.f, 0.f};
    if (font_on_sheet(glyph)) {
        const float x0 = vp_font_x[glyph], y0 = vp_font_row[glyph] * VP_FONT_CELL_H;
        out->u0 = x0 / VP_FONT_ATLAS, out->v0 = y0 / VP_FONT_ATLAS, out->u1 = (x0 + w) / VP_FONT_ATLAS, out->v1 = (y0 + VP_FONT_CELL_H) / VP_FONT_ATLAS;
    }
    return c.advance * px;
}

float font_width(const char* s, float scale, float aspect) {
    float w = 0.f;
    Glyph unused;
    for (int g = font_next(&s); g >= 0; g = font_next(&s)) w += font_place(g, scale, aspect, &unused);
    return w;
}

FontStats font_stats() { return g_stats; }

void font_reset() {
    g_pixels = nullptr;
    memset(&g_stats, 0, sizeof g_stats);
}

}
}
