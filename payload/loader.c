#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/sysctl.h>
#include <sys/user.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>

#include "say.h"
#include "borrow.h"
#include "gamemem.h"
#include "kernelrest.h"
#include "head.h"
#include "hookcode.h"
#include "installlock.h"
#include "gameversion.h"
#include "dataentry.h"
#include "modes.h"
#include "../port/pe/pc_request.h"
#include "saves.h"
#include "diskfiles.h"
#ifdef MODS_FOLDER
#include "modprepare.h"
#include "modneeds.h"
#include "gamefiles.h"
#include "gamebox.h"
#include "homes.h"
#include "places.h"
#include "watchmods.h"
extern const uint8_t vp_host_begin[], vp_host_end[];
#endif

#ifndef BLOB_PATH
#define BLOB_PATH "/data/host.bin"
#endif
#define POLL_S 2
#define HURRY_MS 60000
#define WATCH_GAME_MS 200
#ifndef ENTER_MS
#define ENTER_MS 6000
#define ENTER_AFTER_MS 500
#define KNOW_MS 20000
#define HIDDEN_MS 3000
#define SETTLE_MS 20000
#endif
#define ASSET_INDEX_MAX (512u << 10)
#define ASSET_POLL_MS 40
#define WATCH_POLL_MS 400
#define READ_IDLE_MS 10
#define READ_POLL_MS 3
#define READ_CALM_MS 500
#define MAP_POLL_MS 30
#ifndef MAP_EVERY_MS
#define MAP_EVERY_MS 1000
#endif
#ifndef INIT_POLL_MS
#define INIT_POLL_MS 50
#define INIT_LIMIT_MS 10000
#endif
#define LOCK_PORT 7441

enum { INSTALLED = 0, RETRY = -1, GIVE_UP = -2 };

_Static_assert(HOOKS == HOOK_WATCH + VP_WATCHES && HOOKS * HOOK_STEP <= NEAR_SIZE, "one slot per hook");
#define NEAR_GAME 0x80000000ull
static uint64_t base_glob = 0;

/* The game's process. known: the one we have, it counts as long as it is there: for a moment a second one has the same name. A list that cannot be read says nothing about the game */
enum { NO_GAME = -1, GAME_UNSEEN = -2 };
#ifndef PROCESS_SYSCTL
#define PROCESS_SYSCTL sysctl
#endif
static int find_process(const char* name, size_t letters, int known) {
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0};
    static int told;
    for (int tries = 0; tries < 4; tries++) {
        size_t n = 0;
        if (PROCESS_SYSCTL(mib, 4, 0, &n, 0, 0) || !n) continue;
        uint8_t* const list = malloc(n += n / 4 + 8192); /* it grows while we ask */
        if (!list || PROCESS_SYSCTL(mib, 4, list, &n, 0, 0)) { free(list); continue; }
        int pid = NO_GAME;
        for (size_t off = 0; off + 128 < n;) {
            const struct kinfo_proc* const k = (const struct kinfo_proc*)(list + off);
            if (!k->ki_pid || !k->ki_structsize) break;
            if (!strncmp(k->ki_comm, name, letters) && (pid == NO_GAME || k->ki_pid == known)) pid = k->ki_pid;
            off += (size_t)k->ki_structsize;
        }
        free(list);
        return pid;
    }
    if (!told++) printf("the list of processes cannot be read: %s\n", strerror(errno));
    return GAME_UNSEEN;
}
static int find_game(int known) { return find_process("eboot.bin", sizeof "eboot.bin", known); }

static uint64_t now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000;
}
#ifdef MODS_FOLDER
static int g_models_in;
#endif
/* As find_game, but the game we know is gone only when three looks in a row have not seen it. gone_at: when the first of them was */
#define GONE_LOOKS 3
#ifndef GONE_MS
#define GONE_MS 250
#endif
static int look_for_game(int known, uint64_t* gone_at) {
    for (int look = 1;; look++) {
        const int pid = find_game(known);
        if (pid > 0 || known <= 0) return pid > 0 ? pid : NO_GAME;
        if (pid == GAME_UNSEEN) return known;
        if (look == 1) *gone_at = now_ms();
        if (look == GONE_LOOKS) return NO_GAME;
        nap(GONE_MS);
    }
}
static uint64_t g_born;
static int settled(void) { return now_ms() - g_born >= SETTLE_MS; }
static void tell_time(const char* what) { printf("time: %s, %llu ms after the game was opened\n", what, (unsigned long long)(now_ms() - g_born)); }

static uint64_t g_log_seen;

static void sync_files(int pid) {
    uint64_t table = 0;
    if (!mem_read(pid, base_glob + offsetof(struct VpHead, files), &table, 8) && table) sync_files_at(pid, table, base_glob);
}

static void print_log(int pid) {
    uint64_t v[2];
    if (mem_read(pid, base_glob + offsetof(struct VpHead, log_text), v, sizeof v)) return;
    if (v[1] <= g_log_seen) return; /* less than before: the game is gone, and its memory with it */
    if (v[1] - g_log_seen > VP_LOG_SIZE) {
        say_for(0, "%llu letters of the log are lost, they came too fast", (unsigned long long)(v[1] - g_log_seen - VP_LOG_SIZE));
        g_log_seen = v[1] - VP_LOG_SIZE;
    }
    while (g_log_seen < v[1]) {
        char b[513];
        const uint64_t at = g_log_seen % VP_LOG_SIZE;
        uint64_t n = v[1] - g_log_seen;
        if (n > sizeof b - 1) n = sizeof b - 1;
        if (n > VP_LOG_SIZE - at) n = VP_LOG_SIZE - at;
        if (mem_read(pid, v[0] + at, b, (uint32_t)n)) break;
        say_ring(b, n);
        g_log_seen += n;
    }
    say_keep();
}
/* reads what the in-game part says about the mods, and at once its log when a crash is noted there: the game waits for that */
static void watch(int pid, int log_too) {
    const int note = watch_look(pid, now_ms());
    if (note || log_too) print_log(pid), watch_save();
    if (note) watch_taken(pid, now_ms());
}

static int read_mode(void) {
    char txt[16] = {0};
    int fd = open(MODE_PATH, O_RDONLY);
    if (fd < 0) return VP_MODE_FULL;
    ssize_t n = read(fd, txt, sizeof txt - 1);
    close(fd);
    int mode = n > 0 ? vp_mode_from_text(txt) : VP_MODE_UNKNOWN;
    static int told = VP_MODE_FULL;
    if (mode != told) printf("mode '%.*s' -> %d\n", (int)strcspn(txt, "\r\n"), txt, told = mode);
    return mode;
}
static int mode_wants_data(int mode) { return mode != VP_MODE_CODE; }
static int mode_to_run(int mode) { return mode == VP_MODE_CODE ? VP_MODE_FULL : mode; }

struct AssetHeader { uint32_t magic, version, count, reserved; };
struct AssetEntry { uint64_t name; uint32_t offset, size; uint16_t w, h; uint32_t kind; };
struct Fetch { uint32_t state, entry; uint64_t dst; };
_Static_assert(sizeof(struct AssetHeader) == 16 && sizeof(struct AssetEntry) == 24 && sizeof(struct Fetch) == 16, "assets.h");
#define ASSET_MAGIC 0x4b415056u
#define ASSET_VERSION 1u
#define FETCHES 8
#define ASSET_MAX (64u << 10)
enum { FETCH_WANTED = 1, FETCH_DONE = 2, FETCH_FAILED = 3 };

static int g_pak = -1;
static uint8_t g_index[ASSET_INDEX_MAX];
static uint64_t g_fetches;
static uint64_t g_reads;
static uint64_t g_watches;
static uint64_t g_near;

static uint32_t open_assets(void) {
    struct AssetHeader* h = (struct AssetHeader*)g_index;
    if (g_pak >= 0) close(g_pak);
    g_pak = open(ASSETS_PATH, O_RDONLY);
    if (g_pak < 0) { printf("no picture package\n"); return 0; }
    const uint32_t room = (ASSET_INDEX_MAX - (uint32_t)sizeof *h) / (uint32_t)sizeof(struct AssetEntry);
    if (read_at(g_pak, h, sizeof *h, 0) || h->magic != ASSET_MAGIC || h->version != ASSET_VERSION || h->count > room ||
        read_at(g_pak, h + 1, h->count * sizeof(struct AssetEntry), sizeof *h)) {
        printf("the picture package is broken: going on without it\n");
        close(g_pak);
        g_pak = -1;
        return 0;
    }
    printf("pictures: %u\n", h->count);
    return (uint32_t)(sizeof *h + h->count * sizeof(struct AssetEntry));
}

static uint32_t serve_one(int pid, const struct Fetch* f) {
    static uint8_t body[ASSET_MAX];
    const struct AssetHeader* h = (const struct AssetHeader*)g_index;
    if (f->entry >= h->count) return FETCH_FAILED;
    const struct AssetEntry* e = (const struct AssetEntry*)(h + 1) + f->entry;
    if (e->size > sizeof body || read_at(g_pak, body, e->size, e->offset)) return FETCH_FAILED;
    return mem_write(pid, f->dst, body, e->size) ? FETCH_FAILED : FETCH_DONE;
}

static int patch(int pid, uint64_t fn, uint64_t dest);

static uint32_t serve_watch(int pid, int n, const struct VpWatch* w) {
    uint8_t code[PROLOGUE_LEN], hook[HOOK_STEP], check[HOOK_STEP];
    const uint64_t tramp = tramp_va(g_near, HOOK_WATCH + n), original = g_only_data ? w->fn : tramp;
    if (g_only_data) {
        const int bad = !w->native || mem_write(pid, g_watches + (uint64_t)n * sizeof *w + offsetof(struct VpWatch, original), &original, sizeof original) ||
                        gate_add(pid, g_near, HOOK_WATCH + n, w->fn, w->stub);
        printf("watch %d: 0x%llx %s\n", n, (unsigned long long)w->fn, !bad ? "set in the gate" : w->native ? "could not be set" : "not one of the scripts' natives, not possible when entering through data");
        return bad ? VP_WATCH_FAILED : VP_WATCH_ON;
    }
    if (mem_read(pid, w->fn, code, sizeof code) || !known_entry(code)) {
        printf("watch %d: 0x%llx does not start as expected\n", n, (unsigned long long)w->fn);
        return VP_WATCH_FAILED;
    }
    if (make_hook(hook, g_near, HOOK_WATCH + n, w->fn, code, w->stub) || mem_write(pid, tramp, hook, sizeof hook) ||
        mem_read(pid, tramp, check, sizeof check) || memcmp(check, hook, sizeof hook) ||
        mem_write(pid, g_watches + (uint64_t)n * sizeof *w + offsetof(struct VpWatch, original), &tramp, sizeof tramp) ||
        patch(pid, w->fn, jump_va(g_near, HOOK_WATCH + n)) != INSTALLED) {
        printf("watch %d: could not hook it\n", n);
        return VP_WATCH_FAILED;
    }
    printf("watch %d set at 0x%llx\n", n, (unsigned long long)w->fn);
    return VP_WATCH_ON;
}

static int serve_watches(int pid) {
    struct VpWatch w[VP_WATCHES];
    if (!g_watches) return 0;
    if (mem_read(pid, g_watches, w, sizeof w)) return -1;
    for (int i = 0; i < VP_WATCHES; i++) {
        if (w[i].state != VP_WATCH_WANTED) continue;
        const uint32_t state = serve_watch(pid, i, &w[i]);
        if (mem_write(pid, g_watches + (uint64_t)i * sizeof w[0] + offsetof(struct VpWatch, state), &state, sizeof state)) return -1;
    }
    return 0;
}

static int serve_photos(int pid) {
    struct Fetch f[FETCHES];
    if (g_pak < 0 || !g_fetches) return 0;
    if (mem_read(pid, g_fetches, f, sizeof f)) return -1;
    for (int i = 0; i < FETCHES; i++) {
        if (f[i].state != FETCH_WANTED) continue;
        const uint32_t state = serve_one(pid, &f[i]);
        if (mem_write(pid, g_fetches + (uint64_t)i * sizeof f[0] + offsetof(struct Fetch, state), &state, sizeof state)) return -1;
    }
    return 0;
}

/* The list of all mappings of the game, for the in-game part (struct VpMapList) */
static struct { uint64_t at, made; int told; } g_list;
static uint32_t pack_map(const struct Region* m, size_t n, struct VpMapping out[VP_MAP_ROOM], int joined) {
    uint32_t got = 0;
    for (size_t i = 0; i < n; i++) {
        const uint64_t rights = (uint64_t)m[i].protection & VP_MAP_RIGHTS;
        if (m[i].begin & VP_MAP_RIGHTS || m[i].begin >= m[i].end || (got && m[i].begin < out[got - 1].end)) continue; /* the map changed while it was listed */
        if (joined && got && out[got - 1].end == m[i].begin && (out[got - 1].begin & VP_MAP_RIGHTS) == rights) { out[got - 1].end = m[i].end; continue; }
        if (got == VP_MAP_ROOM) return 0;
        out[got++] = (struct VpMapping){m[i].begin | rights, m[i].end};
    }
    return got;
}
/* About once a second from the first question on that somebody in the game asks about memory; must: now, whether somebody has asked or not */
static int serve_map(int pid, int must) {
    static struct VpMapping line[VP_MAP_ROOM];
    struct { uint32_t taken, asked; } game;
    struct { uint64_t made; uint32_t count; } about = {0};
    struct timespec t;
    uint32_t turn;
    size_t n = 0;
    const uint64_t now = now_ms();
    if (!must && now - g_list.made < MAP_EVERY_MS) return 0;
    if (!g_list.at && (mem_read(pid, base_glob + offsetof(struct VpHead, map_list), &g_list.at, 8) || !g_list.at)) return 0;
    if (mem_read(pid, g_list.at + offsetof(struct VpMapList, taken), &game, sizeof game) || mem_read(pid, g_list.at + offsetof(struct VpMapList, turn), &turn, sizeof turn)) return -1;
    if (game.taken != turn || (!must && !game.asked)) return 0; /* not taken yet: it may be copying it */
    clock_gettime(CLOCK_REALTIME, &t);
    struct Region* const m = mem_map(pid, &n);
    if (m && !(about.count = pack_map(m, n, line, 0))) about.count = pack_map(m, n, line, 1);
    free(m);
    about.made = (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000, g_list.made = now;
    if (!about.count) { if (!g_list.told++) printf("the list of the game's mappings %s: the in-game part has to ask by itself\n", m ? "is too long" : "cannot be read"); return 0; }
    turn++;
    return mem_write(pid, g_list.at, line, about.count * sizeof *line) || mem_write(pid, g_list.at + offsetof(struct VpMapList, made), &about, offsetof(struct VpMapList, turn) - offsetof(struct VpMapList, made)) ||
           mem_write(pid, g_list.at + offsetof(struct VpMapList, turn), &turn, sizeof turn) ? -1 : 0;
}

static void wait_and_serve(int pid) {
    static int busy;
    for (int ms = 0, photos = 0, watches = 0, maps = 0, step; ms < POLL_S * 1000; ms += step) {
        step = busy > 0 ? READ_POLL_MS : READ_IDLE_MS;
        nap((unsigned)step);
        const int served = serve_reads(pid, g_reads);
        if (served < 0) return;
        busy = served ? READ_CALM_MS : busy - step;
        watch(pid, ms >= watches);
        if (ms >= watches && (watches = ms + WATCH_POLL_MS, serve_watches(pid))) return;
        if (ms >= photos && (photos = ms + ASSET_POLL_MS, serve_photos(pid))) return;
        if (ms >= maps && (maps = ms + MAP_POLL_MS, serve_map(pid, 0))) return;
    }
}

static uint64_t real_pad_read(int pid) {
    uint64_t v = 0;
    if (mem_read(pid, g_game->slot_pad, &v, sizeof v) || v >> 47 || v < NEAR_GAME) {
        printf("odd pad slot (0x%llx): the buttons are not filtered\n", (unsigned long long)v);
        return 0;
    }
    return v;
}

static uint64_t function_of(int pid, const char* library, const char* name) {
    uint32_t handle = 0;
    const uint64_t at = kernel_dynlib_handle(pid, library, &handle) ? 0 : (uint64_t)kernel_dynlib_dlsym(pid, handle, name);
    return at < NEAR_GAME || at >> 47 ? 0 : at;
}
static uint64_t kernel_function(int pid, const char* name) {
    static const char* const kLibraries[] = {"libkernel.sprx", "libkernel.prx", "libkernel_web.sprx", "libkernel_sys.sprx"};
    for (size_t i = 0; i < sizeof kLibraries / sizeof kLibraries[0]; i++) {
        const uint64_t at = function_of(pid, kLibraries[i], name);
        if (!at) continue;
        printf("%s: 0x%llx (%s)\n", name, (unsigned long long)at, kLibraries[i]);
        return at;
    }
    printf("%s: not found\n", name);
    return 0;
}

#define BEHIND_GAP (2ull << 20)
#define NEW_MEMORY 0x5012u
struct Memory { uint64_t code, near_page, pc, dlls; };

static uint64_t find_room(int pid, uint64_t size) {
    size_t n = 0;
    struct Region* const m = mem_map(pid, &n);
    const uint64_t at = m ? map_hole(m, n, g_game->image_end + BEHIND_GAP, g_only_data ? GAME_HOME + g_shift + GATE_REACH - NEAR_SIZE : NEAR_GAME, size) : 0;
    free(m);
    return at;
}

static int clear_new(const struct Borrow* b, uint64_t clear, uint64_t at, uint64_t size) {
    const uint64_t args[6] = {at, 0, size};
    uint64_t got = 0;
    return borrow_call(b, clear, args, &got) || got != at ? -1 : 0;
}

// Use the system pool if the game has no memory left.
struct Source { uint64_t map, last_error, system, unmap, clear; int pool; };
static int unmap(const struct Borrow* b, const struct Source* from, uint64_t at, uint64_t size) {
    const uint64_t args[6] = {at, size};
    uint64_t none = 0;
    return !from->unmap || borrow_call(b, from->unmap, args, &none) ? -1 : 0;
}
static int map_from_pool(const struct Borrow* b, const struct Source* from, uint64_t at, uint64_t size) {
    const uint64_t cell = b->errand + offsetof(struct Errand, out), args[6] = {cell, size, PROT_RW, 0, cell + 8};
    uint64_t out[3] = {at}, got = 0;
    strncpy((char*)&out[1], APP_NAME, 15); // its name in the game's memory map
    if (borrow_ask(b, from->system, args, out, &got)) return -1;
    if ((uint32_t)got) { printf("memory: the system's pool refuses %llu KB (0x%x)\n", (unsigned long long)(size >> 10), (unsigned)got); return -1; }
    if (out[0] == at) return clear_new(b, from->clear, at, size);
    printf("memory: the system's pool gave 0x%llx instead of 0x%llx\n", (unsigned long long)out[0], (unsigned long long)at);
    unmap(b, from, out[0], size);
    return -1;
}
static int map_new(const struct Borrow* b, struct Source* from, uint64_t at, uint64_t size) {
    const uint64_t args[6] = {at, size, PROT_RW, NEW_MEMORY, ~0ull, 0}, none[6] = {0};
    uint64_t got = 0, where = 0;
    uint32_t error = 0;
    if (!at) return -1;
    if (from->pool) return map_from_pool(b, from, at, size);
    if (borrow_call(b, from->map, args, &got)) return -1;
    if (got == at) return clear_new(b, from->clear, at, size);
    if (!borrow_call(b, from->last_error, none, &where)) mem_read(b->pid, where, &error, sizeof error);
    printf("memory: the game's own budget refuses %llu KB at 0x%llx (0x%llx, error %u)%s\n", (unsigned long long)(size >> 10), (unsigned long long)at, (unsigned long long)got, error,
           from->system && from->unmap ? ": asking the system's pool" : ", and this firmware has no other pool to ask");
    if (!from->system || !from->unmap) return -1;
    from->pool = 1;
    return map_from_pool(b, from, at, size);
}

static struct VpPcRequest* pc_wanted(uint8_t* blob, size_t len) {
    for (size_t at = 0; at + sizeof(struct VpPcRequest) <= len; at += 8) {
        struct VpPcRequest* const r = (struct VpPcRequest*)(blob + at);
        if (r->magic == VP_PC_MAGIC && !r->base && r->count && r->count <= VP_PC_PIECES) return r;
    }
    return 0;
}
static int pc_sane(const struct VpPcRequest* r) {
    for (uint32_t i = 0; i < r->count; i++)
        if (r->pieces[i].rva % VP_PC_PAGE || r->pieces[i].size % VP_PC_PAGE || !r->pieces[i].size || (uint64_t)r->pieces[i].rva + r->pieces[i].size > r->span) return 0;
    return 1;
}

static uint64_t import_at(int pid, uint64_t slot) {
    uint64_t fn = 0;
    return mem_read(pid, slot, &fn, sizeof fn) || fn < NEAR_GAME || fn >> 47 ? 0 : fn;
}

static uint64_t ask_block(const struct Borrow* b, uint64_t get, uint64_t clear, uint64_t size, uint64_t* raw, const char* what) {
    const uint64_t ask[6] = {size + GAME_PAGE};
    uint64_t got = 0;
    *raw = 0;
    if (borrow_call(b, get, ask, &got)) return 0;
    if (!got || got >> 47) { printf("memory: the game does not give %llu KB for %s\n", (unsigned long long)(size >> 10), what); return 0; }
    *raw = got;
    got = (got + GAME_PAGE - 1) & ~(GAME_PAGE - 1);
    return clear_new(b, clear, got, size) ? 0 : got;
}

static void give_back(const struct Borrow* b, uint64_t raw) {
    const uint64_t args[6] = {raw}, drop = raw ? import_at(b->pid, g_game->slot_free) : 0;
    uint64_t none = 0;
    if (drop) borrow_call(b, drop, args, &none);
}

enum { ASK_DONE, ASK_FAILED, ASK_LATER };
static int ask_memory(const struct Borrow* b, uint64_t size, const struct VpPcRequest* pc, uint64_t dlls, struct Memory* out) {
    const int pid = b->pid;
    const uint64_t left = kernel_function(pid, "sceKernelAvailableFlexibleMemorySize");
    const uint64_t ask_left[6] = {b->errand + offsetof(struct Errand, out)};
    const uint64_t get = import_at(pid, g_game->slot_malloc), clear = import_at(pid, g_game->slot_memset);
    struct Source from = {kernel_function(pid, "mmap"), kernel_function(pid, "__error"), kernel_function(pid, "sceKernelMapNamedSystemFlexibleMemory"), kernel_function(pid, "munmap"), clear, 0};
    uint64_t got = 0, raw = 0, raw_dlls = 0, free_now[3] = {0};
    if (!from.map || !from.last_error || !get || !clear) { printf("memory: a system function is missing\n"); return ASK_FAILED; }
    if (left && !borrow_ask(b, left, ask_left, free_now, &got) && !got) printf("memory: the game has %llu KB of flexible memory left\n", (unsigned long long)(free_now[0] >> 10));

    out->code = ask_block(b, get, clear, size, &raw, "the in-game part and the mods");
    if (out->code && dlls) out->dlls = ask_block(b, get, clear, dlls, &raw_dlls, "the large DLLs");
    if (!out->code || (dlls && !out->dlls && b->by == BORROW_SLEEP)) {
        give_back(b, raw), give_back(b, raw_dlls);
        return b->by == BORROW_SLEEP ? ASK_LATER : ASK_FAILED;
    }
    out->near_page = find_room(pid, NEAR_SIZE);
    const int hooks = !map_new(b, &from, out->near_page, NEAR_SIZE);
    int bad = !hooks;
    out->pc = pc && hooks ? find_room(pid, pc->span) : 0;
    uint32_t done = 0;
    while (pc && !bad && done < pc->count && !(bad = !out->pc || map_new(b, &from, out->pc + pc->pieces[done].rva, pc->pieces[done].size))) done++;
    if (!bad) { printf("memory: hooks and PC image come from %s\n", from.pool ? "the system's pool" : "the game's own budget"); return ASK_DONE; }
    printf("memory: no room for %s\n", hooks ? "the PC image" : "the hooks");
    if (hooks && !unmap(b, &from, out->near_page, NEAR_SIZE)) // (a game that does not answer is not asked again for every piece)
        while (done && !unmap(b, &from, out->pc + pc->pieces[done - 1].rva, pc->pieces[done - 1].size)) done--;
    give_back(b, raw), give_back(b, raw_dlls);
    return ASK_FAILED;
}

static int allow_code(int pid, uint64_t at, uint64_t size) {
    size = (size + GAME_PAGE - 1) & ~(GAME_PAGE - 1);
    return !physical_page(pid, at) || mem_make_executable(pid, at, size) || page_set_execute(pid, at, size, 1) ? -1 : 0;
}

static int reserve(int pid, uint64_t size, const struct VpPcRequest* pc, uint64_t dlls, struct Memory* out) {
    struct Borrow b;
    *out = (struct Memory){0};
    if (pc && !pc_sane(pc)) { printf("memory: the list of PC pieces is not valid\n"); return -1; }
    int asked = ASK_LATER;
    for (enum BorrowBy by = BORROW_SLEEP; by <= BORROW_DRAW && asked == ASK_LATER; by++) {
        *out = (struct Memory){0};
        printf("step: writing into the game's padding and asking the game for the memory (%d)\n", by);
        if (borrow_begin(pid, by, &b)) continue;
        asked = ask_memory(&b, size, pc, dlls, out);
        borrow_end(&b);
        if (asked == ASK_DONE) printf("memory: asked for %s\n", by == BORROW_SLEEP ? "while the game loads" : "at the game's first drawing");
    }
    if (asked != ASK_DONE) return -1;
    printf("step: making the memory executable\n");
    int ok = !allow_code(pid, out->near_page, NEAR_SIZE) && !allow_code(pid, out->code, size);
    for (uint32_t i = 0; ok && pc && i < pc->count; i++) ok = !allow_code(pid, out->pc + pc->pieces[i].rva, pc->pieces[i].size);
    if (!ok) { printf("memory: a piece did not become executable\n"); return -1; }
    printf("memory: code %llu KB at 0x%llx, hooks at 0x%llx, PC image at 0x%llx\n", (unsigned long long)(size >> 10),
           (unsigned long long)out->code, (unsigned long long)out->near_page, (unsigned long long)out->pc);
    if (out->dlls) printf("memory: large DLLs %llu KB at 0x%llx\n", (unsigned long long)(dlls >> 10), (unsigned long long)out->dlls);
    return 0;
}

#define LARGE_REGION (16ull << 20)
static void look(int pid) {
    struct Borrow b;
    size_t n = 0;
    struct Region* const m = mem_map(pid, &n);
    printf("map: %zu pieces\n", n);
    for (size_t i = 0; m && i < n; i++)
        if (m[i].begin < NEAR_GAME)
            printf("  0x%09llx-0x%09llx %d\n", (unsigned long long)m[i].begin, (unsigned long long)m[i].end, m[i].protection);
    int level = 0;
    intptr_t where = 0;
    for (size_t i = 0; m && i < n; i++) {
        if (m[i].begin < NEAR_GAME || m[i].end - m[i].begin < LARGE_REGION) continue;
        const uint64_t e = page_entry(pid, m[i].begin, &level, &where);
        printf("  0x%llx %llu KB rights %d page 0x%016llx level %d\n", (unsigned long long)m[i].begin,
               (unsigned long long)((m[i].end - m[i].begin) >> 10), m[i].protection, (unsigned long long)e, level);
    }
    const uint64_t code = page_entry(pid, g_game->ped, &level, &where);
    printf("page of the game's code: 0x%016llx level %d\n", (unsigned long long)code, level);
    free(m);
    const int found = !borrow_find(pid, &b);
    if (g_only_data) printf("through data: the game starts at 0x%llx; script slots: %s\n", (unsigned long long)(GAME_HOME + g_shift), data_ready(pid) ? "as expected" : "different");
    printf("padding: code 0x%llx data 0x%llx\n", (unsigned long long)b.code, (unsigned long long)b.errand);
    const int known = kernel_function(pid, "mmap") && kernel_function(pid, "__error");
    const uint64_t room = find_room(pid, NEAR_SIZE);
    printf("free place nearby: 0x%llx\n", (unsigned long long)room);
    printf("look: %s\n", found && known && room ? "everything ready to ask for memory" : "something is missing");
}

static int patch(int pid, uint64_t fn, uint64_t dest) {
    uint8_t jmp[JMP_LEN];
    if (make_jmp(jmp, fn, dest)) { printf("target out of reach\n"); return GIVE_UP; }
    if (mem_write(pid, fn, jmp, sizeof jmp)) { printf("patch failed\n"); return RETRY; }
    return INSTALLED;
}

/* The game's question to the console whether its picture is covered goes through our part, which counts the answers: by them watchmods.h knows who has closed the game */
static uint64_t g_status_real;
static void status_on(int pid, uint64_t base, const struct VpHead* h) {
    const uint64_t right = function_of(pid, "libSceSystemService.sprx", "sceSystemServiceGetStatus");
    uint64_t now = 0;
    g_status_real = 0;
    if (mem_read(pid, g_game->slot_status, &now, sizeof now) || now < NEAR_GAME || now >> 47 || (right && now != right))
        printf("the question whether the game is covered: not heard, the slot holds 0x%llx and the function is 0x%llx\n", (unsigned long long)now, (unsigned long long)right);
    else if (mem_write(pid, base + offsetof(struct VpHead, status_real), &now, sizeof now) || slot_put(pid, g_game->slot_status, base + h->status_entry)) printf("the question whether the game is covered: not heard, the slot cannot be written\n");
    else g_status_real = now, printf("the question whether the game is covered: heard\n");
}
static void status_off(int pid, uint64_t base, const struct VpHead* h) {
    if (g_status_real && slot_holds(pid, g_game->slot_status, base + h->status_entry) && slot_put(pid, g_game->slot_status, g_status_real)) printf("could not give the status slot back\n");
}

static uint64_t g_pad_real;
static void unpatch_frame(int pid, uint64_t base, const struct VpHead* h) {
    status_off(pid, base, h);
    if (g_only_data) beat_off(pid, base, h, g_pad_real);
    else if (mem_write(pid, g_game->draw_reset, g_game->draw_prologue, PROLOGUE_LEN)) printf("could not take the draw hook out\n");
}

struct Data { const uint8_t *saves, *far; uint32_t saves_len, index_len, far_len, far_size; };

static int send_data(int pid, uint64_t base, const struct Data* d) {
    const uint64_t ready = VP_DATA_READY;
    uint64_t at = 0;
    if (mem_read(pid, base + offsetof(struct VpHead, data), &at, 8)) return -1;
    if (!at) return 0;
    if ((d->saves_len && mem_write(pid, at, d->saves, d->saves_len)) ||
        (d->index_len && mem_write(pid, at + vp_index_at(d->saves_len), g_index, d->index_len)) ||
        (d->far_len && mem_write(pid, at + vp_far_at(d->saves_len, d->index_len), d->far, d->far_len)) ||
        (g_disk.size && mem_write(pid, at + vp_disk_at(d->saves_len, d->index_len, d->far_size), g_disk.index, g_disk.size)) ||
        mem_write(pid, base + offsetof(struct VpHead, data_state), &ready, 8)) return -1;
    tell_time("data delivered");
    printf("data: %u bytes at 0x%llx\n", d->saves_len + d->index_len + d->far_len + g_disk.size, (unsigned long long)at);
    return 1;
}

static void warn_models(int pid) {
#ifdef MODS_FOLDER
    if (g_models_in && !box_sees(pid, MODS_HOME))
        notice("the models will not show up: the game cannot see their files. Check " SAY_PATH);
#else
    (void)pid;
#endif
}

static int let_mods_start(int pid, uint64_t base, int frame_hook) {
    const uint64_t real = g_only_data ? g_pad_real : frame_hook ? real_pad_read(pid) : 0, go = 1;
    return mem_write(pid, base + offsetof(struct VpHead, pad_real), &real, 8) || mem_write(pid, base + offsetof(struct VpHead, go), &go, 8) ? -1 : 0;
}

static int start_host(int pid, uint64_t base, const struct Data* data, const struct VpHead* h) {
    printf("step: %s\n", g_only_data ? "the pad slot" : "draw hook");
    if (g_only_data ? beat_on(pid, base, h, g_pad_real = real_pad_read(pid)) : patch(pid, g_game->draw_reset, jump_va(g_near, HOOK_DRAW)) != INSTALLED) return GIVE_UP;
    status_on(pid, base, h);
    install_unlock();
    tell_time("hook in place");
    int drawn = 0;
    uint64_t state = 0, taken = 0;
    enum { BEFORE, WAITING, GONE } mods = BEFORE;
    int sent = data->saves_len + data->index_len + data->far_len + g_disk.size == 0;
    g_reads = 0;
    /* no limit once the mods start: a mod may take long, and what is stuck the game's own watchdog ends, with a note */
    for (int ms = 0; ms < INIT_LIMIT_MS; ms += mods != GONE && state && state != VP_INIT_WAIT && (state != VP_INIT_DATA || !sent || taken != VP_DATA_READY) ? INIT_POLL_MS : 0) {
        if (mem_read(pid, base + offsetof(struct VpHead, init_state), &state, 8)) {
            printf("the game closed during the start\n");
            return GIVE_UP;
        }
        if (state && !drawn) drawn = 1, tell_time("first drawing of the game");
        if (state == VP_INIT_DONE) break;
        if (state == VP_INIT_WAIT && mods == BEFORE) {
            mods = WAITING, base_glob = base;
            printf("the in-game part is in, %llu ms after the game was opened: loose files are put in place from now on\n", (unsigned long long)(now_ms() - g_born));
            if (h->frame_hook && g_only_data) printf("rows of the mods in the menus: %s\n", menu_on(pid, base) ? "not possible, nobody will know when they are chosen" : "it will be known when they are chosen");
        }
        if (mods != BEFORE) watch(pid, 1);
        if (mods == GONE) serve_map(pid, 0);
        if (mods == WAITING && settled()) {
            mods = GONE;
            warn_models(pid);
            serve_map(pid, 1);
            if (let_mods_start(pid, base, h->frame_hook != 0)) { printf("could not start the mods\n"); break; }
            watch_begin(pid, base, now_ms());
        }
        if (state == VP_INIT_DATA && !sent) sent = send_data(pid, base, data);
        if (sent < 0 || mem_read(pid, base + offsetof(struct VpHead, data_state), &taken, 8)) {
            printf("could not hand the data over\n");
            break;
        }
        for (int wait = 0; wait < INIT_POLL_MS; wait += READ_POLL_MS) {
            if (!g_reads && taken == VP_DATA_TAKEN && mem_read(pid, base + offsetof(struct VpHead, reads), &g_reads, 8)) g_reads = 0;
            serve_reads(pid, g_reads), watch(pid, 0);
            nap(READ_POLL_MS);
        }
    }
    if (mods == GONE) watch(pid, 1);
    printf("start: stage %llu of %u\n", (unsigned long long)state, VP_INIT_DONE);
    if (state == VP_INIT_DONE && !g_reads && g_disk.size && mem_read(pid, base + offsetof(struct VpHead, reads), &g_reads, 8)) g_reads = 0;
    if (state == VP_INIT_DONE) return INSTALLED;
    printf("start NOT finished: taking the hook out\n");
    base_glob = 0;
    unpatch_frame(pid, base, h);
    return GIVE_UP;
}

static struct { uint8_t* pack; size_t size; uint64_t dll_room; } g_from_folder;

static uint8_t* pack_files(uint32_t* len) {
    uint8_t* const p = realloc(g_from_folder.pack, g_from_folder.size + SAVES_MAX);
    if (!p) return 0;
    g_from_folder.pack = 0;
    *len = (uint32_t)(g_from_folder.size + pack_saves(p + g_from_folder.size, SAVES_MAX));
    g_from_folder.size = 0;
    return p;
}

static int disk_ready(const struct VpHead* h) {
#ifndef MODS_FOLDER
    disk_clear();
#endif
    if (!h->disk_stamp || !disk_open_pak(DISK_PATH, h->disk_stamp)) return 0;
    if (h->disk_must) { printf("error: this in-game part needs its files.pak at " DISK_PATH ": the game is left alone\n"); return -1; }
    printf("going on without it: the mod cannot read its pictures and large files by itself\n");
    return 0;
}

static int prepare_with(int pid, uint8_t* blob, size_t len, uint64_t mode, uint64_t* out_base, const uint8_t* saves, uint32_t saves_len);
static int prepare(int pid, uint8_t* blob, size_t len, uint64_t mode, uint64_t* out_base) {
    uint32_t files_len = 0;
    uint8_t* const files = pack_files(&files_len);
    if (!files) { printf("error: no memory for the mods' files\n"); return GIVE_UP; }
    const int st = prepare_with(pid, blob, len, mode, out_base, files, files_len);
    install_unlock(); // start_host lets go of it as soon as our entry is in
    free(files);
    return st;
}

static int prepare_with(int pid, uint8_t* blob, size_t len, uint64_t mode, uint64_t* out_base, const uint8_t* saves, uint32_t saves_len) {
    struct VpHead h;
    memcpy(&h, blob, sizeof h);
    if (h.near_file + h.far_file != len || h.near_file < sizeof h || h.far_file > h.far_size) { printf("error: the in-game part is incomplete\n"); return GIVE_UP; }
    const uint8_t* const far = blob + h.near_file;
    len = h.near_file;
    uint64_t mem = h.mem_size > len ? h.mem_size : len;
    if (g_from_folder.dll_room) {
        h.dll_room = vp_room_at(mem), h.dll_room_size = g_from_folder.dll_room;
        mem = h.dll_room + h.dll_room_size;
        memcpy(blob + offsetof(struct VpHead, dll_room), &h.dll_room, 8);
        memcpy(blob + offsetof(struct VpHead, dll_room_size), &h.dll_room_size, 8);
    }
    if (alloc_size(mem) > VP_BLOCK_MAX) {
        printf("error: the mods take %llu bytes and %u fit: the game is left alone\n", (unsigned long long)alloc_size(mem), VP_BLOCK_MAX);
        return GIVE_UP;
    }
    if (disk_ready(&h)) return GIVE_UP;
    uint64_t dlls = disk_dll_size();
    if (dlls > VP_DLLS_MAX) { printf("error: the large DLLs take %llu KB and %u fit\n", (unsigned long long)(dlls >> 10), VP_DLLS_MAX >> 10); dlls = 0; }
    const uint32_t index_len = open_assets();
    struct VpPcRequest* const pc = pc_wanted(blob, len);
    struct Memory at;
    tell_time("files ready");
    install_lock();
    if (reserve(pid, alloc_size(mem), pc, dlls, &at)) { printf("giving up on this game\n"); return GIVE_UP; }
    tell_time("memory ready");
    if (mode == VP_MODE_RESERVE) return GIVE_UP;
    if (disk_place(pid, at.dlls) && h.disk_must) { printf("without that DLL there is no mod: the game is left alone\n"); return GIVE_UP; }
    tell_time("large DLLs in place");
    if (pc) pc->base = at.pc;
    const uint64_t base = at.code, near = at.near_page, first = tramp_va(near, HOOK_PED);
    const uint64_t tramp = g_only_data ? g_game->ped : first, frame_tramp = tramp_va(near, HOOK_DRAW), by_data = (uint64_t)g_only_data;
    const uint64_t frame_hook = (uint64_t)vp_mode_has_frame_hook((int)mode);
    printf("memory at 0x%llx for %zu bytes (%llu in all)\n", (unsigned long long)base, len,
           (unsigned long long)mem);

    h.assets_size = index_len;
    memcpy(blob + offsetof(struct VpHead, assets_size), &h.assets_size, 8);
    h.sysarch = kernel_function(pid, "sysarch");
    memcpy(blob + offsetof(struct VpHead, sysarch), &h.sysarch, 8);
    h.sigaction = kernel_function(pid, "sigaction");
    memcpy(blob + offsetof(struct VpHead, sigaction), &h.sigaction, 8);
    h.sigaltstack = kernel_function(pid, "sigaltstack");
    memcpy(blob + offsetof(struct VpHead, sigaltstack), &h.sigaltstack, 8);
    h.protect = kernel_function(pid, "sceKernelMprotect");
    memcpy(blob + offsetof(struct VpHead, protect), &h.protect, 8);
    h.game_from = GAME_HOME + g_shift, h.game_to = g_game->code_slack.end;
    memcpy(blob + offsetof(struct VpHead, game_from), &h.game_from, 16);
    h.map = kernel_function(pid, "mmap");
    memcpy(blob + offsetof(struct VpHead, map), &h.map, 8);
    h.saves_size = saves_len, h.disk_size = g_disk.size;
    memcpy(blob + offsetof(struct VpHead, disk_size), &h.disk_size, 8);
    const struct Data data = {saves, far, saves_len, index_len, (uint32_t)h.far_file, (uint32_t)h.far_size};
    saves_forget();
    g_log_seen = 0, memset(&g_list, 0, sizeof g_list);
    memcpy(blob + offsetof(struct VpHead, saves_size), &h.saves_size, 8);
    memcpy(blob + offsetof(struct VpHead, mode), &mode, 8);
    memcpy(blob + offsetof(struct VpHead, frame_hook), &frame_hook, 8);
    memcpy(blob + offsetof(struct VpHead, by_data), &by_data, 8);
    h.frame_hook = frame_hook;
    memcpy(blob + h.tramp_slot, &tramp, 8);
    memcpy(blob + h.frame_tramp_slot, &frame_tramp, 8);
    uint8_t tr[2 * HOOK_STEP] = {0}, check[sizeof tr];
    if (g_only_data) {
        if (gate_build(pid, near) || gate_add(pid, near, HOOK_PED, g_game->ped, base + (mode == VP_MODE_ASM ? h.asm_stub : h.hook_stub)) ||
            mem_read(pid, first, tr, sizeof tr)) { printf("could not prepare the gate\n"); return GIVE_UP; }
    } else if (make_hook(tr, at.near_page, HOOK_PED, g_game->ped, kPrologue, base + (mode == VP_MODE_ASM ? h.asm_stub : h.hook_stub)) ||
        make_hook(tr + HOOK_STEP, at.near_page, HOOK_DRAW, g_game->draw_reset, g_game->draw_prologue, base + h.frame_stub)) { printf("hooks out of reach\n"); return GIVE_UP; }
    if (mem_write(pid, base, blob, (uint32_t)len)) { printf("could not write the in-game part\n"); return GIVE_UP; }
    if (!g_only_data && mem_write(pid, first, tr, sizeof tr)) { printf("could not write the hook page\n"); return GIVE_UP; }
    uint8_t* back = malloc(len);
    int same = back != 0;
    for (size_t off = 0; same && off < len; off += 0x1000) {
        const uint32_t n = len - off < 0x1000 ? (uint32_t)(len - off) : 0x1000;
        same = !mem_read(pid, base + off, back + off, n);
    }
    same = same && !memcmp(back, blob, len);
    free(back);
    tell_time("in-game part written");
    if (!same) { printf("the in-game part was not written correctly: it is not started\n"); return GIVE_UP; }

    if (mem_read(pid, first, check, sizeof check) || memcmp(check, tr, sizeof tr)) {
        printf("the hook page was not written correctly: nothing is hooked\n");
        return GIVE_UP;
    }
    nap(FORGET_MS);
    g_near = at.near_page;
    if (start_host(pid, base, &data, &h) != INSTALLED) return GIVE_UP;
    if (mem_read(pid, first, check, sizeof check) || memcmp(check, tr, sizeof tr)) {
        printf("the hook page changed during the start: nothing is hooked\n");
        unpatch_frame(pid, base, &h);
        return GIVE_UP;
    }
    if (!frame_hook) unpatch_frame(pid, base, &h);
    if (mem_read(pid, base + offsetof(struct VpHead, fetches), &g_fetches, 8)) g_fetches = 0;
    if (mem_read(pid, base + offsetof(struct VpHead, watches), &g_watches, 8)) g_watches = 0;
    *out_base = base;
    return INSTALLED;
}

static int has_prologue(int pid, uint64_t fn, const uint8_t want[PROLOGUE_LEN]) {
    uint8_t got[PROLOGUE_LEN];
    return !mem_read(pid, fn, got, sizeof got) && !memcmp(got, want, sizeof got);
}

#ifdef MODS_FOLDER
static uint8_t* read_host(size_t* len) {
    *len = (size_t)(vp_host_end - vp_host_begin);
    uint8_t* const p = malloc(*len);
    if (p) memcpy(p, vp_host_begin, *len);
    return p;
}


static void prepare_say(const char* pack, const char* text) {
    const struct Mod* const m = mod_find(pack);
    say_for(m ? m->name : 0, "%s", text);
}
static void prepare_notice(const char* text) { notice("%s", text); }
static const struct PrepareHooks kPrepareHooks = {prepare_say, prepare_notice, mod_is_off};

static void prepare_turn(void) {
    const char* roots[MOD_ROOTS];
    switches_load();
    prepare_idle(roots, mod_roots(roots));
}

static int g_data_shown = 1;
static void show_data(int pid) {
    static const char* const kSaid[] = {"its sandbox was not found", "it sees it already", "in place, read only", "not possible"};
    const int is = box_give(pid);
    printf("the mods' folder in the game's sandbox: %s", kSaid[is]);
    if (is == BOX_FAILED) printf(" (errno %d)", errno);
    printf("\n");
    if (is == BOX_GIVEN) g_data_shown = 2;
}
static void hide_data(void) {
    if (!g_data_shown) return;
    const int left = box_take();
    if (g_data_shown == 2) printf("the mods' folder in the game's sandbox: %s\n", left ? "still in use, taken away later" : "taken away");
    g_data_shown = left != 0;
}

static const struct ModSet* g_needing;
static void need_told(void* who, const char* path, const char* what) {
    char why[sizeof((struct Mod*)0)->why];
    needs_gather(who, path, what);
    for (int i = 0; i < g_needing->count; i++) {
        const struct ModFile* const f = &g_needing->list[i];
        if (f->path != path || !f->mod) continue;
        snprintf(why, sizeof why, "needs %s, which is not here", what);
        if (!strcmp(why, f->mod->why)) return;
        say_for(f->mod->name, "%s", why), mod_set(f->mod, is_mod_file(f->name) ? f->mod->is : MOD_IS_FAILED, "%s", why);
    }
}
static const char* tell_needs(const char* const* roots, int count) {
    static char text[600];
    size_t n = 0;
    struct ModSet s = {0};
    struct NeedList list = {0};
    for (int i = 0; i < count; i++) mods_add(&s, roots[i]);
    g_needing = &s, mods_needs(&s, &list, need_told);
    mods_free(&s);
    text[0] = 0;
    for (int i = 0; i < list.count && n + 220 < sizeof text; i++) n += (size_t)snprintf(text + n, sizeof text - n, "\nMissing: %s, needed by %s", list.line[i].what, list.line[i].users);
    return text;
}
/* the names of all mods that are in one state, "" = none */
static const char* mods_that(enum ModIs is, enum ModIs or_is, char* out, size_t room) {
    size_t n = 0;
    out[0] = 0;
    for (int i = 0; i < g_mods.count; i++) {
        const struct Mod* const m = &g_mods.list[i];
        if (m->shown && (m->is == is || m->is == or_is) && n + strlen(m->name) + 3 < room) n += (size_t)snprintf(out + n, room - n, "%s%s", n ? ", " : "", m->name);
    }
    return out;
}

/* the mods that lie there, for switches.cfg and state.txt: nothing is taken into a game. Answers what they are missing */
static const char* list_mods(void) {
    const char* roots[MOD_ROOTS];
    mods_begin();
    const char* const missing = tell_needs(roots, mod_roots(roots));
    mods_settle(), switches_complete(), mods_wait(), state_write();
    return missing;
}
static int read_mods(int pid) {
    struct ModSet s = {0};
    char game[1024];
    const char* roots[MOD_ROOTS];
    const int count = mod_roots(roots);
    if (g_ended_well) g_ended_well = 0, old_turn();
    mods_begin();
    if (prepare_look(roots, count, 0) == PREPARE_MISSING) notice("there are new models to prepare. Close the game and wait for the notice.");
    if (box_game(pid, game, sizeof game)) game_files(&s, game);
    else printf("game files: its folder was not found\n"), box_tell(pid);
    tell_needs(roots, count);
    mods_gather(&s, roots, count);
    mods_settle(), switches_complete(), state_write();
    const int mods = s.mods, images = mods ? mods_images(&s, ASSETS_PATH) : 0, all = mods + s.loose;
    char names[1024];
    printf("mods: %d files of code (%s), %d files in memory (%zu KB) and %d on the disk, %d left out, %d pictures, %d models, %llu KB of code\n", mods, mods_that(MOD_IS_ON, MOD_IS_ON, names, sizeof names), s.files, s.size >> 10, s.on_disk, s.skipped, images, s.loose, (unsigned long long)(s.dll_room >> 10));
    g_models_in = s.loose;
    if (s.loose) show_data(pid);
    free(g_from_folder.pack);
    g_from_folder.pack = s.pack, g_from_folder.size = s.size, g_from_folder.dll_room = s.dll_room;
    s.pack = 0;
    homes_keep(&s, roots, count);
    mods_free(&s);
    return all;
}
#else
static uint8_t* read_host(size_t* len) {
    uint8_t* const p = slurp(BLOB_PATH, len);
    if (!p) printf("cannot read " BLOB_PATH "\n");
    return p;
}
#endif

static int same_contract(const struct VpHead* h, size_t len) {
    if (h->magic != VP_HEAD_MAGIC) { printf("error: " BLOB_PATH " is not an in-game part\n"); return 0; }
    if (h->abi != VP_HEAD_ABI) {
        printf("error: the in-game part is version %u and this loader is %u: %s is needed. The game is left alone\n", h->abi, VP_HEAD_ABI,
               h->abi > VP_HEAD_ABI ? "the new loader" : "a new in-game part");
        return 0;
    }
    if (h->tramp_slot + 8 > len || h->frame_tramp_slot + 8 > len) { printf("error: the in-game part has an odd header\n"); return 0; }
    return 1;
}

static int pick_layer(uint8_t** blob, size_t* len) {
    struct VpHead h;
    for (size_t left = *len, size; left; *blob += size, left -= size) {
        memset(&h, 0, sizeof h);
        if (left >= sizeof h) memcpy(&h, *blob, sizeof h);
        size = h.near_file + h.far_file + h.move_sites * 4;
        if (!same_contract(&h, left)) return 0;
        if (size < sizeof h || size > left) { printf("error: the in-game part is incomplete\n"); return 0; }
        if (h.game != g_game->number) continue;
        *len = h.near_file + h.far_file;
        return !move_layer(*blob, *len, *blob + *len, h.move_sites);
    }
    printf("error: there is no in-game part for %s: the game is left alone\n", g_game->name);
    return 0;
}

/* one notice for the whole start: who is in, who is not */
static enum { START_NONE, START_EMPTY, START_BARE, START_MODS } g_start; /* what was found for this game; none: nobody looked; bare: mods, but it starts without them (watchmods.h) */
static void announce(int st) {
    char in[700], bad[400], off[400];
    if (g_start == START_NONE) return;
    if (g_start == START_BARE) {
        notice("this start is without mods: the game closed twice within a minute and nothing says which mod it was.\nThey are back at the next start after a minute of play. Best switch off first what you added last.");
        return;
    }
    mods_that(MOD_IS_LOADED, MOD_IS_ON, in, sizeof in), mods_that(MOD_IS_FAILED, MOD_IS_FAILED, bad, sizeof bad), mods_that(MOD_IS_CRASHED, MOD_IS_CRASHED, off, sizeof off);
    if (g_start == START_MODS && st != INSTALLED) {
        for (int i = 0; i < g_mods.count; i++)
            if (g_mods.list[i].is == MOD_IS_ON) mod_set(&g_mods.list[i], MOD_IS_FAILED, APP_NAME " did not get into the game, the log says why");
        state_write(), notice("could not load the mods. Check " SAY_PATH);
        return;
    }
    const int some = g_start == START_MODS;
    notice("%s%s%s%s%s%s", some ? "mods loaded\n" : g_mods.count ? "no mod to start, see state.txt" : "no mods in " MODS_HOME "/asi or /dll", some ? in : "",
           *bad ? "\nNot running, see state.txt: " : "", bad, *off ? "\nSwitched off after a crash: " : "", off);
}

static int install(int pid) {
    const int mode = mode_to_run(read_mode());
    g_start = START_NONE;
    if (mode == VP_MODE_UNKNOWN) { printf("unknown mode: doing nothing\n"); return GIVE_UP; }

    const int frame_hook = vp_mode_has_frame_hook(mode);
    if (g_only_data && mode != VP_MODE_LOOK && !data_ready(pid)) {
        printf("the script slots do not hold what is expected: the game is still opening, or another program is in them\n");
        return RETRY;
    }
    if (!g_only_data && !has_prologue(pid, g_game->ped, kPrologue)) {
        printf("the first bytes of PLAYER_PED_ID are not the expected ones\n");
        return RETRY;
    }
    if (!g_only_data && !has_prologue(pid, g_game->draw_reset, g_game->draw_prologue)) {
        printf("the first bytes of the draw list function are not the expected ones\n");
        return RETRY;
    }
    if (mode == VP_MODE_LOOK) { look(pid); return GIVE_UP; }
#ifdef MODS_FOLDER
    g_start = suspected(NOBODY) >= BARE_AFTER && (list_mods(), mods_wait()) ? START_BARE : read_mods(pid) ? START_MODS : START_EMPTY;
    if (g_start != START_MODS) {
        printf(g_start == START_BARE ? "a start without mods: the game has ended early twice and nothing names a mod\n" : "no mods to start\n");
        watch_begin(pid, 0, now_ms());
        return GIVE_UP;
    }
#endif
    tell_time("folder read");
    size_t len = 0;
    uint8_t* const layers = read_host(&len);
    if (!layers) return RETRY;
    uint8_t* blob = layers;
    if (!pick_layer(&blob, &len)) { free(layers); return GIVE_UP; }
    struct VpHead h;
    memcpy(&h, blob, sizeof h);
    uint64_t base = 0;
    int st = prepare(pid, blob, len, (uint64_t)mode, &base);
    free(layers);
    if (st != INSTALLED) return st;
    base_glob = base;
    if (mode == VP_MODE_INIT) { printf("mode init: nothing is hooked\n"); return GIVE_UP; }

    const uint64_t dest = mode == VP_MODE_RAW ? tramp_va(g_near, HOOK_PED) : jump_va(g_near, HOOK_PED);
    printf("step: %s\n", g_only_data ? "the script slots" : "hook on the scripts' turn");
    if (g_only_data) {
        install_lock();
        const int bad = (frame_hook && turn_on(pid, base, &h)) || gate_open(pid, g_near);
        install_unlock();
        if (bad) { printf("could not change the script slots\n"); return GIVE_UP; }
        printf("in-game part installed through data: pid %d base 0x%llx gate 0x%llx\n", pid, (unsigned long long)base, (unsigned long long)(g_near + GATE_CODE));
        return INSTALLED;
    }
    if (patch(pid, g_game->ped, dest) != INSTALLED) return GIVE_UP; // our part is in the game already: never a second one
    uint64_t real = 0;
    const uint64_t pad_read = base + h.pad_read;
    if (mem_read(pid, base + offsetof(struct VpHead, pad_real), &real, 8)) real = 0;
    if (real) printf("pad filter: %s\n", !slot_holds(pid, g_game->slot_pad, real) ? "left out, another program has changed the slot since" : mem_write(pid, g_game->slot_pad, &pad_read, 8) ? "failed" : "in place");
    printf("in-game part installed: pid %d base 0x%llx target 0x%llx drawing %s\n", pid,
           (unsigned long long)base, (unsigned long long)dest,
           frame_hook ? "yes" : "no");
    return INSTALLED;
}

static int only_loader(void) {
    const int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return 0;
    struct sockaddr_in a = {0};
    a.sin_family = AF_INET;
    a.sin_port = htons(LOCK_PORT);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    for (int tries = 0; tries < 10; tries++) {
        if (!bind(s, (struct sockaddr*)&a, sizeof a)) return !listen(s, 1);
        usleep(100000);
    }
    return 0;
}

static void print_counters(int pid) {
    uint64_t d[4], f[3];
    if (!base_glob || mem_read(pid, base_glob + offsetof(struct VpHead, dbg), d, sizeof d) ||
        mem_read(pid, base_glob + offsetof(struct VpHead, frame_dbg), f, sizeof f))
        return;
    fprintf(stdout, "dbg in %llu tick %llu body %llu out %llu | frames %llu drawn %llu busy %llu\n",
           (unsigned long long)d[0], (unsigned long long)d[1], (unsigned long long)d[2],
           (unsigned long long)d[3], (unsigned long long)f[0], (unsigned long long)f[1],
           (unsigned long long)f[2]);
}

static int can_enter(int pid) {
    static int seen_pid;
    static uint64_t since;
    if (seen_pid != pid) seen_pid = pid, since = 0;
    if (!import_at(pid, g_game->slot_malloc) || !import_at(pid, g_game->slot_memset)) return 0;
    if (g_only_data) since = since ? since : now_ms();
    return (since && now_ms() - since >= ENTER_AFTER_MS) || now_ms() - g_born >= ENTER_MS;
}

enum { GAME_WAIT, GAME_KNOWN, GAME_STRANGE };
static int game_hidden(int pid) {
    const uint64_t base = (uint64_t)kernel_dynlib_mapbase_addr(pid, 0);
    uint8_t code[GAME_MARK_SIZE];
    const int read = base && !mem_read(pid, base, code, sizeof code), hidden = only_runs(pid, base) || (read && all_zero(code, sizeof code));
    printf("the game starts at 0x%llx%s\n", (unsigned long long)base, hidden ? " and its code is protected" : read ? "" : " and its code could not be read");
    return hidden;
}
static const struct GameVersion* hidden_game(int pid, int forced) {
    static int seen_pid;
    static uint64_t since;
    const uint64_t base = (uint64_t)kernel_dynlib_mapbase_addr(pid, 0);
    const struct GameVersion* const g = game_by_data(pid, base, forced);
    if (!g) return since = 0, g;
    if (seen_pid != pid || !since) seen_pid = pid, since = now_ms();
    return forced || only_runs(pid, base) || only_runs(pid, g->ped) || now_ms() - since >= HIDDEN_MS ? g : 0;
}
static int g_hidden;
static int know_game(int pid) {
    const int forced = mode_wants_data(read_mode());
    g_only_data = 0, g_ours_count = 0, g_shift = 0;
    g_game = forced ? 0 : game_version(pid);
    if (g_game && code_locked(pid, g_game, 0)) g_game = 0;
    if (!g_game && (g_game = hidden_game(pid, forced))) g_only_data = 1;
    if (g_game) {
        printf("game version: %s\n", g_game->name);
        printf("way in: %s. The game starts at 0x%llx\n", g_only_data ? "only data is changed" : "code is changed, the mode file asks for it", (unsigned long long)(GAME_HOME + g_shift));
        return GAME_KNOWN;
    }
    if (now_ms() - g_born < KNOW_MS) return GAME_WAIT;
    g_hidden = game_hidden(pid);
    printf("unknown game: it is left alone. Known:");
    const uint64_t base = (uint64_t)kernel_dynlib_mapbase_addr(pid, 0);
    int level = 0;
    intptr_t where = 0;
    for (size_t i = 0; i < GAMES; i++) printf(" %s (%d of %d of its constants)", kGames[i].name, base >= GAME_HOME ? data_marks_seen(pid, &kGames[i], base - GAME_HOME) : 0, GAME_MARKS);
    printf("\nfirst page: 0x%016llx\n", (unsigned long long)page_entry(pid, base, &level, &where));
    return GAME_STRANGE;
}
static void tell_strange(int pid) {
#ifdef MODS_FOLDER
    static const char* const kTitles[] = {"PPSA38500", "PPSA01547"};
    char title[BOX_TITLE + 1];
    for (size_t i = 0; box_title(pid, title) && i < sizeof kTitles / sizeof *kTitles; i++)
        if (!strcmp(title, kTitles[i])) { notice(g_hidden ? "this console protects the game code. It will open without mods." : "this version of the game is not supported. It will open without mods."); return; }
#else
    (void)pid;
#endif
}

static void wait_for_game(int seen, int entering) {
    for (int ms = 0; ms < POLL_S * 1000; ms += WATCH_GAME_MS) {
        nap(WATCH_GAME_MS);
        if ((entering && now_ms() - g_born < HURRY_MS) || find_game(seen) != seen) return;
    }
}

static int hook_present(int pid) {
    if (g_only_data) return gate_there(pid);
    uint8_t b = 0;
    return mem_read(pid, g_game->ped, &b, 1) || b == 0xe9;
}

#define STRANGE_LIMIT 30
int sceKernelSetProcessName(const char*);
int main(void) {
    setvbuf(stdout, 0, _IOLBF, 0);
    signal(SIGPIPE, SIG_IGN);
    rest_at_the_end();
#ifdef MODS_FOLDER
    if (!only_loader()) { notice("already running."); return 1; }
    sceKernelSetProcessName(APP_NAME ".elf"); /* what payload managers list; without a name it is one more payload.elf */
    make_places();
    printf(APP_NAME " " APP_VERSION " (GPL-3.0, see README), firmware %08x\n", kernel_get_fw_version());
    say_keep();
    prepare_start(&kPrepareHooks, CONVERTED_HOME);
    if (find_game(NO_GAME) < 0) {
        const char* const missing = list_mods();
        notice("version " APP_VERSION " is ready.\nMods folder: " MODS_HOME "%s", missing);
    }
#else
    if (!only_loader()) { printf("another loader is running: leaving\n"); return 1; }
#endif
    mem_begin();
    printf("waiting for the game\n");
#ifdef MODS_FOLDER
    say_keep();
    unlink(DATA_HOME "/stop"); // from before this start: it was not meant for us
#endif
    int done = -1, gave_up = -1, lost = -1;
    int seen = -1, entering = 0;
    int strange = 0, idle = 0;
    for (;; done > 0 && done == seen ? wait_and_serve(done) : wait_for_game(seen, entering)) {
#ifdef MODS_FOLDER
        if (!unlink(DATA_HOME "/stop")) { printf("told to stop (" DATA_HOME "/stop)%s\n", done > 0 ? ": the mods in this game keep running, but nothing they save reaches the disk any more" : ""); say_keep(); return 0; }
#endif
        uint64_t gone_at = now_ms();
        const int pid = look_for_game(seen, &gone_at);
        const int fresh = pid != seen;
        seen = pid, entering = 0;
        if (fresh) watch_end(gone_at), g_born = now_ms();
        if (pid < 0) {
            if (!idle++) disk_let_go(), printf("no game\n");
            done = -1;
#ifdef MODS_FOLDER
            hide_data();
            prepare_turn();
#endif
            continue;
        }
        idle = 0;
        if (fresh) strange = 0;
        if (pid == gave_up) { watch(pid, 0); continue; }
        if (pid == done) {
            print_log(pid);
            sync_files(pid);
            print_counters(pid);
            if (!hook_present(pid) && lost != pid) lost = pid, printf("another program has taken our entry out of this game: the mods stand still until the game is opened again\n");
            continue;
        }
        if (fresh) printf("new game, pid %d\n", pid), g_game = 0;
        if (!g_game) {
            const int known = know_game(pid);
            if (known == GAME_STRANGE) gave_up = pid, tell_strange(pid);
            if (known != GAME_KNOWN) { entering = known == GAME_WAIT; continue; }
        }
        if (!can_enter(pid)) { entering = 1; continue; }
        base_glob = 0;
        const int st = install(pid);
        if (st == INSTALLED) done = pid;
        else if (st == GIVE_UP) gave_up = pid;
        else if (++strange == STRANGE_LIMIT) { printf("unknown game: giving up\n"); gave_up = pid; }
        if (done == pid || (gave_up == pid && strange < STRANGE_LIMIT && find_game(pid) == pid)) announce(st);
    }
}
