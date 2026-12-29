#pragma once
#include <stdint.h>

namespace vp {
namespace ui {

// The game retains the active draw list while paused.
struct DrawList {
    uint64_t blocks, active;
    uint32_t stride, count_off;
};
constexpr uint32_t kDrawItems = 400;

void drawlist_install(const DrawList& list, bool (*below_hud)() = nullptr);
uint32_t drawlist_count();
bool drawlist_kept();                // what we painted into this block is still in it: the game keeps its list, painting again would double everything
void drawlist_painted(uint32_t from); // we have just painted; `from`: how many items there were before
void drawlist_below(uint32_t from);

}
}
