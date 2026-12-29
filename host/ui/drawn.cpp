#include "drawn.h"

#include <string.h>

#include "outside.h"

namespace vp {
namespace ui {
namespace {

struct Drawn { const DrawnKind* kind; int user; uint16_t w, h; uint32_t version; };
struct All { Drawn at[kDrawnMost]; };
Outside<All> g_drawn;
int g_count;

const Drawn* at(int id) {
    id -= kDrawnFirst;
    return id >= 0 && id < __atomic_load_n(&g_count, __ATOMIC_ACQUIRE) ? &g_drawn->at[id] : nullptr;
}
uint16_t pixels(float v) { return static_cast<uint16_t>(v < 1.f ? 1 : v > kCellMost ? kCellMost : static_cast<int>(v + 0.5f)); }

}

int drawn_add(const DrawnKind* kind, int user, int w, int h) {
    if (g_count == kDrawnMost || !kind || w < 1 || h < 1 || w > 65535 || h > 65535) return -1;
    g_drawn->at[g_count] = {kind, user, static_cast<uint16_t>(w), static_cast<uint16_t>(h), 0};
    __atomic_store_n(&g_count, g_count + 1, __ATOMIC_RELEASE);
    return kDrawnFirst + g_count - 1;
}
void drawn_resize(int id, int w, int h) {
    if (Drawn* const d = const_cast<Drawn*>(at(id))) d->w = static_cast<uint16_t>(w), d->h = static_cast<uint16_t>(h);
}
void drawn_changed(int id, int w, int h) {
    drawn_resize(id, w, h);
    if (Drawn* const d = const_cast<Drawn*>(at(id))) __atomic_add_fetch(&d->version, 1, __ATOMIC_RELEASE);
}
bool drawn_is(int id) { return at(id) != nullptr; }
uint32_t drawn_version(int id) { return at(id) ? __atomic_load_n(&at(id)->version, __ATOMIC_ACQUIRE) : 0; }
bool drawn_size(int id, uint16_t* w, uint16_t* h) {
    const Drawn* const d = at(id);
    return d && (*w = d->w, *h = d->h, true);
}

bool drawn_take(int id, const float part[4], float spread, float wide, float high, bool light, ImagePart* out) {
    const Drawn* const d = at(id);
    if (!d || !(wide > 0.f) || !(high > 0.f)) return false;
    DrawnPart asked = {{part[0], part[1], part[2], part[3]}, wide, high};
    if (!(asked.part[2] > 0.f) || !(asked.part[3] > 0.f)) asked.part[0] = asked.part[1] = 0.f, asked.part[2] = d->w, asked.part[3] = d->h;
    DrawnFit fit = {{id, __atomic_load_n(&d->version, __ATOMIC_ACQUIRE), {asked.part[0], asked.part[1], asked.part[2], asked.part[3]}, spread, pixels(wide), pixels(high), 1, light}, 0.f, 0.f, 1.f, 1.f};
    if (d->kind->fit && !d->kind->fit(d->user, asked, &fit)) return false;
    if (!cell_take(fit.key, d->kind->paint, d->user, out)) return false;
    out->x = fit.x, out->y = fit.y, out->w = fit.w, out->h = fit.h;
    return true;
}

void drawn_reset() { g_count = 0; }

}
}
