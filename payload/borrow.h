#pragma once
#include "gamemem.h"
#include "hookcode.h"
#include "gameversion.h"

#ifndef FORGET_MS
#define FORGET_MS 1000
#endif
#ifndef BORROW_POLL_MS
#define BORROW_POLL_MS 10
#define BORROW_LIMIT_MS 5000
#define BORROW_SLEEP_MS 3000
#define BORROW_LEAVE_MS 100
#endif

enum BorrowBy { BORROW_SLEEP, BORROW_DRAW };
enum { ERRAND_NONE, ERRAND_WANTED, ERRAND_RUNNING, ERRAND_DONE };
struct Errand { uint64_t state, fn, args[6], ret, out[3]; }; // out: for a call that wants a place in the game: a word it fills, a name it reads

struct __attribute__((packed)) BorrowCode {
    uint8_t save[18];
    uint8_t mov_rbx[2];
    uint64_t errand;
    uint8_t work[98];
    uint8_t entry[14];
};

static int borrow_code(struct BorrowCode* out, uint64_t at, uint64_t errand, uint64_t fn, const uint8_t* prologue) {
    static const struct BorrowCode kCode = {
        .save = {0x55, 0x48, 0x89, 0xe5,
                 0x50, 0x57, 0x56, 0x52, 0x51,
                 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,
                 0x53},
        .mov_rbx = {0x48, 0xbb},
        .work = {0x48, 0x83, 0x3b, 1,
                 0x75, 0x4d,
                 0xb8, 1, 0, 0, 0,
                 0xb9, 2, 0, 0, 0,
                 0xf0, 0x48, 0x0f, 0xb1, 0x0b,
                 0x75, 0x3c,
                 0x48, 0x81, 0xec, 0, 2, 0, 0,
                 0x0f, 0xae, 0x04, 0x24,
                 0x48, 0x8b, 0x7b, 16, 0x48, 0x8b, 0x73, 24, 0x48, 0x8b, 0x53, 32,
                 0x48, 0x8b, 0x4b, 40, 0x4c, 0x8b, 0x43, 48, 0x4c, 0x8b, 0x4b, 56,
                 0xff, 0x53, 8,
                 0x48, 0x89, 0x43, 64,
                 0x0f, 0xae, 0x0c, 0x24,
                 0x48, 0x81, 0xc4, 0, 2, 0, 0,
                 0x48, 0xc7, 0x03, 3, 0, 0, 0,
                 0x5b, 0x41, 0x5b, 0x41, 0x5a, 0x41, 0x59, 0x41, 0x58,
                 0x59, 0x5a, 0x5e, 0x5f, 0x58, 0x5d}};
    *out = kCode;
    out->errand = errand;
    if (!prologue) {
        static const uint8_t kJump[14] = {0x49, 0xbb, 0, 0, 0, 0, 0, 0, 0, 0, 0x41, 0xff, 0xe3, 0xcc};
        memcpy(out->entry, kJump, sizeof kJump), memcpy(out->entry + 2, &fn, 8);
        return 0;
    }
    return make_tramp(out->entry, at + offsetof(struct BorrowCode, entry), fn, prologue);
}

struct Borrow { int pid; enum BorrowBy by; uint64_t code, errand, slot, was; };

static int all_zero(const uint8_t* p, size_t n) {
    while (n) if (p[--n]) return 0;
    return 1;
}

static uint64_t slack_room(int pid, struct Range r, size_t size) {
    uint8_t page[GAME_PAGE];
    const size_t n = r.end - r.begin;
    if (n > sizeof page || mem_read(pid, r.begin, page, n)) return 0;
    for (uint64_t at = (r.begin + 63) & ~63ull; at + size <= r.end; at += 64)
        if (all_zero(page + (at - r.begin), size)) return at;
    return 0;
}

static int borrow_find(int pid, struct Borrow* b) {
    size_t n = 0;
    struct Region* const m = mem_map(pid, &n);
    *b = (struct Borrow){.pid = pid, .by = b->by, .slot = b->slot, .was = b->was};
    if (!m) { printf("could not read the game's memory map\n"); return -1; }
    if (!g_only_data) b->code = slack_room(pid, g_game->code_slack, sizeof(struct BorrowCode));
    for (size_t i = 0; i < GAME_DATA_SLACKS && g_game->data_slack[i].end && !b->errand; i++) {
        int level = 0;
        intptr_t where = 0;
        if ((map_protection(m, n, g_game->data_slack[i].begin, g_game->data_slack[i].end) & ~4) != PROT_RW) continue;
        const uint64_t at = slack_room(pid, g_game->data_slack[i], sizeof(struct Errand) + (g_only_data ? 64 + sizeof(struct BorrowCode) : 0));
        if (at && page_entry(pid, at, &level, &where)) b->errand = at; // a page the game has not touched yet is not in memory: the next place then
    }
    free(m);
    if (g_only_data && b->errand) b->code = (b->errand + sizeof(struct Errand) + 63) & ~63ull;
    if (!b->code) printf("no free padding left in the game's code\n");
    if (!b->errand) printf("no free padding left in the game's data\n");
    return b->code && b->errand ? 0 : -1;
}

static int borrow_hook(const struct Borrow* b, uint64_t to) {
    uint8_t jmp[JMP_LEN];
    return make_jmp(jmp, g_game->draw_reset, to) || mem_write(b->pid, g_game->draw_reset, jmp, sizeof jmp) ? -1 : 0;
}

static int borrow_wake(const struct Borrow* b) { // 0 = the import is the game's again. Somebody else in it by now: he may jump on to our code, which stays then
    uint64_t now = 0;
    if (mem_read(b->pid, b->slot, &now, sizeof now) || now != b->code) return -1;
    if (!mem_write(b->pid, b->slot, &b->was, sizeof b->was)) return 0;
    printf("could not give the game its import slot back\n");
    return -1;
}

static void borrow_end(struct Borrow* b) {
    static const uint8_t kNothing[sizeof(struct BorrowCode)];
    uint64_t state = ERRAND_RUNNING;
    if (!b->code) return;
    if (!b->slot && mem_write(b->pid, g_game->draw_reset, g_game->draw_prologue, PROLOGUE_LEN)) printf("could not take the draw hook out\n");
    else if (!b->slot || !borrow_wake(b)) { // whoever is in our code right now leaves it with a jump and never comes back into it: zeros again when nobody can be in there
        nap(BORROW_LEAVE_MS);
        if (mem_read(b->pid, b->errand, &state, sizeof state) || state == ERRAND_RUNNING || mem_write(b->pid, b->code, kNothing, sizeof kNothing) ||
            mem_write(b->pid, b->errand, kNothing, sizeof(struct Errand))) printf("the borrowed call's code stays in the game (0x%llx, state %llu)\n", (unsigned long long)b->code, (unsigned long long)state);
    }
    b->code = 0;
}

static int borrow_run(int pid, uint64_t code) {
    const uint64_t first = code & ~(GAME_PAGE - 1), size = ((code + sizeof(struct BorrowCode) + GAME_PAGE - 1) & ~(GAME_PAGE - 1)) - first;
    if (mem_make_executable(pid, first, size) || page_set_execute(pid, first, size, 1)) { printf("could not make the padding in the data executable\n"); return -1; }
    nap(FORGET_MS);
    return 0;
}

static int borrow_begin(int pid, enum BorrowBy by, struct Borrow* b) {
    struct BorrowCode code, back;
    *b = (struct Borrow){.by = by, .slot = by == BORROW_SLEEP ? g_game->slot_sleep : g_only_data ? g_game->slot_pad : 0};
    if (b->slot && (mem_read(pid, b->slot, &b->was, sizeof b->was) || b->was < g_game->image_end || b->was >> 47)) return -1;
    if (b->slot && !physical_page(pid, b->slot & ~(GAME_PAGE - 1))) return -1; // before anything is written: can this page be, and is the way into memory right? (an empty page, as ours may be, proves nothing)
    if (borrow_find(pid, b)) return -1;
    const int wrong = (b->slot ? borrow_code(&code, b->code, b->errand, b->was, 0) : borrow_code(&code, b->code, b->errand, g_game->draw_reset, g_game->draw_prologue)) ? 1 : mem_write(pid, b->code, &code, sizeof code) ? 2 :
                      mem_read(pid, b->code, &back, sizeof back) || memcmp(&back, &code, sizeof code) ? 3 : 0;
    if (wrong) {
        printf("could not write into the game's padding (step %d)\n", wrong);
        b->code = 0;
        return -1;
    }
    if (g_only_data && borrow_run(pid, b->code)) { b->code = 0; return -1; }
    if (b->slot ? mem_write(pid, b->slot, &b->code, sizeof b->code) : borrow_hook(b, b->code)) { borrow_end(b); return -1; }
    return 0;
}

static int borrow_ask(const struct Borrow* b, uint64_t fn, const uint64_t args[6], uint64_t out[3], uint64_t* ret) {
    struct Errand e = {.fn = fn};
    const uint64_t wanted = ERRAND_WANTED;
    memcpy(e.args, args, sizeof e.args), memcpy(e.out, out, sizeof e.out);
    if (mem_write(b->pid, b->errand, &e, sizeof e) || mem_write(b->pid, b->errand, &wanted, sizeof wanted)) return -1;
    int running = 0, asleep = 0;
    do {
        nap(BORROW_POLL_MS);
        if (mem_read(b->pid, b->errand, &e, sizeof e)) return -1;
        running = e.state == ERRAND_RUNNING ? running + BORROW_POLL_MS : 0;
        asleep += e.state == ERRAND_WANTED ? BORROW_POLL_MS : 0;
        if (b->slot && asleep > BORROW_SLEEP_MS) return -1;
        if (running > BORROW_LIMIT_MS) { printf("the borrowed call does not come back\n"); return -1; }
    } while (e.state != ERRAND_DONE);
    *ret = e.ret, memcpy(out, e.out, sizeof e.out);
    return 0;
}
static int borrow_call(const struct Borrow* b, uint64_t fn, const uint64_t args[6], uint64_t* ret) {
    uint64_t none[3] = {0};
    return borrow_ask(b, fn, args, none, ret);
}
