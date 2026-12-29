#pragma once
/* Settings use one name = value per line with optional # comments.
   Reading takes what it understands and skips the rest. Writing changes the lines of one name and keeps every other byte. Of two lines with one name the last counts. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "saves.h"

#define CFG_NAME 96
#define CFG_REMARK 160
#define CFG_MOST (256u << 10)

struct Cfg { char* text; size_t size; int broken; }; /* broken: there is a file, but it cannot be read or is no text of ours: never written over */
struct CfgLine { size_t from, next; char name[CFG_NAME], value[24], remark[CFG_REMARK]; };

static void cfg_free(struct Cfg* c) { free(c->text), *c = (struct Cfg){0}; }
static void cfg_load(struct Cfg* c, const char* path) {
    struct stat st;
    size_t size = 0;
    cfg_free(c);
    const int there = !stat(path, &st);
    uint8_t* const file = there && S_ISREG(st.st_mode) && st.st_size <= (off_t)CFG_MOST ? slurp(path, &size) : 0;
    c->broken = there && !file && st.st_size;
    c->text = calloc(1, size + 1);
    if (c->text && file) memcpy(c->text, file, size), c->size = size;
    if (!c->text) c->broken = 1;
    free(file);
}

static void cfg_part(char* out, size_t room, const char* from, const char* to) {
    while (from < to && (unsigned char)*from <= ' ') from++;
    while (to > from && (unsigned char)to[-1] <= ' ') to--;
    const size_t n = (size_t)(to - from) < room ? (size_t)(to - from) : room - 1;
    memcpy(out, from, n), out[n] = 0;
}
/* the line at "at"; 0 at the end. A line without a name and a value (a comment, rubbish) comes with an empty name */
static int cfg_line(const struct Cfg* c, size_t at, struct CfgLine* l) {
    if (at >= c->size) return 0;
    const char *from = c->text + at, *const all = c->text + c->size, *const nl = memchr(from, '\n', (size_t)(all - from)), *const end = nl ? nl : all;
    *l = (struct CfgLine){.from = at, .next = (size_t)(nl ? nl + 1 - c->text : all - c->text)};
    if (!at && c->size >= 3 && !memcmp(from, "\xef\xbb\xbf", 3)) from += 3;
    while (from < end && (*from == ' ' || *from == '\t')) from++;
    const char* const is = from < end && *from != '#' && *from != ';' ? memchr(from, '=', (size_t)(end - from)) : 0;
    if (!is) return 1;
    const char* const hash = memchr(is, '#', (size_t)(end - is));
    cfg_part(l->name, sizeof l->name, from, is), cfg_part(l->value, sizeof l->value, is + 1, hash ? hash : end);
    if (hash) cfg_part(l->remark, sizeof l->remark, hash + 1, end);
    return 1;
}

static size_t cfg_letters(const char* s) { /* people write the file name as well as the name */
    const size_t n = strlen(s);
    return n > 4 && (!strcasecmp(s + n - 4, ".asi") || !strcasecmp(s + n - 4, ".dll")) ? n - 4 : n;
}
static int cfg_same(const char* a, const char* b) { const size_t n = cfg_letters(a); return n && n == cfg_letters(b) && !strncasecmp(a, b, n); }
static int cfg_get(const struct Cfg* c, const char* name, struct CfgLine* out) {
    struct CfgLine l;
    int found = 0;
    for (size_t at = 0; cfg_line(c, at, &l); at = l.next) if (cfg_same(l.name, name)) *out = l, found = 1;
    return found;
}
static int cfg_set(struct Cfg* c, const char* name, const char* value, const char* remark) {
    char line[CFG_NAME + CFG_REMARK + 64];
    struct CfgLine l;
    int found = 0;
    const size_t n = (size_t)snprintf(line, sizeof line, "%s = %s%s%s\n", name, value, remark && *remark ? "   # " : "", remark ? remark : "");
    size_t used = 0, room = c->size + n + 2;
    for (size_t at = 0; cfg_line(c, at, &l); at = l.next) room += cfg_same(l.name, name) ? n : 0;
    char* const text = n < sizeof line ? malloc(room) : 0;
    if (!text) return -1;
    for (size_t at = 0; cfg_line(c, at, &l); at = l.next) {
        const int mine = cfg_same(l.name, name);
        memcpy(text + used, mine ? line : c->text + at, mine ? n : l.next - at), used += mine ? n : l.next - at, found |= mine;
    }
    if (!found && used && text[used - 1] != '\n') text[used++] = '\n';
    if (!found) memcpy(text + used, line, n), used += n;
    text[used] = 0;
    free(c->text), c->text = text, c->size = used;
    return 0;
}
static int cfg_save(const struct Cfg* c, const char* path) { return c->broken || replace_file(path, (const uint8_t*)c->text, c->size) ? -1 : 0; }

enum Switch { SWITCH_ON, SWITCH_OFF, SWITCH_CRASHED, SWITCH_UNKNOWN };
static enum Switch switch_from(const char* value) {
    static const struct { const char* word; enum Switch is; } kWords[] = {{"on", SWITCH_ON}, {"off", SWITCH_OFF}, {"crashed", SWITCH_CRASHED},
        {"1", SWITCH_ON}, {"0", SWITCH_OFF}, {"true", SWITCH_ON}, {"false", SWITCH_OFF}, {"yes", SWITCH_ON}, {"no", SWITCH_OFF}};
    for (size_t i = 0; i < sizeof kWords / sizeof *kWords; i++) if (!strcasecmp(value, kWords[i].word)) return kWords[i].is;
    return SWITCH_UNKNOWN;
}
