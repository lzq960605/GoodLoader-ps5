#pragma once
#include <dirent.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "diskfiles.h"
#include "modimages.h"
#include "modlist.h"
#include "modloose.h"
#include "prepare.h"
#include "saves.h"

#define MOD_IMAGES 16384
#define MOD_NAME 96
#define MOD_BYTES (192u << 20)
#define MOD_DEPTH 8
#define DLL_PAGE 0x1000u

enum { MOD_KEEP, MOD_DISK, MOD_BIG_DLL, MOD_OUT };
struct ModFile { char *name, *path; uint64_t size, time; int order, where, asks, game; struct DiskView view; int loose, ours; struct Mod* mod; };
struct ModSet {
    struct ModFile* list;
    int count, room_count;
    uint8_t* pack;
    size_t size, room;
    uint64_t dll_room;
    int mods, files, on_disk, skipped, many;
    int wants_images;
    struct ModPicture { char* name; char* path; int w, h; }* pictures;
    int picture_count;
    int loose;
    int ours;        /* the loader's own converted models are being added: no mod of the player's, no switch */
    struct Mod* mod; /* whose files are being added, 0 = nobody's */
    int models;      /* model files seen in this entry */
};

static void mod_forget(struct ModFile* f) { free(f->name), free(f->path), view_free(&f->view); }
static void mods_free(struct ModSet* s) {
    for (int i = 0; i < s->count; i++) mod_forget(&s->list[i]);
    free(s->list), free(s->pack), free(s->pictures);
    *s = (struct ModSet){0};
}

static int name_ends(const char* s, const char* end) {
    const size_t n = strlen(s), m = strlen(end);
    return n >= m && !strcasecmp(s + n - m, end);
}
static int name_in(const char* s, const char* const* ends, size_t count) {
    for (size_t i = 0; i < count; i++) if (name_ends(s, ends[i])) return 1;
    return 0;
}
static int is_picture(const char* s) {
    static const char* const kEnds[] = {".png", ".jpg", ".jpeg"};
    return name_in(s, kEnds, 3);
}
static int is_pack_part(const char* s) {
    static const char* const kEnds[] = {".o6tail", ".o6meta", "opensix-lite.txt"};
    return name_in(s, kEnds, 3) || strstr(s, ".o6tail.part");
}
static int is_model(const char* s) {
    static const char* const kEnds[] = {".pft", ".zft", ".zdr", ".zdd", ".ztd"};
    return name_in(s, kEnds, sizeof kEnds / sizeof kEnds[0]);
}
static int is_useless(const char* s) {
    static const char* const kEnds[] = {".exe", ".zip", ".rar", ".7z", ".pdb", ".lib", ".log", ".md", "readme.txt"};
    return name_in(s, kEnds, sizeof kEnds / sizeof kEnds[0]) || is_pack_part(s);
}
static int is_dll_name(const char* name) { return name_ends(name, ".asi") || name_ends(name, ".dll"); }
static const char* package_dll(const char* name) {
    const char* const id = !strncasecmp(name, "packages/", 9) ? strchr(name + 9, '/') : 0;
    return id && !strncasecmp(id, "/plugins/", 9) ? id + 9 : 0;
}
static int is_mod_file(const char* name) {
    const char* const leaf = !strncasecmp(name, "mods/", 5) ? name + 5 : !strncasecmp(name, "plugins/", 8) ? name + 8 : package_dll(name);
    return leaf && !strchr(leaf, '/') && is_dll_name(leaf);
}
static uint32_t dll_size(const uint8_t* d, size_t len) {
    uint32_t at = 0, size = 0;
    if (len < 0x40 || memcmp(d, "MZ", 2)) return 0;
    memcpy(&at, d + 0x3c, 4);
    if (at > len || len - at < 84 || memcmp(d + at, "PE\0\0", 4)) return 0;
    memcpy(&size, d + at + 24 + 56, 4);
    return size > UINT32_MAX - DLL_PAGE ? 0 : (size + DLL_PAGE - 1) & ~(DLL_PAGE - 1);
}

static void mods_note(struct ModSet* s, const char* path, const char* name, const struct stat* st) {
    if (s->count == s->room_count) {
        const int room = s->room_count * 2 + 256;
        struct ModFile* const more = realloc(s->list, sizeof *more * (size_t)room);
        if (!more) { s->skipped++; return; }
        s->list = more, s->room_count = room;
    }
    struct ModFile* const f = &s->list[s->count];
    *f = (struct ModFile){strdup(name), strdup(path), (uint64_t)st->st_size, windows_time(st), s->count, MOD_KEEP, 0, 0, {0}, 0, s->ours, s->mod};
    if (strlen(name) >= MOD_NAME || !f->name || !f->path) { say_for(s->mod ? s->mod->name : 0, "%s is left out: its name is too long", name); s->skipped++, free(f->name), free(f->path); return; }
    s->count++;
}

static int is_folder(const char* path) { struct stat st; return !stat(path, &st) && S_ISDIR(st.st_mode); }
static int is_root_name(const char* s) { return !strcasecmp(s, "mods") || !strcasecmp(s, "plugins") || !strcasecmp(s, "scripts") || !strcasecmp(s, "packages"); }

static int by_name(const void* a, const void* b) { return strcmp(*(char* const*)a, *(char* const*)b); }

static char** folder_names(const char* path, int* count) {
    DIR* const d = opendir(path);
    char** list = 0;
    int n = 0, room = 0;
    for (struct dirent* e; d && (e = readdir(d));) {
        if (e->d_name[0] == '.') continue;
        if (n == room) {
            char** const more = realloc(list, sizeof *list * (size_t)(room = room * 2 + 32));
            if (!more) break;
            list = more;
        }
        if (!(list[n] = strdup(e->d_name))) break;
        n++;
    }
    if (d) closedir(d);
    if (n) qsort(list, (size_t)n, sizeof *list, by_name);
    *count = n;
    return list;
}

/* A Lua mod: a folder with a main.lua. ViceLua and ViceMenu look for it in mods/scripts, and for the .lua files that mods share in mods/scripts/lib, wherever they were copied from */
static int is_lua_mod(const char* path) {
    char inner[600];
    struct stat st;
    snprintf(inner, sizeof inner, "%s/main.lua", path);
    return !stat(inner, &st) && S_ISREG(st.st_mode);
}

static void mods_walk(struct ModSet* s, const char* path, const char* as, int depth) {
    int n = 0;
    char** const names = folder_names(path, &n);
    for (int i = 0; i < n; i++) {
        char full[512], name[MOD_NAME * 2], below[MOD_NAME * 2 + 1];
        struct stat st;
        const int long_path = snprintf(full, sizeof full, "%s/%s", path, names[i]) >= (int)sizeof full;
        const int long_name = snprintf(name, sizeof name, "%s%s", as, names[i]) >= (int)sizeof name;
        if (long_path || long_name || stat(full, &st)) { s->skipped++; continue; }
        if (S_ISDIR(st.st_mode)) {
            snprintf(below, sizeof below, "%s%s/", !strcasecmp(as, "scripts/") && is_lua_mod(full) ? "mods/" : "", name);
            if (depth < MOD_DEPTH) mods_walk(s, full, below, depth + 1);
            continue;
        }
        s->models += is_pack_part(name) || is_model(name);
        if (s->mod && depth == 1 && !strncmp(as, "mods/", 5) && is_dll_name(names[i])) snprintf(s->mod->deep, sizeof s->mod->deep, "%s", names[i]);
        snprintf(below, sizeof below, "%s%s", !strncasecmp(as, "scripts/lib/", 12) && name_ends(name, ".lua") ? "mods/" : "", name);
        if (!is_useless(name)) mods_note(s, full, below, &st);
    }
    for (int i = 0; i < n; i++) free(names[i]);
    free(names);
}

static int is_mod_folder(const char* path) {
    char inner[600];
    int found = 0;
    snprintf(inner, sizeof inner, "%s/mods", path);
    if (is_folder(inner)) return 1;
    snprintf(inner, sizeof inner, "%s/packages", path);
    if (is_folder(inner)) return 1;
    for (int k = 0; k < 2; k++) {
        int n = 0;
        snprintf(inner, sizeof inner, "%s/%s", path, k ? "scripts" : "plugins");
        char** const names = folder_names(inner, &n);
        for (int i = 0; i < n; i++) found |= k ? name_ends(names[i], ".luau") : is_dll_name(names[i]), free(names[i]);
        free(names);
    }
    return found;
}

/* Example/ with Example.asi beside it, or with a program in it: its scripts are that program's own */
static int has_program(const char* path, const char* name, char* const* beside, int count) {
    const size_t n = strlen(name);
    int found = 0, inner = 0;
    for (int i = 0; i < count; i++) found |= is_dll_name(beside[i]) && strlen(beside[i]) == n + 4 && !strncasecmp(beside[i], name, n);
    char** const in = folder_names(path, &inner);
    for (int i = 0; i < inner; i++) found |= is_dll_name(in[i]), free(in[i]);
    free(in);
    return found;
}
static int has_lua_mods(const char* path) { /* scripts/<mod>/main.lua */
    char scripts[600], inner[900];
    int n = 0, found = 0;
    snprintf(scripts, sizeof scripts, "%s/scripts", path);
    char** const names = folder_names(scripts, &n);
    for (int i = 0; i < n; i++) snprintf(inner, sizeof inner, "%s/%s", scripts, names[i]), found |= is_lua_mod(inner), free(names[i]);
    free(names);
    return found;
}

/* what a PC mod brings along to get into the game: this loader does all of that itself, and running it as a mod can only go wrong */
static int is_pc_only(const char* leaf) {
    static const char* const kNames[] = {"ViceHook.dll", "vise_core.dll", "xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll", "dinput8.dll", "dxgi.dll", "d3d11.dll", "d3d12.dll", "version.dll", "winmm.dll", "dsound.dll"};
    for (size_t i = 0; i < sizeof kNames / sizeof *kNames; i++) if (!strcasecmp(leaf, kNames[i])) return 1;
    return 0;
}

/* "as" is empty in a mods folder itself; in a folder mods/, mods/scripts/, plugins/, scripts/ or packages/ that was copied from the PC as it is, it is that name */
static void mods_add_in(struct ModSet* s, const char* folder, const char* as) {
    static const char kLua[] = "mods/scripts/";
    const int in_mods = !strcasecmp(as, "mods/"), scripts = !strcasecmp(as, "scripts/") || !strcasecmp(as, kLua), listed = scripts || !strcasecmp(as, "packages/");
    int n = 0;
    char** const names = folder_names(folder, &n);
    for (int i = 0; i < n; i++) {
        char path[512], name[MOD_NAME * 2] = "";
        struct stat st;
        snprintf(path, sizeof path, "%s/%s", folder, names[i]);
        if (stat(path, &st)) { s->skipped++; continue; }
        const int inside = S_ISDIR(st.st_mode), code = !inside && is_dll_name(names[i]);
        if (inside && (in_mods ? !strcasecmp(names[i], "scripts") : !*as && is_root_name(names[i]))) {
            snprintf(name, sizeof name, "%s%s/", as, names[i]);
            mods_add_in(s, path, name);
            continue;
        }
        if (!inside && ((!*as && is_picture(names[i])) || is_useless(names[i]))) {
            if (name_ends(names[i], ".zip") || name_ends(names[i], ".rar") || name_ends(names[i], ".7z")) printf("mods: %s has to be unpacked first\n", names[i]);
            continue;
        }
        const int lua = inside && (scripts || !*as || in_mods) && is_lua_mod(path) && (scripts || !has_program(path, names[i], names, n));
        const int parts = inside && !*as && !lua && (is_mod_folder(path) || (has_lua_mods(path) && !has_program(path, names[i], names, n)));
        char* const dot = !inside && !code ? strrchr(names[i], '.') : 0;
        if (dot) snprintf(name, sizeof name, "%.*s", (int)(dot - names[i]), names[i]); /* Example.ini goes with Example.asi */
        s->mod = s->ours ? 0 : mod_meet(dot ? name : names[i], path, code || parts || lua || (listed && strcasecmp(names[i], "lib")), code);
        if (!s->mod && !s->ours) { /* no place for it: nobody could switch it off, and the guard could not name it */
            if (!s->many++) printf("mods: only the first %d entries of asi and dll have a place, without the files that go with one: %s and all that follow are left out\n", MODS_MOST, names[i]);
            s->skipped++;
            continue;
        }
        if (s->mod && code && is_pc_only(names[i])) mod_set(s->mod, MOD_IS_OFF, "not needed: " APP_NAME " does the work of %s itself", names[i]);
        if (s->mod && !mod_runs(s->mod)) continue;
        s->models = 0;
        snprintf(name, sizeof name, "%s%s%s", parts ? "" : lua ? kLua : *as ? as : "mods/", parts ? "" : names[i], inside && !parts ? "/" : "");
        if (!inside) mods_note(s, path, name, &st);
        else mods_walk(s, path, name, 1);
        if (s->mod && s->models && inside && !s->mod->shown) s->mod->shown = 1, mod_set(s->mod, MOD_IS_ON, "%d model file%s", s->models, s->models == 1 ? "" : "s");
    }
    s->mod = 0;
    for (int i = 0; i < n; i++) free(names[i]);
    free(names);
}
static void mods_add(struct ModSet* s, const char* folder) { mods_add_in(s, folder, ""); }

static int by_place(const void* a, const void* b) {
    const struct ModFile *x = a, *y = b;
    const int order = vp_disk_compare(x->name, y->name);
    return order ? order : x->order - y->order;
}
static int by_size(const void* a, const void* b) {
    const struct ModFile *x = *(struct ModFile* const*)a, *y = *(struct ModFile* const*)b;
    return x->size != y->size ? (x->size < y->size ? -1 : 1) : vp_disk_compare(x->name, y->name);
}

static void mods_dll(struct ModSet* s, struct ModFile* f) {
    const char *const leaf = strrchr(f->name, '/') + 1, *const mod = f->mod ? f->mod->name : leaf;
    if (is_pc_only(leaf)) {
        say_for(mod, "%s is not needed here and not used", leaf);
        f->where = MOD_OUT;
        return;
    }
    static uint8_t head[PE_HEAD_MAX];
    const int fd = open(f->path, O_RDONLY);
    const ssize_t n = fd >= 0 ? read(fd, head, sizeof head) : -1;
    if (fd >= 0) close(fd);
    const uint32_t room = n > 0 ? dll_size(head, (size_t)n) : 0;
    if (!room) {
        say_for(mod, "%s is not a 64-bit Windows mod", f->path);
        if (f->mod) mod_set(f->mod, MOD_IS_FAILED, "%s is not a 64-bit Windows mod, or not copied completely", leaf);
        f->where = MOD_OUT, s->skipped++;
        return;
    }
    if (f->mod) mod_has_code(f->mod, f->name);
    f->where = room > VP_DLL_APART ? MOD_BIG_DLL : MOD_KEEP;
    if (f->where == MOD_KEEP) s->dll_room += room;
    s->mods++;
}

static void mods_choose(struct ModSet* s) {
    struct ModFile** const line = malloc(sizeof *line * (size_t)(s->count + 1));
    uint64_t bytes = 0;
    int n = 0, kept = 0;
    for (int i = 0; i < s->count; i++) {
        struct ModFile* const f = &s->list[i];
        if (is_mod_file(f->name)) mods_dll(s, f);
        else if (f->view.front || f->loose || is_picture(f->name) || f->size > VP_KEEP_FILE || !line) f->where = MOD_DISK;
        else line[n++] = f;
        if (is_mod_file(f->name) && f->where == MOD_KEEP) bytes += f->size, kept++;
    }
    if (n) qsort(line, (size_t)n, sizeof *line, by_size);
    for (int i = 0; i < n; i++) {
        if (kept == VP_KEEP_COUNT || bytes + line[i]->size > VP_KEEP_ALL) line[i]->where = MOD_DISK;
        else bytes += line[i]->size, kept++;
    }
    free(line);
}

static int holds(const uint8_t* at, size_t len, const char* text, size_t want) {
    const uint8_t* const end = at + len;
    while ((size_t)(end - at) >= want && (at = memchr(at, text[0], (size_t)(end - at) - want + 1))) {
        if (!memcmp(at, text, want)) return 1;
        at++;
    }
    return 0;
}
static int file_says(const char* path, const char* text) {
    static uint8_t part[1 << 16];
    const size_t want = strlen(text);
    const int fd = open(path, O_RDONLY);
    size_t have = 0;
    int found = 0;
    for (ssize_t r; fd >= 0 && !found && (r = read(fd, part + have, sizeof part - have)) > 0;) {
        have += (size_t)r;
        found = holds(part, have, text, want);
        const size_t tail = have < want ? have : want - 1;
        memmove(part, part + have - tail, tail), have = tail;
    }
    if (fd >= 0) close(fd);
    return found;
}

static int mods_pack(struct ModSet* s, const struct ModFile* f) {
    const uint32_t letters = (uint32_t)strlen(f->name), head[2] = {letters | PACK_TIMED, (uint32_t)f->size};
    const size_t before = sizeof head + sizeof f->time + letters, more = before + f->size;
    if (s->size + more > MOD_BYTES) return -1;
    if (s->size + more > s->room) {
        const size_t room = (s->size + more) * 3 / 2;
        uint8_t* const p = realloc(s->pack, room);
        if (!p) return -1;
        s->pack = p, s->room = room;
    }
    uint8_t* const at = s->pack + s->size;
    const int fd = open(f->path, O_RDONLY);
    const int bad = fd < 0 || read_at(fd, at + before, f->size, 0);
    if (fd >= 0) close(fd);
    if (bad) return -1;
    memcpy(at, head, sizeof head), memcpy(at + sizeof head, &f->time, sizeof f->time), memcpy(at + sizeof head + sizeof f->time, f->name, letters);
    s->size += more, s->files++;
    return 0;
}

static void mods_index(struct ModSet* s) {
    uint32_t count = 0, letters = 0, row = 0, at = 0;
    for (int i = 0; i < s->count; i++)
        if (s->list[i].where == MOD_DISK || s->list[i].where == MOD_BIG_DLL) count++, letters += (uint32_t)strlen(s->list[i].name) + 1;
    disk_clear();
    if (!count) return;
    if (disk_room(count, letters)) { printf("mods: no memory for the index of %u files\n", count); s->skipped += (int)count; return; }
    char* const names = (char*)(disk_rows() + count);
    for (int i = 0; i < s->count; i++) {
        struct ModFile* const f = &s->list[i];
        if (f->where != MOD_DISK && f->where != MOD_BIG_DLL) continue;
        disk_rows()[row] = (struct VpDiskFile){.size = f->size, .time = f->time, .name = at, .flags = (f->where == MOD_BIG_DLL ? VP_DISK_DLL : 0) | (f->game ? VP_DISK_GAME : 0)};
        struct DiskSource* const from = &g_disk.from[row++];
        from->path = strdup(f->path), from->view = f->view, f->view = (struct DiskView){0};
        memcpy(names + at, f->name, strlen(f->name) + 1), at += (uint32_t)strlen(f->name) + 1;
    }
    s->on_disk = (int)count;
}

static int picture_wanted(const struct ModSet* s, const char* picture) {
    for (int i = 0; i < s->count; i++) {
        const struct ModFile* const m = &s->list[i];
        if (!is_mod_file(m->name) || m->where == MOD_OUT) continue;
        const size_t len = (size_t)(strrchr(m->name, '.') - m->name);
        if (!strncasecmp(picture, m->name, len) && picture[len] == '/') return m->asks;
    }
    return 1;
}

static int (*g_loose_refused)(const char* path);

static void mods_loose(struct ModSet* s) {
    struct ModFile* const found = malloc(sizeof *found * (size_t)(s->count + 1));
    int kept = 0, n = 0;
    for (int i = 0; i < s->count; i++) {
        struct ModFile* const f = &s->list[i];
        struct LooseHead h;
        if (!found || !loose_head(f->path, f->size, &h)) { s->list[kept++] = *f; continue; }
        struct ModFile game = *f, seen = *f;
        seen.loose = 1, seen.name = strdup(game.name), seen.path = strdup(game.path);
        if (seen.name && seen.path && !game.ours) s->list[kept++] = seen;
        else free(seen.name), free(seen.path), s->skipped += !game.ours;
        const int use = g_loose_refused ? g_loose_refused(game.path) : 0;
        if (use == PREPARE_REPLACED) { free(game.name), free(game.path); continue; }
        if (use) { say_for(game.mod ? game.mod->name : 0, "%s: cannot be used on the PS5", game.path), s->skipped++, free(game.name), free(game.path); continue; }
        int same = 0;
        while (same < n && !loose_same(found[same].path, game.path)) same++;
        const int bad = strncmp(game.path, LOOSE_ROOT, strlen(LOOSE_ROOT)) || strlen(game.path) >= VP_LOOSE_PATH || same == VP_LOOSE_MOST;
        if (bad) say_for(game.mod ? game.mod->name : 0, "%s: the game cannot read it from there", game.path), s->skipped++;
        struct ModFile* const out = bad ? &game : &found[same];
        if (bad || same < n) free(out->name), free(out->path);
        if (!bad) *out = game, n += same == n;
    }
    s->count = kept, s->loose = n;
    unlink(LOOSE_FILE);
    FILE* const list = n ? fopen(LOOSE_FILE, "wb") : 0;
    for (int i = 0; i < n; i++) {
        struct LooseHead h;
        if (list && loose_head(found[i].path, found[i].size, &h))
            fprintf(list, VP_LOOSE_LINE "\n", h.flags, h.system, h.graphics, (unsigned long long)found[i].size, (unsigned long long)found[i].time, found[i].path);
        free(found[i].name), free(found[i].path);
    }
    free(found);
#ifdef LOOSE_EXTRA
    FILE* const extra = list ? fopen(LOOSE_EXTRA, "rb") : 0;
    for (int c; extra && (c = fgetc(extra)) != EOF;) fputc(c, list);
    if (extra) fclose(extra), printf("mods: with the requests of " LOOSE_EXTRA "\n");
#endif
    struct stat st;
    if (list && !fclose(list) && !stat(LOOSE_FILE, &st)) mods_note(s, LOOSE_FILE, VP_LOOSE_LIST, &st);
#ifdef ROWS_OFF
    if (!stat(ROWS_OFF, &st)) mods_note(s, ROWS_OFF, VP_ROWS_OFF, &st);
#endif
}

static void mods_add_ours(struct ModSet* s, const char* folder) {
    s->ours = 1, mods_add(s, folder), s->ours = 0;
}

static void mods_share(struct ModSet* s) {
    int kept = 0;
    mods_loose(s);
    if (s->count) qsort(s->list, (size_t)s->count, sizeof *s->list, by_place);
    for (int i = 0; i < s->count; i++) {
        if (i + 1 < s->count && !vp_disk_compare(s->list[i].name, s->list[i + 1].name)) mod_forget(&s->list[i]);
        else s->list[kept++] = s->list[i];
    }
    s->count = kept;
    mods_choose(s);
    for (int i = 0; i < s->count; i++) {
        struct ModFile* const f = &s->list[i];
        if (is_mod_file(f->name) && f->where != MOD_OUT) f->asks = file_says(f->path, "createTexture") || file_says(f->path, "vise.ui.draw_image"), s->wants_images |= f->asks;
    }
    for (int i = 0; i < s->count; i++) {
        struct ModFile* const f = &s->list[i];
        if (f->where == MOD_KEEP && mods_pack(s, f)) {
            say_for(f->mod ? f->mod->name : 0, "%s cannot be read: left out", f->path);
            if (f->mod && is_mod_file(f->name)) mod_set(f->mod, MOD_IS_FAILED, "%s cannot be read, or there is no memory for it", f->path);
            f->where = MOD_OUT, s->skipped++;
        }
        if (!is_picture(f->name) || !picture_wanted(s, f->name)) continue;
        if (!s->pictures) s->pictures = calloc(MOD_IMAGES, sizeof *s->pictures);
        if (s->pictures && s->picture_count < MOD_IMAGES) s->pictures[s->picture_count++] = (struct ModPicture){f->name, f->path, 0, 0};
    }
    mods_index(s);
}

static uint8_t* read_whole(const char* path, size_t* len) {
    struct stat st;
    const int fd = open(path, O_RDONLY);
    uint8_t* const p = fd >= 0 && !fstat(fd, &st) && st.st_size > 0 && st.st_size <= MOD_BYTES ? malloc((size_t)st.st_size) : 0;
    size_t got = 0;
    for (ssize_t r; p && got < (size_t)st.st_size && (r = read(fd, p + got, (size_t)st.st_size - got)) > 0;) got += (size_t)r;
    if (fd >= 0) close(fd);
    if (p && got == (size_t)st.st_size) { *len = got; return p; }
    free(p);
    return 0;
}
static size_t folder_len(const char* name) { const char* const at = strrchr(name, '/'); return at ? (size_t)(at - name) : 0; }

static int same_folder(const struct ModSet* s, int from, int* letters) {
    const size_t len = folder_len(s->pictures[from].name);
    int n = 0, widths = 0, pngs = 0, even = 1, seen[64];
    for (int i = from; i < s->picture_count && folder_len(s->pictures[i].name) == len && !strncmp(s->pictures[i].name, s->pictures[from].name, len); i++, n++) {
        const struct ModPicture* const p = &s->pictures[i];
        int k = 0;
        if (!name_ends(p->name, ".png")) continue;
        pngs++, even = even && p->h == s->pictures[from].h;
        while (k < widths && seen[k] != p->w) k++;
        if (k == widths && widths < 64) seen[widths++] = p->w;
    }
    *letters = pngs >= IMG_LETTERS_MIN && even && widths >= IMG_LETTER_WIDTHS;
    return n;
}

struct PakRow { uint64_t name; uint32_t offset, size; uint16_t w, h; uint32_t kind; };
struct PakImage { struct PakRow row; uint8_t* body; int order; };
static int by_hash(const void* a, const void* b) {
    const struct PakImage *x = a, *y = b;
    return x->row.name != y->row.name ? (x->row.name < y->row.name ? -1 : 1) : x->order - y->order;
}

static int mods_images(struct ModSet* s, const char* out) {
    if (!s->wants_images) { unlink(out); return 0; }
    struct PakImage* const list = s->picture_count ? calloc((size_t)s->picture_count, sizeof *list) : 0;
    int n = 0, letters = 0, left = 0;
    unlink(out);
    for (int i = 0; list && i < s->picture_count; i++) {
        size_t len = 0;
        uint8_t* const file = read_whole(s->pictures[i].path, &len);
        int c = 0;
        if (file) stbi_info_from_memory(file, (int)len, &s->pictures[i].w, &s->pictures[i].h, &c);
        free(file);
    }
    for (int i = 0; list && i < s->picture_count; i++) {
        if (!left) left = same_folder(s, i, &letters);
        left--;
        size_t len = 0;
        struct ModImage im = {0};
        uint8_t* const file = read_whole(s->pictures[i].path, &len);
        if (file && !img_encode(file, len, letters ? IMG_LETTER_SIDE : IMG_CUTOUT_SIDE, &im)) {
            list[n] = (struct PakImage){{img_path_hash(s->pictures[i].name), 0, im.size, im.w, im.h, im.kind}, im.body, i};
            n++;
        } else printf("mods: picture empty or broken: %s\n", s->pictures[i].name);
        free(file);
    }
    if (n) qsort(list, (size_t)n, sizeof *list, by_hash);
    const int kept = n;
    const uint32_t head[4] = {0x4b415056u, 1u, (uint32_t)kept, 0};
    uint32_t at = (uint32_t)(sizeof head + (size_t)kept * sizeof(struct PakRow));
    const int fd = kept ? open(out, O_WRONLY | O_CREAT | O_TRUNC, 0666) : -1;
    int ok = fd >= 0 && write(fd, head, sizeof head) == (ssize_t)sizeof head;
    for (int i = 0; i < kept; at += list[i++].row.size) {
        list[i].row.offset = at;
        ok = ok && write(fd, &list[i].row, sizeof list[i].row) == (ssize_t)sizeof list[i].row;
    }
    for (int i = 0; i < kept; i++) {
        ok = ok && write(fd, list[i].body, list[i].row.size) == (ssize_t)list[i].row.size;
        free(list[i].body);
    }
    if (fd >= 0) close(fd);
    if (!ok && fd >= 0) unlink(out);
    free(list);
    return ok ? kept : 0;
}
