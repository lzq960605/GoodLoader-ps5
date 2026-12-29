#include "vicehook.h"

namespace vp {
namespace pe {
namespace {

int64_t no() { return 0; }

void* pattern_find(const char*, int* count) {
    if (count) *count = 0;
    return nullptr;
}

constexpr int kKeptJobs = 256, kNoJob = -2, kFailed = -1;
constexpr char kNoRpf[] = "rpf mods can't be installed on PS5: the game's files can't be rebuilt here";
int g_jobs;
int rpf_job() { return ++g_jobs; }
bool rpf_there(int job) { return job > 0 && job <= g_jobs && job > g_jobs - kKeptJobs; }
int rpf_state(int job) { return rpf_there(job) ? kFailed : kNoJob; }
int rpf_output(int job, char* out, int cap) { return rpf_there(job) ? give_text(kNoRpf, out, cap) : -1; }
int rpf_info(char* out, int cap) { return give_text(kNoRpf, out, cap); }

// The game saves when it wants to: a save that a mod puts off is made later or never, and that costs the player's progress. ViceHook has this answer itself, for "neither native could be hooked".
uint32_t hold_saves(uint32_t ms) {
    static bool told;
    if (ms && !told) told = true, logf("holdGameSaves: refused, nothing here holds the game's saves back");
    return ~0u;
}

const Row kRows[] = {
    VP_ROW_AS("hookInstall", no), VP_ROW_AS("hookRemove", no), VP_ROW_AS("patternFind", pattern_find),
    VP_ROW_AS("holdGameSaves", hold_saves), VP_ROW_AS("dropHeldSaves", no),
    VP_ROW_AS("rpfModInstall", rpf_job), VP_ROW_AS("rpfModUninstall", rpf_job), VP_ROW_AS("rpfModList", rpf_job),
    VP_ROW_AS("rpfModJobState", rpf_state), VP_ROW_AS("rpfModJobOutput", rpf_output), VP_ROW_AS("rpfModInfo", rpf_info),
};
}

const Family kAbsentFamily = {table_of(kRows), &cannot, nullptr};

}
}
