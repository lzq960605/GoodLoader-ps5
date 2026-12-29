// When do the mods get their turn? host/core/game_clock.cpp in a small copy of the game: scripts that run one after the other in every frame, in the loop of their common base, and some of them ask for
// the player's figure now and then. The base asks IS_THREAD_EXIT_REQUESTED twice, and most of a script's own work comes after that (seen on the console, 29 Dec 2026: in 473 to 600 of 600 frames).
// Each frame has to have one turn, under the name of one and the same script, and inside that script whenever it asks for the player: only there things can be made, because the native that makes a car
// looks into the program of the function that is running.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <map>
#include <set>
#include <vector>

#include "../host/core/game_clock.cpp"

// ---- the game
struct Runner { uint64_t table, thread, state, own[2]; };
struct GameScript { int id; double asks; double sleeps; double early = .2; bool base = true; bool alive = true; bool later = false; };
// asks: in how many of its frames it calls PLAYER_PED_ID; sleeps: frames in which it does not run; early: in which its work comes before what the base asks; later: its work comes when all the others have run
static int g_program; // of the function that is running: the number of its script, 0 = the common base
static const uint64_t kTable = 0xA2D0000;
static Runner g_runner{kTable, 0, 1, {}};
alignas(16) static uint8_t g_tls[0x1000];
static std::vector<GameScript*> g_order;
static int32_t g_frame = 1000;
static GameScript* script_now() { return reinterpret_cast<GameScript*>(g_runner.thread); }
static double chance() { return arc4random_uniform(1000000) / 1e6; }
namespace vp {
uint64_t thread_base() { return reinterpret_cast<uint64_t>(g_tls + 0x800); }
void tick_set_clock(ClockFn) {}
bool script_can_make() { return g_program != 0; }
static GateFn g_gate; static void (*g_over)();
void tick_set_gate(GateFn f, void (*over)()) { g_gate = f, g_over = over; }
}
extern "C" uint64_t vp_invoke_aligned(uint64_t fn, void* ctx) { return reinterpret_cast<void (*)(vp::NativeCtx*)>(fn)(static_cast<vp::NativeCtx*>(ctx)), 0; }
static void n_frame(vp::NativeCtx* c) { c->ret[0] = static_cast<uint64_t>(g_frame); }
static void n_time(vp::NativeCtx* c) { c->ret[0] = static_cast<uint64_t>(g_frame) * 33; }
static void n_thread(vp::NativeCtx* c) { c->ret[0] = static_cast<uint64_t>(script_now()->id); }
static void n_active(vp::NativeCtx* c) { c->ret[0] = 0; for (const GameScript* s : g_order) if (s->id == static_cast<int>(c->args[0])) c->ret[0] = s->alive; }
template <class F> static uint64_t va(F* f) { return reinterpret_cast<uint64_t>(f); }

struct TurnOfMods { int32_t frame; int in, as; bool guest; int program; };
static std::vector<TurnOfMods> g_turns;
static bool g_making; // a mod makes something and waits for a turn inside ours
static int g_bad;
#define CHECK(what) ((what) ? void() : void((g_bad++, fprintf(stderr, "line %d: %s\n", __LINE__, #what))))
static void turn_if(bool due, GameScript* in) {
    if (!due) return;
    CHECK(script_now()->alive && vp::clock_stands_in() == (in->id != vp::clock_thread())); // whoever makes something hears of every turn that is not inside the right script
    g_turns.push_back({g_frame, in->id, script_now()->id, vp::clock_stands_in(), g_program});
    if (g_making && vp::clock_stands_in()) vp::clock_keep_next();
    vp::g_over();
    CHECK(script_now() == in && !vp::clock_stands_in()); // everything is given back
}
static bool g_hears_base = true;
static void base_asks(GameScript* s) { if (g_program = 0; s->base && g_hears_base) turn_if(vp::clock_asked(), s); }
static void work(GameScript* s) { for (int i = 0; g_program = s->id, chance() < s->asks && i < 3; i++) turn_if(vp::g_gate(), s); }
static void frame() {
    g_frame++;
    const std::vector<GameScript*> all = g_order;
    for (GameScript* s : all) {
        if (!s->alive || chance() < s->sleeps) continue;
        const bool early = chance() < s->early;
        g_runner.thread = reinterpret_cast<uint64_t>(s), g_runner.own[0] = static_cast<uint64_t>(s->id);
        if (early) work(s);
        base_asks(s), base_asks(s);
        if (!early && !s->later) work(s);
    }
    for (GameScript* s : all)
        if (s->later && s->alive) g_runner.thread = reinterpret_cast<uint64_t>(s), g_runner.own[0] = static_cast<uint64_t>(s->id), work(s);
}
static void run(int frames) { for (int i = 0; i < frames; i++) frame(); }
static void begin(std::vector<GameScript*> scripts) {
    const Runner* const p = &g_runner;
    memcpy(g_tls + 0x800 - 0x180, &p, sizeof p);
    g_order = scripts, g_turns.clear(), g_hears_base = true;
    CHECK(vp::clock_install({va(&n_frame), va(&n_time), va(&n_thread), va(&n_active), kTable}));
    run(100), g_turns.clear(), vp::g_stats = {}; // by then one has been chosen
}
struct Seen { int frames, two, none, as_others, guests, elsewhere, able; };
static Seen look(int32_t from, int id) {
    std::map<int32_t, int> per;
    Seen s{g_frame - from, 0, 0, 0, 0, 0, 0};
    for (const TurnOfMods& t : g_turns) if (t.frame > from) s.two += ++per[t.frame] == 2, s.as_others += t.as != id, s.guests += t.guest, s.elsewhere += t.in != id, s.able += !t.guest && t.program == id;
    s.none = s.frames - static_cast<int>(per.size());
    return s;
}

int main() {
    // as measured on the console on 28 Dec 2026: ours is missing in 8 % of the frames, and in one of eight of those nobody who comes later asks for the player either
    GameScript before[] = {{11, 1, 0}, {12, .5, 0}, {13, 0, 0}}, ours{20, .92 , 0}, after[] = {{31, .5, 0}, {32, .5, 0}, {33, .5, 0}, {34, 0, 0}};
    before[0].asks = .4;
    const std::vector<GameScript*> all = {&before[0], &before[1], &before[2], &ours, &after[0], &after[1], &after[2], &after[3]};
    begin(all), g_hears_base = false, g_turns.clear();
    int32_t from = g_frame;
    run(6000);
    Seen s = look(from, 20);
    CHECK(vp::clock_thread() == 20 && s.none > 30 && s.guests > 200 && !s.two && !s.as_others); // (so it is without the base)
    CHECK(vp::clock_stats().missed == static_cast<uint32_t>(s.none) || vp::clock_stats().missed + 1 == static_cast<uint32_t>(s.none));

    // now: one turn in every frame, and inside ours whenever it asks for the player. In the other 8 % the next script stands in
    begin(all), from = g_frame, run(6000), s = look(from, 20);
    CHECK(!s.none && !s.two && !s.as_others && s.guests > 300 && s.guests < 700 && s.able == s.frames - s.guests);
    CHECK(!vp::clock_stats().missed && vp::clock_stats().stood == static_cast<uint32_t>(s.guests) && vp::clock_stats().able == static_cast<uint32_t>(s.able));
    // a script that always asks, and always after what the base asks (t23 on the console): every turn is inside it
    ours.asks = 1, ours.early = 0, begin(all), from = g_frame, run(3000), s = look(from, 20), CHECK(s.able == 3000 && !s.guests), ours.asks = .92, ours.early = .2;

    // The selected script runs late. Check that it still gets its reserved turns.
    ours.asks = 1, ours.early = 0, ours.later = true, begin(all), from = g_frame, run(3000), s = look(from, 20), CHECK(!s.none && !s.two && !s.able && vp::clock_thread() == 20);
    g_making = true, from = g_frame, run(3000), s = look(from, 20), CHECK(!s.none && !s.two && !s.as_others && s.able >= 1499);
    ours.asks = 0, from = g_frame, run(80), s = look(from, 20), CHECK(s.none <= 41 && !s.two); // it asks no more: every second frame is without a turn while something waits
    g_making = false, ours.asks = .92, ours.early = .2, ours.later = false;

    // ours does not run at all in some frames: one that comes later stands in, under the name of ours
    ours.sleeps = .1, begin(all), from = g_frame, run(3000), s = look(from, 20);
    CHECK(!s.none && !s.two && !s.as_others && s.guests > 400 && s.guests < 620 && s.able == s.frames - s.guests);
    ours.sleeps = 0;

    // .. and only one that is known to come later: whoever asks first in the frame must not take a turn that is still to come
    for (const TurnOfMods& t : g_turns) CHECK(t.in != 11 && t.in != 12 && t.in != 13);

    // more scripts before ours than can be remembered, and those that come later have not asked for the player yet when ours is chosen: they are still found
    std::vector<GameScript> crowd(60);
    std::vector<GameScript*> crowded;
    for (size_t i = 0; i < crowd.size(); i++) crowd[i] = {500 + static_cast<int>(i), 0, 0}, crowded.push_back(&crowd[i]);
    crowded.insert(crowded.end(), all.begin(), all.end());
    for (int i = 0; i < 3; i++) after[i].asks = 0;
    ours.sleeps = .1, begin(crowded);
    for (int i = 0; i < 3; i++) after[i].asks = .5; // (the last one never does: behind whichever is chosen there is somebody. Without that its silent frames have no turn)
    run(200), from = g_frame, run(2000), s = look(from, 20), CHECK(!s.none && !s.two && s.elsewhere > 120), ours.sleeps = 0;

    // it runs on but never asks for the player any more: others stand in until another one is chosen, the one that asks most, and then things can be made again
    begin(all), CHECK(vp::clock_thread() == 20), after[1].asks = .97, ours.asks = 0, from = g_frame, run(400), s = look(from, 20);
    CHECK(vp::clock_thread() == 32 && !s.none && !s.two);
    from = g_frame, run(600), s = look(from, 32), CHECK(!s.none && !s.as_others && s.able > 540);
    ours.asks = .92, after[1].asks = .5;

    // one asks in every frame of the beginning and is gone before anybody is chosen, the others ask seldom: the mods begin all the same
    GameScript starter{15, 1, 0}, seldom{40, .08, 0};
    begin({&starter, &before[2], &seldom, &after[3]}), vp::clock_install({va(&n_frame), va(&n_time), va(&n_thread), va(&n_active), kTable}), g_turns.clear(), from = g_frame;
    run(50), CHECK(g_turns.empty()), starter.alive = false, run(250), CHECK(vp::clock_thread() == 40 && !g_turns.empty() && g_turns[0].frame - from < 250);

    // it ends: another one is chosen
    begin(all), run(200), ours.alive = false, run(300), CHECK(vp::clock_thread() != 20), from = g_frame, run(600), s = look(from, vp::clock_thread()), CHECK(!s.none && !s.two);
    ours.alive = true;

    // hours of play: scripts come and go, each with a new number. There is still somebody to stand in
    ours.sleeps = .1, begin(all);
    std::vector<GameScript> many(400);
    for (int i = 0; i < 400; i++) many[static_cast<size_t>(i)] = {1000 + i, .5, 0}, g_order.push_back(&many[static_cast<size_t>(i)]), run(100), many[static_cast<size_t>(i)].alive = false, g_order.pop_back();
    for (GameScript& a : after) a.id += 100; // and all that were known at the beginning have been started anew
    run(300), from = g_frame, run(2000), s = look(from, 20), CHECK(!s.none && s.elsewhere > 120);
    ours.sleeps = 0;

    // a script outside of that loop is served as before
    for (GameScript* g : all) g->base = false;
    begin(all), from = g_frame, run(3000), s = look(from, 20), CHECK(s.none && !s.two && !s.as_others);

    fprintf(stderr, "clock_test: %s\n", g_bad ? "BAD" : "ok");
    return g_bad != 0;
}
