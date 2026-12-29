#include "pc_bridge.h"

#include <stddef.h>
#include <string.h>

#include "abi.h"
#include "pc_back.h"

namespace vp {
uint64_t thread_base();
namespace pe {
namespace {

constexpr int kWholes = 6, kReals = 8, kCells = 16, kInRegisters = 4;
struct alignas(16) Vec { uint64_t low, high; };
struct alignas(16) Crossing {       // the offsets stand in bridge() as well
    uint64_t whole_in[kInRegisters]; // rcx rdx r8 r9
    Vec real_in[kInRegisters];
    uint64_t whole[kWholes];         // rdi rsi rdx rcx r8 r9
    uint64_t to, count;             // count: cells on the stack, an even number
    Vec real[kReals];
    uint64_t cells[kCells];
    uint64_t back[2];
    Vec back_real;
    const Way *way, *before;
    uint64_t* place;
    int slot;
};
static_assert(offsetof(Crossing, real_in) == 0x20 && offsetof(Crossing, whole) == 0x60 && offsetof(Crossing, to) == 0x90 && offsetof(Crossing, count) == 0x98 && offsetof(Crossing, real) == 0xA0, "bridge()");
static_assert(offsetof(Crossing, cells) == 0x120 && offsetof(Crossing, back) == 0x1A0 && offsetof(Crossing, back_real) == 0x1B0 && sizeof(Crossing) == 0x1E0, "bridge()");

// which call each thread is in: for the note of a crash
struct Open { uint64_t thread; const Way* way; };
constexpr int kThreads = 16;
Open g_open[kThreads];
int slot_of(uint64_t thread, bool take) {
    for (int i = 0; i < kThreads; i++)
        if (__atomic_load_n(&g_open[i].thread, __ATOMIC_ACQUIRE) == thread) return i;
    uint64_t none = 0;
    for (int i = 0; take && i < kThreads; i++, none = 0)
        if (__atomic_compare_exchange_n(&g_open[i].thread, &none, thread, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return i;
    return -1;
}

void cross(Crossing* c, const Way* way, const uint64_t* more) {
    int whole = 0, real = 0, cells = 0;
    memset(c->whole, 0, sizeof c->whole);
    c->way = way, c->to = way->to, c->place = nullptr;
    const auto put = [&](uint64_t v) { (whole < kWholes ? c->whole[whole++] : c->cells[cells++]) = v; };
    const auto put_real = [&](const Vec& v) { if (real < kReals) c->real[real++] = v; else c->cells[cells++] = v.low; };
    for (int i = 0; way->kinds[i]; i++) {
        const uint64_t v = i < kInRegisters ? c->whole_in[i] : more[i - kInRegisters];
        switch (way->kinds[i]) {
        case 'b': put(static_cast<uint8_t>(v)); break;
        case 'w': put(static_cast<uint16_t>(v)); break;
        case 'c': put(static_cast<uint32_t>(static_cast<int8_t>(v))); break;
        case 's': put(static_cast<uint32_t>(static_cast<int16_t>(v))); break;
        case 'f': put_real(i < kInRegisters ? c->real_in[i] : Vec{v, 0}); break;
        case 'V': put_real(*reinterpret_cast<const Vec*>(v)); break;
        case 'H': { // both halves in registers or both on the stack
            const Vec both = *reinterpret_cast<const Vec*>(v);
            if (whole + 2 <= kWholes) put(both.low), put(both.high);
            else c->cells[cells++] = both.low, c->cells[cells++] = both.high;
            break;
        }
        case 'k': put(back_for(v)); break;
        case '0': case 'X': c->place = reinterpret_cast<uint64_t*>(v); break;
        default: put(v);
        }
    }
    if (cells & 1) c->cells[cells++] = 0;
    c->count = static_cast<uint64_t>(cells);
    c->slot = slot_of(thread_base(), true);
    if (c->slot >= 0) c->before = g_open[c->slot].way, g_open[c->slot].way = way;
}
uint64_t cross_back(const Crossing* c) {
    if (c->slot >= 0) {
        g_open[c->slot].way = c->before;
        if (!c->before) __atomic_store_n(&g_open[c->slot].thread, 0, __ATOMIC_RELEASE);
    }
    if (!c->place) return c->back[0];
    if (strchr(c->way->kinds, 'X')) memcpy(c->place, &c->back_real, sizeof c->back_real);
    else memcpy(c->place, c->back, sizeof c->back);
    return reinterpret_cast<uint64_t>(c->place);
}

// Windows code expects rdi, rsi and xmm6 to xmm15 to be kept, which the console's functions do not do. The frame: ten vector registers, a Crossing.
constexpr int kFrame = 0xA0 + sizeof(Crossing), kPushed = 0x10, kBack = 0xA0 + offsetof(Crossing, back), kBackReal = 0xA0 + offsetof(Crossing, back_real);
static_assert(kFrame % 16 == 0, "the stack is on 16 bytes at a call");
__attribute__((naked)) void bridge() {
    __asm__("pushq %%rbp\n\tmovq %%rsp, %%rbp\n\tpushq %%rdi\n\tpushq %%rsi\n\tsubq %2, %%rsp\n\t" VP_EACH_XMM(VP_KEEP)
            "leaq 0xa0(%%rsp), %%rdi\n\tmovq %%rcx, (%%rdi)\n\tmovq %%rdx, 0x08(%%rdi)\n\tmovq %%r8, 0x10(%%rdi)\n\tmovq %%r9, 0x18(%%rdi)\n\t"
            "movaps %%xmm0, 0x20(%%rdi)\n\tmovaps %%xmm1, 0x30(%%rdi)\n\tmovaps %%xmm2, 0x40(%%rdi)\n\tmovaps %%xmm3, 0x50(%%rdi)\n\t"
            "movq %%rax, %%rsi\n\tleaq 0x30(%%rbp), %%rdx\n\tcallq %p0\n\t"
            "leaq 0xa0(%%rsp), %%r10\n\tmovq 0x98(%%r10), %%rcx\n\t"
            "1:\n\ttestq %%rcx, %%rcx\n\tjz 2f\n\tpushq 0x118(%%r10,%%rcx,8)\n\tdecq %%rcx\n\tjmp 1b\n\t2:\n\t"
            "movaps 0xa0(%%r10), %%xmm0\n\tmovaps 0xb0(%%r10), %%xmm1\n\tmovaps 0xc0(%%r10), %%xmm2\n\tmovaps 0xd0(%%r10), %%xmm3\n\t"
            "movaps 0xe0(%%r10), %%xmm4\n\tmovaps 0xf0(%%r10), %%xmm5\n\tmovaps 0x100(%%r10), %%xmm6\n\tmovaps 0x110(%%r10), %%xmm7\n\t"
            "movq 0x60(%%r10), %%rdi\n\tmovq 0x68(%%r10), %%rsi\n\tmovq 0x70(%%r10), %%rdx\n\tmovq 0x78(%%r10), %%rcx\n\tmovq 0x80(%%r10), %%r8\n\tmovq 0x88(%%r10), %%r9\n\t"
            "movl $8, %%eax\n\tcallq *0x90(%%r10)\n\t"
            "leaq %c3(%%rbp), %%rsp\n\tmovq %%rax, %c4(%%rsp)\n\tmovq %%rdx, %c4+8(%%rsp)\n\tmovaps %%xmm0, %c5(%%rsp)\n\t"
            "leaq 0xa0(%%rsp), %%rdi\n\tcallq %p1\n\tmovaps %c5(%%rsp), %%xmm0\n\t" VP_EACH_XMM(VP_GIVE)
            "addq %2, %%rsp\n\tpopq %%rsi\n\tpopq %%rdi\n\tpopq %%rbp\n\tret"
            : : "Ws"(cross), "Ws"(cross_back), "i"(kFrame), "i"(-(kPushed + kFrame)), "i"(kBack), "i"(kBackReal));
}

}

bool way_fits(const char* kinds) {
    int whole = 0, real = 0, cells = 0, places = 0, i = 0;
    for (; kinds[i]; i++) {
        const char k = kinds[i];
        if (i == static_cast<int>(sizeof(Way::kinds)) - 1 || !strchr("ikbwcsfHV0X", k)) return false;
        if (k == 'f') real < kReals ? real++ : cells++;
        else if (k == 'V' && ++real > kReals) return false; // it would have to lie on 16 bytes on the stack
        else if (k == '0' || k == 'X') places++;
        else if (k == 'H') whole + 2 <= kWholes ? whole += 2 : cells += 2;
        else if (k != 'V') whole < kWholes ? whole++ : cells++;
    }
    return cells < kCells && places <= 1;
}
uint64_t pc_bridge() { return reinterpret_cast<uint64_t>(&bridge); }
const Way* way_open() {
    const int slot = slot_of(thread_base(), false);
    return slot < 0 ? nullptr : g_open[slot].way;
}

}
}
