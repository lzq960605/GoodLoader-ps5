#pragma once
/* Where a file of the in-game part lies on the disk. What a mod writes goes where it would go on a PC: over the file it was read from, or, when it is new, beside the others of that folder.
   Nothing is written outside the mods folders: what belongs to none of their files stays in SAVES_DIR. The names come from the game in lower case. */
#include "modfolder.h"

static struct { struct Home { char *name, *path; }* list; int count; } g_homes;

static void homes_keep(const struct ModSet* s, const char* const* roots, int count) { /* before the set is freed */
    while (g_homes.count) g_homes.count--, free(g_homes.list[g_homes.count].name), free(g_homes.list[g_homes.count].path);
    free(g_homes.list), g_homes.list = malloc(sizeof *g_homes.list * (size_t)(s->count + 1));
    for (int i = 0; g_homes.list && i < s->count; i++) {
        int inside = 0;
        for (int r = 0; r < count; r++) inside |= !strncmp(s->list[i].path, roots[r], strlen(roots[r])) && s->list[i].path[strlen(roots[r])] == '/';
        const struct Home h = {inside ? strdup(s->list[i].name) : 0, inside ? strdup(s->list[i].path) : 0};
        if (h.name && h.path) g_homes.list[g_homes.count++] = h;
        else free(h.name), free(h.path);
    }
}

/* the first `letters` of the file's name are a folder of h as well: the file in that folder on the disk */
static int home_beside(const struct Home* h, const char* name, size_t letters, char path[512]) {
    const size_t rest = strlen(h->name) - letters, whole = strlen(h->path);
    return rest < whole && !strcasecmp(h->path + whole - rest, h->name + letters) && snprintf(path, 512, "%.*s%s", (int)(whole - rest), h->path, name + letters) < 512;
}
static int home_of(const char* name, char path[512]) {
    for (int i = 0; i < g_homes.count; i++)
        if (!strcasecmp(g_homes.list[i].name, name)) return snprintf(path, 512, "%s", g_homes.list[i].path) < 512;
    const char* const top = shared_end(name);
    if (!top) return 0;
    for (const char* end = strrchr(name, '/'); end > top;) { /* its folder, or the nearest one above it: mods/<mod>/ or mods/scripts/<mod>/ at least */
        const size_t letters = (size_t)(end + 1 - name);
        for (int i = 0; i < g_homes.count; i++)
            if (!strncasecmp(g_homes.list[i].name, name, letters) && home_beside(&g_homes.list[i], name, letters, path)) return 1;
        do end--; while (end > top && *end != '/');
    }
    const size_t letters = (size_t)(top + 1 - name);
    for (int i = 0; i < g_homes.count; i++) { /* mods/<mod>.ini, mods/<mod>/new: beside <mod>.asi */
        const char* const leaf = g_homes.list[i].name + letters;
        const size_t stem = is_mod_file(g_homes.list[i].name) && !strncasecmp(g_homes.list[i].name, name, letters) ? strlen(leaf) - 4 : 0;
        if (stem && !strncasecmp(leaf, top + 1, stem) && (top[1 + stem] == '.' || top[1 + stem] == '/') && home_beside(&g_homes.list[i], name, letters, path)) return 1;
    }
    return 0;
}
