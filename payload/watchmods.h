#pragma once
/* Crash guard. The game cannot tell anybody any more when it dies, so this side reads what it says about itself (struct VpGuard) all the time.
   - A note names a mod, or a mod has ended the game by itself within EARLY_MS after the mods were started: that mod is switched off (crashed).
   - No note, within EARLY_MS, and the game was not closed by hand: the mod that ran last is suspected. The second time it is switched off.
   - A note that names nobody, or nothing that names a mod: no mod answers for that. After the second time within EARLY_MS the game starts without mods, until it has run that long.
   - A game that lives longer, or is closed by hand, wipes the slate.
   A crash and the console's own "Close game" both end with signal 9, about as long after the last drawing (seen 28 Dec 2026). What tells them apart: who closes a game opens the console's
   menu first, and the game hears from the console that its picture is covered (vp_blob_status in payload/blob/blob.cpp). */
#include <signal.h>
#include <sys/event.h>
#include <sys/wait.h>
#include "gamemem.h"
#include "modlist.h"

#ifndef SUSPECTS_PATH
#define SUSPECTS_PATH DATA_HOME "/suspects.txt"
#endif
#define EARLY_MS 60000
#define STILL_MS 3000   /* longer without a drawing: it stands still */
#define COVERED_MS 5000 /* closed by hand: so long ago the console's menu may have been open for the last time */
#define NOBODY "/nobody" /* in suspects.txt: ends that name no mod. No mod's name has a slash */
#define BARE_AFTER 2
#define LIVES_FRAMES 120 /* drawn after a note, and that long after it: the game went on, somebody dealt with that fault */
#define LIVES_MS 10000

static struct Run {
    int pid, events;
    uint64_t at, started, moved, noted_at; /* at: of VpGuard, 0 = a run without mods */
    uint64_t covered_from, covered_at;      /* the last time the console's menu was open; 0 = never */
    uint32_t noted_beat;
    int noted, late, news, covered;
    struct VpGuard seen;
} g_run = {.events = -1};

static void watch_begin(int pid, uint64_t base, uint64_t now) {
    if (g_run.events >= 0) close(g_run.events);
    memset(&g_run, 0, sizeof g_run);
    if (!base || mem_read(pid, base + offsetof(struct VpHead, guard), &g_run.at, sizeof g_run.at)) g_run.at = 0;
    if (g_run.at && mem_read(pid, g_run.at + offsetof(struct VpGuard, covered), &g_run.seen.covered, sizeof g_run.seen.covered)) g_run.seen.covered = 0; /* what was before the mods does not count */
    g_run.pid = pid, g_run.started = g_run.moved = now;
    struct kevent e;
    EV_SET(&e, pid, EVFILT_PROC, EV_ADD, NOTE_EXIT, 0, 0);
    if ((g_run.events = kqueue()) >= 0 && kevent(g_run.events, &e, 1, 0, 0, 0)) close(g_run.events), g_run.events = -1;
}

#ifndef run_status
/* how the process ended, as wait() would say it; -1 = not known */
static int run_status(void) {
    const struct timespec wait = {.tv_sec = 1};
    struct kevent e;
    return g_run.events >= 0 && kevent(g_run.events, 0, 0, &e, 1, &wait) == 1 && e.fflags & NOTE_EXIT ? (int)e.data : -1;
}
#endif

static const char* does_text(uint32_t who) {
    static const char* const kDoes[] = {"starting", "in its script", "in a thread of its own", "in its turn", "handling a key", "handling an event", "drawing", "in a hook", "in a sound callback"};
    return who >> 8 < sizeof kDoes / sizeof *kDoes ? kDoes[who >> 8] : "at work";
}
static struct Mod* mod_of_row(uint32_t who) {
    const uint32_t n = who & 0xff;
    return n && n <= VP_MODS ? mod_of_code(g_run.seen.mod[n - 1].file) : 0;
}

static void mod_crashed(struct Mod* m, const char* did, const char* what) {
    char remark[CFG_REMARK], day[24] = "";
    const time_t now = time(0);
    struct tm t = {0};
    localtime_r(&now, &t);
    strftime(day, sizeof day, "%Y-%m-%d %H:%M", &t);
    snprintf(remark, sizeof remark, "%s, %s", day, what);
    mod_set(m, MOD_IS_CRASHED, "%s", remark);
    switches_read(); /* somebody may have changed it since the start of the game */
    const char* const unwritten = cfg_set(&g_mods.switches, m->name, "crashed", remark) ? "no memory" : switches_write();
    if (unwritten) switches_remember(m->name, remark);
    say_for(m->name, "%s: %s. %s", did, what, unwritten ? "It stays off as long as " APP_NAME " runs, and no longer: switches.cfg could not be written" : "It is switched off (crashed) in switches.cfg; to try it again write on there");
    if (unwritten) notice("%s %s. It is off only until " APP_NAME " is started again: " SWITCHES_PATH " could not be written (%s).\nTake the mod out of its folder, or make room and write \"%s = off\" there", m->name, did, unwritten, m->name);
    else notice("%s %s and is switched off now.\nTo try it again, switch it on in " SWITCHES_PATH, m->name, did);
}

/* Ends of the game shortly after its start since the last run that went well: by mod, and under NOBODY. In memory too: on a full disk they have to count as well */
static struct Cfg g_suspects;
static int suspected(const char* name) {
    static int known;
    struct CfgLine l;
    if (!known) known = 1, cfg_load(&g_suspects, SUSPECTS_PATH);
    return cfg_get(&g_suspects, name, &l) ? atoi(l.value) : 0;
}
static void suspect(const char* name, int times) {
    char n[12];
    snprintf(n, sizeof n, "%d", times);
    if (!cfg_set(&g_suspects, name, n, 0)) cfg_save(&g_suspects, SUSPECTS_PATH);
}
static void suspects_clear(void) { suspected(NOBODY), cfg_free(&g_suspects), unlink(SUSPECTS_PATH); }

static void mod_suspected(struct Mod* m, uint32_t who, unsigned seconds) {
    const int before = suspected(m->name);
    mod_set(m, m->is, "suspected: the game ended %u s after the mods were started, and this mod ran last", seconds);
    say_for(m->name, "suspected: the game ended %u s after the mods were started and nothing names a mod; this one ran last (%s)%s", seconds, does_text(who),
            before ? ", and it is not the first time" : ". It stays on; if that happens again at the next start, it is switched off");
    if (before) mod_crashed(m, "closed the game", "the game ended twice shortly after its start, this mod ran last");
    suspect(m->name, !before);
}
/* The game ends early and nobody can say why: is its next start one without mods? Then every mod says so, and when that is over they say so no longer. Answers how many wait */
static int mods_wait(void) {
    static const char kWhy[] = "waits: the game closed twice within a minute and nothing names a mod. Back at the next start after a minute of play without mods";
    const int bare = suspected(NOBODY) >= BARE_AFTER;
    int waiting = 0;
    for (int i = 0; i < g_mods.count; i++) {
        struct Mod* const m = &g_mods.list[i];
        if (m->is != MOD_IS_ON || !m->shown) continue;
        if (bare) waiting++, mod_set(m, MOD_IS_ON, "%s", kWhy);
        else if (!strcmp(m->why, kWhy)) *m->why = 0;
    }
    return waiting;
}
static void run_lives(uint64_t now) {
    if (g_run.late || now - g_run.started < EARLY_MS) return;
    g_run.late = 1, suspects_clear();
    if (!g_run.at) mods_wait(), state_write();
}

/* New numbers of what each mod takes of a frame, every 10 s: for state.txt, and a line when it is much or not what it was */
static void watch_costs(const struct VpGuard* g) {
    enum { MUCH = 5000, CHANGE = 2000 };
    static uint32_t told;
    static const char* const kIn[] = {"texts", "memory queries", "faults"};
    struct { const char* name; uint32_t us; } part[VP_MODS + 1] = {{APP_NAME, g->cost_ours}};
    int parts = 1;
    uint32_t sum = g->cost_ours;
    for (int i = 0; i < g_mods.count; i++) g_mods.list[i].us = 0;
    for (uint32_t i = 0; i < g->count && i < VP_MODS; i++) {
        struct Mod* const m = mod_of_code(g->mod[i].file);
        if (m) m->us += g->cost[i];
        sum += g->cost[i];
    }
    for (int i = 0; i < g_mods.count && parts <= VP_MODS; i++) if (g_mods.list[i].us >= 50) part[parts].name = g_mods.list[i].name, part[parts++].us = g_mods.list[i].us;
    g_mods.costs = g_run.news = 1;
    if (sum < MUCH && (sum > told ? sum - told : told - sum) < CHANGE) return;
    told = sum;
    char line[SAY_LINE];
    int n = snprintf(line, sizeof line, "mods: %u.%u ms a frame:", sum / 1000, sum / 100 % 10);
    for (int left = parts; left; left--) {
        int most = 0;
        for (int i = 1; i < parts; i++) if (part[i].us > part[most].us) most = i;
        if (n < (int)sizeof line) n += snprintf(line + n, sizeof line - (size_t)n, "%s %s %u.%u", left == parts ? "" : ",", part[most].name, part[most].us / 1000, part[most].us / 100 % 10);
        part[most].us = 0;
    }
    for (int i = 0; i < 3; i++) if (g->cost_in[i] >= 100 && n < (int)sizeof line) n += snprintf(line + n, sizeof line - (size_t)n, "; %s %u.%u of it", kIn[i], g->cost_in[i] / 1000, g->cost_in[i] / 100 % 10);
    say_for(0, "%s", line);
}

/* one look; 1 = something is waiting in the log ring that must be read now */
static int watch_look(int pid, uint64_t now) {
    enum { FRONT = offsetof(struct VpGuard, note) };
    struct VpGuard g;
    if (g_run.pid != pid) return 0;
    if (!g_run.at) { run_lives(now); return 0; }
    if (mem_read(pid, g_run.at, &g, FRONT)) return 0;
    const struct VpGuard* const was = &g_run.seen;
    if (g.beat < was->beat || g.changes < was->changes) return 0; /* both only grow: the game is gone, and what we know of it stays */
    if (g.beat != was->beat) g_run.moved = now;
    if (g.asks != was->asks) g_run.covered = g.covered != was->covered; /* the last answer counts, however long ago it was: a game in the background may stand still altogether */
    if (g.covered != was->covered) {
        if (!g_run.covered_at || now - g_run.covered_at > COVERED_MS) g_run.covered_from = now;
        g_run.covered_at = now;
    }
    run_lives(now);
    if (g_run.noted && g.beat - g_run.noted_beat > LIVES_FRAMES && now - g_run.noted_at > LIVES_MS) {
        const uint32_t none = VP_CRASH_NONE;
        g_run.noted = 0, say_for(0, "the game goes on after that note: nobody is switched off");
        mem_write(pid, g_run.at + offsetof(struct VpGuard, crash), &none, sizeof none);
    }
    const int news = g.changes != was->changes, note = g.crash == VP_CRASH_NOTED || g.crash == VP_CRASH_ASKED, costs = g.costs != was->costs;
    memcpy(&g_run.seen, &g, FRONT);
    if ((news || note) && !mem_read(pid, g_run.at + FRONT, &g.note, sizeof g - FRONT)) memcpy(&g_run.seen.note, &g.note, sizeof g - FRONT);
    if (news) mods_take(&g_run.seen), g_run.news = 1;
    if (costs) watch_costs(&g_run.seen);
    return note;
}
static void watch_save(void) {
    if (g_run.news) g_run.news = 0, state_write();
}
/* the note is in the log now: the game need not wait any longer */
static void watch_taken(int pid, uint64_t now) {
    const uint32_t taken = VP_CRASH_TAKEN;
    g_run.noted = (int)g_run.seen.crash, g_run.noted_beat = g_run.seen.beat, g_run.noted_at = now;
    g_run.seen.note[sizeof g_run.seen.note - 1] = 0;
    mem_write(pid, g_run.at + offsetof(struct VpGuard, crash), &taken, sizeof taken);
}

/* closed from the console's own menu? */
static int run_by_hand(uint64_t now) {
    if (!g_run.at) return 0;
    if (!g_run.seen.asks) return now - g_run.moved > STILL_MS; /* the game has not asked the console anything: all we know is that it stands still for that menu, and hardly before a crash */
    if (!g_run.covered && (!g_run.covered_at || now - g_run.covered_at > COVERED_MS)) return 0;
    return g_run.covered_from <= g_run.moved + STILL_MS; /* else it hung before the menu was opened, and that is why it was closed */
}

enum RunEnd { RUN_CLEAN, RUN_CRASHED, RUN_SUSPECT, RUN_UNKNOWN };
/* noted: the note's VP_CRASH_, 0 = none; culprit: it names a mod; early: within EARLY_MS; status: as from wait(), -1 = not known; ran: it is known which mod ran last */
static enum RunEnd run_judge(int noted, int culprit, int early, int status, int by_hand, int ran) {
    const int ended = status < 0 ? SIGKILL : WIFSIGNALED(status) ? WTERMSIG(status) : 0; /* 0: it left by itself */
    if (noted == VP_CRASH_ASKED && !early) return RUN_CLEAN;
    if (noted && culprit) return RUN_CRASHED;
    if (noted) return RUN_UNKNOWN;
    if (!ended || ended == SIGTERM || (ended == SIGKILL && by_hand)) return RUN_CLEAN;
    return early && ran ? RUN_SUSPECT : RUN_UNKNOWN;
}
static int g_ended_well; /* the last run */
static void watch_end(uint64_t now) {
    if (!g_run.pid) return;
    const int status = run_status(), by_hand = run_by_hand(now), early = now - g_run.started < EARLY_MS;
    const uint32_t last = g_run.seen.now ? g_run.seen.now : g_run.seen.last;
    const unsigned seconds = (unsigned)((now - g_run.started) / 1000);
    struct Mod *const culprit = mod_of_row(g_run.seen.culprit), *const suspect_one = mod_of_row(last);
    const enum RunEnd end = run_judge(g_run.noted, culprit != 0, early, status, by_hand, suspect_one != 0);
    char how[32] = "how is not known";
    if (status >= 0) snprintf(how, sizeof how, WIFEXITED(status) ? "exit %d" : "signal %d", WIFEXITED(status) ? WEXITSTATUS(status) : WTERMSIG(status));
    if (g_run.at) say_for(0, "the game ended %u s after the mods were started: %s, last drawing %u ms before%s, %s", seconds, how, (unsigned)(now - g_run.moved),
                          !g_run.seen.asks ? ", and it has never asked whether it is covered" : by_hand ? ", under the console's own menu" : "",
                          end == RUN_CLEAN ? "a clean end" : end == RUN_CRASHED ? "a mod is named" : "no mod is named");
    else say_for(0, "the game ended %u s after it was left without mods: %s", seconds, how);
    if (end == RUN_CRASHED) mod_crashed(culprit, g_run.noted == VP_CRASH_ASKED ? "ended the game by itself" : "closed the game", g_run.seen.note);
    if (end == RUN_SUSPECT) mod_suspected(suspect_one, last, seconds);
    if (end == RUN_UNKNOWN && early && g_run.at) suspect(NOBODY, suspected(NOBODY) + 1), say_for(0, suspected(NOBODY) < BARE_AFTER ? "if the game ends like that once more, it is started without mods" : "not for the first time: the next start is without mods");
    if (end == RUN_CLEAN || !early) suspects_clear();
    g_ended_well = end == RUN_CLEAN;
    for (int i = 0; i < g_mods.count; i++) if (g_mods.list[i].is == MOD_IS_LOADED) g_mods.list[i].is = MOD_IS_ON;
    g_mods.costs = 0, mods_wait(), state_write();
    g_run.pid = 0;
}
