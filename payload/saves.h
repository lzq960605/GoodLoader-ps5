#pragma once
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "gamemem.h"
#include "save_names.h"
#include "say.h"

#define SAVES_MAX (4u << 20) /* all files of SAVES_DIR together: they go into the game at its start */
#define PICTURE_MAX (1u << 20) /* a larger .png is a screenshot: the game is not given it again, the settings need the room */
#define HOME_MAX (8u << 20)  /* one file in a mods folder: no bigger one can be opened for writing in the game */
/* What a mod has deleted or renamed. It stays here for the rest of this run and for the whole of the next one that ends well */
#define OLD_DIR SAVES_DIR "/old"
#define OLDER_DIR SAVES_DIR "/older"
static int home_of(const char* name, char path[512]); /* homes.h */
static const char* mod_of_data(const char* file); /* modlist.h */

static uint8_t* slurp(const char* path, size_t* len) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) return 0;
    off_t sz = lseek(fd, 0, SEEK_END);
    lseek(fd, 0, SEEK_SET);
    uint8_t* p = malloc((size_t)sz);
    if (!p) { close(fd); return 0; }
    size_t got = 0;
    while (got < (size_t)sz) {
        ssize_t r = read(fd, p + got, (size_t)sz - got);
        if (r <= 0) break;
        got += (size_t)r;
    }
    close(fd);
    if (got != (size_t)sz) { free(p); return 0; }
    *len = got;
    return p;
}

struct VfsFile {
    char name[96];
    uint64_t data;
    uint32_t size, capacity, version, removed, held, changing;
    uint64_t time;
};
_Static_assert(sizeof(struct VfsFile) == 136, "vfs.h");
#define VFS_FILES 256
#define PACK_TIMED 0x80000000u
enum { HOLD_NONE, HOLD_NEW, HOLD_OVER };

static uint32_t g_saved_version[VFS_FILES];
static char g_saved_name[VFS_FILES][96];
static struct { uint32_t version; int looks; } g_held[VFS_FILES];

static int g_tmp_told;
static void saves_forget(void) {
    g_tmp_told = 0, memset(g_saved_version, 0, sizeof g_saved_version), memset(g_saved_name, 0, sizeof g_saved_name), memset(g_held, 0, sizeof g_held);
}

static uint64_t windows_time(const struct stat* st) { return ((uint64_t)st->st_mtime + 11644473600ull) * 10000000ull; }

static int ends_in(const char* name, const char* end) {
    const size_t n = strlen(name), m = strlen(end);
    return n >= m && !strcasecmp(name + n - m, end);
}
// What a mod left behind is never run as a program (port/rt/vfs.cpp refuses to write one; this covers what lies there already).
static int is_program(const char* name) { return ends_in(name, ".asi") || ends_in(name, ".dll"); }

struct Saved { char leaf[3 * 96]; off_t size; };
static int by_saved_size(const void* a, const void* b) {
    const struct Saved *x = a, *y = b;
    return x->size != y->size ? (x->size < y->size ? -1 : 1) : strcmp(x->leaf, y->leaf);
}
/* What did not go into the game at its start: the mod begins without it and makes a new one, which must not take the player's place */
static struct { struct Saved* list; int count; } g_left_out;
static struct Saved* left_out(const char* leaf) {
    for (int i = 0; i < g_left_out.count; i++) if (!strcasecmp(g_left_out.list[i].leaf, leaf)) return &g_left_out.list[i];
    return 0;
}

static size_t pack_saves(uint8_t* out, size_t room) {
    struct Saved* list = 0;
    int count = 0, places = 0;
    size_t at = 0;
    DIR* const d = opendir(SAVES_DIR);
    for (const struct dirent* e; d && (e = readdir(d));) {
        char path[512], whole[3 * 96];
        struct stat st;
        if (e->d_name[0] == '.' || strlen(e->d_name) >= sizeof whole || ends_in(e->d_name, ".new") || ends_in(e->d_name, ".log") || !strncmp(e->d_name, "logs+", 5)) continue;
        save_name_whole(e->d_name, whole);
        if (strlen(whole) >= 96) continue;
        if (is_program(e->d_name)) { printf("refused: a program among the files of the mods: %s\n", e->d_name); continue; }
        snprintf(path, sizeof path, SAVES_DIR "/%s", e->d_name);
        if (stat(path, &st) || !S_ISREG(st.st_mode) || (ends_in(e->d_name, ".png") && st.st_size > PICTURE_MAX)) continue;
        struct Saved* const more = count < places ? list : realloc(list, sizeof *list * (size_t)(places = places * 2 + 64));
        if (!more) break;
        list = more, strcpy(list[count].leaf, e->d_name), list[count++].size = st.st_size;
    }
    if (d) closedir(d);
    if (count) qsort(list, (size_t)count, sizeof *list, by_saved_size); /* the settings come before what is large */
    g_left_out.count = 0;
    for (int i = 0; i < count; i++) {
        char path[512], name[3 * 96];
        struct stat st;
        size_t len = 0;
        snprintf(path, sizeof path, SAVES_DIR "/%s", list[i].leaf);
        save_name_whole(list[i].leaf, name);
        const size_t before = 2 * sizeof(uint32_t) + sizeof(uint64_t) + strlen(name);
        uint8_t* const body = at + before + (size_t)list[i].size <= room ? slurp(path, &len) : 0;
        if (!body || at + before + len > room) {
            free(body), list[g_left_out.count++] = list[i];
            say_for(mod_of_data(name), "error: %s (%lld bytes) does not fit or cannot be read: the mod starts without it, and it stays as it is", name, (long long)list[i].size);
            continue;
        }
        const uint32_t head[2] = {(uint32_t)strlen(name) | PACK_TIMED, (uint32_t)len};
        const uint64_t time = stat(path, &st) ? 0 : windows_time(&st);
        memcpy(out + at, head, sizeof head), memcpy(out + at + sizeof head, &time, sizeof time), memcpy(out + at + sizeof head + sizeof time, name, strlen(name)), memcpy(out + at + before, body, len);
        at += before + len;
        say_for(mod_of_data(name), "saved file: %s (%zu bytes)", name, len);
        free(body);
    }
    free(g_left_out.list), g_left_out.list = list;
    return at;
}

static int replace_file(const char* path, const uint8_t* body, size_t n) {
    char tmp[520];
    snprintf(tmp, sizeof tmp, "%s.new", path);
    const int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    const int ok = fd >= 0 && write(fd, body, n) == (ssize_t)n && !fsync(fd);
    if (fd >= 0) close(fd);
    if (ok && !rename(tmp, path)) return 0;
    const int why = errno;
    if (fd >= 0) unlink(tmp);
    errno = why;
    return -1;
}

static int saved_path(const char* game_name, char path[512]) {
    char name[96], flat[3 * 96];
    snprintf(name, sizeof name, "%s", game_name);
    if (!name[0] || save_name_climbs(name) || ends_in(name, ".tmp") || is_program(name)) return 0;
    save_name_flat(name, flat);
    return snprintf(path, 512, SAVES_DIR "/%s", flat) < 512;
}

static void put_away(const char* name, const char* path, const char* leaf) {
    char old[600];
    size_t n = 0;
    if (access(path, F_OK)) return;
    mkdir(OLD_DIR, 0777), snprintf(old, sizeof old, OLD_DIR "/%s", leaf);
    if (rename(path, old)) { /* on a USB drive: another disk */
        uint8_t* const body = slurp(path, &n);
        const int copied = body && !replace_file(old, body, n) && !unlink(path);
        free(body);
        if (!copied) { say_for(mod_of_data(name), "%s is gone in the game, but could not be put away: it stays", path); return; }
    }
    say_for(mod_of_data(name), "no longer used: %s, kept for a while as %s", path, old);
}
static void forget_file(const char* name) { /* a mod has deleted it or given it another name. Never unlinked here: this rests on what was read out of the game */
    char flat[512], home[512];
    if (!saved_path(name, flat)) return;
    put_away(name, flat, flat + sizeof SAVES_DIR);
    if (home_of(name, home)) put_away(name, home, flat + sizeof SAVES_DIR);
}
/* a game starts, and the run before it ended well */
static void old_turn(void) {
    char path[600];
    DIR* const d = opendir(OLDER_DIR);
    for (const struct dirent* e; d && (e = readdir(d));) snprintf(path, sizeof path, OLDER_DIR "/%s", e->d_name), e->d_name[0] != '.' && unlink(path);
    if (d) closedir(d);
    rmdir(OLDER_DIR), rename(OLD_DIR, OLDER_DIR);
}

static int store_file(int pid, uint64_t entry, const struct VfsFile* f) {
    char path[512], flat[512], folder[512];
    int stored = 0;
    if (!saved_path(f->name, flat)) {
        if (ends_in(f->name, ".tmp") && !g_tmp_told++) say_for(mod_of_data(f->name), "%s is not saved: no file whose name ends in .tmp is", f->name);
        return 1;
    }
    if (f->removed) { forget_file(f->name); return 1; }
    const int home = home_of(f->name, path);
    if (f->size > (home ? HOME_MAX : SAVES_MAX)) { say_for(mod_of_data(f->name), "error: %s is too large to be saved (%u bytes)", f->name, f->size); return 1; }
    uint8_t* body = malloc(f->size + 1);
    if (!body) return 0;
    struct VfsFile again;
    if ((f->size == 0 || !mem_read(pid, f->data, body, f->size)) && !mem_read(pid, entry, &again, sizeof again) &&
        again.version == f->version && !again.changing) {
        if (home) {
            snprintf(folder, sizeof folder, "%.*s", (int)(strrchr(path, '/') - path), path), make_folders(folder);
            if ((stored = !replace_file(path, body, f->size))) put_away(f->name, flat, flat + sizeof SAVES_DIR); /* an older copy there would win at the next start */
            else say_for(mod_of_data(f->name), "could not write %s: %s", path, strerror(errno));
        }
        struct Saved* const kept = stored ? 0 : left_out(flat + sizeof SAVES_DIR);
        if (kept) {
            if (kept->size >= 0) kept->size = -1, say_for(mod_of_data(f->name), "%s is not written: what lies there did not go into the game at its start, and the mod does not know it", flat);
            free(body);
            return 1;
        }
        if (!stored) stored = !replace_file(strcpy(path, flat), body, f->size);
        if (stored) say_for(mod_of_data(f->name), "saved to the disk: %s (%u bytes)", path, f->size);
        else say_for(mod_of_data(f->name), "error: could not save %s: %s", f->name, strerror(errno));
    }
    free(body);
    return stored;
}

#define HELD_LOOKS 5
static int still_held(int i, const struct VfsFile* f) {
    if (f->held == HOLD_NONE) { g_held[i].looks = 0; return 0; }
    if (f->held == HOLD_NEW || f->version != g_held[i].version) g_held[i].looks++;
    g_held[i].version = f->version;
    return g_held[i].looks <= HELD_LOOKS;
}

static int in_table(const struct VfsFile* t, const char* name) {
    for (int i = 0; i < VFS_FILES; i++) if (!strncmp(t[i].name, name, sizeof t[i].name)) return 1;
    return 0;
}

/* The memory of a game that has closed reads as zeros, and the read itself says "good". So whatever was read counts only when our magic word is still there AFTER it */
static int still_there(int pid, uint64_t head) {
    uint32_t magic = 0;
    return !mem_read(pid, head + offsetof(struct VpHead, magic), &magic, sizeof magic) && magic == VP_HEAD_MAGIC && game_alive(pid);
}

static void sync_files_at(int pid, uint64_t table, uint64_t head) {
    static struct VfsFile t[VFS_FILES];
    for (uint32_t off = 0; off < sizeof t; off += 0x800) {
        const uint32_t n = sizeof t - off < 0x800 ? sizeof t - off : 0x800;
        if (mem_read(pid, table + off, (uint8_t*)t + off, n)) return;
    }
    if (!still_there(pid, head)) return;
    for (int i = 0; i < VFS_FILES; i++) t[i].name[sizeof t[i].name - 1] = 0;
    for (int i = 0; i < VFS_FILES; i++) {
        if (g_saved_name[i][0] && strcmp(g_saved_name[i], t[i].name)) {
            if (!in_table(t, g_saved_name[i])) forget_file(g_saved_name[i]);
            g_saved_name[i][0] = 0;
        }
        if (!t[i].name[0] || !t[i].version) continue;
        if (t[i].version == g_saved_version[i] && !strcmp(t[i].name, g_saved_name[i])) continue;
        if (t[i].changing || still_held(i, &t[i])) continue;
        if (!store_file(pid, table + (uint64_t)i * sizeof t[0], &t[i])) continue;
        g_saved_version[i] = t[i].version;
        memcpy(g_saved_name[i], t[i].name, sizeof t[i].name);
    }
}
