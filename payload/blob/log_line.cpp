#include <stdint.h>

#include "../head.h"
#include "tick.h"
#include "who.h"

extern "C" {
extern __attribute__((visibility("hidden"))) VpHead g_head;
extern __attribute__((visibility("hidden"))) char vp_log_text[VP_LOG_SIZE];
int gettimeofday(void* tv, void* zone);
}

namespace {
char* put_hex(char* p, uint64_t v) {
    int digits = 1;
    while (digits < 16 && v >> 4 * digits) digits++;
    while (digits--) *p++ = "0123456789abcdef"[v >> 4 * digits & 15];
    return p;
}
}

// Every line of the text gets its own head (payload/head.h says what is in it): the loader makes "time #frame [mod] text" of it.
extern "C" void logLine(const char* s) {
    constexpr int kMostSpins = 200000;
    static uint32_t busy;
    if (!s) return;
    int64_t tv[2] = {};
    gettimeofday(tv, nullptr);
    char head[160];
    char* h = head;
    *h++ = VP_LINE_HEAD;
    h = put_hex(h, static_cast<uint64_t>(tv[0]) * 1000 + static_cast<uint32_t>(tv[1]) / 1000), *h++ = ' ';
    h = put_hex(h, vp::frame()), *h++ = ' ';
    if (const VpMod* const mod = vp::who_mod(vp::who()))
        for (const char* c = mod->file; *c; c++) *h++ = *c;
    *h++ = VP_LINE_TEXT, *h = '\0';
    // several threads write here; one that died in here (its crash is logged too) must not block the others for ever
    for (int i = 0; i < kMostSpins && __atomic_exchange_n(&busy, 1, __ATOMIC_ACQUIRE); i++) __builtin_ia32_pause();
    uint64_t at = g_head.log_total;
    do {
        for (const char* c = head; *c; c++) vp_log_text[at++ % VP_LOG_SIZE] = *c;
        for (; *s && *s != '\n'; s++) vp_log_text[at++ % VP_LOG_SIZE] = static_cast<uint8_t>(*s) < ' ' ? ' ' : *s;
        vp_log_text[at++ % VP_LOG_SIZE] = '\n';
        s += *s == '\n';
    } while (*s);
    __atomic_store_n(&g_head.log_total, at, __ATOMIC_RELEASE);
    __atomic_store_n(&busy, 0, __ATOMIC_RELEASE);
}
