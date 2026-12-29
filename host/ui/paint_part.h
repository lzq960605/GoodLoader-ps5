#pragma once
#include <stddef.h>
#include <stdint.h>

#include "drawn.h"

namespace vp {
namespace ui {

inline int least(int a, int b) { return a < b ? a : b; }
inline int most(int a, int b) { return a > b ? a : b; }
inline float within(float v, float low, float high) { return v < low ? low : v > high ? high : v; }

struct Sum {
    uint32_t c[4] = {}, n = 0;
    void add(uint32_t p) {
        for (int i = 0; i < 4; i++) c[i] += p >> (8 * i) & 255;
        n++;
    }
    uint32_t mean() const {
        uint32_t p = 0;
        for (int i = 0; n && i < 4; i++) p |= (c[i] + n / 2) / n << (8 * i);
        return p;
    }
};

// A part of a picture of W x H pixels as AT(x, y) gives them: made smaller by the mean of what falls on one pixel, or, when it is a distance
// field, made sharp at its size (half the field is the edge; ViceHook's own step, one pixel wide)
template <class At> void paint_part(const CellKey& key, uint8_t* blocks, int w, int h, float step, At at) {
    const float x0 = key.part[0] / step, y0 = key.part[1] / step, wide = key.part[2] / step, high = key.part[3] / step, ux = wide / key.w, uy = high / key.h;
    if (key.spread > 0.f) {
        const float edge = (ux > uy ? ux : uy) / (2.f * key.spread / step), left = most(0, static_cast<int>(x0)), top = most(0, static_cast<int>(y0));
        const float right = within(x0 + wide - 1.f, left, static_cast<float>(w - 1)), bottom = within(y0 + high - 1.f, top, static_cast<float>(h - 1));
        return blocks_by(key, blocks, [&](int x, int y) -> uint32_t {
            const float fx = within(x0 + (static_cast<float>(x) + 0.5f) * ux - 0.5f, left, right), fy = within(y0 + (static_cast<float>(y) + 0.5f) * uy - 0.5f, top, bottom);
            const int ix = static_cast<int>(fx), iy = static_cast<int>(fy), jx = least(ix + 1, w - 1), jy = least(iy + 1, h - 1);
            const float tx = fx - static_cast<float>(ix), ty = fy - static_cast<float>(iy);
            const auto field = [&](int u, int v) { return static_cast<float>(at(u, v) >> 24) / 255.f; };
            const float f = (field(ix, iy) * (1 - tx) + field(jx, iy) * tx) * (1 - ty) + (field(ix, jy) * (1 - tx) + field(jx, jy) * tx) * ty;
            const float c = within((f - 0.5f) / edge + 0.5f, 0.f, 1.f);
            const uint32_t a = static_cast<uint32_t>(c * c * (3 - 2 * c) * 255.f + 0.5f);
            return a << 24 | a << 16 | a << 8 | a;
        });
    }
    blocks_by(key, blocks, [&](int x, int y) -> uint32_t {
        const int left = most(0, static_cast<int>(x0 + static_cast<float>(x) * ux)), top = most(0, static_cast<int>(y0 + static_cast<float>(y) * uy));
        const int right = least(w, most(left + 1, static_cast<int>(x0 + static_cast<float>(x + 1) * ux))), bottom = least(h, most(top + 1, static_cast<int>(y0 + static_cast<float>(y + 1) * uy)));
        Sum sum;
        for (int v = top; v < bottom; v++)
            for (int u = left; u < right; u++) sum.add(at(u, v));
        return sum.mean();
    });
}

}
}
