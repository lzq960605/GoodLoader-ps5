#include "pixels.h"

#include <string.h>

#include "assets.h"
#include "drawn.h"
#include "made_images.h"
#include "paint_part.h"

namespace vp {
namespace ui {
namespace {

constexpr size_t kBudget = 32u << 20;
constexpr int kLongest = 2048;

struct Kept { uint32_t* px; size_t room; int w, h, step, id; };
Kept g_kept[kPixelsMost];
int g_count;
size_t g_used;
int g_fields[kMadeMost];

bool fit_kept(int user, const DrawnPart& asked, DrawnFit* fit) {
    CellKey& key = fit->key;
    if (key.spread > 0.f) return true;
    const float step = static_cast<float>(g_kept[user].step), w = asked.part[2] / step, h = asked.part[3] / step;
    if (key.w > w) key.w = static_cast<uint16_t>(most(1, static_cast<int>(w)));
    if (key.h > h) key.h = static_cast<uint16_t>(most(1, static_cast<int>(h)));
    key.edge = 0;
    return true;
}
bool paint_kept(int user, const CellKey& key, uint8_t* blocks) {
    const Kept& k = g_kept[user];
    return !blocks || (paint_part(key, blocks, k.w, k.h, static_cast<float>(k.step), [&](int x, int y) { return k.px[static_cast<size_t>(y) * static_cast<size_t>(k.w) + static_cast<size_t>(x)]; }), true);
}
const DrawnKind kKept = {&fit_kept, &paint_kept};

bool fit_field(int user, const DrawnPart&, DrawnFit* fit) {
    Made m;
    return made_find(user, &m) && (fit->key.version = m.version, true);
}
bool paint_field(int user, const CellKey& key, uint8_t* blocks) {
    Made m;
    if (!made_find(user, &m) || !blocks) return made_find(user, &m);
    const int w = m.entry.w, h = m.entry.h, across = (w + 3) / 4;
    int had = -1;
    uint32_t px[16];
    const auto at = [&](int x, int y) {
        const int n = y / 4 * across + x / 4;
        if (n != had) bc7_decode(m.body + sizeof(CutoutHead) + static_cast<size_t>(n) * 16, px), had = n;
        return px[y % 4 * 4 + x % 4];
    };
    return paint_part(key, blocks, w, h, static_cast<float>(m.w) / static_cast<float>(w), at), true;
}
const DrawnKind kField = {&fit_field, &paint_field};

}

int pixels_put(int id, const uint32_t* px, int w, int h, void* (*take)(size_t), void (*give)(void*)) {
    int at = 0;
    while (at < g_count && g_kept[at].id != id) at++;
    if (!px || w < 1 || h < 1 || w > kMadeLargest || h > kMadeLargest || at == kPixelsMost || (id >= 0 && at == g_count)) return -1;
    Kept& k = g_kept[at];
    const int step = (most(w, h) + kLongest - 1) / kLongest, kw = most(1, w / step), kh = most(1, h / step);
    const size_t need = static_cast<size_t>(kw) * static_cast<size_t>(kh) * 4;
    if (need > k.room) {
        uint32_t* const room = g_used - k.room + need <= kBudget ? static_cast<uint32_t*>(take(need)) : nullptr;
        if (!room) return -1;
        if (k.px) give(k.px);
        g_used += need - k.room, k.px = room, k.room = need;
    }
    if (step == 1) memcpy(k.px, px, need);
    for (int y = 0; step > 1 && y < kh; y++)
        for (int x = 0; x < kw; x++) {
            Sum sum;
            for (int v = 0; v < step; v++)
                for (int u = 0; u < step; u++) sum.add(px[static_cast<size_t>(y * step + v) * static_cast<size_t>(w) + static_cast<size_t>(x * step + u)]);
            k.px[static_cast<size_t>(y) * static_cast<size_t>(kw) + static_cast<size_t>(x)] = sum.mean();
        }
    k.w = kw, k.h = kh, k.step = step;
    if (id >= 0) return drawn_changed(id, w, h), id;
    if ((k.id = drawn_add(&kKept, at, w, h)) >= 0) g_count++;
    return k.id;
}

int pixels_field(int made) {
    Made m;
    const int at = made - kMadeFirst;
    if (at < 0 || at >= kMadeMost || !made_find(made, &m)) return -1;
    if (!g_fields[at]) g_fields[at] = drawn_add(&kField, made, m.w, m.h);
    if (g_fields[at] > 0) drawn_resize(g_fields[at], m.w, m.h);
    return g_fields[at];
}

void pixels_reset() { memset(static_cast<void*>(g_kept), 0, sizeof g_kept), memset(g_fields, 0, sizeof g_fields), g_count = 0, g_used = 0; }

}
}
