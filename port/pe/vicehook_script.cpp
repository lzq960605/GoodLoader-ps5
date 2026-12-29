#include "../../host/core/scripts.h"
#include "host_loader.h"
#include "vicehook.h"

extern "C" int nativeExists(uint64_t id);

namespace vp {
namespace pe {
namespace {

// The places a mod knows in the scripts are those of the PC's 1.0.2.1: the same scripts as on the console's 01.002.001,
// in every later version they moved.
constexpr bool kSameScripts = VP_GAME_NUMBER == 1002001;
constexpr int kMostArgs = 64, kMostResults = 16, kNativeArgs = 16, kNativeResults = 4;

void moved(const char* what) {
    static bool told;
    if (!told) told = true, logf("%s: refused, this version of the game has other scripts than the one the mod's numbers are for", what);
}
bool cells(const uint64_t* args, int argc, int most, const uint64_t* ret, int retc, int most_back) {
    return argc >= 0 && argc <= most && (!argc || args) && retc >= 0 && retc <= most_back && (!retc || ret);
}

int list(uint32_t* ids, uint32_t* names, int cap) { return !tick_thread() || cap < 0 || (cap && !ids) ? -1 : scripts_running(ids, names, cap); }
void* statics(uint32_t id, uint32_t program) { return kSameScripts ? scripts_statics(id, program) : (moved("scriptStatics"), nullptr); }
int call(uint32_t program, uint32_t offset, const uint64_t* args, int argc, uint64_t* ret, int retc) {
    if (!tick_thread() || !cells(args, argc, kMostArgs, ret, retc, kMostResults)) return 0;
    if (!kSameScripts) return moved("scriptFunctionCall"), 0;
    const char* const why = scripts_call(program, offset, args, argc, ret, retc);
    if (why) logf("scriptFunctionCall: 0x%X in %08X: %s", offset, program, why);
    return !why;
}
int native_as(uint32_t id, uint64_t native, const uint64_t* args, int argc, uint64_t* ret, int retc) {
    if (!tick_thread() || !cells(args, argc, kNativeArgs, ret, retc, kNativeResults) || !::nativeExists(native) || !scripts_stand_for(id)) return 0;
    const uint64_t* const r = native_run(native, args, argc);
    scripts_stand_for(0);
    if (retc) memcpy(ret, r, static_cast<size_t>(retc) * sizeof *ret);
    return 1;
}

const Row kRows[] = {
    VP_ROW_AS("scriptList", list), VP_ROW_AS("scriptStatics", statics), VP_ROW_AS("scriptFunctionCall", call), VP_ROW_AS("scriptNativeAs", native_as),
};
bool can(const char* name) { return kSameScripts || !strcmp(name, "scriptList") || !strcmp(name, "scriptNativeAs"); }
}

const Family kScriptFamily = {table_of(kRows), &can, nullptr};

}
}
