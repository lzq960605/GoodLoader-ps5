#include <math.h>

#include "../../host/core/tuning.h"
#include "vicehook.h"

namespace vp {
namespace pe {
namespace {

// The last mod that set it holds it. A mod is never unloaded while the game runs, so only gravityReset gives it back
constexpr float kNormal = 9.8f, kLowest = 1.6f, kNear = 0.01f;
const void* g_holder;

bool put(const char* what, const void* holder, float strength) {
    if (!tick_thread()) return logf("%s: refused off the script thread", what), false;
    const float before = tuning_gravity();
    if (!tuning_gravity_set(strength)) return logf("%s: the game's gravity is not where it was, it stays as it is", what), false;
    g_holder = holder;
    if (fabsf(before - strength) >= kNear) logf("gravity: %.1f m/s2%s", static_cast<double>(strength), strength == kNormal ? ", the game's own" : "");
    return true;
}
int gravity_set(const void* module, float strength) {
    if (module && strength >= kLowest && strength <= kNormal) return put("gravitySet", module, strength);
    return logf("gravitySet: needs the plugin's module and a strength from %.1f to %.1f", static_cast<double>(kLowest), static_cast<double>(kNormal)), 0;
}
int gravity_reset(const void* module) { return module && module == g_holder && put("gravityReset", nullptr, kNormal); }

const Row kRows[] = {VP_ROW_AS("gravitySet", gravity_set), VP_ROW_AS("gravityReset", gravity_reset), VP_ROW_AS("gravityGet", tuning_gravity)};
bool can(const char*) { return tuning_game().gravity != 0; }
}

const Family kGravityFamily = {table_of(kRows), &can, nullptr};

}
}
