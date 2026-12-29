#include "zero_read.h"

#include <string.h>

namespace vp {
namespace pe {
namespace {

constexpr int kLongest = 15, kSlots = 128;
// The same instruction, only that its operand is a place of ours full of zeros, and behind it a jump back to where the original goes on. So the processor
// itself does whatever it does with what it reads: moves, comparisons, sums, also in the wide registers. A slot keeps its instruction for good, because
// another thread may be in it.
struct Slot {
    uint64_t from; // 0: free
    uint8_t was[kLongest], length;
    uint8_t code[40];
};
alignas(0x1000) struct { Slot slot[kSlots]; uint8_t zeros[0x1000]; } g_room; // our own memory may run (as g_stubs in win_module.cpp)

struct Shape {
    int operand, number, length; // where the operand (ModRM) stands, how many bytes a number behind it has, and the whole instruction
    int copies;                  // movs: the size of a piece, 0 for all others
    bool again;                  // .. with rep
};

// 0f xx: those that read memory and write only registers and flags
bool reads(uint8_t op, int kind) {
    return (op >= 0x10 && op <= 0x16 && op != 0x11 && op != 0x13) || op == 0x28 || op == 0x2a || (op >= 0x2c && op <= 0x2f) || (op >= 0x40 && op <= 0x76) || op == 0x7c || op == 0x7d ||
           (op == 0x7e && kind == 0xf3) || op == 0xaf || (op >= 0xb6 && op <= 0xb8) || (op >= 0xbc && op <= 0xbf) || op == 0xc2 || op == 0xc4 || op == 0xc6 ||
           (op >= 0xd0 && op <= 0xfe && op != 0xd6 && op != 0xe7);
}

// False for everything that is not known to do nothing but read.
bool shape(const uint8_t* const at, Shape* s) {
    static const uint8_t kKinds[4] = {0, 0x66, 0xf3, 0xf2};
    const uint8_t* p = at;
    uint8_t kind = 0; // f3 or f2 in front counts more than 66
    bool half = false, wide = false;
    for (;; p++) {
        if (*p == 0x66) half = true;
        else if (*p == 0xf2 || *p == 0xf3) kind = *p;
        else break;
    }
    int map = 0;
    uint8_t op = *p++;
    if (op == 0xc5) kind = kKinds[*p++ & 3], map = 1, op = *p++;
    else if (op == 0xc4) map = *p++ & 31, kind = kKinds[*p++ & 3], op = *p++, map = map >= 1 && map <= 3 ? map : -1;
    else {
        if ((op & 0xf0) == 0x40) wide = op & 8, op = *p++;
        if (op == 0x0f) map = 1, op = *p++;
        if (map && (op == 0x38 || op == 0x3a)) map = op == 0x38 ? 2 : 3, op = *p++;
    }
    const uint8_t form = *p;
    const int mod = form >> 6, more = form >> 3 & 7, base = form & 7, whole = half && !wide ? 2 : 4;
    *s = {static_cast<int>(p - at), 0, 0, 0, false};
    bool good = false;
    if (map == 0) switch (op) {
        case 0xa4: case 0xa5:
            s->copies = op == 0xa4 ? 1 : wide ? 8 : half ? 2 : 4, s->again = kind, s->length = s->operand;
            return true;
        case 0x38: case 0x39: case 0x63: case 0x84: case 0x85: case 0x8a: case 0x8b: good = true; break;
        case 0x69: good = true, s->number = whole; break;
        case 0x6b: good = true, s->number = 1; break;
        case 0x80: case 0x83: good = more == 7, s->number = 1; break;
        case 0x81: good = more == 7, s->number = whole; break;
        case 0xf6: good = more < 2, s->number = 1; break;
        case 0xf7: good = more < 2, s->number = whole; break;
        default: good = op < 0x40 && (op & 6) == 2;
    }
    else if (map == 1) good = reads(op, kind) || (op == 0xba && more == 4), s->number = op == 0x70 || op == 0xba || op == 0xc2 || op == 0xc4 || op == 0xc6;
    else if (map == 2) good = op != 0x2e && op != 0x2f && op != 0x8e && !(op >= 0x90 && op <= 0x93) && (op != 0xf1 || kind == 0xf2); // 90 to 93: from many places at once
    else if (map == 3) good = !(op >= 0x14 && op <= 0x17) && op != 0x19 && op != 0x1d && op != 0x39, s->number = 1;
    if (!good || mod == 3) return false;
    const bool index = base == 4, far = mod == 2 || (mod == 0 && (base == 5 || (index && (p[1] & 7) == 5)));
    s->length = s->operand + 1 + index + (far ? 4 : mod) + s->number;
    return s->length <= kLongest;
}

uint8_t* stand_in(uint64_t from, const Shape& s) {
    static uint32_t busy;
    const uint8_t* const was = reinterpret_cast<const uint8_t*>(from);
    while (__atomic_exchange_n(&busy, 1, __ATOMIC_ACQUIRE)) __builtin_ia32_pause();
    Slot *t = g_room.slot, *const end = t + kSlots;
    while (t < end && t->from && (t->from != from || t->length != s.length || memcmp(t->was, was, static_cast<size_t>(s.length)))) t++;
    if (t < end && !t->from) {
        static const uint8_t kBack[6] = {0xff, 0x25, 0, 0, 0, 0}; // jmp to the address behind it
        const uint64_t back = from + static_cast<uint64_t>(s.length);
        uint8_t* p = t->code;
        memcpy(p, was, static_cast<size_t>(s.operand)), p += s.operand;
        *p++ = static_cast<uint8_t>((was[s.operand] & 0x38) | 5); // the operand lies at a distance from the end of the instruction
        const int32_t away = static_cast<int32_t>(g_room.zeros - (p + 4 + s.number));
        memcpy(p, &away, 4), p += 4;
        memcpy(p, was + s.length - s.number, static_cast<size_t>(s.number)), p += s.number;
        memcpy(p, kBack, sizeof kBack), memcpy(p + sizeof kBack, &back, sizeof back);
        memcpy(t->was, was, static_cast<size_t>(s.length)), t->length = static_cast<uint8_t>(s.length), t->from = from;
    }
    __atomic_store_n(&busy, 0, __ATOMIC_RELEASE);
    return t < end ? t->code : nullptr;
}

// movs, also with rep: what lies on the page that is not there is zeros, and the rest is read as usual. A piece on the border of two pages is zeros as a whole.
void copy_zeros(FaultRegs* r, const Shape& s) {
    constexpr uint64_t kPage = 0x4000, kBackwards = 0x400;
    const uint64_t size = static_cast<uint64_t>(s.copies), in = r->reg[kRsi] % kPage;
    const bool back = r->flags & kBackwards;
    const uint64_t left = in + size > kPage ? 1 : back ? in / size + 1 : (kPage - in + size - 1) / size, n = !s.again ? 1 : r->reg[kRcx] < left ? r->reg[kRcx] : left, step = back ? -(n * size) : n * size;
    memset(reinterpret_cast<void*>(back ? r->reg[kRdi] - (n - 1) * size : r->reg[kRdi]), 0, n * size);
    r->reg[kRsi] += step, r->reg[kRdi] += step;
    if (s.again) r->reg[kRcx] -= n;
    else r->rip += static_cast<uint64_t>(s.length);
}

}

bool read_zeros(FaultRegs* r) {
    Shape s;
    if (!shape(reinterpret_cast<const uint8_t*>(r->rip), &s)) return false;
    if (s.copies) return copy_zeros(r, s), true;
    uint8_t* const code = stand_in(r->rip, s);
    if (code) r->rip = reinterpret_cast<uint64_t>(code);
    return code != nullptr;
}

}
}
