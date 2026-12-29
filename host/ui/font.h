#pragma once
#include <stddef.h>
#include <stdint.h>

namespace vp {
namespace ui {

constexpr float kLinePerScale = 0.085f;

using TexLookup = uint64_t (*)(uint64_t dict, uint32_t tex);

bool font_sync(TexLookup lookup, uint64_t dict, uint32_t tex);
bool font_ready();
uint8_t* font_pixels();
uint8_t font_alpha(int glyph, int x, int y);
int font_glyph_at(float u, float v);
struct GlyphCell { float advance; int w, h, pad, base, line, em; };  // texels: a glyph's place on the sheet, PAD of it empty at each side, its letter stands on BASE; LINE, EM: how high a line and the size are
GlyphCell font_cell(int glyph);

struct Glyph {
    float x, w;
    float y, h;
    float u0, v0, u1, v1;
};

uint32_t text_code(const char** s);  // the next letter of UTF-8 text, 0 at its end; what nobody sees (joiners, control characters) is passed over
int font_glyph(uint32_t code);       // a letter our font lacks is a sign of ours, or an empty box
bool font_on_sheet(int glyph);       // false: a sign, drawn from a cell (glyph_cell, faces.h)
float font_ink(int glyph, float x, float y, float pixel);  // 0 to 1 at that texel, for pixels that large
int font_next(const char** s);
float font_place(int glyph, float scale, float aspect, Glyph* out);
float font_width(const char* s, float scale, float aspect);
float font_px(float scale, float aspect);
float font_scale_of(float size);
float font_rise(float scale);

struct FontStats {
    uint64_t uploads;
    uint64_t missing;
    uint64_t rejected;
};
FontStats font_stats();
void font_reset();

}
}
