// A file of a mod lies in one flat folder: '/' is written as '+', so a '+' or '%' of the name itself is written as %2B or %25 (and a leading dot as %2E).
#pragma once
#include <string.h>

/* flat: room for 3 * strlen(name) + 1 */
static void save_name_flat(const char* name, char* flat) {
    for (size_t i = 0; name[i]; i++) {
        const char c = name[i];
        const char* const code = c == '+' ? "%2B" : c == '%' ? "%25" : c == '.' && !i ? "%2E" : 0;
        if (code) memcpy(flat, code, 3), flat += 3;
        else *flat++ = c == '/' ? '+' : c;
    }
    *flat = 0;
}
/* name: room for strlen(flat) + 1; any other '%' stands as it is, as older files have it */
static void save_name_whole(const char* flat, char* name) {
    while (*flat) {
        const char c = !strncmp(flat, "%2B", 3) ? '+' : !strncmp(flat, "%25", 3) ? '%' : !strncmp(flat, "%2E", 3) ? '.' : 0;
        if (c) *name++ = c, flat += 3;
        else *name++ = *flat == '+' ? '/' : *flat, flat++;
    }
    *name = 0;
}
/* ".." as a whole part of the path leads out of the folder; "a..b" does not */
static int save_name_climbs(const char* name) {
    for (const char* p = name; *p;) {
        const size_t n = strcspn(p, "/\\");
        if (n == 2 && p[0] == '.' && p[1] == '.') return 1;
        p += n + (p[n] != 0);
    }
    return 0;
}
