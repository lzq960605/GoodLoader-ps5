#include "pc_back.h"

#include <string.h>

#include "guard.h"
#include "win.h"

namespace vp {
namespace pe {
void logf(const char* format, ...) __attribute__((format(printf, 1, 2)));
namespace {

constexpr int kBacks = 64, kPiece = 16;
uint64_t g_backs[kBacks];

uint64_t into_mod(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f, uint64_t which) {
    const uint64_t to = __atomic_load_n(&g_backs[which], __ATOMIC_ACQUIRE);
    const Inside in(guard_at(to), VP_DOES_HOOK);
    return reinterpret_cast<MsFn<uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t>>(to)(a, b, c, d, e, f);
}
// A piece for each: its number goes along as the seventh argument, which also puts the stack on 16 bytes.
__attribute__((naked, aligned(kPiece))) void pieces() {
    __asm__(".set vp_back_n, 0\n\t.rept %c1\n\t.p2align 4\n\t.byte 0x6a, vp_back_n\n\tcallq %p0\n\tpopq %%rcx\n\tret\n\t.set vp_back_n, vp_back_n + 1\n\t.endr" : : "Ws"(into_mod), "i"(kBacks));
}

}

bool back_is_windows(uint64_t p) {
    const void* const at = reinterpret_cast<const void*>(p);
    if (const Module* const m = module_at(at); m && m->image) return function_begins(*m->image, p);
    Spot s;
    return guard_spot(p, false, &s) && !strcmp(s.name, APP_FILE) && is_windows(at);
}
uint64_t back_for(uint64_t function) {
    if (!back_is_windows(function)) return function;
    for (int i = 0; i < kBacks; i++) {
        uint64_t has = __atomic_load_n(&g_backs[i], __ATOMIC_ACQUIRE);
        const bool mine = !has && __atomic_compare_exchange_n(&g_backs[i], &has, function, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
        if (!mine && has != function) continue;
        Spot s;
        if (mine && guard_spot(function, false, &s)) logf("the game gets %s+%#llx to call, through a stand-in of ours", s.name, static_cast<unsigned long long>(s.offset));
        return reinterpret_cast<uint64_t>(&pieces) + static_cast<uint64_t>(i) * kPiece;
    }
    return 0;
}

}
}
