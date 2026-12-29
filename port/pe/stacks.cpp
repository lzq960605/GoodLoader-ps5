#include "stacks.h"

#include <stdlib.h>

#include "host_api.h"
#include "win.h"

namespace vp {
namespace pe {
namespace {

struct Stack { uint8_t* at; size_t size; bool used, guarded; Stack* next; };
Stack* g_stacks;
ProtectFn g_protect;

const Stack* stack_of(uint64_t sp) {
    for (const Stack* s = g_stacks; s; s = s->next)
        if (sp - reinterpret_cast<uint64_t>(s->at) < s->size) return s;
    return nullptr;
}

// shortcut: a function whose own variables take more than the page can step over it; let __chkstk look (stack_limit of the thread's Teb) if a mod ever does.
bool guard(uint8_t* page) {
    static bool told;
    const int refused = g_protect ? g_protect(page, kStackGuard, 0) : -1;
    if (!refused) host_memory_gone(reinterpret_cast<uint64_t>(page), kStackGuard);
    if (!told) told = true, refused ? logf("no page can be closed below the stacks of the mods (%#x): endless recursion runs into the game's data", static_cast<unsigned>(refused)) : logf("a closed page lies below every stack of the mods");
    return !refused;
}

}

void stacks_install(ProtectFn fn) { g_protect = fn; }
uint8_t* stack_new(size_t size) {
    for (Stack* s = g_stacks; s; s = s->next)
        if (!s->used && s->size >= size && s->size / 2 <= size) return s->used = true, s->at;
    Stack* const s = static_cast<Stack*>(calloc(1, sizeof(Stack)));
    uint8_t* const block = s ? static_cast<uint8_t*>(malloc(size + kStackGuard)) : nullptr;
    if (!block) return free(s), nullptr;
    s->at = reinterpret_cast<uint8_t*>((reinterpret_cast<uint64_t>(block) + kStackGuard - 1) & ~uint64_t{kStackGuard - 1});
    s->size = size, s->used = true, s->guarded = guard(s->at), s->next = g_stacks;
    __atomic_store_n(&g_stacks, s, __ATOMIC_RELEASE); // a signal handler may be looking
    return s->at;
}
void stack_done(uint8_t* stack) {
    for (Stack* s = g_stacks; s; s = s->next)
        if (s->at == stack) s->used = false;
}
uint64_t stack_end(uint64_t sp) {
    const Stack* const s = stack_of(sp);
    return s ? reinterpret_cast<uint64_t>(s->at) + s->size : 0;
}
uint64_t stack_open(uint64_t sp) {
    const Stack* const s = stack_of(sp);
    const uint64_t open = s && s->guarded ? reinterpret_cast<uint64_t>(s->at) + kStackGuard : 0;
    return open > sp ? open : sp;
}

}
}
