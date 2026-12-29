// Fibers and the per-thread and per-fiber slots. A fiber is a stack of its own inside a mod's thread; the game's script switch (host_wait) saves whatever stack it is on.
#include <stdlib.h>

#include "../../host/core/tick.h"
#include "stacks.h"
#include "win.h"

namespace vp {
namespace pe {
namespace {

constexpr uint32_t kErrAlreadyFiber = 1280, kErrAlreadyThread = 1282, kErrNoItems = 259;
constexpr size_t kStackUsual = 256 * 1024, kStackLeast = 64 * 1024, kStackMost = 1024 * 1024;

struct Fiber {
    void* data; // first: GetFiberData() reads it through gs:[0x20]
    void* sp;
    uint8_t* stack;
    size_t size;
    MsFn<void, void*> start;
    uint64_t base, limit;
    void* fls[kFlsSlots];
    Fiber* next;
};
Fiber* g_fibers;
struct Slot { bool used, fls; MsFn<void, void*> done; };
Slot g_slot[kFlsSlots];

Fiber* current() { return reinterpret_cast<Fiber*>(thread_now()->teb.fiber); }
bool known(const Fiber* f) {
    for (const Fiber* o = g_fibers; o; o = o->next)
        if (o == f) return true;
    return false;
}
Fiber* make(void* data) {
    Fiber* const f = static_cast<Fiber*>(calloc(1, sizeof(Fiber)));
    if (!f) return set_error(kErrNoMemory), nullptr;
    f->data = data, f->next = g_fibers;
    return g_fibers = f;
}
void forget(Fiber* f) {
    for (Fiber** p = &g_fibers; *p; p = &(*p)->next)
        if (*p == f) { *p = f->next; break; }
    if (f->stack) stack_done(f->stack);
    free(f);
}
// What FlsFree, DeleteFiber and the end of a thread owe: the callback once for each value that is there.
void call_done(uint32_t i, void*& value) {
    void* const v = value;
    value = nullptr;
    if (v && g_slot[i].fls && g_slot[i].done) g_slot[i].done(v);
}
void run_done(void** values) {
    for (uint32_t i = 0; i < kFlsSlots; i++)
        if (g_slot[i].used && g_slot[i].fls) call_done(i, values[i]);
}

[[noreturn]] void fiber_entry() {
    Fiber* const f = current();
    f->start(f->data);
    thread_exit(0); // as Windows: a fiber function that returns ends the thread
}

void* CreateFiberEx(uint64_t commit, uint64_t reserve, uint32_t, MsFn<void, void*> start, void* data) {
    if (!start) return set_error(kErrBadParameter), nullptr;
    size_t size = commit > reserve ? commit : reserve;
    if (!size) size = kStackUsual;
    // shortcut: at most 1 MB of stack; raise kStackMost if a mod's fiber overflows.
    size = size < kStackLeast ? kStackLeast : size > kStackMost ? kStackMost : size;
    Fiber* const f = make(data);
    if (!f) return nullptr;
    f->stack = stack_new(size += kStackGuard);
    if (!f->stack) return forget(f), set_error(kErrNoMemory), nullptr;
    f->size = size, f->start = start;
    f->limit = reinterpret_cast<uint64_t>(f->stack) + kStackGuard, f->base = (reinterpret_cast<uint64_t>(f->stack) + size) & ~uint64_t{15};
    uint64_t* sp = reinterpret_cast<uint64_t*>(f->base);
    *--sp = 0, *--sp = reinterpret_cast<uint64_t>(&fiber_entry);
    for (int i = 0; i < 6; i++) *--sp = 0; // the registers vp_fiber_switch takes back
    f->sp = sp;
    return f;
}
void* CreateFiber(uint64_t size, MsFn<void, void*> start, void* data) { return CreateFiberEx(size, 0, 0, start, data); }
void* ConvertThreadToFiberEx(void* data, uint32_t) {
    if (current()) return set_error(kErrAlreadyFiber), nullptr;
    Fiber* const f = make(data);
    if (!f) return nullptr;
    thread_now()->teb.fiber = reinterpret_cast<uint64_t>(f);
    return set_error(kErrNone), f;
}
void* ConvertThreadToFiber(void* data) { return ConvertThreadToFiberEx(data, 0); }
int ConvertFiberToThread() {
    Fiber* const f = current();
    if (!f) return answer(false, kErrAlreadyThread);
    thread_now()->teb.fiber = 0;
    // shortcut: a thread that lets go while on a created fiber keeps running on that stack, so the stack stays.
    if (!f->stack) forget(f);
    return 1;
}
void SwitchToFiber(void* to) {
    Fiber *const from = current(), *const f = static_cast<Fiber*>(to);
    if (!from || f == from) return;
    if (!known(f) || !f->sp) return static_cast<void>(set_error(kErrBadParameter));
    Thread* const t = thread_now();
    for (uint32_t i = 0; i < kFlsSlots; i++)
        if (g_slot[i].fls) from->fls[i] = t->fls[i], t->fls[i] = f->fls[i], f->fls[i] = nullptr; // a running fiber's values are the thread's
    from->base = t->teb.stack_base, from->limit = t->teb.stack_limit;
    t->teb.stack_base = f->base, t->teb.stack_limit = f->limit;
    t->teb.fiber = reinterpret_cast<uint64_t>(f);
    void* const next = f->sp;
    f->sp = nullptr; // running: nobody else may switch to it
    vp_fiber_switch(&from->sp, next);
}
void DeleteFiber(void* which) {
    Fiber* const f = static_cast<Fiber*>(which);
    if (!known(f)) return static_cast<void>(set_error(kErrBadParameter));
    if (f == current()) thread_exit(1);
    run_done(f->fls);
    forget(f);
}

uint32_t take_slot(bool fls, MsFn<void, void*> done) {
    for (uint32_t i = 0; i < kFlsSlots; i++) {
        if (g_slot[i].used) continue;
        g_slot[i] = {true, fls, done};
        return i;
    }
    return set_error(kErrNoItems), ~0u;
}
uint32_t FlsAlloc(MsFn<void, void*> done) { return take_slot(true, done); }
uint32_t TlsAlloc() { return take_slot(false, nullptr); }
bool taken(uint32_t i, bool fls) { return i < kFlsSlots && g_slot[i].used && g_slot[i].fls == fls; }
int free_slot(uint32_t i, bool fls) {
    if (!taken(i, fls)) return answer(false, kErrBadParameter);
    if (fls) {
        call_done(i, thread_now()->fls[i]);
        for (Fiber* f = g_fibers; f; f = f->next)
            if (f != current()) call_done(i, f->fls[i]);
    }
    threads_clear_slot(i);
    for (Fiber* f = g_fibers; f; f = f->next) f->fls[i] = nullptr;
    g_slot[i] = {};
    return 1;
}
int FlsFree(uint32_t i) { return free_slot(i, true); }
int TlsFree(uint32_t i) { return free_slot(i, false); }
int FlsSetValue(uint32_t i, void* v) {
    if (i >= kFlsSlots) return answer(false, kErrBadParameter);
    return thread_now()->fls[i] = v, 1;
}
void* FlsGetValue(uint32_t i) {
    if (i >= kFlsSlots) return set_error(kErrBadParameter), nullptr;
    return set_error(kErrNone), thread_now()->fls[i];
}

void GetCurrentThreadStackLimits(uint64_t* low, uint64_t* high) {
    char here;
    const Fiber* const f = current();
    uint64_t from = 0, to = 0;
    if (f && f->stack && reinterpret_cast<uint8_t*>(&here) - f->stack < static_cast<ptrdiff_t>(f->size) && reinterpret_cast<uint8_t*>(&here) >= f->stack)
        from = f->limit, to = f->base;
    else {
        to = stack_end(reinterpret_cast<uint64_t>(&here));
        if (!to) to = (reinterpret_cast<uint64_t>(&here) + 0x10000) & ~uint64_t{0xffff};
        from = to - kScriptStackBig;
    }
    if (low) *low = from;
    if (high) *high = to;
}

const Row kRows[] = {
    VP_ROW(CreateFiber), VP_ROW(CreateFiberEx), VP_ROW(ConvertThreadToFiber), VP_ROW(ConvertThreadToFiberEx), VP_ROW(ConvertFiberToThread),
    VP_ROW(SwitchToFiber), VP_ROW(DeleteFiber), VP_ROW(FlsAlloc), VP_ROW(FlsFree), VP_ROW(FlsSetValue), VP_ROW(FlsGetValue),
    VP_ROW(TlsAlloc), VP_ROW(TlsFree), VP_ROW_AS("TlsSetValue", FlsSetValue), VP_ROW_AS("TlsGetValue", FlsGetValue),
    VP_ROW(GetCurrentThreadStackLimits),
};
const Table kTable = table_of(kRows);

}

void fls_thread_ends(Thread* t) {
    run_done(t->fls);
    Fiber* const f = reinterpret_cast<Fiber*>(t->teb.fiber);
    t->teb.fiber = 0;
    // shortcut: the stack of the fiber we stand on cannot be freed here; other fibers of the thread stay until DeleteFiber.
    if (f && !f->stack) forget(f);
}
const Table* fiber_table() { return &kTable; }

}
}
