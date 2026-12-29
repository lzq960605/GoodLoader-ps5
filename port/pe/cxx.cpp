// Our C++ library for Windows (port/cxx) lies in this block as a loaded DLL would. It starts when a mod asks for one of its names.
#include "cxx.h"

#include "win.h"

extern "C" {
#define VP_LOCAL __attribute__((visibility("hidden")))
VP_LOCAL extern uint8_t vp_cxx[], vp_cxx_end[];
VP_LOCAL extern const uint32_t vp_cxx_names[]; // how many, then the hash of a name and its place, sorted by the hash (tools/cxxnames.py)
}

namespace vp {
namespace pe {
namespace {

Image g_image;
enum class State { Asleep, Starting, Awake, Broken } g_state;

bool awake() {
    constexpr uint32_t kAttach = 1;
    if (g_state != State::Asleep) return g_state == State::Awake; // what it needs itself it finds in the tables, never here
    g_state = State::Starting;
    const Status s = image_adopt(vp_cxx, g_image.size, &resolve_import, &g_image);
    const bool ok = s == Status::Ok && reinterpret_cast<MsFn<int, void*, uint32_t, void*>>(g_image.entry)(g_image.base, kAttach, nullptr);
    logf("the C++ library for mods: %s", ok ? "ready" : status_name(s));
    return g_state = ok ? State::Awake : State::Broken, ok;
}
uint32_t place_of(const char* name) {
    uint32_t hash = 2166136261u, low = 0, high = vp_cxx_names[0];
    for (; *name; name++) hash = (hash ^ static_cast<uint8_t>(*name)) * 16777619u;
    while (low < high) {
        const uint32_t middle = (low + high) / 2, found = vp_cxx_names[1 + 2 * middle];
        if (found == hash) return vp_cxx_names[2 + 2 * middle];
        found < hash ? low = middle + 1 : high = middle;
    }
    return 0;
}

}

void cxx_announce() {
    g_image.base = vp_cxx, g_image.size = static_cast<uint32_t>(vp_cxx_end - vp_cxx);
    module_add({"msvcp140.dll", "msvcp140.dll", vp_cxx, g_image.size, &g_image, nullptr, true});
}
void* cxx_find(const char* name) {
    const uint32_t at = place_of(name);
    return at && awake() ? vp_cxx + at : nullptr;
}

}
}
