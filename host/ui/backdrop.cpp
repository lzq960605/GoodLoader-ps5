#include "backdrop.h"

#include <string.h>

#include "gamepics.h"
#include "own_tex.h"

namespace vp {
namespace ui {
namespace {

constexpr uint32_t kTexture = 8, kView = 0x28, kUntilMade = 4, kUntilLetGo = 60;
uint32_t g_frame, g_used, g_since;
bool g_held;

template <class T> T at(uint64_t p) { T v; memcpy(&v, reinterpret_cast<const void*>(p), sizeof v); return v; }
bool pointer(uint64_t p) { return p >= 0x10000 && !(p >> 47) && p % 8 == 0; }
int32_t* users() { return reinterpret_cast<int32_t*>(gamepics().blur_users); }

}

bool backdrop_part(float x, float y, float w, float h, ImagePart* out) {
    if (!gamepics().blur_users || !gamepics().blur || !own_tex_ready()) return false;
    g_used = g_frame;
    if (!g_held) {  // the game makes it only while one of its panels counts itself here
        const bool made = __atomic_fetch_add(users(), 1, __ATOMIC_ACQ_REL) > 0;
        g_held = true, g_since = made ? g_frame - kUntilMade : g_frame;
    }
    const uint64_t target = at<uint64_t>(gamepics().blur), texture = pointer(target) ? at<uint64_t>(target + kTexture) : 0;
    const float x0 = x > 0.f ? x : 0.f, y0 = y > 0.f ? y : 0.f, x1 = x + w < 1.f ? x + w : 1.f, y1 = y + h < 1.f ? y + h : 1.f;
    if (g_frame - g_since < kUntilMade || !pointer(texture) || !pointer(at<uint64_t>(texture + kView)) || x1 <= x0 || y1 <= y0) return false;
    own_tex_point(kOwnBlur, texture);
    *out = {own_tex(kOwnBlur), {x0, y0, x1, y1}, (x0 - x) / w, (y0 - y) / h, (x1 - x0) / w, (y1 - y0) / h, 1.f};
    return true;
}

void backdrop_frame() {
    g_frame++;
    if (g_held && g_frame - g_used > kUntilLetGo) g_held = false, __atomic_fetch_sub(users(), 1, __ATOMIC_ACQ_REL);
}

}
}
