#include "guard.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "../../payload/name.h"
#include "../win32/pcimage.h"
#include "win.h"

extern "C" {
__attribute__((visibility("hidden"))) extern const uint8_t __text_end[];
__attribute__((visibility("hidden"))) extern VpHead g_head;
}

namespace vp {
namespace pe {
namespace {

const Image* g_images[VP_MODS];

void changed(uint32_t mod, uint32_t state) {
    vp_guard.mod[mod - 1].state = state;
    __atomic_add_fetch(&vp_guard.changes, 1, __ATOMIC_RELEASE);
}

}

uint32_t guard_add(const char* file) {
    if (vp_guard.count == VP_MODS) return 0;
    VpMod& m = vp_guard.mod[vp_guard.count];
    strncpy(m.file, file, sizeof m.file - 1);
    changed(++vp_guard.count, VP_MOD_STARTS);
    return vp_guard.count;
}
void guard_image(uint32_t mod, const Image& image) {
    if (mod) g_images[mod - 1] = &image;
}
void guard_loaded(uint32_t mod) {
    if (mod) changed(mod, VP_MOD_LOADED);
}
void guard_failed(uint32_t mod, const char* format, ...) {
    char why[sizeof(VpMod::why)];
    va_list args;
    va_start(args, format);
    vsnprintf(why, sizeof why, format, args);
    va_end(args);
    const Inside in(mod, VP_DOES_START);
    logf("does not run: %s", why);
    if (!mod) return;
    strcpy(vp_guard.mod[mod - 1].why, why);
    changed(mod, VP_MOD_FAILED);
}
void guard_asked() {
    strcpy(vp_guard.note, "it ended the program by itself, with code 0"), vp_guard.culprit = who() & 0xff;
    __atomic_store_n(&vp_guard.crash, VP_CRASH_ASKED, __ATOMIC_RELEASE);
}
uint32_t guard_at(uint64_t address) {
    for (uint32_t i = 0; i < vp_guard.count; i++)
        if (g_images[i] && g_images[i]->holds(address)) return i + 1;
    return 0;
}
bool guard_layer(uint64_t v) { return v - reinterpret_cast<uint64_t>(&g_head) < reinterpret_cast<uint64_t>(__text_end) - reinterpret_cast<uint64_t>(&g_head); }
bool guard_spot(uint64_t v, bool from_stack, Spot* out) {
    if (const uint32_t mod = guard_at(v)) {
        const Image& m = *g_images[mod - 1];
        const uint64_t offset = v - reinterpret_cast<uint64_t>(m.base);
        const FunctionRow* const f = function_at(m, v);
        if (from_stack && (!f || f->begin == offset)) return false;
        const char* const file = vp_guard.mod[mod - 1].file;
        const char* const slash = strrchr(file, '/');
        return *out = {slash ? slash + 1 : file, offset, mod}, true;
    }
    if (guard_layer(v)) return *out = {APP_FILE, v - reinterpret_cast<uint64_t>(&g_head), 0}, true;
    if (v - g_head.game_from < g_head.game_to - g_head.game_from) return *out = {"game", v - g_head.game_from, 0}, true;
    if (pc_holds(v) && pc_page_runs(v)) return *out = {"game.exe", v - pc_base(), 0}, true;
    return false;
}

}
}
