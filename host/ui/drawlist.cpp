#include "drawlist.h"

#include <string.h>

namespace vp {
namespace ui {
namespace {

constexpr uint32_t kItem = 0x50, kRectAt = 0xc, kRectSize = 16;
constexpr uint32_t kPassAt = 0x34, kPassFlag = 0x20, kPassBeforeHud = 2;

DrawList g_list;
bool (*g_below_hud)();
struct Mark { uint32_t at; uint8_t rect[kRectSize]; };
struct { bool there; Mark first, last; } g_ours[2]; // our first and last item in each block. Both: another thread may have put one of its own in front or behind

uint32_t active() { return *reinterpret_cast<const volatile uint32_t*>(g_list.active) & 1; }
uint32_t count_in(uint32_t block) { return *reinterpret_cast<const volatile uint32_t*>(g_list.blocks + uint64_t{block} * g_list.stride + g_list.count_off); }
uint8_t* item(uint32_t block, uint32_t i) { return reinterpret_cast<uint8_t*>(g_list.blocks + uint64_t{block} * g_list.stride + uint64_t{i} * kItem); }
void mark(Mark* m, uint32_t block, uint32_t i) { m->at = i, memcpy(m->rect, item(block, i) + kRectAt, kRectSize); }
bool still(const Mark& m, uint32_t block) { return count_in(block) > m.at && !memcmp(item(block, m.at) + kRectAt, m.rect, kRectSize); }

}

void drawlist_install(const DrawList& list, bool (*below_hud)()) { g_list = list, g_below_hud = below_hud, memset(g_ours, 0, sizeof g_ours); }

uint32_t drawlist_count() { return g_list.blocks ? count_in(active()) : 0; }

bool drawlist_kept() {
    const uint32_t b = g_list.blocks ? active() : 0;
    return g_ours[b].there && still(g_ours[b].last, b) && still(g_ours[b].first, b);
}

void drawlist_painted(uint32_t from) {
    if (!g_list.blocks) return;
    const uint32_t b = active(), n = count_in(b);
    g_ours[b].there = n > from && n <= kDrawItems;
    if (g_ours[b].there) mark(&g_ours[b].first, b, from), mark(&g_ours[b].last, b, n - 1);
}

void drawlist_below(uint32_t from) {
    const uint32_t n = drawlist_count();
    if (n <= from || n > kDrawItems || !g_below_hud || !g_below_hud()) return;
    for (uint32_t i = from; i < n; i++) {
        uint32_t pass;
        memcpy(&pass, item(active(), i) + kPassAt, sizeof pass);
        pass = (pass & kPassFlag) | kPassBeforeHud;
        memcpy(item(active(), i) + kPassAt, &pass, sizeof pass);
    }
}

}
}
