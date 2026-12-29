#pragma once
/* The mods as a player sees them: an .asi / .dll file with the folder of the same name, a folder that holds the parts of one mod, or a pack of models.
   switches.cfg, state.txt, the log and the notices all use these names. */
#include <time.h>
#include "../port/rt/diskindex.h"
#include "head.h"
#include "say.h"
#include "switches.h"

#ifndef SWITCHES_PATH
#define SWITCHES_PATH MODS_HOME "/switches.cfg"
#define STATE_PATH MODS_HOME "/state.txt"
#endif
#define MODS_MOST 256

enum ModIs { MOD_IS_ON, MOD_IS_OFF, MOD_IS_LOADED, MOD_IS_FAILED, MOD_IS_CRASHED };
struct Mod {
    char name[CFG_NAME], file[256], why[200];
    char deep[CFG_NAME]; /* a .asi / .dll that lies one folder too deep */
    enum ModIs is;
    uint32_t us; /* of a frame, all its files together */
    int shown; /* 0: only a folder of files, no mod by itself */
    int code;  /* how many of its .asi / .dll files the game gets */
};
static struct { struct Mod list[MODS_MOST]; int count; struct Cfg switches; int costs; /* it is known what each takes */ } g_mods;
static struct { char file[96]; int mod; } g_code[VP_MODS];
static int g_code_count;

static void mod_name(char out[CFG_NAME], const char* leaf) {
    cfg_part(out, CFG_NAME, leaf, leaf + cfg_letters(leaf));
    for (char* p = out; *p; p++) if ((unsigned char)*p < ' ' || strchr("=|/\\", *p) || (p == out && strchr("#;", *p))) *p = '_';
}
static struct Mod* mod_find(const char* name) {
    for (int i = 0; i < g_mods.count; i++) if (cfg_same(g_mods.list[i].name, name)) return &g_mods.list[i];
    return 0;
}

/* Mods that closed the game when switches.cfg could not be written. They stay off as long as this program runs, or until somebody else has changed the file */
static struct { struct { char name[CFG_NAME], why[CFG_REMARK]; } list[VP_MODS]; int count; struct stat file; } g_unwritten;
static struct stat switches_file(void) {
    struct stat st;
    if (stat(SWITCHES_PATH, &st)) memset(&st, 0, sizeof st);
    return st;
}
static void switches_remember(const char* name, const char* why) {
    if (g_unwritten.count == VP_MODS) return;
    snprintf(g_unwritten.list[g_unwritten.count].name, CFG_NAME, "%s", name), snprintf(g_unwritten.list[g_unwritten.count++].why, CFG_REMARK, "%s", why);
    g_unwritten.file = switches_file();
}
static const char* switches_write(void) { /* 0 = written, or why not */
    if (!cfg_save(&g_mods.switches, SWITCHES_PATH)) { g_unwritten.count = 0; return 0; }
    const char* const why = g_mods.switches.broken ? "what is there cannot be read" : strerror(errno);
    say_for(0, "switches: could not write " SWITCHES_PATH ": %s", why);
    return why;
}
static void switches_load(void) {
    const struct stat now = switches_file();
    if (now.st_mtime != g_unwritten.file.st_mtime || now.st_size != g_unwritten.file.st_size || now.st_ino != g_unwritten.file.st_ino) g_unwritten.count = 0;
    cfg_load(&g_mods.switches, SWITCHES_PATH);
    for (int i = 0; i < g_unwritten.count; i++) cfg_set(&g_mods.switches, g_unwritten.list[i].name, "crashed", g_unwritten.list[i].why);
}
static void switches_read(void) {
    switches_load();
    if (g_unwritten.count) switches_write();
    if (g_mods.switches.broken) say_for(0, "switches: " SWITCHES_PATH " cannot be read: every mod is on, and the file stays as it is");
    struct CfgLine l;
    for (size_t at = 0; cfg_line(&g_mods.switches, at, &l); at = l.next)
        if (*l.name && switch_from(l.value) == SWITCH_UNKNOWN) say_for(0, "switches: \"%s = %s\" says neither on, off nor crashed: that mod is on", l.name, l.value);
}
static enum Switch mod_switch(const char* name, struct CfgLine* l) { return cfg_get(&g_mods.switches, name, l) ? switch_from(l->value) : SWITCH_UNKNOWN; }
/* the entry of a mods folder with this name is not to be used */
static int mod_is_off(const char* leaf) {
    char name[CFG_NAME];
    struct CfgLine l;
    mod_name(name, leaf);
    const enum Switch is = mod_switch(name, &l);
    return is == SWITCH_OFF || is == SWITCH_CRASHED;
}

/* An entry of a mods folder: its mod, 0 when there are too many. A file of code gives the mod its place in the list, whatever came before it */
static struct Mod* mod_meet(const char* leaf, const char* path, int shown, int code) {
    char name[CFG_NAME];
    struct CfgLine l;
    mod_name(name, leaf);
    struct Mod* m = mod_find(name);
    if (!m && g_mods.count < MODS_MOST) {
        m = &g_mods.list[g_mods.count++];
        *m = (struct Mod){.is = MOD_IS_ON};
        strcpy(m->name, name), snprintf(m->file, sizeof m->file, "%s", path);
        const enum Switch is = mod_switch(name, &l);
        if (is == SWITCH_OFF || is == SWITCH_CRASHED) {
            m->is = is == SWITCH_OFF ? MOD_IS_OFF : MOD_IS_CRASHED, m->shown = 1;
            snprintf(m->why, sizeof m->why, "%s", *l.remark ? l.remark : is == SWITCH_OFF ? "switched off in switches.cfg" : "it closed the game");
        }
    }
    if (m && code) snprintf(m->file, sizeof m->file, "%s", path);
    if (m) m->shown |= shown;
    return m;
}
static int mod_runs(const struct Mod* m) { return m->is != MOD_IS_OFF && m->is != MOD_IS_CRASHED; }

__attribute__((format(__printf__, 3, 4))) static void mod_set(struct Mod* m, enum ModIs is, const char* format, ...) {
    va_list args;
    va_start(args, format);
    vsnprintf(m->why, sizeof m->why, format, args);
    va_end(args);
    for (char* p = m->why; *p; p++) if ((unsigned char)*p < ' ') *p = ' ';
    m->is = is;
}

static void mod_has_code(struct Mod* m, const char* file) {
    m->code++;
    if (g_code_count == VP_MODS) return;
    snprintf(g_code[g_code_count].file, sizeof g_code[0].file, "%s", file), g_code[g_code_count++].mod = (int)(m - g_mods.list);
}
static struct Mod* mod_of_code(const char* file) {
    for (int i = 0; i < g_code_count; i++) if (!vp_disk_compare(g_code[i].file, file)) return &g_mods.list[g_code[i].mod];
    return 0;
}

/* a new look at the folders begins */
static void mods_begin(void) {
    g_mods.count = g_code_count = 0;
    switches_read();
}
/* it is over: what became of the folders that are no mod */
static void mods_settle(void) {
    for (int i = 0; i < g_mods.count; i++) {
        struct Mod* const m = &g_mods.list[i];
        if (!mod_runs(m) || m->shown || !*m->deep) continue;
        m->shown = 1, mod_set(m, MOD_IS_FAILED, "%s lies one folder too deep: move it and its folder out of here, up into asi or dll", m->deep);
        say_for(m->name, "%s", m->why);
    }
}
/* what the in-game part says about its rows */
static void mods_take(const struct VpGuard* g) {
    for (uint32_t i = 0; i < g->count && i < VP_MODS; i++) {
        const struct VpMod* const row = &g->mod[i];
        struct Mod* const m = mod_of_code(row->file);
        const char* const slash = strrchr(row->file, '/');
        if (m && row->state == VP_MOD_FAILED) mod_set(m, MOD_IS_FAILED, "%s: %s", slash ? slash + 1 : row->file, row->why);
        else if (m && row->state == VP_MOD_LOADED && m->is == MOD_IS_ON) m->is = MOD_IS_LOADED;
    }
}
/* the end of the folder that mods share: "mods/", "scripts/" .., and "mods/scripts/", where the Lua mods lie */
static const char* shared_end(const char* file) {
    static const char kLua[] = "mods/scripts/";
    return strncasecmp(file, kLua, sizeof kLua - 1) ? strchr(file, '/') : file + sizeof kLua - 2;
}
/* the mod that "mods/<it>.ini", "mods/<it>/whatever" or "mods/scripts/<it>/whatever" belongs to, 0 = nobody's */
static const char* mod_of_data(const char* file) {
    char name[CFG_NAME];
    const char* const part = shared_end(file);
    if (!part) return 0;
    snprintf(name, sizeof name, "%.*s", (int)strcspn(part + 1, "/"), part + 1);
    const struct Mod* m = mod_find(name);
    char* const dot = strrchr(name, '.');
    if (!m && dot) *dot = 0, m = mod_find(name);
    return m && m->shown ? m->name : 0;
}
static const char* say_owner(const char* file) {
    const struct Mod* const m = mod_of_code(file);
    const char* const slash = strrchr(file, '/');
    return m ? m->name : slash ? slash + 1 : file;
}

static const char kSwitches[] =
    "# " APP_NAME ": which mods are on. One line per mod: name = on | off | crashed\n"
    "# It is read at every start of the game. The name is that of the file without .asi / .dll, or of the folder. A mod without a line is on.\n"
    "# crashed: " APP_NAME " switched the mod off because it closed the game. Write on to try it again.\n";
/* a line for every mod that has none, so that there is something to change */
static void switches_complete(void) {
    struct CfgLine l;
    int news = 0;
    if (!g_mods.switches.size && !g_mods.switches.broken) {
        char* const text = strdup(kSwitches);
        if (text) free(g_mods.switches.text), g_mods.switches.text = text, g_mods.switches.size = strlen(text);
    }
    for (int i = 0; i < g_mods.count; i++)
        if (g_mods.list[i].shown && mod_runs(&g_mods.list[i]) && !cfg_get(&g_mods.switches, g_mods.list[i].name, &l)) news += !cfg_set(&g_mods.switches, g_mods.list[i].name, "on", 0);
    if (news) switches_write();
}

static void state_write(void) {
    static const char* const kIs[] = {"on", "off", "loaded", "failed", "crashed"};
    enum { LINE = sizeof(struct Mod) + 64 };
    char* const text = malloc((size_t)(g_mods.count + 2) * LINE);
    if (!text) return;
    const time_t now = time(0);
    struct tm t = {0};
    localtime_r(&now, &t);
    size_t n = strftime(text, LINE, "# " APP_NAME " " APP_VERSION " wrote this on %Y-%m-%d at %H:%M:%S. One line per mod: name | file | on, off, loaded, failed or crashed | why | milliseconds of a frame, while the game runs\n", &t);
    for (int i = 0; i < g_mods.count; i++) {
        struct Mod m = g_mods.list[i];
        if (!m.shown) continue;
        const int scripts = g_code_count && !m.code && cfg_letters(m.file) == strlen(m.file);
        if (!*m.why && m.is == MOD_IS_ON) strcpy(m.why, scripts ? "scripts, another mod runs them" : "starts with the game");
        for (char* p = m.file; (p = strchr(p, '|'));) *p = '_';
        for (char* p = m.why; (p = strchr(p, '|'));) *p = '_';
        n += (size_t)snprintf(text + n, LINE, "%s | %s | %s | %s", m.name, m.file, kIs[m.is], m.why);
        n += (size_t)snprintf(text + n, LINE, g_mods.costs && m.is == MOD_IS_LOADED ? " | %u.%u\n" : "\n", m.us / 1000, m.us / 100 % 10);
    }
    if (replace_file(STATE_PATH, (const uint8_t*)text, n)) say_for(0, "state: could not write " STATE_PATH ": %s", strerror(errno));
    free(text);
}
