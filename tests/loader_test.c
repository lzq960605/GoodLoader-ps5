// From the project's folder: clang -Wall -Wno-unused-function -O1 -fsanitize=undefined -fsanitize-trap=undefined -Itests/game -Igame -o /tmp/loader_test tests/loader_test.c && /tmp/loader_test
// payload/loader.c as it is, against a made-up game: real page tables in a made-up physical memory, the kernel's list of mappings, the game's import slots, and a thread that plays the game's
// (it goes through the import slots all the time and does what the borrowed code asks for). Nothing of the game itself is needed: only its addresses.
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#define FORGET_MS 1
#define BORROW_POLL_MS 1
#define BORROW_LIMIT_MS 300
#define BORROW_SLEEP_MS 150
#define BORROW_LEAVE_MS 20
#ifndef TEST_FOLDER
#define TEST_FOLDER "goodloader_test"
#endif
#define INSTALL_LOCK_ROOT "/tmp/" TEST_FOLDER
#define INSTALL_LOCK INSTALL_LOCK_ROOT "/run/install.lock"
#define INSTALL_LOCK_MS 1200
#define MAP_EVERY_MS 100
static int game_sysctl(int* mib, unsigned n, void* out, size_t* len, void* in, size_t in_len);
#define GAME_SYSCTL game_sysctl
static int list_sysctl(int* mib, unsigned n, void* out, size_t* len, void* in, size_t in_len);
#define PROCESS_SYSCTL list_sysctl
#define GONE_MS 20
static int g_rest_to = -1, g_rests; // the kernel channel is put to rest: counted, and told to a parent
static void test_rest(void) { g_rests++; if (g_rest_to >= 0 && write(g_rest_to, "r", 1) != 1) _exit(9); }
#define kernel_rest test_rest
#define main loader_main
// as payload/app.c does it, but every place lies in a folder of the test
#define MODS_FOLDER TEST_FOLDER "/mods"
#define MODS_HOME "/tmp/" MODS_FOLDER
#define DATA_HOME MODS_HOME "/.own"
#define LOG_HOME INSTALL_LOCK_ROOT "/logs"
#define SAY_PATH LOG_HOME "/all.log"
#define SAY_MODS LOG_HOME "/one"
#define SAVES_DIR DATA_HOME "/saves"
#define MODE_PATH DATA_HOME "/mode.txt"
#define ASSETS_PATH DATA_HOME "/pictures.pak"
#define CONVERTED_HOME DATA_HOME "/converted"
#define DISK_PATH DATA_HOME "/files.pak"
#define LOOSE_FILE DATA_HOME "/loose.txt"
#define LOOSE_EXTRA DATA_HOME "/ask.txt"
#define LOOSE_ROOT MODS_HOME "/"
#define BOX_ROOT INSTALL_LOCK_ROOT "/sandbox"
#include <sys/mount.h>
static int box_statfs(const char* path, struct statfs* s);
#define box_statfs box_statfs
#include "../payload/loader.c"
#undef main
#undef printf
const uint8_t vp_host_begin[1], vp_host_end[1];
int sceKernelSendNotificationRequest(int a, struct Notice* n, size_t size, int b) { (void)a, (void)n, (void)size, (void)b; return 0; }
int sceKernelSetProcessName(const char* name) { (void)name; return 0; }
void prepare_begin(const struct PrepareHooks* hooks, const char* store) { (void)hooks, (void)store; }
enum PrepareState prepare_look(const char* const* roots, int count, int may_work) { (void)roots, (void)count, (void)may_work; return PREPARE_SAME; }
const char* prepare_folder(int i, int* over) { (void)i, (void)over; return 0; }
int prepare_refused(const char* path) { (void)path; return 0; }
static const char* g_title; // of the game that runs, 0 = the console does not say
int sceKernelGetAppInfo(int pid, struct BoxApp* app) { (void)pid; if (g_title) strcpy(app->bytes + 20, g_title); return g_title ? 0 : -1; }
static struct { char from[300], on[300]; int refused, busy; } g_mount; // the one mount there is
int nmount(struct iovec* w, unsigned n, int flags) {
    assert(n == 6 && flags == MNT_RDONLY && !strcmp(w[1].iov_base, "nullfs") && !strcmp(w[2].iov_base, "from") && !strcmp(w[4].iov_base, "fspath") && box_folder(w[5].iov_base));
    if (g_mount.refused) return errno = EPERM, -1;
    return strcpy(g_mount.from, w[3].iov_base), strcpy(g_mount.on, w[5].iov_base), 0;
}
int unmount(const char* path, int flags) { assert(!flags && !strcmp(path, g_mount.on)); return g_mount.busy ? -1 : (g_mount.on[0] = 0, 0); }
static int (box_statfs)(const char* path, struct statfs* s) {
    memset(s, 0, sizeof *s), strcpy(s->f_mntonname, strcmp(path, g_mount.on) ? "/" : path);
    if (!strcmp(path, g_mount.on)) strcpy(s->f_fstypename, "nullfs"), snprintf(s->f_mntfromname, sizeof s->f_mntfromname, "/user%s", g_mount.from), s->f_flags = MNT_RDONLY;
    return 0;
}
static void hush(void) { unlink(SAY_PATH); }
static int said(const char* what) { // a line of the loader's log since the last hush()
    static char text[1 << 16];
    FILE* const f = fopen(SAY_PATH, "r");
    const size_t n = f ? fread(text, 1, sizeof text - 1, f) : 0;
    if (f) fclose(f);
    text[n] = 0;
    return strstr(text, what) != 0;
}

// ---- the console: physical memory with page tables in it, a process record, mappings
static int g_pid = 76; // every made-up game is a process of its own
#define DMAP 0xffff800000000000ull
#define PROC 0xffffa00000001000ull
#define SPACE 0xffffa00000002000ull
#define ROOM (96u << 20)
intptr_t KERNEL_ADDRESS_DMAP_BASE = (intptr_t)DMAP;
const off_t KERNEL_OFFSET_PROC_P_PID = 0xbc, KERNEL_OFFSET_PROC_P_VMSPACE = 0x200, KERNEL_OFFSET_VMSPACE_VM_PMAP = 0x2e8;
static uint8_t* g_ram;
static uint64_t g_ram_used = 0x4000, g_top;
static struct { uint64_t begin, end; int rights; char name[16]; } g_map[64];
static int g_maps, g_kernel_writes, g_closing, g_code_reads = 1, g_state = 1;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
enum { FN_SLEEP, FN_PAD, FN_MALLOC, FN_FREE, FN_MEMSET, FN_MMAP, FN_ERROR, FN_LEFT, FN_SYSTEM, FN_MUNMAP, FN_STATUS, FNS };
#define LIB 0x800530000ull
static uint64_t fn_at(int n) { return LIB + 0x10 + (uint64_t)n * 0x40; }

static uint64_t* entry_of(uint64_t va, int make) {
    uint64_t table = g_top;
    for (int level = 3;; level--) {
        uint64_t* const e = (uint64_t*)(g_ram + table) + (va >> (12 + 9 * level) & 511);
        if (!level) return e;
        if (!*e) { if (!make) return 0; *e = g_ram_used | 7, g_ram_used += 0x1000; assert(g_ram_used < ROOM); }
        table = *e & PTE_FRAME;
    }
}
static void map_put(uint64_t at, uint64_t size, int rights, const char* name, int there) {
    assert(!(at % GAME_PAGE) && !(size % GAME_PAGE) && g_maps < 64);
    g_map[g_maps].begin = at, g_map[g_maps].end = at + size, g_map[g_maps].rights = rights, snprintf(g_map[g_maps].name, 16, "%s", name), g_maps++;
    g_ram_used = (g_ram_used + GAME_PAGE - 1) & ~(GAME_PAGE - 1);
    uint64_t physical = g_ram_used;
    if (!there) return;
    g_ram_used += size;
    assert(g_ram_used < ROOM - (1u << 20));
    for (uint64_t p = 0; p < size; p += 0x1000)
        *entry_of(at + p, 1) = (physical + p) | 5 | (rights & 2 ? PTE_WRITE : 0) | (rights & 4 ? 0 : PTE_NO_RUN) | (rights == 4 ? PTE_RUN_ONLY : 0);
}
static uint8_t* ram_at(uint64_t va) { uint64_t* const e = entry_of(va, 0); return e && *e & 1 ? g_ram + (*e & PTE_FRAME) + (va & 0xfff) : 0; }
static int in_map(uint64_t va) { for (int i = 0; i < g_maps; i++) if (va >= g_map[i].begin && va < g_map[i].end) return i; return -1; }

static uint8_t* kernel_at(uint64_t k, size_t n) {
    static uint8_t proc[0x1000], space[0x1000];
    const uint32_t record[4] = {g_closing ? 0x2000 : 0, 0, (uint32_t)g_state, (uint32_t)g_pid};
    const uint64_t top = DMAP + g_top, where = SPACE;
    memcpy(proc + KERNEL_OFFSET_PROC_P_PID - 12, record, 16), memcpy(proc + KERNEL_OFFSET_PROC_P_VMSPACE, &where, 8), memcpy(space + KERNEL_OFFSET_VMSPACE_VM_PMAP + PMAP_TOP, &top, 8);
    if (k >= PROC && k + n <= PROC + 0x1000) return proc + (k - PROC);
    if (k >= SPACE && k + n <= SPACE + 0x1000) return space + (k - SPACE);
    assert(k >= DMAP && k + n <= DMAP + ROOM);
    return g_ram + (k - DMAP);
}
int kernel_copyout(intptr_t from, void* to, size_t n) { return memcpy(to, kernel_at((uint64_t)from, n), n), 0; }
int kernel_copyin(const void* from, intptr_t to, size_t n) {
    assert(n <= 0x1000 && !(((uint64_t)to & 0xfff) + n > 0x1000)); // one page at a time
    g_kernel_writes++;
    uint8_t* const at = kernel_at((uint64_t)to, n);
    if (n == 8 && !((uint64_t)to & 7)) __atomic_store_n((uint64_t*)at, *(const uint64_t*)from, __ATOMIC_SEQ_CST);
    else memcpy(at, from, n);
    return 0;
}
intptr_t kernel_get_proc(pid_t pid) { return pid == g_pid ? (intptr_t)PROC : 0; }
uint64_t kernel_get_ucred_authid(pid_t pid) { (void)pid; return 1; }
int kernel_set_ucred_authid(pid_t pid, uint64_t id) { (void)pid, (void)id; return 0; }
int kernel_get_ucred_caps(pid_t pid, uint8_t caps[16]) { (void)pid; memset(caps, 0, 16); return 0; }
int kernel_set_ucred_caps(pid_t pid, const uint8_t caps[16]) { (void)pid, (void)caps; return 0; }
int kernel_get_vmem_protection(pid_t pid, intptr_t at, size_t n) { (void)pid, (void)n; const int i = in_map((uint64_t)at); return i < 0 ? -1 : g_map[i].rights; }
int kernel_set_vmem_protection(pid_t pid, intptr_t at, size_t n, int rights) { (void)pid, (void)n; g_kernel_writes++; const int i = in_map((uint64_t)at); if (i < 0) return -1; g_map[i].rights = rights; return 0; }
int kernel_proc_getpaddr(pid_t pid, intptr_t at, uint64_t* physical, uint64_t* left) { (void)pid; uint8_t* const p = ram_at((uint64_t)at); if (!p) return -1; *physical = (uint64_t)(p - g_ram), *left = 0x1000; return 0; }
int kernel_dynlib_handle(pid_t pid, const char* name, uint32_t* handle) { (void)pid; *handle = 0x2001; return strcmp(name, "libkernel.sprx") && strcmp(name, "libSceSystemService.sprx"); }
static int g_no_system, g_no_status; // this firmware has no sceKernelMapNamedSystemFlexibleMemory; the system service cannot be asked for its function
intptr_t kernel_dynlib_dlsym(pid_t pid, uint32_t handle, const char* name) {
    static const struct { const char* name; int fn; } kNames[] = {{"sceSystemServiceGetStatus", FN_STATUS}, {"mmap", FN_MMAP}, {"__error", FN_ERROR}, {"sceKernelAvailableFlexibleMemorySize", FN_LEFT}, {"sceKernelMapNamedSystemFlexibleMemory", FN_SYSTEM}, {"munmap", FN_MUNMAP}};
    (void)pid, (void)handle;
    for (size_t i = 0; i < sizeof kNames / sizeof *kNames; i++) if (!strcmp(name, kNames[i].name) && !(g_no_system && kNames[i].fn == FN_SYSTEM) && !(g_no_status && kNames[i].fn == FN_STATUS)) return (intptr_t)fn_at(kNames[i].fn);
    return 0;
}
intptr_t kernel_dynlib_mapbase_addr(pid_t pid, uint32_t handle) { (void)pid, (void)handle; return 0x400000; }
uint32_t kernel_get_fw_version(void) { return 0x11400000; }
int mdbg_copyout(pid_t pid, intptr_t from, void* to, size_t n) {
    if (pid != g_pid) return -1;
    for (size_t i = 0; i < n;) {
        const uint64_t va = (uint64_t)from + i;
        const size_t k = 0x1000 - (va & 0xfff) < n - i ? 0x1000 - (va & 0xfff) : n - i;
        const int m = in_map(va);
        const uint8_t* const p = ram_at(va);
        if (m < 0) return -1;
        if (!p || (g_map[m].rights == 4 && !g_code_reads)) memset((uint8_t*)to + i, 0, k);
        else if (k == 8 && !(va & 7)) *(uint64_t*)((uint8_t*)to + i) = __atomic_load_n((const uint64_t*)p, __ATOMIC_SEQ_CST);
        else memcpy((uint8_t*)to + i, p, k);
        i += k;
    }
    return 0;
}
static int g_listed; // how often the kernel went through the whole map
static int game_sysctl(int* mib, unsigned n, void* out, size_t* len, void* in, size_t in_len) {
    (void)n, (void)in, (void)in_len;
    assert(mib[2] == KERN_PROC_VMMAP && mib[3] == g_pid);
    const size_t want = (size_t)g_maps * sizeof(struct kinfo_vmentry);
    g_listed++;
    if (!out) return *len = want, 0;
    if (*len < want) return errno = ENOMEM, -1;
    for (int i = 0; i < g_maps; i++) { // in the order of the addresses
        int k = 0;
        for (int j = 0; j < g_maps; j++) k += g_map[j].begin < g_map[i].begin;
        ((struct kinfo_vmentry*)out)[k] = (struct kinfo_vmentry){sizeof(struct kinfo_vmentry), g_map[i].rights, g_map[i].begin, g_map[i].end, {0}};
    }
    return *len = want, 0;
}

// ---- the game: its slots, and a thread that comes through them
static uint64_t g64(uint64_t va) { uint8_t* const p = ram_at(va); assert(p); return __atomic_load_n((uint64_t*)p, __ATOMIC_SEQ_CST); }
static void p64(uint64_t va, uint64_t v) { uint8_t* const p = ram_at(va); assert(p); __atomic_store_n((uint64_t*)p, v, __ATOMIC_SEQ_CST); }
static int g_calls[FNS], g_budget, g_asleep, g_no_pool, g_pool_elsewhere; // g_budget: so many pieces the game's own budget still gives
static char g_name[16];
static uint64_t g_heap;
static uint64_t game_call(uint64_t fn, const uint64_t a[6]) {
    int n = -1;
    for (int i = 0; i < FNS; i++) if (fn == fn_at(i)) n = i;
    assert(n >= 0);
    g_calls[n]++;
    if (n == FN_MALLOC) { const uint64_t at = g_heap + 0x40; g_heap += (a[0] + 2 * GAME_PAGE) & ~(GAME_PAGE - 1); return at; }
    if (n == FN_MEMSET) { for (uint64_t i = 0; i < a[2]; i++) { uint8_t* const p = ram_at(a[0] + i); assert(p); *p = (uint8_t)a[1]; } return a[0]; }
    if (n == FN_MMAP) {
        assert(a[3] == NEW_MEMORY);
        if (!g_budget) return ~0ull;
        g_budget--;
        pthread_mutex_lock(&g_lock), map_put(a[0], a[1], (int)a[2], "anon", 1), pthread_mutex_unlock(&g_lock);
        return a[0];
    }
    if (n == FN_ERROR) return LIB + 0x3f00;
    if (n == FN_LEFT) { p64(a[0], 3u << 20); return 0; }
    if (n == FN_SYSTEM) {
        if (g_no_pool) return 0x8002000c;
        const uint64_t at = g64(a[0]) + (g_pool_elsewhere ? 0x4000000 : 0);
        assert(a[2] == PROT_RW && !a[3]);
        for (int i = 0; i < 16; i++) g_name[i] = (char)*ram_at(a[4] + (uint64_t)i);
        assert(!strcmp(g_name, APP_NAME));
        pthread_mutex_lock(&g_lock), map_put(at, a[1], PROT_RW, g_name, 1), pthread_mutex_unlock(&g_lock);
        p64(a[0], at);
        return 0;
    }
    if (n == FN_MUNMAP) {
        const int i = in_map(a[0]);
        assert(i >= 0 && g_map[i].begin == a[0] && g_map[i].end == a[0] + a[1]);
        for (uint64_t at = a[0]; at < a[0] + a[1]; at += 0x1000) *entry_of(at, 0) = 0;
        pthread_mutex_lock(&g_lock), g_map[i] = g_map[--g_maps], pthread_mutex_unlock(&g_lock);
        return 0;
    }
    return 0;
}
static volatile int g_playing;
static void through(uint64_t slot, uint64_t own) { // one call through an import slot
    const uint64_t to = g64(slot);
    struct BorrowCode want;
    if (to == own) return;
    const int m = in_map(to);
    assert(m >= 0 && (g_map[m].rights & 4)); // the game would close here
    uint64_t* const e = entry_of(to, 0);
    assert(e && *e & 1 && !(*e & PTE_NO_RUN));
    const uint8_t* const code = ram_at(to);
    uint64_t errand;
    memcpy(&errand, code + 20, 8);
    borrow_code(&want, to, errand, own, 0);
    assert(!memcmp(&want, code, sizeof want)); // whole, or the game would close here
    if (g64(errand) != ERRAND_WANTED || g_asleep) return;
    p64(errand, ERRAND_RUNNING);
    uint64_t a[6];
    for (int i = 0; i < 6; i++) a[i] = g64(errand + 16 + (uint64_t)i * 8);
    p64(errand + 64, game_call(g64(errand + 8), a));
    p64(errand, ERRAND_DONE);
}
static void* play(void* unused) {
    while (g_playing) through(g_game->slot_sleep, fn_at(FN_SLEEP)), through(g_game->slot_pad, fn_at(FN_PAD)), usleep(300);
    return unused;
}
static pthread_t g_thread;
static void start_game(int locked) { // 01.002.001 at 0x400000, its last pages only as far as the loader touches them
    static struct GameVersion game;
    free(g_ram), g_ram = calloc(1, ROOM);
    g_ram_used = 0x4000, g_maps = 0, g_top = 0x1000, g_closing = 0, g_state = 1, g_budget = 99, g_no_system = g_asleep = g_no_pool = g_pool_elsewhere = 0;
    memset(g_calls, 0, sizeof g_calls);
    g_pid++;
    game = kGames[0], g_game = &game, g_only_data = 1, g_ours_count = 0, g_shift = 0, g_proven = 0;
    map_put(0x400000, 0x8f6c000, 4, "eboot.bin", 0);
    for (uint64_t at = 0x9368000; at < 0x936c000; at += 0x1000) *entry_of(at, 1) = (g_ram_used + (at - 0x9368000)) | 5 | (locked ? PTE_RUN_ONLY : 0);
    g_ram_used += 0x4000;
    map_put(0xa2d8000, 0x4000, 1, "eboot.bin", 1), map_put(0xa7b0000, 0x4000, 1, "eboot.bin", 1); // the script interpreter's table, a class table
    map_put(0xa7e8000, 0x8000, 1, "eboot.bin", 1); // the imports
    map_put(0xafe0000, 0xe4e4000 - 0xafe0000, 3, "eboot.bin", 0);
    map_put(0xe4e4000, 0x4000, 3, "eboot.bin", 1);
    map_put(0xe4e8000, 0xebc4000 - 0xe4e8000, 3, "eboot.bin", 0);
    map_put(0xebc4000, 0x4000, 3, "eboot.bin", 1);
    map_put(LIB & ~0x3fffull, 0x4000, 5, "libkernel.sprx", 1);
    map_put(g_heap = 0x1000000000ull, 24u << 20, 3, "heap", 1);
    memset(ram_at(0xebc4000), 0x5a, 0x14e8); // the game's last variables
    p64(g_game->slot_sleep, fn_at(FN_SLEEP)), p64(g_game->slot_pad, fn_at(FN_PAD)), p64(g_game->slot_malloc, fn_at(FN_MALLOC)), p64(g_game->slot_memset, fn_at(FN_MEMSET)), p64(g_game->slot_free, fn_at(FN_FREE)), p64(g_game->slot_status, fn_at(FN_STATUS));
    g_playing = 1;
    assert(!pthread_create(&g_thread, 0, play, 0));
}
static void end_game(void) { g_playing = 0; pthread_join(g_thread, 0); }

// ---- the list of processes: which one is the game, and when is it gone?
static struct { int pids[6]; int unreadable, late; } g_look[8]; // one after the other; late: so many tries the list is longer than there is room
static int g_looks, g_tries;
static int list_sysctl(int* mib, unsigned n, void* out, size_t* len, void* in, size_t in_len) {
    enum { EACH = 256, OTHERS = 200 };
    (void)n, (void)in, (void)in_len;
    assert(mib[2] == KERN_PROC_PROC);
    if (g_look[g_looks].unreadable) { if (++g_tries == 4) g_tries = 0, g_looks++; return errno = EPERM, -1; }
    if (!out) return *len = OTHERS * EACH, 0;
    if (g_look[g_looks].late-- > 0) return errno = ENOMEM, -1;
    size_t at = 0;
    for (int i = -6; i < OTHERS; i++) { // the newest first, as the console has it
        const int pid = i < 0 ? g_look[g_looks].pids[i + 6] : 1000 + i;
        if (!pid) continue;
        struct console_proc p = {EACH, pid, "eboot.bin"};
        if (i >= 0) strcpy(p.ki_comm, "SceShellUI");
        assert(at + EACH <= *len), memcpy((char*)out + at, &p, sizeof p), at += EACH;
    }
    return *len = at + 200, memset((char*)out + at, 0, 200), g_looks++, 0;
}
static int looks(int known, int want_looks, uint64_t* gone_at) { g_looks = g_tries = 0; const int pid = look_for_game(known, gone_at); assert(g_looks == want_looks); return pid; }
#define LOOKS(...) memset(g_look, 0, sizeof g_look), memcpy(g_look, (__typeof__(g_look[0])[]){__VA_ARGS__}, sizeof(__typeof__(g_look[0])[]){__VA_ARGS__})
static void process_test(void) {
    uint64_t gone = 0;
    hush();
    LOOKS({{0}}), assert(looks(NO_GAME, 1, &gone) == NO_GAME);
    LOOKS({{656}}), assert(looks(NO_GAME, 1, &gone) == 656);
    LOOKS({{657, 656}}), assert(looks(656, 1, &gone) == 656); // a child of the game has its name for a moment
    LOOKS({{656}, .late = 2}), assert(looks(656, 1, &gone) == 656); // the list grew while we asked
    LOOKS({.unreadable = 1}, {{656}}), assert(looks(656, 1, &gone) == 656 && !gone && said("cannot be read")); // nobody can tell: nothing changes ..
    LOOKS({.unreadable = 1}), assert(looks(NO_GAME, 1, &gone) == NO_GAME); // .. either way
    LOOKS({{0}}, {{0}}, {{656}}), assert(looks(656, 3, &gone) == 656);
    LOOKS({{0}}, {.unreadable = 1}), assert(looks(656, 2, &gone) == 656);
    LOOKS({{700}}), assert(looks(656, 1, &gone) == 700); // opened again
    const uint64_t from = now_ms();
    LOOKS({{0}}, {{0}}, {{0}}), assert(looks(656, 3, &gone) == NO_GAME && gone >= from && gone < from + GONE_MS); // and the end is when it was first missed
}

// ---- point 3: the lock, and the pad's slot
static void lock_test(void) {
    int go[2], c;
    system("rm -rf " INSTALL_LOCK_ROOT);
    install_lock(); // the folders do not exist yet
    assert(g_install_lock >= 0 && !access(INSTALL_LOCK, F_OK));
    install_unlock(), assert(g_install_lock < 0);
    assert(!pipe(go));
    for (int hold = 300; hold <= 3000; hold += 2700) { // another loader has it: for a moment, and for too long
        const pid_t other = fork();
        if (!other) { install_lock(); if (write(go[1], "x", 1) != 1) _exit(1); usleep((useconds_t)hold * 1000); _exit(0); } // it ends without letting go: the lock goes with it
        assert(read(go[0], &c, 1) == 1);
        const uint64_t from = now_ms();
        hush(), install_lock();
        const uint64_t took = now_ms() - from;
        assert(said("waiting for it") && (hold < 1000 ? took >= 200 && took < 1000 && g_install_lock >= 0 : took >= INSTALL_LOCK_MS && took < 2000 && g_install_lock < 0 && said("still taken")));
        install_unlock(), kill(other, SIGKILL), waitpid(other, 0, 0);
    }
}
static void pad_test(void) {
    start_game(0), end_game();
    assert(real_pad_read(g_pid) == fn_at(FN_PAD));
    p64(g_game->slot_pad, 0), hush();
    assert(!real_pad_read(g_pid) && said("odd pad slot"));
    p64(g_game->slot_pad, g_game->ped), hush();
    assert(!real_pad_read(g_pid) && said("odd pad slot"));
}
// ---- the crash guard: the game's question to the console goes through our part, and a start without mods
static void status_test(void) {
    const uint64_t base = 0x1000000000ull, slot = kGames[0].slot_status, ours = base + 0x777;
    const struct VpHead h = {.status_entry = 0x777};
    start_game(1), end_game(), p64(base + 64, 7), hush();
    status_on(g_pid, base, &h);
    assert(g64(slot) == ours && g64(base + offsetof(struct VpHead, status_real)) == fn_at(FN_STATUS) && said("whether the game is covered: heard"));
    p64(slot, 0x1000000040), status_off(g_pid, base, &h), assert(g64(slot) == 0x1000000040); // somebody is in front of us now: not ours to change
    p64(slot, ours), status_off(g_pid, base, &h), assert(g64(slot) == fn_at(FN_STATUS));
    p64(slot, 0x936bfb8), hush(), status_on(g_pid, base, &h), assert(g64(slot) == 0x936bfb8 && said("not heard, the slot holds 0x936bfb8")); // another program has it: hands off
    status_off(g_pid, base, &h), assert(g64(slot) == 0x936bfb8);
    p64(slot, fn_at(FN_PAD)), status_on(g_pid, base, &h), assert(g64(slot) == fn_at(FN_PAD)); // some other function of the console: the slot is not what we take it for
    g_no_status = 1, p64(slot, fn_at(FN_STATUS)), status_on(g_pid, base, &h), assert(g64(slot) == ours);
    p64(slot, 0x7000000), status_on(g_pid, base, &h), assert(g64(slot) == 0x7000000), g_no_status = 0; // a function of the game
    assert(kGames[1].slot_status - kGames[1].slot_pad == kGames[0].slot_status - kGames[0].slot_pad); // both versions import the same functions in the same order around here
}
static void bare_test(void) {
    char text[4096] = "";
    system("rm -rf " MODS_HOME "; mkdir -p " MODS_HOME "/asi " DATA_HOME "; printf 'MZ' > " MODS_HOME "/asi/one.asi; printf 'MZ' > " MODS_HOME "/asi/two.asi; echo 'two = off' > " SWITCHES_PATH);
    start_game(1), end_game(), hush();
    p64(g_game->turn_slot, g_game->turn_code), p64(g_game->door_slot, g_game->door_code);
    suspects_clear(), suspect(NOBODY, 2);
    const int before = g_kernel_writes;
    assert(install(g_pid) == GIVE_UP && g_start == START_BARE && g_kernel_writes == before && g64(g_game->slot_pad) == fn_at(FN_PAD));
    assert(g_run.pid == g_pid && !g_run.at && said("a start without mods"));
    announce(GIVE_UP), assert(said("this start is without mods") && !said("no mod to start"));
    FILE* const f = fopen(STATE_PATH, "r");
    assert(f && fread(text, 1, sizeof text - 1, f) && !fclose(f) && strstr(text, "one | " MODS_HOME "/asi/one.asi | on | waits: ") && strstr(text, "two | " MODS_HOME "/asi/two.asi | off | "));
    watch_look(g_pid, now_ms() + EARLY_MS), assert(!suspected(NOBODY)); // a minute later
    system("rm " MODS_HOME "/asi/one.asi"), suspect(NOBODY, 2), hush();
    assert(install(g_pid) == GIVE_UP && g_start == START_EMPTY && said("no mods to start") && g_run.pid == g_pid), suspects_clear(); // nothing would have run anyway: no word about crashes
}

// ---- point 4: the borrowed call: where it sits, and that nothing of it is left
static int zeros(uint64_t from, uint64_t to) { for (uint64_t a = from; a < to; a += 8) if (g64(a)) return 0; return 1; }
static struct VpPcRequest* pieces(void) { // three pieces of the PC program, as the in-game part asks for them
    static struct { struct VpPcRequest r; uint8_t more[4096]; } all;
    all.r = (struct VpPcRequest){.magic = VP_PC_MAGIC, .count = 3, .span = 0x100000};
    for (int i = 0; i < 3; i++) all.r.pieces[i].rva = (uint32_t)i * 0x40000, all.r.pieces[i].size = VP_PC_PAGE * (uint32_t)(i + 1);
    return &all.r;
}
#define OWN_ROOM 0xe4e4000ull, 0xe4e4600ull
#define TAIL_ROOM 0xebc5500ull, 0xebc8000ull
static void borrow_test(void) {
    struct Memory got;
    start_game(1);
    assert(!reserve(g_pid, 0x300000, pieces(), 0, &got));
    assert(got.code >= 0x1000000000 && got.near_page > g_game->image_end && got.near_page < 0x100000000 && got.pc && g_calls[FN_MMAP] == 4 && !g_calls[FN_SYSTEM]);
    assert(zeros(OWN_ROOM) && zeros(TAIL_ROOM)); // our own place in the crash dump buffer, and nothing left in it
    assert(g64(g_game->slot_sleep) == fn_at(FN_SLEEP) && g64(g_game->slot_pad) == fn_at(FN_PAD));
    end_game();

    start_game(1), *entry_of(0xe4e4000, 0) = 0; // the game has not touched that page yet: the zeros behind the last variable, from the front
    struct Borrow b = {.by = BORROW_SLEEP};
    assert(!borrow_begin(g_pid, BORROW_SLEEP, &b) && b.errand == 0xebc5500 && b.code == 0xebc5580);
    borrow_end(&b), assert(zeros(TAIL_ROOM) && g64(g_game->slot_sleep) == fn_at(FN_SLEEP));
    p64(0xebc5540, 1), assert(!borrow_find(g_pid, &b) && b.errand == 0xebc5580), p64(0xebc5540, 0); // somebody else's word there: behind it
    end_game();

    start_game(1), g_asleep = 1; // the game does not come through: both ways are tried, both leave nothing behind
    assert(reserve(g_pid, 0x300000, pieces(), 0, &got) && zeros(OWN_ROOM) && zeros(TAIL_ROOM) && g64(g_game->slot_sleep) == fn_at(FN_SLEEP) && g64(g_game->slot_pad) == fn_at(FN_PAD));
    end_game();

    start_game(1), end_game(); // a call that never came back: its code must stay
    b = (struct Borrow){0};
    assert(!borrow_begin(g_pid, BORROW_SLEEP, &b));
    p64(b.errand, ERRAND_RUNNING);
    const uint64_t code = b.code;
    borrow_end(&b), assert(g64(code) && said("stays in the game") && g64(g_game->slot_sleep) == fn_at(FN_SLEEP));
    p64(b.errand, 0), assert(!borrow_begin(g_pid, BORROW_SLEEP, &b)); // somebody has put himself in front of our code in the meantime
    p64(g_game->slot_sleep, 0x1000000040), borrow_end(&b), assert(g64(g_game->slot_sleep) == 0x1000000040);
}

// ---- what the game may see of the console's disk: the mods' folder and nothing else
static void box_test(void) {
#define BOX BOX_ROOT "/PPSA38500_000"
    system("rm -rf " BOX_ROOT "; mkdir -p " BOX "/app0 " BOX_ROOT "/PPSA38500_001 " BOX_ROOT "/NPXS40000_000/data");
    g_title = "PPSA38500";
    assert(!box_sees(1, MODS_HOME) && box_give(1) == BOX_GIVEN && !strcmp(g_mount.from, MODS_HOME) && !strcmp(g_mount.on, BOX MODS_HOME) && box_sees(1, MODS_HOME));
    assert(box_give(1) == BOX_GIVEN); // it is there already, and it is ours
    g_mount.busy = 1, assert(box_take() == 1 && box_sees(1, MODS_HOME));
    g_mount.busy = 0, assert(!box_take() && !box_sees(1, "/tmp") && box_folder(BOX "/app0") && box_folder(BOX_ROOT "/NPXS40000_000/data"));
    g_mount.refused = 1, assert(box_give(1) == BOX_FAILED && errno == EPERM && !box_sees(1, "/tmp")), g_mount.refused = 0;
    system("mkdir -p " BOX MODS_HOME); // another program shows it all of /data
    assert(box_give(1) == BOX_HAD && !box_take() && box_sees(1, MODS_HOME));
    g_title = 0, assert(box_give(1) == BOX_UNKNOWN);
}

static void door_test(void) {
    const uint64_t near_page = 0xfc10000;
    start_game(1), end_game(), hush();
    p64(g_game->turn_slot, g_game->turn_code);
    p64(g_game->door_slot, g_game->door_code);
    assert(data_ready(g_pid) && !gate_there(g_pid));
    assert(gate_open(g_pid, near_page) == 0 && gate_there(g_pid));
    const uint64_t installed = g64(g_game->door_slot);
    assert(installed == near_page + GATE_CODE);
    assert(!data_ready(g_pid) && gate_open(g_pid, near_page) == -1);
    assert(g64(g_game->door_slot) == installed);
}

// ---- point 6: the game's own budget says no: the system's pool, for everything from then on
static int blocks_of(const char* name) { int n = 0; for (int i = 0; i < g_maps; i++) n += !strcmp(g_map[i].name, name); return n; }
static void memory_test(void) {
    struct Memory got;
    for (int budget = 0; budget <= 4; budget++) { // it gives none of the four pieces, one .. all
        start_game(1), hush(), g_budget = budget;
        assert(!reserve(g_pid, 0x300000, pieces(), 0, &got) && blocks_of("anon") == budget && blocks_of(APP_NAME) == 4 - budget && g_calls[FN_MMAP] == (budget < 4 ? budget + 1 : 4));
        assert(said(budget < 4 ? "come from the system's pool" : "come from the game's own budget") && said("refuses 16 KB") == (budget < 2));
        for (int i = 0; i < 3; i++) for (uint64_t at = 0; at < pieces()->pieces[i].size; at += 0x1000) assert(!(*entry_of(got.pc + pieces()->pieces[i].rva + at, 0) & PTE_NO_RUN)); // and it may run
        end_game();
    }
    for (int how = 0; how < 3; how++) { // no way at all: nothing of ours stays in the game
        start_game(1), hush(), g_budget = how ? 2 : 0, g_no_pool = how == 0, g_pool_elsewhere = how == 1, g_no_system = how == 2;
        const int maps = g_maps;
        assert(reserve(g_pid, 0x300000, pieces(), 0, &got) && g_maps == maps && g_calls[FN_FREE] == 1 && zeros(OWN_ROOM));
        assert(said(how == 0 ? "pool refuses 16 KB (0x8002000c)" : how == 1 ? "instead of" : "no other pool to ask") && said(how ? "no room for the PC image" : "no room for the hooks"));
        end_game();
    }
}

// ---- point 5: nothing is written into a game that is closing, and the kernel channel is at rest whenever nothing is copied and however the program ends
static void alive_test(void) {
    const uint64_t at = 0x1000000000ull, v = 5;
    start_game(1), end_game();
    p64(at + 64, 7); // (a page that is empty proves nothing)
    assert(!mem_write(g_pid, at, &v, 8) && !mem_make_executable(g_pid, at, GAME_PAGE) && !page_set_execute(g_pid, at, GAME_PAGE, 1) && !(*entry_of(at, 0) & PTE_NO_RUN));
    for (int how = 0; how < 2; how++) {
        if (how) g_closing = 0, g_state = 2; else g_closing = 1;
        const int before = g_kernel_writes;
        hush();
        assert(mem_write(g_pid, at, &v, 8) && mem_make_executable(g_pid, 0xebc4000, GAME_PAGE) && page_set_execute(g_pid, at + GAME_PAGE, GAME_PAGE, 1) && g_kernel_writes == before);
        assert(said("the game is closing") == !how); // said once
    }
    start_game(1), end_game();
    p64(at + 64, 7), g_state = 7; // a firmware whose records look different: the pid alone has to do
    assert(!mem_write(g_pid, at, &v, 8) && said("not as on the firmware we know"));
}
// ---- the log of the in-game part: a game that is gone reads as zeros for a moment, and then nothing is said to be lost
static void ring_test(void) {
    static const char line[] = "\1" "10 2 \2hello from the game\n";
    const uint64_t total = offsetof(struct VpHead, log_total);
    start_game(1), end_game();
    base_glob = g_heap, g_log_seen = 0, hush();
    memcpy(ram_at(g_heap + 0x10000), line, sizeof line - 1), p64(g_heap + offsetof(struct VpHead, log_text), g_heap + 0x10000), p64(g_heap + total, sizeof line - 1);
    print_log(g_pid), assert(said("#2 hello from the game") && g_log_seen == sizeof line - 1);
    p64(g_heap + total, 0), print_log(g_pid), assert(!said("letters of the log") && g_log_seen == sizeof line - 1);
    p64(g_heap + total, sizeof line - 1 + VP_LOG_SIZE + 7), print_log(g_pid), assert(said("7 letters of the log are lost"));
    base_glob = 0;
}
static void rest_test(void) {
    static const int kEnds[] = {0, SIGTERM, SIGSEGV, SIGABRT, SIGINT};
    for (size_t i = 0; i < sizeof kEnds / sizeof *kEnds; i++) {
        int told[2], how = 0;
        char c = 0;
        assert(!pipe(told));
        const pid_t child = fork();
        if (!child) { g_rest_to = told[1], rest_at_the_end(); if (kEnds[i]) kill(getpid(), kEnds[i]), usleep(1000000); exit(3); }
        assert(waitpid(child, &how, 0) == child && read(told[0], &c, 1) == 1 && c == 'r');
        assert(kEnds[i] ? WIFSIGNALED(how) && WTERMSIG(how) == kEnds[i] : WIFEXITED(how) && WEXITSTATUS(how) == 3);
        close(told[0]), close(told[1]);
    }
    start_game(1), end_game();
    g_rests = 0, wait_and_serve(g_pid), assert(g_rests >= POLL_S * 1000 / READ_IDLE_MS / 2); // while a game is served
}

// ---- the list of the game's mappings for the in-game part
static struct VpMapList g_theirs;
static uint32_t map_turn(uint64_t list) { assert(!mdbg_copyout(g_pid, (intptr_t)list, &g_theirs, sizeof g_theirs)); return g_theirs.turn; }
static void map_word(uint64_t at, uint32_t v) { memcpy(ram_at(at), &v, sizeof v); }
static void map_test(void) {
    start_game(1), end_game();
    const uint64_t base = 0x1000000000ull + 0x100000, list = base + 0x20000, taken = list + offsetof(struct VpMapList, taken), asked = list + offsetof(struct VpMapList, asked);
    memset(ram_at(base), 0x5a, 0x1000), p64(base + offsetof(struct VpHead, map_list), 0);
    memset(&g_list, 0, sizeof g_list), base_glob = base;
    assert(!serve_map(g_pid, 1)); // the in-game part has not told yet where its list lies
    p64(base + offsetof(struct VpHead, map_list), list), p64(base + 0x800, 1);
    const uint64_t one = 2;
    assert(!mem_write(g_pid, base + 0x800, &one, sizeof one)); // (as in the game: the way into its memory is proven by now)
    assert(!serve_map(g_pid, 0) && !map_turn(list)); // nobody has asked yet: nothing is written

    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    assert(!serve_map(g_pid, 1) && map_turn(list) == 1 && g_theirs.count == (uint32_t)g_maps && g_theirs.made / 1000 - (uint64_t)t.tv_sec <= 1);
    for (uint32_t i = 0; i < g_theirs.count; i++) {
        const int m = in_map(g_theirs.line[i].begin & ~(uint64_t)VP_MAP_RIGHTS);
        assert(m >= 0 && g_map[m].begin == (g_theirs.line[i].begin & ~(uint64_t)VP_MAP_RIGHTS) && g_map[m].end == g_theirs.line[i].end && (uint64_t)g_map[m].rights == (g_theirs.line[i].begin & VP_MAP_RIGHTS));
        assert(!i || (g_theirs.line[i].begin & ~(uint64_t)VP_MAP_RIGHTS) >= g_theirs.line[i - 1].end);
    }
    map_word(asked, 5), nap(120);
    assert(!serve_map(g_pid, 0) && !serve_map(g_pid, 1) && map_turn(list) == 1); // the game has not taken that one yet: hands off

    map_word(taken, 1), map_put(0x2000000000ull, 0x8000, 1, "new", 1);
    g_listed = 0, assert(!serve_map(g_pid, 0) && map_turn(list) == 2 && g_theirs.count == (uint32_t)g_maps && g_theirs.line[g_theirs.count - 1].begin == 0x2000000001ull);
    assert(g_listed == 1); // the size is known from the last time: once through the map, not twice
    map_word(taken, 2), assert(!serve_map(g_pid, 0) && map_turn(list) == 2); // not every time it looks ..
    nap(120), assert(!serve_map(g_pid, 0) && map_turn(list) == 3); // .. but when the time has come ..
    map_word(taken, 3), nap(600), assert(!serve_map(g_pid, 0) && map_turn(list) == 4); // .. also when nobody has asked for long: the next question must not find an old list

    while (g_maps < 64) map_put(0x3000000000ull + (uint64_t)g_maps * 0x10000, 0x4000, 3, "many", 0); // more than there was room for the last time
    map_word(taken, 4), nap(120), assert(!serve_map(g_pid, 0) && map_turn(list) == 5 && g_theirs.count == 64);

    map_word(taken, 5), nap(120), g_closing = 1; // the game is on its way out: its pages may be somebody else's already
    const int writes = g_kernel_writes;
    assert(serve_map(g_pid, 0) == -1 && g_kernel_writes == writes), g_closing = 0;

    // more than fits: neighbours with the same rights are put together; what the kernel tells in no order is left out
    static struct Region many[3 * VP_MAP_ROOM];
    static struct VpMapping out[VP_MAP_ROOM];
    const size_t n = sizeof many / sizeof *many;
    for (size_t i = 0; i < n; i++) many[i] = (struct Region){(i + 1) * GAME_PAGE, (i + 2) * GAME_PAGE, i / 3 % 2 ? 3 : 1};
    assert(!pack_map(many, n, out, 0) && pack_map(many, n, out, 1) == VP_MAP_ROOM && out[1].begin == (4 * GAME_PAGE | 3) && out[1].end == 7 * GAME_PAGE);
    many[1].begin = 0, many[2].end = many[2].begin;
    assert(pack_map(many, 5, out, 0) == 3 && out[1].begin == (4 * GAME_PAGE | 3));
    base_glob = 0, memset(&g_list, 0, sizeof g_list);
}

int main(void) {
    if (!getenv("SHOW")) assert(freopen("/dev/null", "w", stdout)); // the loader's log lines: SHOW=1 shows them
    process_test();
    lock_test();
    pad_test();
    status_test();
    bare_test();
    borrow_test();
    memory_test();
    door_test();
    box_test();
    alive_test();
    map_test();
    ring_test();
    rest_test();
    fputs("loader_test: ok\n", stderr);
    return 0;
}
