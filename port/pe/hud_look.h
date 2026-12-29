#pragma once
#include "../../host/ui/decor.h"
#include "../../host/ui/pad.h"
#include "host_api.h"

namespace vp {
namespace pe {

// The look of our own pages, and how the pad works them.
constexpr uint32_t kWhite = ~0u, kPanel = 0x0A0C12D8, kGold = 0xFFD27AFF, kDim = 0xC8CCD6FF, kChosen = 0xFFFFFFE6, kInk = 0x101216FF;
inline ui::TextStyle look(float size, uint32_t rgba, int align, int fit) {
    ui::TextStyle s = {};
    s.size = sizeof s, s.text_size = size, s.rgba = rgba, s.align = align, s.fit = fit;
    s.shadow_x = s.shadow_y = 0.0015f, s.shadow_rgba = 0xC0;
    return s;
}
struct PadArrows { // a held arrow counts again and again
    uint32_t held = 0, when = 0;
    uint32_t take(uint32_t pad, uint32_t fresh) {
        constexpr uint32_t kFirstMs = 350, kThenMs = 70;
        const uint32_t now = pad & kPadArrows, ms = host_ms();
        if (now != held) return held = now, when = ms + kFirstMs, fresh & kPadArrows;
        if (!now || static_cast<int32_t>(ms - when) < 0) return 0;
        return when = ms + kThenMs, now;
    }
};

bool hud_there(int message);              // a box, tip or toast that still shows
bool hud_drop(int message);
bool hud_picture(int message, int image); // beside the text of a box
// A page over the game and its pause menu; buttons: one per line, up to five, null for one that says Back. Its id, 0 if the texts are not fit for it.
int hud_page(const char* heading, const char* body, const char* buttons = nullptr);
bool hud_page_change(int id, const char* heading, const char* body, const char* buttons); // null: as it is
int hud_page_pressed(int id);             // the button since the last question, 1 to 5, 0 none, -1 no such page
bool hud_page_up(int id);
bool hud_page_close(int id);

}
}
