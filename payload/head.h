#pragma once
#include <stddef.h>
#include <stdint.h>

#define VP_HEAD_MAGIC 0x54534856u
#define VP_HEAD_ABI 27u
#define VP_LOG_SIZE 32768u
#define VP_INIT_DONE 5u
#define VP_INIT_DATA 3u
#define VP_INIT_WAIT 6u
#define VP_BLOCK_MAX (32u << 20)
#define VP_DLLS_MAX (64u << 20)

struct VpHead {
    uint32_t magic;
    uint32_t abi;
    uint64_t hook_stub;
    uint64_t tramp_slot;
    uint64_t mode;
    uint64_t mem_size;
    uint64_t asm_stub;
    uint64_t init_state;
    uint64_t dbg[4];
    uint64_t frame_stub;
    uint64_t frame_tramp_slot;
    uint64_t frame_hook;
    uint64_t frame_dbg[3];
    uint64_t thread_base;
    uint64_t log_text;
    uint64_t log_total;
    uint64_t files;
    uint64_t saves;
    uint64_t saves_size;
    uint64_t pad_read;
    uint64_t pad_real;
    uint64_t assets;
    uint64_t assets_size;
    uint64_t fetches;
    uint64_t sysarch;
    uint64_t sigaction;
    uint64_t probe;
    uint64_t watches;
    uint64_t data;
    uint64_t data_state;
    uint64_t near_file;
    uint64_t far_file;
    uint64_t far_size;
    uint64_t far_sites, far_site_count;
    uint64_t dll_room, dll_room_size;
    uint64_t disk;
    uint64_t disk_size;
    uint64_t reads;
    uint64_t disk_stamp;
    uint64_t disk_must;
    uint64_t game;
    uint64_t go;
    uint64_t move_sites;
    uint64_t by_data;
    uint64_t pad_entry;
    uint64_t turn_stub, turn_real;
    uint64_t map;
    uint64_t menu_told;
    uint64_t guard;
    uint64_t game_from, game_to; /* the game's code */
    uint64_t map_list; /* struct VpMapList */
    uint64_t status_entry, status_real; /* the game's question to the console about its own state (sceSystemServiceGetStatus) */
    uint64_t sigaltstack, protect; /* protect: sceKernelMprotect */
};

enum { VP_DATA_NONE, VP_DATA_READY, VP_DATA_TAKEN };
static inline uint64_t vp_index_at(uint64_t saves_size) { return (saves_size + 15) & ~(uint64_t)15; }
static inline uint64_t vp_room_at(uint64_t mem_size) { return (mem_size + 0x3fffu) & ~(uint64_t)0x3fffu; }
#define VP_FAR 0x100000000ull
#define VP_DATA_ALIGN 64u
static inline uint64_t vp_far_at(uint64_t saves_size, uint64_t assets_size) {
    return (vp_index_at(saves_size) + assets_size + VP_DATA_ALIGN - 1) & ~(uint64_t)(VP_DATA_ALIGN - 1);
}
static inline uint64_t vp_disk_at(uint64_t saves_size, uint64_t assets_size, uint64_t far_size) {
    return (vp_far_at(saves_size, assets_size) + far_size + VP_DATA_ALIGN - 1) & ~(uint64_t)(VP_DATA_ALIGN - 1);
}

enum { VP_THING_NONE, VP_THING_CAR, VP_THING_OBJECT, VP_THING_PED };
#define VP_PROBE_THINGS 256
#define VP_PROBE_ARGS 12
struct VpProbeThing {
    uint64_t model, ref[2];
    uint64_t kind;
};
struct VpProbe {
    uint32_t asked, done;
    uint32_t each, argc;
    uint64_t native, model;
    uint64_t args[VP_PROBE_ARGS];
    uint64_t ret[2];
    uint64_t calls;
    uint64_t made;
    struct VpProbeThing things[VP_PROBE_THINGS];
};

/* Every mapping of the game, as the loader sees them from outside with one call that costs the game nothing. Inside, the kernel's answer about a single
   address takes up to 2 ms: it waits for the lock of the memory map. The loader writes only while taken == turn, and turn last; the in-game part reads
   only when turn has changed, copies the list and says so in taken. So nobody ever sees a list that is half old and half new. */
#define VP_MAP_ROOM 8192u
#define VP_MAP_RIGHTS 0xfffu
struct VpMapping { uint64_t begin, end; }; /* begin | rights: 1 read, 2 write, 4 run. In order, and none reaches into the next */
struct VpMapList {
    struct VpMapping line[VP_MAP_ROOM];
    uint64_t made; /* ms since 1970, right before the kernel was asked */
    uint32_t count, turn;
    uint8_t apart[0x4000]; /* what the game writes is on another page: before a write the loader compares the whole page twice */
    uint32_t taken, asked; /* asked: not 0 any more as soon as somebody has wanted to know something */
};

/* A line in the log ring: VP_LINE_HEAD, ms since 1970, blank, frame (both hex), blank, file of the mod that runs (may be empty), VP_LINE_TEXT, text, \n */
#define VP_LINE_HEAD '\1'
#define VP_LINE_TEXT '\2'

/* What the in-game part says about the mods. The loader reads it all the time and outlives the game, so this is also what is left of a crash. */
#define VP_MODS 32
enum { VP_MOD_STARTS, VP_MOD_LOADED, VP_MOD_FAILED };
enum { VP_DOES_START, VP_DOES_SCRIPT, VP_DOES_THREAD, VP_DOES_TICK, VP_DOES_KEY, VP_DOES_EVENT, VP_DOES_DRAW, VP_DOES_HOOK, VP_DOES_SOUND };
enum { VP_CRASH_NONE, VP_CRASH_NOTED, VP_CRASH_ASKED, VP_CRASH_TAKEN }; /* asked: a mod closes the game on purpose */
struct VpMod {
    char file[96];
    uint32_t state;
    char why[92];
};
struct VpGuard {
    uint32_t now, last; /* number of a mod (row in mod[] + 1, 0 = none) | what it does << 8 */
    uint32_t crash, culprit;
    uint32_t count, changes;
    uint32_t beat; /* one more with every drawing of the game */
    uint32_t costs; /* one more with every set of new numbers in cost.. */
    uint32_t asks, covered; /* one more with every question of the game to the console about its state, and with every answer "your picture is covered" or "in the background": the console's own menu is open */
    uint64_t thread; /* the one "now" is about */
    uint32_t cost[VP_MODS], cost_ours; /* microseconds of a frame, on average over the last 10 s: each mod with all it calls, and our own part */
    uint32_t cost_in[3]; /* of the mods' time: texts for natives, questions about memory, faults (host/core/turn_meter.h) */
    char note[160];
    struct VpMod mod[VP_MODS];
};

#define VP_WATCHES 16
#define VP_WATCH_WANTED 1u
#define VP_WATCH_ON 2u
#define VP_WATCH_FAILED 3u
struct VpWatch {
    uint32_t state;
    uint32_t native;
    uint64_t fn;
    uint64_t stub;
    uint64_t original;
};
