// Pictures that are painted at the size they are shown, by whoever made them: the game's letters and icons (from their outlines), its photos, and the
// large pictures of mods. They have ids like any other picture (images.h); cells.h keeps what was painted.
#pragma once
#include <stdint.h>

#include "bc7.h"
#include "cells.h"

namespace vp {
namespace ui {

constexpr int kDrawnFirst = 1 << 21, kDrawnMost = 4096;

struct DrawnPart {
    float part[4];             // x, y, w, h in the picture's pixels
    float wide, high;          // the pixels it covers on the screen
};
struct DrawnFit {
    CellKey key;               // part, w, h and edge: what is painted (the part itself, at its size on the screen, unless the kind says otherwise)
    float x, y, w, h;          // where that lies in the place it is drawn at (0, 0, 1, 1: all of it)
};
struct DrawnKind {
    bool (*fit)(int user, const DrawnPart& asked, DrawnFit* fit);  // false: nothing to show (yet). None: any size
    CellPaint paint;
};

int drawn_add(const DrawnKind* kind, int user, int w, int h);
void drawn_resize(int id, int w, int h);
void drawn_changed(int id, int w, int h);  // other pixels: what was painted of it is old
bool drawn_is(int id);
uint32_t drawn_version(int id);
bool drawn_size(int id, uint16_t* w, uint16_t* h);
bool drawn_take(int id, const float part[4], float spread, float wide, float high, bool light, ImagePart* out);

inline uint32_t light_of(uint32_t p) {
    const uint32_t r = p >> 16 & 255, g = p >> 8 & 255, b = p & 255, top = r > g ? (r > b ? r : b) : (g > b ? g : b);
    return top << 24 | (p & 0xffffffu);
}
// The blocks of a cell from its pixels: PIXEL(x, y) gives one, its colour times its opacity (0, 0: the first of the part; -1 and w, h: the edge round it)
template <class Pixel> void blocks_by(const CellKey& key, uint8_t* blocks, Pixel pixel) {
    const int edge = static_cast<int>(key.edge), w = key.w + edge, h = key.h + edge;
    for (int y = -edge; y < h; y += 4)
        for (int x = -edge; x < w; x += 4, blocks += 16) {
            uint32_t p[16];
            for (int i = 0; i < 16; i++) {
                const int u = x + i % 4 < w ? x + i % 4 : w - 1, v = y + i / 4 < h ? y + i / 4 : h - 1;
                p[i] = key.light ? light_of(pixel(u, v)) : pixel(u, v);
            }
            bc7_encode(p, blocks);
        }
}

void drawn_reset();

}
}
