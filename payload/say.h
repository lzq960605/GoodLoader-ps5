#pragma once
/* The log. A line is "hh:mm:ss.mmm text", one from the game "hh:mm:ss.mmm #frame text". A line that has to do with a mod says "[mod] " before the text
   and stands in SAY_MODS/<mod>.log as well. A file that would grow over SAY_MAX becomes <file>.1 first; there is only one .1. */
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include "head.h"
#include "name.h"

#ifndef SAY_MAX
#define SAY_MAX (1l << 20)
#endif
#define SAY_LINE 1400

static void make_folders(const char* path) {
    char part[256];
    snprintf(part, sizeof part, "%s", path);
    for (char* p = part; (p = strchr(p + 1, '/')); *p = '/') *p = 0, mkdir(part, 0777);
    mkdir(part, 0777);
}

struct SayFile { char path[256]; size_t used; char text[16 << 10]; };
static struct SayFile g_say_all = {.path = SAY_PATH}, g_say_mod;
static pthread_mutex_t g_say_lock = PTHREAD_MUTEX_INITIALIZER;
static const char* say_owner(const char* file); /* modlist.h: the mod a file of the in-game part belongs to */

static int64_t say_now(void) {
    struct timeval t;
    gettimeofday(&t, 0);
    return (int64_t)t.tv_sec * 1000 + t.tv_usec / 1000;
}
static int say_open(const char* path) { return open(path, O_WRONLY | O_CREAT | O_APPEND, 0666); }
static void say_write(struct SayFile* f, int through) {
    char old[sizeof f->path + 2];
    struct stat st;
    if (!f->used) return;
    int fd = say_open(f->path);
    if (fd < 0) make_folders(SAY_MODS), fd = say_open(f->path);
    if (fd >= 0 && !fstat(fd, &st) && st.st_size && st.st_size + (off_t)f->used > SAY_MAX) {
        close(fd);
        snprintf(old, sizeof old, "%s.1", f->path), rename(f->path, old);
        fd = say_open(f->path);
    }
    for (size_t done = 0; fd >= 0 && done < f->used;) {
        const ssize_t n = write(fd, f->text + done, f->used - done);
        if (n <= 0) break;
        done += (size_t)n;
    }
    if (fd >= 0 && through) fsync(fd); /* when the console itself goes down the last lines are the ones that count */
    if (fd >= 0) close(fd);
    f->used = 0;
}
static void say_put(struct SayFile* f, const char* line, size_t n) {
    if (f->used + n > sizeof f->text) say_write(f, 0);
    memcpy(f->text + f->used, line, n), f->used += n;
}
static void say_line(int64_t ms, const char* frame, const char* mod, const char* text) {
    char line[SAY_LINE + 160], path[sizeof g_say_mod.path];
    const time_t s = (time_t)(ms / 1000);
    struct tm t = {0};
    localtime_r(&s, &t);
    int n = snprintf(line, sizeof line, "%02d:%02d:%02d.%03d %s%s%s%s%s\n", t.tm_hour, t.tm_min, t.tm_sec, (int)(ms % 1000), frame, mod ? "[" : "", mod ? mod : "", mod ? "] " : "", text);
    if (n >= (int)sizeof line) n = sizeof line - 1, line[n - 1] = '\n';
    fwrite(line, 1, (size_t)n, stdout);
    say_put(&g_say_all, line, (size_t)n);
    if (!mod) return;
    snprintf(path, sizeof path, SAY_MODS "/%s.log", mod);
    if (strcmp(path, g_say_mod.path)) say_write(&g_say_mod, 0), strcpy(g_say_mod.path, path);
    say_put(&g_say_mod, line, (size_t)n);
}
static void say_keep(void) {
    pthread_mutex_lock(&g_say_lock);
    say_write(&g_say_all, 1), say_write(&g_say_mod, 0);
    pthread_mutex_unlock(&g_say_lock);
}

/* printf of this program: the text may come in pieces, a line is written when its \n is there */
__attribute__((format(printf, 1, 2))) static int say(const char* format, ...) {
    static char part[SAY_LINE];
    static size_t used;
    int whole = 0;
    va_list args;
    pthread_mutex_lock(&g_say_lock);
    va_start(args, format);
    const int n = vsnprintf(part + used, sizeof part - used, format, args);
    va_end(args);
    used = strlen(part);
    if (used == sizeof part - 1) part[used - 1] = '\n';
    for (char* end; (end = strchr(part, '\n')); whole = 1) {
        *end = 0, say_line(say_now(), "", 0, part);
        used -= (size_t)(end + 1 - part), memmove(part, end + 1, used + 1);
    }
    pthread_mutex_unlock(&g_say_lock);
    if (whole) say_keep();
    return n;
}
/* one whole line about a mod; mod 0 = about none */
__attribute__((format(printf, 2, 3))) static void say_for(const char* mod, const char* format, ...) {
    char text[SAY_LINE];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof text, format, args);
    va_end(args);
    pthread_mutex_lock(&g_say_lock);
    say_line(say_now(), "", mod, text);
    pthread_mutex_unlock(&g_say_lock);
    say_keep();
}

static void say_ring_line(char* line) {
    char *at = line + 1, *text = strchr(line, VP_LINE_TEXT), frame[24];
    if (*line != VP_LINE_HEAD || !text) return;
    *text++ = 0;
    const int64_t ms = strtoll(at, &at, 16);
    snprintf(frame, sizeof frame, "#%lu ", strtoul(at, &at, 16));
    at += *at == ' ';
    say_line(ms, frame, *at ? say_owner(at) : 0, text);
}
/* what came out of the game's log ring, cut anywhere; a line whose beginning is lost is left out */
static void say_ring(const char* p, size_t n) {
    static char line[SAY_LINE];
    static size_t used;
    pthread_mutex_lock(&g_say_lock);
    for (; n; p++, n--) {
        if (*p == VP_LINE_HEAD) used = 0;
        if (*p != '\n') used += used < sizeof line - 1 ? (line[used] = *p, 1) : 0;
        else line[used] = 0, used = 0, say_ring_line(line);
    }
    pthread_mutex_unlock(&g_say_lock);
}

struct Notice { char unknown[45], text[3075]; };
int sceKernelSendNotificationRequest(int, struct Notice*, size_t, int);
__attribute__((unused, format(printf, 1, 2))) static void notice(const char* format, ...) {
    struct Notice n;
    va_list args;
    memset(&n, 0, sizeof n);
    strcpy(n.text, APP_NAME ": ");
    va_start(args, format);
    vsnprintf(n.text + sizeof APP_NAME + 1, sizeof n.text - sizeof APP_NAME - 1, format, args);
    va_end(args);
    sceKernelSendNotificationRequest(0, &n, sizeof n, 0);
    for (char* c = n.text; (c = strchr(c, '\n'));) *c = ' ';
    say("notice: %s\n", n.text);
}
#define printf say
