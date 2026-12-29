#include <strings.h>

#include "../../host/core/gamepics.h"
#include "../../host/ui/ui.h"
#include "host_slots.h"
#include "png_write.h"
#include "screenshot.h"
#include "vicehook.h"
#include "win_files.h"

// captureScreen: the game's picture as a PNG, read from what the console sends to the television. A thread of its own waits for a finished picture, reads it and
// makes the file, so the game goes on; the loader puts the file on the console's disk like every other file a mod writes.
// presentRegister and gameImageSet are about Direct3D 12 and the mapping of the PC's program: refused.
namespace vp {
namespace pe {
namespace {

template <class F> F* at(uint64_t slot) { return *reinterpret_cast<F* const*>(slot); }

constexpr int kMostWaiting = 8, kRemembered = 64, kMostKept = 3, kBareFrames = 6, kTries = 3;
constexpr uint32_t kPatienceMs = 10000, kBareMs = 200, kStoredMs = 20000, kMostIdle = 300;
constexpr size_t kSmall = static_cast<size_t>(kShotWide) * kShotHigh * 4, kRoomToWork = 20u << 20, kLeastRoom = 64;

enum State { kFailed = -1, kWaiting = 0, kSaved = 1, kBeingMade = 2 };
struct Shot {
    int id;
    bool overlay;
    State state;
    uint32_t asked, saved;  // saved: when, 0: its bytes are not here
    char path[kVfsName];
};
Shot g_shots[kRemembered];  // number N lies at N % kRemembered
int g_last;
Shot* g_now;
uint32_t g_since;
int g_frames;

enum Step : uint32_t { kNothing, kTake, kMake, kMade };
uint32_t g_step;  // what the thread is to do or does
struct Work {
    const uint8_t* screens[2];
    uint32_t* small;
    std::vector<uint8_t> png;
    uint32_t us;
    bool hdr, whole;
} g_work;

void rest(uint32_t us) { at<int(uint32_t)>(VP_SLOT_sceKernelUsleep)(us); }

// The game paints its two pictures in turns: one that has just changed and come to rest is finished, and stays so until the turn after next
bool take(Work* w) {
    ScreenEyes eyes[2] = {};
    int which = -1;
    for (int i = 0; i < 2; i++) screen_look(w->screens[i], &eyes[i]);
    for (uint32_t i = 0; i < kMostIdle && which < 0; i++) rest(500), which = screen_look(w->screens[0], &eyes[0]) ? 0 : screen_look(w->screens[1], &eyes[1]) ? 1 : -1;
    if (which < 0) which = 0;  // nothing moves at all
    for (int i = 0; i < 40; i++) {
        rest(400);
        if (!screen_look(w->screens[which], &eyes[which])) break;
    }
    const uint64_t from = vfs_now();
    w->hdr = screen_is_hdr(w->screens[which]);
    screen_halve(w->screens[which], w->hdr, w->small);
    w->us = static_cast<uint32_t>((vfs_now() - from) / 10);
    return !screen_look(w->screens[which], &eyes[which]);
}
void* run(void*) {
    for (;;) {
        if (__atomic_load_n(&g_step, __ATOMIC_ACQUIRE) != kTake) { rest(10000); continue; }
        g_work.whole = false;
        for (int i = 0; i < kTries && !g_work.whole; i++) g_work.whole = take(&g_work);
        __atomic_store_n(&g_step, uint32_t{kMake}, __ATOMIC_RELEASE);
        screen_colours(g_work.small, g_work.hdr);
        g_work.png = png_write(reinterpret_cast<const uint8_t*>(g_work.small), kShotWide, kShotHigh);
        __atomic_store_n(&g_step, uint32_t{kMade}, __ATOMIC_RELEASE);
    }
}

const char* begin() {  // why not, or null
    static bool started;
    const uint64_t screens = gamepics().screens;
    for (int i = 0; i < 2; i++) {
        const uint64_t p = screens ? reinterpret_cast<const uint64_t*>(screens)[4 * i] : 0;  // SceVideoOutBuffers
        if (!p || p % 0x10000 || !host_readable(p, kScreenBytes)) return "the picture on the television cannot be read";
        g_work.screens[i] = reinterpret_cast<const uint8_t*>(p);
    }
    void* const room = malloc(kRoomToWork);  // asked first: the thread's own requests must not fail
    g_work.small = room ? static_cast<uint32_t*>(malloc(kSmall)) : nullptr;
    free(room);
    if (!g_work.small) return "the game has no memory left for it";
    void* thread = nullptr;
    if (!started && at<int(void**, const void*, void* (*)(void*), void*, const char*)>(VP_SLOT_scePthreadCreate)(&thread, nullptr, &run, nullptr, "airboat picture"))
        return free(g_work.small), "the console gives no thread";
    return started = true, nullptr;
}
void end(State state) { g_now->state = state, g_now = nullptr, g_since = 0; }

int kept() {
    int n = 0;
    for (const Shot& s : g_shots) n += s.saved != 0;
    return n;
}
void let_go_of_old(uint32_t now) {  // by then the loader has put it on the disk
    if (kept() < kMostKept) return;
    Shot* oldest = nullptr;
    for (Shot& s : g_shots)
        if (s.saved && (!oldest || s.id < oldest->id)) oldest = &s;
    if (static_cast<int32_t>(now - oldest->saved) > static_cast<int32_t>(kStoredMs)) vfs_let_go(oldest->path), oldest->saved = 0;
}

bool late(const Shot& s, uint32_t now) { return s.state == kWaiting && now - s.asked > kPatienceMs; }
void next(uint32_t now) {
    Shot* s = nullptr;
    for (Shot& one : g_shots)
        if (one.id && one.state == kWaiting && (!s || one.id < s->id)) s = &one;
    if (!s) return;
    if (late(*s, now)) return ui::ui_hide(false), static_cast<void>(g_since = 0, s->state = kFailed);
    if (kept() >= kMostKept) return static_cast<void>(s->asked = now);
    if (!g_since) g_since = now | 1, g_frames = 0, ui::ui_hide(!s->overlay);
    if (!s->overlay && (++g_frames < kBareFrames || now - g_since < kBareMs)) return;  // until what we drew is gone from the television
    g_now = s, s->state = kBeingMade;
    if (const char* const why = begin()) return logf("[pictures] captureScreen %s: %s", s->path, why), ui::ui_hide(false), end(kFailed);
    __atomic_store_n(&g_step, uint32_t{kTake}, __ATOMIC_RELEASE);
}
void finish(uint32_t now) {
    const std::vector<uint8_t> png = std::move(g_work.png);
    free(g_work.small);
    const bool saved = vfs_write(g_now->path, png.data(), png.size());
    logf("[pictures] captureScreen %s: %s, %d x %d, %u KB, read in %u ms from %s%s", g_now->path, saved ? "saved" : "no room for the file", kShotWide, kShotHigh,
         static_cast<unsigned>(png.size() >> 10), g_work.us / 1000, g_work.hdr ? "an HDR picture" : "an SDR picture", g_work.whole ? "" : " that changed meanwhile");
    if (saved) g_now->saved = now | 1;
    __atomic_store_n(&g_step, uint32_t{kNothing}, __ATOMIC_RELEASE);
    end(saved ? kSaved : kFailed);
}
void frame() {
    if (!g_last) return;
    const uint32_t now = host_ms(), step = __atomic_load_n(&g_step, __ATOMIC_ACQUIRE);
    if (step == kNothing) return let_go_of_old(now), next(now);
    if (step != kTake) ui::ui_hide(false);
    if (step == kMade) finish(now);
}

int capture_screen(const char* path, int overlay) {
    wchar_t wide[kPathMax];
    char local[kVfsName];
    const auto refuse = [&](const char* why) { return logf("[pictures] captureScreen %s: %s", path ? path : "(no name)", why), 0; };
    if (!good_text(path, kPathMax - 8) || strlen(path) < 5 || strcasecmp(path + strlen(path) - 4, ".png")) return refuse("the name must end in .png");
    if (MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, kPathMax) <= 0 || !to_local(wide, local)) return refuse("no such folder");
    const char* const name = strrchr(local, '/');
    char folder[kVfsName] = "";
    if (name) memcpy(folder, local, static_cast<size_t>(name - local));
    if (attributes_of(folder) != kAttrDir) return refuse("no such folder");
    size_t free_places = 0;
    for (int i = 0; i < kVfsFiles; i++) free_places += !vfs_table()[i].name[0];
    if (free_places < kLeastRoom) return refuse("too many files since the game was started");
    int waiting = 0;
    for (const Shot& s : g_shots) waiting += s.id && !late(s, host_ms()) && (s.state == kWaiting || s.state == kBeingMade);
    if (waiting >= kMostWaiting) return refuse("8 are waiting already");
    const int id = ++g_last;
    Shot& s = g_shots[id % kRemembered];
    if (s.saved) vfs_let_go(s.path);
    s = {id, overlay != 0, kWaiting, host_ms(), 0, {}};
    return strcpy(s.path, local), id;
}
int capture_state(int id) {
    const Shot& s = g_shots[static_cast<unsigned>(id) % kRemembered];
    if (id <= 0 || s.id != id || late(s, host_ms())) return kFailed;
    return s.state == kBeingMade ? kWaiting : s.state;
}

int refuse_once(const char* name, const char* why) {
    static const char* told[4];
    for (const char*& t : told) {
        if (t == name) break;
        if (!t) { t = name, logf("[pictures] %s: %s", name, why); break; }
    }
    return 0;
}
int present_register(const void*, void*) { return refuse_once("presentRegister", "there is no Direct3D 12 on the PS5"); }
int present_unregister(int) { return 0; }
int present_seen() { return 0; }
int game_image_set(void*, uint64_t) { return refuse_once("gameImageSet", "the game's image is known already"); }

const Row kRows[] = {
    VP_ROW_AS("captureScreen", capture_screen), VP_ROW_AS("captureScreenState", capture_state), VP_ROW_AS("presentRegister", present_register),
    VP_ROW_AS("presentUnregister", present_unregister), VP_ROW_AS("presentSeen", present_seen), VP_ROW_AS("gameImageSet", game_image_set),
};
bool can(const char* name) { return !strncmp(name, "capture", 7); }
}

const Family kFrameFamily = {table_of(kRows), &can, &frame};

}
}
