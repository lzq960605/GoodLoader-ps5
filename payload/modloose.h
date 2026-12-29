#pragma once
#include "../port/rt/loose_list.h"

struct LooseHead { uint32_t magic, flags, system, graphics; };

static int loose_head(const char* path, uint64_t size, struct LooseHead* h) {
    const int fd = size > sizeof *h ? open(path, O_RDONLY) : -1;
    const int whole = fd >= 0 && read(fd, h, sizeof *h) == (ssize_t)sizeof *h;
    if (fd >= 0) close(fd);
    return whole && !memcmp(&h->magic, "RSC8", 4) && size == sizeof *h + (uint64_t)(h->system & 0x7ffffff0u) + (h->graphics & ~0xfu);
}
static const char* loose_base(const char* path) { const char* const at = strrchr(path, '/'); return at ? at + 1 : path; }
/* one name for the game: x.zdr of the PC and x.pdr of the PS5 are the same, too */
static int loose_same(const char* one, const char* other) {
    const char *const a = loose_base(one), *const b = loose_base(other), *const dot = strrchr(a, '.');
    const size_t n = dot ? (size_t)(dot - a) + 1 : 0;
    const int platforms = n && strlen(b) > n && a[n] && strchr("pPzZ", a[n]) && strchr("pPzZ", b[n]);
    return platforms ? !strncasecmp(a, b, n) && !strcasecmp(a + n + 1, b + n + 1) : !strcasecmp(a, b);
}
