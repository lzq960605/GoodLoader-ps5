#include "../../host/core/storyflow.h"
#include "vicehook.h"

namespace vp {
namespace pe {
namespace {

// A mod asks these over and over: each reason is told once in a row.
bool tell(const char* name, bool ok) {
    static const char* last = "";
    const char* const why = ok ? "" : storyflow_why();
    if (*why && strcmp(why, last)) logf("%s: %s", name, why);
    return last = why, ok;
}

struct Flow { int running, ticking, busy, nodes; };
int flow_state(Flow* out) {
    StoryFlow now;
    if (!out) return 0;
    *out = {};
    if (!tick_thread() || !tell("getFlowState", storyflow_state(&now))) return 0;
    return *out = {now.running, now.ticking, now.busy, now.nodes}, 1;
}
int set_running(int run) { return tick_thread() && tell("setFlowRunning", storyflow_run(run != 0)); }
int active_nodes(uint32_t* out, int cap) {
    const int n = tick_thread() ? storyflow_nodes(false, out, cap) : -1;
    return tell("getFlowActiveNodes", n >= 0) ? n : -1;
}

constexpr int kMostNodes = 4096;
void hex8(Text& to, uint32_t v) {
    char s[12];
    snprintf(s, sizeof s, "%08X ", v);
    to << s;
}
bool list_nodes(Text& say, bool finished, int most) {
    auto* const ids = static_cast<uint32_t*>(malloc(kMostNodes * sizeof(uint32_t)));
    const int n = ids ? storyflow_nodes(finished, ids, kMostNodes) : -1;
    const int shown = n < most ? n : most;
    if (n < 0) say << storyflow_why();
    if (n >= 0 && finished) say << "finished nodes " << n << "\n";
    for (int i = 0; i < shown && i < kMostNodes; i++) {
        if (i && i % 10 == 0) say << "\n";
        hex8(say, ids[i]);
    }
    if (shown < n) say << "\n(listed " << shown << " of " << n << ": give a larger N)";
    free(ids);
    return n >= 0 && shown == n;
}
bool state_line(Text& say) {
    StoryFlow now;
    if (!storyflow_state(&now)) return say << storyflow_why(), false;
    say << "active nodes " << now.nodes << "  busy " << now.busy << "  IsRunning " << (now.running ? "true" : "false") << "  ticking " << now.ticking;
    return true;
}
// What the PC's console command "flow" answers, as far as it only looks. Handing the story a result, or jumping in it, makes the game save where that leads.
bool flow(Text& say, const char* verb, const char* rest) {
    const auto is = [verb](const char* name) { return !strcasecmp(verb, name); };
    if (!*verb || is("ctl")) return state_line(say);
    if (is("active") || is("finished")) {
        constexpr int kUsual = 300;
        const int n = atoi(rest);
        Text status;
        if (!state_line(status)) return say << status.c(), false;
        if (is("active")) say << status.c() << "\n";
        return list_nodes(say, is("finished"), *rest && n >= 0 ? n : kUsual);
    }
    if (is("arm") && (!*rest || !strcasecmp(rest, "clear"))) return say << "no node armed", true;
    if (is("stop") || is("start")) {
        if (!storyflow_run(is("start"))) return say << storyflow_why(), false;
        return say << (is("start") ? "StartFlow" : "StopFlow") << " done, IsRunning " << (is("start") ? "true" : "false"), true;
    }
    if (is("pass") || is("post") || is("arm") || is("jump")) return say << "refused on PS5: it moves the story on, and the game then saves over the player's own story by itself", false;
    return say << "flow: nothing done, no such command here: " << verb << " (active, finished, ctl, stop, start)", false;
}
int flow_run(const char* line, char* out, int cap) {
    if (!tick_thread()) return give_text("refused: flowRun is for the script thread", out, cap), 0;
    char verb[16] = {};
    const auto blank = [](char c) { return c == ' ' || c == '\t'; };
    const char* s = line ? line : "";
    while (blank(*s)) s++;
    for (size_t n = 0; *s && !blank(*s); s++)
        if (n + 1 < sizeof verb) verb[n++] = *s;
    while (blank(*s)) s++;
    Text say;
    const bool ok = flow(say, verb, s);
    return say.give(out, cap), ok;
}

const Row kRows[] = {
    VP_ROW_AS("flowRun", flow_run), VP_ROW_AS("getFlowState", flow_state), VP_ROW_AS("setFlowRunning", set_running), VP_ROW_AS("getFlowActiveNodes", active_nodes),
};
}

const Family kFlowFamily = {table_of(kRows), nullptr, nullptr};

}
}
