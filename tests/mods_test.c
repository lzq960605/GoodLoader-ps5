/* The loader's side: switches.cfg, the list of mods, state.txt, the log files, the crash guard. On a Mac, in the project's folder:
   xcrun clang -std=gnu11 -Wall -Wextra -Wno-unused-function -Itests/fake -Igame tests/mods_test.c -o /tmp/mods_test && /tmp/mods_test */
#include <assert.h>
#include <spawn.h>

static char g_home[] = "/tmp/mods_test.XXXXXX"; /* the test runs in here: every path below is a relative one */
#define MODS_FOLDER "mods"
#define MODS_HOME "m"
#define DATA_HOME "m/.own"
#define LOG_HOME "l"
#define SAY_PATH "l/all.log"
#define SAY_MODS "l/one"
#define SAVES_DIR "m/.own/saves"
#define LOOSE_FILE "m/.own/loose.txt"
#define LOOSE_EXTRA "m/.own/ask.txt"
#define LOOSE_ROOT "m/"
#define SAY_MAX 20000l
#include "nogame.h"
#include "../payload/borrow.h"
static int allow_code(int pid, uint64_t at, uint64_t size) { return (void)pid, (void)at, (void)size, 0; }
#include "../payload/modfolder.h"
#include "../payload/modneeds.h"
#include "../payload/places.h"
#include "../payload/homes.h"
#include "../payload/save_names.h"
static int g_status = -1; /* how the game ended, as wait() says it */
#define run_status() g_status
#include "../payload/watchmods.h"
#undef printf

static char g_noticed[4096];
int sceKernelSendNotificationRequest(int a, struct Notice* n, size_t size, int b) { return (void)a, (void)size, (void)b, snprintf(g_noticed, sizeof g_noticed, "%s", n->text), 0; }

static int g_checks, g_bad;
#define CHECK(what) check(what, #what, __LINE__)
static void check(int good, const char* text, int line) {
    g_checks++;
    if (!good) g_bad++, fprintf(stderr, "line %d: %s\n", line, text);
}
static char* text_of(const char* path) {
    static char text[8][1 << 17];
    static int turn;
    char* const out = text[turn = (turn + 1) % 8];
    FILE* const f = fopen(path, "rb");
    out[f ? fread(out, 1, sizeof *text - 1, f) : 0] = 0;
    if (f) fclose(f);
    return out;
}
static void put_text(const char* path, const char* text, size_t n) {
    char folder[512];
    snprintf(folder, sizeof folder, "%.*s", (int)(strrchr(path, '/') - path), path), make_folders(folder);
    FILE* const f = fopen(path, "wb");
    assert(f && fwrite(text, 1, n, f) == n && !fclose(f));
}
static void put_file(const char* path, const char* text) { put_text(path, text, strlen(text)); }
static void put_dll(const char* path) {
    uint8_t d[0x400] = {'M', 'Z'};
    const uint32_t at = 0x80, size = 0x5000;
    memcpy(d + 0x3c, &at, 4), memcpy(d + at, "PE\0\0", 4), memcpy(d + at + 24 + 56, &size, 4);
    put_text(path, (const char*)d, sizeof d);
}
static int has(const char* text, const char* part) { return strstr(text, part) != 0; }
static int times(const char* text, const char* part) {
    int n = 0;
    for (; (text = strstr(text, part)); text++) n++;
    return n;
}
static enum ModIs is_of(const char* name) { const struct Mod* const m = mod_find(name); return m ? m->is : (enum ModIs)99; }

static void switches(void) {
    struct Cfg c = {0};
    struct CfgLine l;
    static const char kOdd[] = "\xef\xbb\xbf# a comment = off\r\n  Kerosene =OFF \r\n; also = off\nno value here\n= off\n===\nTwo Words.asi\t=\tCrashed # 2026-12-28 17:20, a = b\nTwice = off\n"
                               "\0\0rubbish\xff\xfe\nTwice = on\nodd = maybe\nLast = off";
    put_text("./s.cfg", kOdd, sizeof kOdd - 1);
    cfg_load(&c, "./s.cfg");
    CHECK(!c.broken && c.size == sizeof kOdd - 1);
    CHECK(cfg_get(&c, "kerosene", &l) && switch_from(l.value) == SWITCH_OFF);
    CHECK(cfg_get(&c, "Kerosene.asi", &l) && cfg_get(&c, "KEROSENE.DLL", &l));
    CHECK(cfg_get(&c, "Two Words", &l) && switch_from(l.value) == SWITCH_CRASHED && !strcmp(l.remark, "2026-12-28 17:20, a = b"));
    CHECK(cfg_get(&c, "Twice", &l) && switch_from(l.value) == SWITCH_ON);
    CHECK(cfg_get(&c, "odd", &l) && switch_from(l.value) == SWITCH_UNKNOWN);
    CHECK(cfg_get(&c, "Last", &l) && switch_from(l.value) == SWITCH_OFF);
    CHECK(!cfg_get(&c, "a comment", &l) && !cfg_get(&c, "also", &l) && !cfg_get(&c, "", &l) && !cfg_get(&c, "Kero", &l));
    /* one name changes, every other byte stays */
    CHECK(!cfg_set(&c, "Kerosene", "on", 0) && !cfg_set(&c, "Twice", "crashed", "why") && !cfg_set(&c, "New", "on", 0) && !cfg_save(&c, "./s.cfg"));
    const size_t size = c.size;
    cfg_load(&c, "./s.cfg");
    CHECK(c.size == size && cfg_get(&c, "New", &l) && cfg_get(&c, "Last", &l) && switch_from(l.value) == SWITCH_OFF);
    CHECK(has(c.text, "# a comment = off\r\nKerosene = on\n; also = off\nno value here\n= off\n===\n"));
    CHECK(!strcmp(c.text + size - 26, "maybe\nLast = off\nNew = on\n"));
    CHECK(cfg_get(&c, "Twice", &l) && !strcmp(l.remark, "why") && !memcmp(memchr(c.text, 0, c.size), "\0\0rubbish\xff\xfe\nTwice = crashed   # why\n", 36));
    /* no file, an empty one, one that cannot be ours */
    cfg_load(&c, "./none.cfg");
    CHECK(!c.broken && !c.size && !cfg_get(&c, "x", &l) && !cfg_set(&c, "x", "off", 0) && !strcmp(c.text, "x = off\n"));
    put_file("./empty.cfg", ""), cfg_load(&c, "./empty.cfg");
    CHECK(!c.broken && !c.size);
    char* const big = calloc(1, CFG_MOST + 1);
    put_text("./big.cfg", big, CFG_MOST + 1), free(big), cfg_load(&c, "./big.cfg");
    CHECK(c.broken && !cfg_set(&c, "x", "off", 0) && cfg_save(&c, "./big.cfg"));
    mkdir("folder.cfg", 0777), cfg_load(&c, "./folder.cfg");
    CHECK(c.broken && cfg_save(&c, "./folder.cfg"));
    /* a line longer than any name, and only newlines */
    char longer[700];
    memset(longer, 'a', sizeof longer), memcpy(longer + 600, " = off\n\n\n\n", 11);
    put_file("./long.cfg", longer), cfg_load(&c, "./long.cfg");
    CHECK(!cfg_get(&c, "aa", &l) && !cfg_set(&c, "aa", "off", 0) && has(c.text, "\n\n\naa = off\n"));
    cfg_free(&c);
}

static void look_all(struct ModSet* s) {
    const char* const roots[] = {"m/asi", "m/dll"};
    mods_begin();
    for (int i = 0; i < 2; i++) mods_add(s, roots[i]);
    mods_share(s), mods_settle(), switches_complete(), state_write();
}
static void folders(void) {
    struct ModSet s = {0};
    make_places();
    CHECK(has(text_of("m/asi/README.txt"), APP_NAME " " APP_VERSION) && has(text_of("m/dll/README.txt"), "switches.cfg"));
    put_file("m/asi/Kerosene/menu.ini", "x"), put_file("m/asi/Kerosene/pic.png", "x"), put_dll("m/asi/Kerosene.asi"), put_dll("m/asi/ViceHook.dll");
    put_dll("m/dll/fight_club.dll"), put_file("m/dll/FightClub/data.bin", "x"), put_dll("m/dll/wrong place.asi");
    put_dll("m/asi/Zip/mods/ViceHook.dll"), put_dll("m/asi/Zip/mods/Zeta.asi"), put_file("m/asi/Zip/mods/Zeta/a.txt", "x");
    put_dll("m/asi/VISE/plugins/vise-luau.asi"), put_dll("m/asi/VISE/plugins/vise-vfs.asi");
    put_file("m/asi/SuperGTA/packages/superman/main.luau", "x"), put_file("m/asi/scripts/garage/main.lua", "x"), put_file("m/asi/scripts/lib/util.lua", "x");
    put_dll("m/asi/Deep/Deep.asi"), put_file("m/asi/broken.asi", "no program"), put_file("m/asi/Cars/levels.o6tail", "x"), put_file("m/asi/#1=a|b.asi", "x");
    put_dll("m/asi/mods/Inner.asi"), put_file("m/asi/mods/Inner/x.txt", "x"), put_file("m/asi/Kerosene.ini", "x");
    put_file("m/switches.cfg", "Kerosene = off\nvise = crashed # yesterday\nCars = off\n");
    look_all(&s);
    CHECK(is_of("Kerosene") == MOD_IS_OFF && is_of("VISE") == MOD_IS_CRASHED && is_of("Cars") == MOD_IS_OFF);
    CHECK(is_of("fight_club") == MOD_IS_ON && is_of("wrong place") == MOD_IS_ON && is_of("SuperGTA") == MOD_IS_ON && is_of("garage") == MOD_IS_ON && is_of("Inner") == MOD_IS_ON);
    CHECK(is_of("Deep") == MOD_IS_FAILED && has(mod_find("Deep")->why, "Deep.asi lies one folder too deep"));
    CHECK(is_of("broken") == MOD_IS_FAILED && is_of("_1_a_b") == MOD_IS_FAILED && is_of("ViceHook") == MOD_IS_OFF);
    CHECK(s.mods == 4 && g_code_count == 4 && is_of("Zip") == MOD_IS_ON && mod_of_code("mods/Zeta.asi") == mod_find("Zip"));
    for (int i = 0; i < s.count; i++) CHECK(!has(s.list[i].path, "Kerosene") && !has(s.list[i].path, "VISE"));
    CHECK(mod_of_code("mods\\WRONG place.asi") == mod_find("wrong place") && !mod_of_code("mods/Kerosene.asi"));
    CHECK(!strcmp(mod_of_data("mods/Inner/x.txt"), "Inner") && !strcmp(mod_of_data("mods/inner.ini"), "Inner") && !mod_of_data("mods/FightClub/data.bin") && !mod_of_data("x"));
    mods_free(&s);
    /* what the files say */
    const char* const state = text_of("m/state.txt");
    CHECK(!strncmp(state, "# " APP_NAME, 2 + strlen(APP_NAME)) && has(state, "\nKerosene | m/asi/Kerosene.asi | off | switched off in switches.cfg\n"));
    CHECK(has(state, "\nVISE | m/asi/VISE | crashed | yesterday\n") && has(state, "\nfight_club | m/dll/fight_club.dll | on | starts with the game\n"));
    CHECK(has(state, "\nSuperGTA | m/asi/SuperGTA | on | scripts, another mod runs them\n") && has(state, "\n_1_a_b | m/asi/#1=a_b.asi | failed | #1=a_b.asi is not"));
    CHECK(!has(state, "FightClub") && !has(state, "lib") && times(state, "\n") == 1 + 13);
    char* const cfg = text_of("m/switches.cfg");
    CHECK(!strncmp(cfg, "Kerosene = off\nvise = crashed # yesterday\nCars = off\n", 52) && has(cfg, "\nInner = on\n") && has(cfg, "\n_1_a_b = on\n") && !has(cfg, "FightClub"));
    look_all(&s), mods_free(&s);
    CHECK(!strcmp(cfg, text_of("m/switches.cfg")));
    /* switched on again: everything of it is back, and a new file explains itself */
    unlink("m/switches.cfg"), look_all(&s);
    CHECK(is_of("Kerosene") == MOD_IS_ON && is_of("VISE") == MOD_IS_ON && mod_find("VISE")->code == 2 && is_of("Cars") == MOD_IS_ON && has(mod_find("Cars")->why, "1 model file"));
    CHECK(!strncmp(text_of("m/switches.cfg"), "# " APP_NAME, 2 + strlen(APP_NAME)) && has(text_of("m/switches.cfg"), "\nVISE = on\n"));
    int found = 0;
    for (int i = 0; i < s.count; i++) found += !strcmp(s.list[i].name, "mods/Kerosene/pic.png") || !strcmp(s.list[i].name, "mods/Kerosene/menu.ini") || !strcmp(s.list[i].name, "mods/Inner/x.txt");
    CHECK(found == 3);
    mods_free(&s);
}

/* a Lua mod reaches mods/scripts from every way it is copied, with a switch of its own; what belongs to a program stays with that program */
static int in_set(const struct ModSet* s, const char* name) {
    for (int i = 0; i < s->count; i++) if (!strcmp(s->list[i].name, name)) return 1;
    return 0;
}
static void needs_print(void* who, const char* path, const char* what) { strcat(strcat(strcat(who, path), " needs "), what), strcat(who, "\n"); }
static void lua_mods(void) {
    static const char* const roots[] = {"m/asi", "m/dll"};
    struct ModSet s = {0};
    char at[512], needs[2048] = "";
    put_file("m/asi/scripts/plain/main.lua", "x"), put_file("m/asi/scripts/plain/pictures/a.txt", "x"), put_file("m/asi/pack/scripts/packed/main.lua", "x"), put_file("m/asi/pack/scripts/packed/manifest.ini", "x");
    put_file("m/asi/whole/mods/scripts/inner/main.lua", "x"), put_file("m/dll/single/main.lua", "x"), put_file("m/asi/mods/scripts/copied/main.lua", "x"), put_dll("m/asi/scripts/plain/module.dll");
    put_file("m/asi/pack/scripts/lib/kit.lua", "x"), put_file("m/asi/pack/scripts/lib/kit.luau", "x");
    put_dll("m/asi/Own.asi"), put_file("m/asi/Own/main.lua", "x"), put_file("m/asi/Own/scripts/part/main.lua", "x"), put_dll("m/asi/Low/Low.asi"), put_file("m/asi/Low/scripts/part/main.lua", "x");
    put_file("m/switches.cfg", "single = off\n"), look_all(&s);
    CHECK(in_set(&s, "mods/scripts/plain/main.lua") && in_set(&s, "mods/scripts/plain/pictures/a.txt") && in_set(&s, "mods/scripts/packed/main.lua") && in_set(&s, "mods/scripts/packed/manifest.ini"));
    CHECK(in_set(&s, "mods/scripts/inner/main.lua") && in_set(&s, "mods/scripts/copied/main.lua") && in_set(&s, "mods/scripts/garage/main.lua") && !in_set(&s, "mods/scripts/single/main.lua"));
    CHECK(in_set(&s, "mods/scripts/lib/util.lua") && in_set(&s, "mods/scripts/lib/kit.lua") && in_set(&s, "scripts/lib/kit.luau"));
    CHECK(in_set(&s, "mods/Own/main.lua") && in_set(&s, "mods/Own/scripts/part/main.lua") && is_of("Low") == MOD_IS_FAILED && has(mod_find("Low")->why, "one folder too deep"));
    CHECK(is_of("plain") == MOD_IS_ON && is_of("pack") == MOD_IS_ON && is_of("whole") == MOD_IS_ON && is_of("copied") == MOD_IS_ON && is_of("single") == MOD_IS_OFF);
    CHECK(has(text_of("m/state.txt"), "\npack | m/asi/pack | on | scripts, another mod runs them\n") && has(text_of("m/switches.cfg"), "\npack = on\n") && has(text_of("m/switches.cfg"), "\nplain = on\n"));
    mods_needs(&s, needs, needs_print);
    CHECK(has(needs, "m/asi/pack/scripts/packed/main.lua needs ViceLua.asi\n") && has(needs, "m/asi/scripts/plain/main.lua needs ViceLua.asi\n") && !has(needs, "m/asi/Own/"));
    /* what it saves goes into its own folder, and what is no Lua mod's own does not end up in one */
    homes_keep(&s, roots, 2), mods_free(&s);
    CHECK(home_of("mods/scripts/packed/store.json", at) && !strcmp(at, "m/asi/pack/scripts/packed/store.json") && home_of("mods/scripts/plain/new/a.txt", at) && !strcmp(at, "m/asi/scripts/plain/new/a.txt"));
    CHECK(!home_of("mods/scripts/.data/other.json", at) && !home_of("mods/scripts/another/main.lua", at) && !strcmp(mod_of_data("mods/scripts/plain/store.json"), "plain") && !mod_of_data("mods/scripts/packed/x"));
    unlink("m/switches.cfg"), look_all(&s), CHECK(in_set(&s, "mods/scripts/single/main.lua") && is_of("single") == MOD_IS_ON), mods_free(&s);
    unlink("m/asi/Own.asi"), unlink("m/asi/Own/main.lua"), unlink("m/asi/Own/scripts/part/main.lua"), unlink("m/asi/Low/Low.asi"), unlink("m/asi/Low/scripts/part/main.lua"), unlink("m/switches.cfg");
}

/* somebody has unpacked the inside of a mod's folder into asi/: what has no place in the list does not run, a mod that is off least of all. And a README of a mod's own stays */
static void crowd(void) {
    char path[64];
    struct ModSet s = {0};
    for (int i = 0; i < 300; i++) snprintf(path, sizeof path, "m/asi/loose%03d.dat", i), put_file(path, "x");
    put_dll("m/asi/zz off.asi"), put_dll("m/asi/zz on.asi"), put_file("m/switches.cfg", "zz off = off\n"), unlink(SAY_PATH);
    look_all(&s);
    CHECK(g_mods.count == MODS_MOST && s.skipped >= 46 && times(text_of(SAY_PATH), "and all that follow are left out") == 1);
    for (int i = 0; i < s.count; i++) CHECK(!has(s.list[i].path, "zz o"));
    mods_free(&s);
    for (int i = 0; i < 300; i++) snprintf(path, sizeof path, "m/asi/loose%03d.dat", i), unlink(path);
    unlink("m/switches.cfg"), unlink("m/asi/zz off.asi"), look_all(&s), CHECK(is_of("zz on") == MOD_IS_ON && s.many == 0), mods_free(&s), unlink("m/asi/zz on.asi"), unlink("m/switches.cfg");
    put_file("m/asi/README.txt", "How to install my mod\r\n"), put_file("m/dll/README.txt", APP_NAME " 0.0" README_IS "\r\nold text"), make_places();
    CHECK(!strcmp(text_of("m/asi/README.txt"), "How to install my mod\r\n") && !strcmp(text_of("m/dll/README.txt"), kReadme));
    unlink("m/asi/README.txt"), make_places(), CHECK(!strcmp(text_of("m/asi/README.txt"), kReadme));
}

/* what a mod writes: into its own folder, whatever the case of the name, and nowhere else */
static struct VfsFile g_table[VFS_FILES];
static struct VpHead g_table_head = {.magic = VP_HEAD_MAGIC};
static void look_at_files(void) { sync_files_at(1, (uint64_t)(uintptr_t)g_table, (uint64_t)(uintptr_t)&g_table_head); }
static void game_writes(int i, const char* name, const char* text) {
    strcpy(g_table[i].name, name), g_table[i].data = (uint64_t)(uintptr_t)text, g_table[i].size = (uint32_t)strlen(text), g_table[i].removed = 0, g_table[i].version += 1 + (uint32_t)i;
    look_at_files();
}
static int there(const char* path) { return !access(path, F_OK); }
static void homes(void) {
    static const char* const roots[] = {"m/asi", "m/dll"};
    struct ModSet s = {0};
    unlink("m/switches.cfg"), g_gone = 0;
    put_file("m/dll/Kerosene/Menu.ini", "the one in dll wins"), put_dll("m/asi/Lonely.asi"), put_file("m/.own/converted/x/mods/Cars/a.txt", "x");
    look_all(&s), homes_keep(&s, roots, 2), mods_free(&s);
    make_folders(SAVES_DIR), saves_forget(), memset(g_table, 0, sizeof g_table);
    char at[512];
    CHECK(home_of("mods/kerosene/menu.ini", at) && !strcmp(at, "m/dll/Kerosene/Menu.ini")); /* (the Mac's disk does not care about the case, the console's does) */
    game_writes(0, "mods/kerosene/menu.ini", "changed");
    CHECK(!strcmp(text_of("m/dll/Kerosene/Menu.ini"), "changed") && !strcmp(text_of("m/asi/Kerosene/menu.ini"), "x") && !there("m/dll/Kerosene/Menu.ini.new"));
    put_file("m/.own/saves/mods+kerosene+new.cfg", "older"), game_writes(1, "mods/kerosene/new.cfg", "new"), game_writes(2, "mods/kerosene/deep/er/still.txt", "deep");
    CHECK((!strcmp(text_of("m/asi/Kerosene/new.cfg"), "new") || !strcmp(text_of("m/dll/Kerosene/new.cfg"), "new")) && !there("m/.own/saves/mods+kerosene+new.cfg"));
    CHECK(there("m/asi/Kerosene/deep/er/still.txt") || there("m/dll/Kerosene/deep/er/still.txt"));
    game_writes(3, "mods/lonely.ini", "beside"), game_writes(4, "mods/lonely/own.txt", "in its folder"), game_writes(5, "mods/inner.ini", "in the pack's folder");
    CHECK(!strcmp(text_of("m/asi/lonely.ini"), "beside") && there("m/asi/lonely/own.txt") && there("m/asi/mods/inner.ini"));
    game_writes(6, "packages/superman/state.json", "{}"), CHECK(there("m/asi/SuperGTA/packages/superman/state.json"));
    /* nobody's, not a place, and names that lead out of there */
    game_writes(7, "mods/stranger.ini", "?"), game_writes(8, "vicehook.ini", "?"), game_writes(9, "mods/lonely/../../../escaped.txt", "?"), game_writes(10, "mods/kerosene/a.tmp", "?");
    CHECK(there("m/.own/saves/mods+stranger.ini") && there("m/.own/saves/vicehook.ini") && !there("escaped.txt") && !there("m/escaped.txt") && !there("m/asi/Kerosene/a.tmp") && !there("m/dll/Kerosene/a.tmp"));
    /* renamed away, deleted, and a folder that cannot be written into */
    memset(g_table[3].name, 0, sizeof g_table[3].name), g_table[3].version = 0, look_at_files();
    CHECK(!there("m/asi/lonely.ini"));
    g_table[4].removed = 1, g_table[4].version += 50, look_at_files();
    CHECK(!there("m/asi/lonely/own.txt") && there("m/asi/Lonely.asi"));
    CHECK(!strcmp(text_of(OLD_DIR "/mods+lonely.ini"), "beside") && !strcmp(text_of(OLD_DIR "/mods+lonely+own.txt"), "in its folder")); /* and both are still to be had */
    chmod("m/asi/SuperGTA/packages/superman", 0555), game_writes(6, "packages/superman/state.json", "{1}"), chmod("m/asi/SuperGTA/packages/superman", 0755);
    CHECK(!strcmp(text_of("m/.own/saves/packages+superman+state.json"), "{1}") && !strcmp(text_of("m/asi/SuperGTA/packages/superman/state.json"), "{}"));
}

/* the game closes in the middle of a look at its files, wherever that is: nothing a mod has saved is lost, moved or written over with nothing */
static void closes_in_a_look(void) {
    saves_forget(), memset(g_table, 0, sizeof g_table);
    for (int i = 0; i < 3; i++) game_writes(200 + i, (const char*[]){"mods/lonely/one.ini", "mods/nobody's.ini", "mods/kerosene/menu.ini"}[i], "saved");
    for (int reads = 0; reads < 80; reads++) {
        g_record_late = reads >= 40;
        strcpy(g_table[60].name, "mods/lonely/two.ini"), g_table[60].data = (uint64_t)(uintptr_t)(reads & 1 ? "odd" : "even"), g_table[60].size = reads & 1 ? 3 : 4, g_table[60].version = 1000 + (uint32_t)reads;
        g_zeros_after = reads % 40, look_at_files(), g_zeros_after = -1;
        const char* const two = text_of("m/asi/lonely/two.ini");
        CHECK(!strcmp(text_of("m/asi/lonely/one.ini"), "saved") && !strcmp(text_of("m/.own/saves/mods+nobody's.ini"), "saved") && !strcmp(text_of("m/dll/Kerosene/Menu.ini"), "saved"));
        CHECK((!*two && reads < 20) || !strcmp(two, "odd") || !strcmp(two, "even"));
        CHECK(!there(OLD_DIR "/mods+lonely+one.ini") && !there(OLD_DIR "/mods+nobody's.ini"));
    }
    g_record_late = 0, look_at_files(), CHECK(!strcmp(text_of("m/asi/lonely/two.ini"), "odd")); /* a game that lives is written down as always */
    /* what a mod let go stays for a whole run that ends well */
    memset(&g_table[200], 0, sizeof *g_table), look_at_files(), CHECK(!there("m/asi/lonely/one.ini") && there(OLD_DIR "/mods+lonely+one.ini"));
    old_turn(), CHECK(there(OLDER_DIR "/mods+lonely+one.ini")), old_turn(), CHECK(!there(OLDER_DIR "/mods+lonely+one.ini") && !there(OLD_DIR));
}

/* files that belong to no mod's folder: the small ones first, no logs, and what does not fit is not written over by what the mod makes instead */
static void flat_files(void) {
    static uint8_t pack[4096];
    char big[1200];
    memset(big, 'b', sizeof big);
    saves_forget(), memset(g_table, 0, sizeof g_table), unlink(SAY_PATH);
    put_text(SAVES_DIR "/a+replay.dat", big, 860), put_text(SAVES_DIR "/b+long.log", big, 20), put_text(SAVES_DIR "/c+half.dat", big, 600), put_file(SAVES_DIR "/z+settings.ini", "volume = 7"), make_folders(OLD_DIR);
    char more[40];
    for (int i = 0; i < 8; i++) snprintf(more, sizeof more, SAVES_DIR "/%c+large.dat", 'd' + i), put_text(more, big, 850); /* whatever order the folder has, one of these is before the settings */
    const size_t n = pack_saves(pack, 900);
    for (int i = 0; i < 8; i++) snprintf(more, sizeof more, SAVES_DIR "/%c+large.dat", 'd' + i), unlink(more);
    CHECK(n > 600 && n <= 900 && memmem(pack, n, "z/settings.ini", 14) && memmem(pack, n, "c/half.dat", 10) && !memmem(pack, n, "a/replay.dat", 12) && !memmem(pack, n, "long.log", 8) && !has(text_of(SAY_PATH), "error: old"));
    game_writes(0, "a/replay.dat", "a new one"), game_writes(0, "a/replay.dat", "and again"), game_writes(1, "z/settings.ini", "volume = 9");
    CHECK(!strncmp(text_of(SAVES_DIR "/a+replay.dat"), big, 860) && !strcmp(text_of(SAVES_DIR "/z+settings.ini"), "volume = 9") && times(text_of(SAY_PATH), "a+replay.dat is not written") == 1);
    CHECK(pack_saves(pack, sizeof pack) > 1480), saves_forget(), g_table[0].version = 0, game_writes(0, "a/replay.dat", "known now");
    CHECK(!strcmp(text_of(SAVES_DIR "/a+replay.dat"), "known now"));
    /* a '+' or '%' of the name itself: longer on the disk, and the same file for all of this */
    char odd[96] = "z/", leaf[400], flat[400];
    memset(odd + 2, '+', 60), strcpy(odd + 62, "50%.dat"), save_name_flat(odd, leaf), snprintf(flat, sizeof flat, SAVES_DIR "/%s", leaf);
    CHECK(strlen(leaf) == 2 + 180 + 9), put_text(flat, big, 900), pack_saves(pack, 700), saves_forget();
    game_writes(5, odd, "a new one"), CHECK(!strncmp(text_of(flat), big, 900));
    CHECK(pack_saves(pack, sizeof pack) > 900), saves_forget(), g_table[5].version = 0, game_writes(5, odd, "known now"), CHECK(!strcmp(text_of(flat), "known now"));
    g_table[5].removed = 1, g_table[5].version += 50, look_at_files(), snprintf(flat, sizeof flat, OLD_DIR "/%s", leaf), CHECK(!strcmp(text_of(flat), "known now"));
    memset(&g_table[5], 0, sizeof *g_table);
    /* only what ENDS in .tmp is a temporary file, and the log says so once */
    game_writes(2, "mods/layout.tmpl.json", "{}"), game_writes(3, "mods/kerosene/one.tmp", "?"), game_writes(4, "mods/kerosene/two.TMP", "?"), game_writes(3, "mods/kerosene/one.tmp", "!");
    CHECK(there(SAVES_DIR "/mods+layout.tmpl.json") && times(text_of(SAY_PATH), "ends in .tmp is") == 1 && !there("m/asi/Kerosene/one.tmp") && !there("m/dll/Kerosene/one.tmp"));
}

/* streamed files: what the loader made of a file of the PC goes to the game in its place, under one name; what it refused does not; the rest goes as it is */
static void put_model(const char* path, uint32_t version, uint32_t graphics) {
    uint8_t file[16 + 32 + 32] = "RSC8";
    const uint32_t head[3] = {0x1F00 | version, 32 | version >> 4, graphics | (version & 15)};
    memcpy(file + 4, head, sizeof head), put_text(path, (const char*)file, 16 + 32 + graphics);
}
static int use_of(const char* path) { return has(path, "bad.zdr") ? PREPARE_REFUSED : name_ends(path, ".zdr") ? PREPARE_REPLACED : PREPARE_USE; }
static void streamed(void) {
    struct ModSet s = {0};
    unlink("m/switches.cfg");
    put_model("m/asi/Lamps/stream/lamp.zdr", 0xB1, 32), put_model("m/asi/Lamps/stream/bad.zdr", 0xB1, 32), put_model("m/asi/Lamps/stream/lamp.ztyp", 3, 0), put_model("m/asi/Lamps/stream/own.pft", 0x62, 32);
    put_model("m/.own/converted/0123456789abcdef/lamp.pdr", 0xB1, 32), put_model("m/dll/Later/Own.ZFT", 0x62, 32);
    g_loose_refused = use_of;
    mods_begin(), mods_add(&s, "m/asi"), mods_add(&s, "m/dll"), mods_add_ours(&s, "m/.own/converted/0123456789abcdef"), mods_share(&s), mods_settle(), switches_complete(), state_write();
    const char* const list = text_of(LOOSE_FILE);
    CHECK(s.loose == 3 && times(list, "\n") == 3 && has(list, "1fb1 2b 21 ") && has(list, " m/.own/converted/0123456789abcdef/lamp.pdr\n") && has(list, " m/asi/Lamps/stream/lamp.ztyp\n"));
    CHECK(has(list, " m/dll/Later/Own.ZFT\n") && !has(list, "own.pft") && !has(list, "zdr")); /* one name on both platforms, the later file counts */
    CHECK(has(text_of(SAY_PATH), "bad.zdr: cannot be used on the PS5\n") && !has(text_of(SAY_PATH), "lamp.zdr"));
    CHECK(has(text_of("m/state.txt"), "\nLamps | m/asi/Lamps | on | 3 model files\n") && has(text_of("m/switches.cfg"), "\nLamps = on\n"));
    CHECK(loose_same("a/x.zdr", "b/X.pdr") && loose_same("x.pdr", "x.PDR") && !loose_same("x.zdr", "x.zdd") && !loose_same("x.zdr", "xy.pdr") && !loose_same("png", "zng") && !loose_same("a.cfg", "a.dfg"));
    g_loose_refused = 0, mods_free(&s);
}

/* as payload/blob/log_line.cpp writes them; tests/ring_test.cpp checks that side */
static size_t ring(char* to, int64_t ms, unsigned frame, const char* file, const char* text) { return (size_t)sprintf(to, "\1%llx %x %s\2%s\n", (long long)ms, frame, file, text); }
static void logs(void) {
    char a[4096];
    unlink(SAY_PATH);
    size_t n = ring(a, 1798480800123ll, 0x4d2, "mods/fight_club.dll", "first [x] line");
    n += ring(a + n, 1798480800124ll, 0x4d2, "", "of nobody");
    n += ring(a + n, 1798480800125ll, 0x4d3, "mods/unknown.asi", "second");
    for (size_t i = 0; i < n; i++) say_ring(a + i, 1); /* cut at every place */
    say_ring("the end of a lost line\n\1zz", 25), say_ring(a, 9), say_ring(a, n), say_keep(); /* a line without its beginning, two without an end */
    say("whole %d\nhal", 1), say("f\n"), say_for("fight_club", "of the loader");
    char* const all = text_of(SAY_PATH);
    CHECK(times(all, "\n") == 9 && !has(all, "lost") && has(all, ".123 #1234 [fight_club] first [x] line\n") && has(all, ".124 #1234 of nobody\n") && has(all, ".125 #1235 [unknown.asi] second\n"));
    CHECK(has(all, " whole 1\n") && has(all, " half\n") && all[2] == ':' && all[5] == ':' && all[8] == '.' && all[12] == ' ');
    char* const one = text_of(SAY_MODS "/fight_club.log");
    CHECK(times(one, "\n") == 3 && times(one, " [fight_club] ") == 3 && has(one, "of the loader") && !has(one, "nobody") && times(text_of(SAY_MODS "/unknown.asi.log"), "\n") == 2);
    /* a full file goes to .1, and nothing is cut */
    for (int i = 0; i < 700; i++) say_for("fight_club", "line %04d of a mod that says a lot", i);
    struct stat now, old;
    CHECK(!stat(SAY_PATH, &now) && now.st_size <= SAY_MAX && !stat(SAY_PATH ".1", &old) && old.st_size <= SAY_MAX && old.st_size > SAY_MAX / 2);
    CHECK(!stat(SAY_MODS "/fight_club.log.1", &old) && has(text_of(SAY_PATH), "line 0699 of a mod that says a lot\n") && stat(SAY_PATH ".1.1", &old));
    char longest[3000];
    memset(longest, 'x', sizeof longest - 1), longest[sizeof longest - 1] = 0;
    say("%s\n", longest), say("after\n");
    CHECK(has(text_of(SAY_PATH), "x\n") && has(text_of(SAY_PATH), " after\n"));
}

static struct { struct VpHead head; struct VpGuard guard; } g_play;
static void start_game(uint64_t now) {
    struct ModSet s = {0};
    memset(&g_play, 0, sizeof g_play), g_gone = 0;
    g_play.head.guard = (uint64_t)(uintptr_t)&g_play.guard;
    look_all(&s), mods_free(&s);
    watch_begin(12345, (uint64_t)(uintptr_t)&g_play.head, now);
    for (int i = 0; i < 2; i++) strcpy(g_play.guard.mod[i].file, i ? "mods/wrong place.asi" : "mods/fight_club.dll"), g_play.guard.mod[i].state = VP_MOD_LOADED;
    g_play.guard.count = 2, g_play.guard.changes = 4, g_play.guard.beat = 1, g_play.guard.asks = 1;
    CHECK(!watch_look(12345, now + 100));
    watch_save();
}
static void guard(void) {
    struct Cfg c = {0};
    struct CfgLine l;
    put_file("m/switches.cfg", "# mine\n");
    /* a note that names a mod: written down first, switched off when the game is gone */
    start_game(1000000);
    CHECK(is_of("fight_club") == MOD_IS_LOADED && has(text_of("m/state.txt"), "fight_club | m/dll/fight_club.dll | loaded | \n"));
    /* what each takes: in state.txt every time, in the log when it is much or not what it was */
    g_play.guard.cost[0] = 1240, g_play.guard.cost[1] = 2950, g_play.guard.cost_ours = 610, g_play.guard.costs = 1;
    CHECK(!watch_look(12345, 1010000)), watch_save();
    CHECK(has(text_of("m/state.txt"), "fight_club | m/dll/fight_club.dll | loaded |  | 1.2\n") && has(text_of("m/state.txt"), "wrong place | m/dll/wrong place.asi | loaded |  | 2.9\n"));
    CHECK(has(text_of(SAY_PATH), " mods: 4.8 ms a frame: wrong place 2.9, fight_club 1.2, GoodLoader 0.6\n"));
    g_play.guard.cost[1] = 3050, g_play.guard.costs = 2, watch_look(12345, 1020000);
    CHECK(times(text_of(SAY_PATH), " ms a frame: ") == 1); /* neither much nor another number */
    g_play.guard.cost[1] = 9000, g_play.guard.cost_in[1] = 4100, g_play.guard.costs = 3, watch_look(12345, 1030000), watch_look(12345, 1030100);
    CHECK(times(text_of(SAY_PATH), " ms a frame: ") == 2 && has(text_of(SAY_PATH), " mods: 10.8 ms a frame: wrong place 9.0, fight_club 1.2, GoodLoader 0.6; memory queries 4.1 of it\n"));
    strcpy(g_play.guard.note, "signal 11 at game+0x10, called from fight_club.dll+0x20, address 0"), g_play.guard.culprit = 1, g_play.guard.crash = VP_CRASH_NOTED;
    CHECK(watch_look(12345, 1090000)), watch_taken(12345, 1090000);
    CHECK(g_play.guard.crash == VP_CRASH_TAKEN && !watch_look(12345, 1090010) && is_of("fight_club") == MOD_IS_LOADED);
    memset(&g_play.guard, 0, sizeof g_play.guard), watch_look(12345, 1090015); /* the memory of a game that is gone reads as zeros for a moment */
    g_gone = 1, watch_look(12345, 1090020), watch_end(1091000);
    CHECK(is_of("fight_club") == MOD_IS_CRASHED && is_of("wrong place") == MOD_IS_ON && has(g_noticed, "fight_club closed the game"));
    cfg_load(&c, "m/switches.cfg");
    CHECK(cfg_get(&c, "fight_club", &l) && switch_from(l.value) == SWITCH_CRASHED && has(l.remark, "called from fight_club.dll+0x20") && !strncmp(c.text, "# mine\n", 7));
    CHECK(!has(text_of("m/state.txt"), " | 1.2\n") && has(text_of("m/state.txt"), "| crashed | 20") && has(text_of(SAY_MODS "/fight_club.log"), "[fight_club] closed the game: signal 11"));
    CHECK(!g_run.pid), watch_end(1092000); /* once is enough */

    /* no note: suspected once, off the second time in a row */
    start_game(2000000);
    CHECK(is_of("fight_club") == MOD_IS_CRASHED);
    g_play.guard.last = 2 | VP_DOES_SCRIPT << 8, watch_look(12345, 2010000);
    g_gone = 1, watch_end(2015000);
    CHECK(is_of("wrong place") == MOD_IS_ON && has(text_of(SAY_MODS "/wrong place.log"), "suspected: the game ended 15 s after") && has(text_of("m/state.txt"), " | on | suspected: the game ended 15 s after") && has(text_of(SUSPECTS_PATH), "wrong place = 1"));
    start_game(3000000), g_play.guard.now = 2 | VP_DOES_TICK << 8, g_play.guard.last = 2, watch_look(12345, 3010000), g_gone = 1, watch_end(3059000);
    CHECK(is_of("wrong place") == MOD_IS_CRASHED && has(text_of("m/switches.cfg"), "\nwrong place = crashed   # 20"));

    /* a game that lives a minute wipes the slate, and so does one that is closed */
    cfg_load(&c, "m/switches.cfg"), cfg_set(&c, "wrong place", "on", 0), cfg_save(&c, "m/switches.cfg");
    start_game(4000000), g_play.guard.last = 2, watch_look(12345, 4001000), g_gone = 1, watch_end(4002000);
    CHECK(has(text_of(SUSPECTS_PATH), "wrong place = 1") && is_of("wrong place") == MOD_IS_ON);
    start_game(5000000), g_play.guard.last = 2, watch_look(12345, 5061000), CHECK(access(SUSPECTS_PATH, F_OK)), g_gone = 1, watch_end(5062000);
    start_game(6000000), g_play.guard.last = 2, watch_look(12345, 6001000), g_gone = 1, watch_end(6002000);
    CHECK(is_of("wrong place") == MOD_IS_ON && has(text_of(SUSPECTS_PATH), "wrong place = 1"));

    /* the game goes on after a note: nobody is switched off when it is closed later */
    start_game(7000000), g_play.guard.culprit = 2, g_play.guard.crash = VP_CRASH_NOTED, CHECK(watch_look(12345, 7001000)), watch_taken(12345, 7001000);
    g_play.guard.beat += LIVES_FRAMES + 1, watch_look(12345, 7003000);
    CHECK(g_play.guard.crash == VP_CRASH_TAKEN && g_run.noted); /* other threads may draw while the first one waits for us */
    watch_look(12345, 7012000);
    CHECK(g_play.guard.crash == VP_CRASH_NONE), watch_look(12345, 7200000), g_gone = 1, watch_end(7200100);
    CHECK(is_of("wrong place") == MOD_IS_ON);

    enum { EXIT0 = 0, EXIT1 = 1 << 8, SEGV = SIGSEGV, KILLED = SIGKILL, TERM = SIGTERM };
    /* noted, culprit, early, status, by hand, ran */
    CHECK(run_judge(VP_CRASH_NOTED, 1, 0, SEGV, 0, 1) == RUN_CRASHED && run_judge(VP_CRASH_NOTED, 1, 1, KILLED, 1, 1) == RUN_CRASHED);
    CHECK(run_judge(VP_CRASH_NOTED, 0, 1, KILLED, 0, 1) == RUN_UNKNOWN && run_judge(VP_CRASH_NOTED, 0, 0, SEGV, 0, 1) == RUN_UNKNOWN); /* a note that names nobody counts against nobody */
    CHECK(run_judge(VP_CRASH_ASKED, 1, 1, KILLED, 0, 1) == RUN_CRASHED && run_judge(VP_CRASH_ASKED, 1, 0, KILLED, 0, 1) == RUN_CLEAN && run_judge(VP_CRASH_ASKED, 0, 1, KILLED, 0, 0) == RUN_UNKNOWN);
    CHECK(run_judge(0, 0, 1, EXIT0, 0, 1) == RUN_CLEAN && run_judge(0, 0, 1, EXIT1, 0, 1) == RUN_CLEAN && run_judge(0, 0, 1, TERM, 0, 1) == RUN_CLEAN);
    CHECK(run_judge(0, 0, 1, KILLED, 1, 1) == RUN_CLEAN && run_judge(0, 0, 1, KILLED, 0, 1) == RUN_SUSPECT && run_judge(0, 0, 1, KILLED, 0, 0) == RUN_UNKNOWN && run_judge(0, 0, 0, KILLED, 0, 1) == RUN_UNKNOWN);
    CHECK(run_judge(0, 0, 1, -1, 1, 1) == RUN_CLEAN && run_judge(0, 0, 1, -1, 0, 1) == RUN_SUSPECT && run_judge(0, 0, 1, SEGV, 1, 1) == RUN_SUSPECT && run_judge(0, 0, 0, SEGV, 0, 1) == RUN_UNKNOWN);
    cfg_free(&c);
}

/* Who closed the game? Signal 9 every time, and "wrong place" is the mod that ran last */
enum { DRAWS = 1, COVERED = 2, ASKS = 4, PLAYS = DRAWS | ASKS, MENU = COVERED | ASKS };
static uint64_t g_clock = 10000000;
static void live(unsigned ms, int how) {
    for (unsigned i = 0; i < ms; i += 50) {
        g_play.guard.beat += how & DRAWS ? 3 : 0, g_play.guard.asks += how & ASKS ? 3 : 0, g_play.guard.covered += how & COVERED ? 3 : 0;
        CHECK(!watch_look(12345, g_clock += 50));
    }
}
static void begin(void) { suspects_clear(), unlink("m/switches.cfg"), unlink(SAY_PATH), g_status = SIGKILL, start_game(g_clock += 1000000), g_play.guard.last = 2 | VP_DOES_SCRIPT << 8, g_clock += 100; }
static int blamed(unsigned after) { /* the loader notices the end only so many ms later */
    return g_gone = 1, watch_end(g_clock += after), suspected("wrong place");
}
static void watch_again(void) { watch_begin(12345, (uint64_t)(uintptr_t)&g_play.head, g_clock); }
static void who_closed_it(void) {
    begin(), live(20000, PLAYS), CHECK(blamed(1300) && has(text_of(SAY_PATH), " signal 9, last drawing 1300 ms before, no mod is named\n") && !g_ended_well);
    begin(), live(20000, PLAYS), live(3000, MENU), CHECK(!blamed(1300) && has(text_of(SAY_PATH), " ms before, under the console's own menu, a clean end\n") && g_ended_well);
    begin(), live(20000, PLAYS), live(3000, MENU), live(900, PLAYS), CHECK(!blamed(1300)); /* the menu goes away and then the game is closed */
    begin(), live(20000, PLAYS), live(3000, MENU), live(9000, PLAYS), CHECK(blamed(1300)); /* back in the game for a while: that was no closing */
    begin(), live(20000, PLAYS), live(9000, ASKS), live(3000, MENU), CHECK(blamed(1300)); /* it hung, and that is why it was closed */
    begin(), live(20000, PLAYS), live(500, MENU), live(30000, 0), CHECK(!blamed(1300)); /* in the background, and there it stands still altogether */
    begin(), live(20000, PLAYS), live(30000, 0), CHECK(blamed(1300)); /* everything hangs */
    begin(), g_status = SIGTERM, live(20000, PLAYS), CHECK(!blamed(1300) && g_ended_well);
    begin(), live(70000, PLAYS), CHECK(!blamed(1300) && has(text_of(SAY_PATH), "no mod is named") && !has(text_of(SAY_PATH), "once more") && !g_ended_well && !suspected(NOBODY)); /* late: not known, and nobody's */
    /* covered before the mods were started: the game's counter still knows it, but it says nothing about this run */
    begin(), g_play.guard.covered = 500, watch_again(), live(1000, PLAYS), CHECK(blamed(1300));
    /* a console on which the question cannot be heard: it stands still for the menu, hardly before a crash */
    begin(), g_play.guard.asks = 0, watch_again(), live(20000, DRAWS), CHECK(blamed(1300) && has(text_of(SAY_PATH), "never asked"));
    begin(), g_play.guard.asks = 0, watch_again(), live(20000, DRAWS), live(4000, 0), CHECK(!blamed(1300) && has(text_of(SAY_PATH), ", and it has never asked whether it is covered, a clean end\n"));
    /* and the second time the mod is off */
    begin(), live(20000, PLAYS), CHECK(blamed(1300)), start_game(g_clock += 1000000), g_play.guard.last = 2, live(5000, PLAYS), blamed(1300), CHECK(is_of("wrong place") == MOD_IS_CRASHED && has(g_noticed, "wrong place closed the game"));

    /* a mod ends the game by itself: right after its start as good as a crash, later its own affair */
    begin(), live(3000, PLAYS), strcpy(g_play.guard.note, "it ended the program by itself, with code 0"), g_play.guard.culprit = 1, g_play.guard.crash = VP_CRASH_ASKED;
    CHECK(watch_look(12345, g_clock += 50)), watch_taken(12345, g_clock), blamed(900);
    CHECK(is_of("fight_club") == MOD_IS_CRASHED && has(g_noticed, "fight_club ended the game by itself and is switched off now") && has(text_of("m/switches.cfg"), "fight_club = crashed   # 20") && has(text_of("m/switches.cfg"), "it ended the program by itself, with code 0\n"));
    begin(), live(70000, PLAYS), g_play.guard.culprit = 1, g_play.guard.crash = VP_CRASH_ASKED, CHECK(watch_look(12345, g_clock += 50)), watch_taken(12345, g_clock), blamed(900);
    CHECK(is_of("fight_club") == MOD_IS_ON && g_ended_well);
}

/* the game closes early and a note names nobody: no mod is blamed; after the second time a start without mods, until a minute has gone well */
static void nobodys(void) {
    begin();
    for (int time = 1; time <= 2; time++) {
        if (time == 2) start_game(g_clock += 1000000), g_play.guard.last = 2;
        CHECK(suspected(NOBODY) == time - 1 && !mods_wait());
        live(4000, PLAYS), strcpy(g_play.guard.note, "signal 11 at game+0x10, address 0"), g_play.guard.crash = VP_CRASH_NOTED, CHECK(watch_look(12345, g_clock += 50)), watch_taken(12345, g_clock);
        CHECK(!blamed(900) && !suspected("fight_club") && suspected(NOBODY) == time);
        CHECK(has(text_of(SAY_PATH), time == 1 ? "once more, it is started without mods" : "the next start is without mods") && has(text_of("m/state.txt"), "wrong place | m/dll/wrong place.asi | on | waits: the game closed twice") == (time == 2));
    }
    CHECK(is_of("wrong place") == MOD_IS_ON && is_of("fight_club") == MOD_IS_ON && has(text_of(SUSPECTS_PATH), NOBODY " = 2\n"));
    cfg_free(&g_suspects), cfg_load(&g_suspects, SUSPECTS_PATH), CHECK(suspected(NOBODY) == 2); /* another loader, or the console was off */
    /* closed again before the minute is over, by whomever: it stays so. Nothing is counted while there are no mods */
    watch_begin(12345, 0, g_clock += 1000000), CHECK(!watch_look(12345, g_clock += 59000)), watch_end(g_clock += 100);
    CHECK(suspected(NOBODY) == 2 && mods_wait() > 0 && !g_ended_well && has(text_of(SAY_PATH), "s after it was left without mods: signal 9\n"));
    /* a minute: they are back at the next start, and state.txt says so at once */
    watch_begin(12345, 0, g_clock += 1000000), CHECK(!watch_look(12345, g_clock += 59000) && suspected(NOBODY) == 2), CHECK(!watch_look(12345, g_clock += 2000));
    CHECK(!suspected(NOBODY) && !mods_wait() && !there(SUSPECTS_PATH) && has(text_of("m/state.txt"), "wrong place | m/dll/wrong place.asi | on | starts with the game\n")), watch_end(g_clock += 100);
    /* a game that was opened without any mod and closed early twice is nobody's crash either */
    suspects_clear(), watch_begin(12345, 0, g_clock += 1000000), watch_end(g_clock += 5000), watch_begin(12345, 0, g_clock += 1000000), watch_end(g_clock += 5000), CHECK(!suspected(NOBODY));
}

/* switches.cfg cannot be written: the mod is off all the same, as long as this program runs, and the notice says how it is */
static void unwritable(void) {
    struct ModSet s = {0};
    begin(), put_file("m/switches.cfg", "fight_club = on\nwrong place = on\n"), assert(!mkdir("m/switches.cfg.new", 0777)); /* (where the new text is written first) */
    live(4000, PLAYS), strcpy(g_play.guard.note, "signal 11 at fight_club.dll+0x20, address 0"), g_play.guard.culprit = 1, g_play.guard.crash = VP_CRASH_NOTED, CHECK(watch_look(12345, g_clock += 50)), watch_taken(12345, g_clock), blamed(900);
    CHECK(has(g_noticed, "fight_club closed the game. It is off only until " APP_NAME " is started again: ") && has(g_noticed, "could not be written") && !has(g_noticed, "switched off now") && !strcmp(text_of("m/switches.cfg"), "fight_club = on\nwrong place = on\n"));
    for (int i = 0; i < 2; i++) {
        look_all(&s), CHECK(is_of("fight_club") == MOD_IS_CRASHED && is_of("wrong place") == MOD_IS_ON && mod_is_off("fight_club.dll") && g_unwritten.count == 1), mods_free(&s);
        switches_load(), CHECK(mod_is_off("Fight_Club") && !mod_is_off("wrong place"));
    }
    /* somebody has changed the file: what they say counts */
    put_file("m/switches.cfg", "fight_club = on\n# mine\n"), look_all(&s), CHECK(is_of("fight_club") == MOD_IS_ON && !g_unwritten.count), mods_free(&s);
    /* and as soon as it can be written it is */
    switches_remember("fight_club", "2026-12-28 22:00, why"), assert(!rmdir("m/switches.cfg.new")), switches_load(), CHECK(g_unwritten.count == 1), switches_read(), CHECK(!g_unwritten.count), look_all(&s);
    CHECK(is_of("fight_club") == MOD_IS_CRASHED && has(text_of("m/switches.cfg"), "fight_club = crashed   # 2026-12-28 22:00, why\n# mine\n")), mods_free(&s);
    /* a folder of that name */
    unlink("m/switches.cfg"), assert(!mkdir("m/switches.cfg", 0777)), put_file("m/switches.cfg/x", "x"), look_all(&s), CHECK(is_of("fight_club") == MOD_IS_ON), mods_free(&s);
    switches_remember("fight_club", "why"), look_all(&s), CHECK(is_of("fight_club") == MOD_IS_CRASHED), mods_free(&s), unlink("m/switches.cfg/x"), rmdir("m/switches.cfg");
}

static void save_names(void) {
    const char* const kNames[] = {"user/documents/a+b.ini", "a..b.ini", "100%.cfg", "%2B", ".hidden", "x/y.ini"};
    for (int i = 0; i < 6; i++) {
        char flat[3 * 96], back[3 * 96];
        save_name_flat(kNames[i], flat), save_name_whole(flat, back);
        assert(!strcmp(back, kNames[i]) && !strchr(flat, '/') && flat[0] != '.' && !save_name_climbs(kNames[i]));
    }
    assert(save_name_climbs("..") && save_name_climbs("a/../b") && save_name_climbs("a\\.."));
}

int main(void) {
    save_names();
    assert(mkdtemp(g_home) && !chdir(g_home));
    freopen("out.txt", "w", stdout);
    switches(), folders(), lua_mods(), crowd(), homes(), closes_in_a_look(), flat_files(), logs(), guard(), who_closed_it(), nobodys(), unwritable(), streamed();
    fprintf(stderr, "%d checks, %d wrong (%s)\n", g_checks, g_bad, g_home);
    return g_bad != 0;
}
