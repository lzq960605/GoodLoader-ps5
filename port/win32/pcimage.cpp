#include "pcimage.h"

#include <stddef.h>
#include <string.h>

#include "host_api.h"
#include "host_doors.h"

#ifdef __ELF__
extern "C" __attribute__((visibility("hidden"))) uint8_t vp_pc_header[];
__asm__(".section .lastbss,\"aw\",@nobits\n.globl vp_pc_header\n.hidden vp_pc_header\n.balign 4096\nvp_pc_header:\n.zero 4096\n.previous\n");
#else
alignas(4096) static uint8_t vp_pc_header[4096];
#endif

namespace vp {
namespace {

constexpr uint64_t kPcDoorTable = 0x7C22880;
constexpr uint64_t kDoorTableSize = 16;

constexpr uint64_t kHeaderSize = kPcHeaderSize, kNowhere = 0x500000000000ull;
constexpr uint32_t kPeAt = 0x80;
bool g_has_header;
uint64_t g_placed;
uint64_t header() { return g_placed ? g_placed : reinterpret_cast<uint64_t>(vp_pc_header); }
template <class T> void put(uint32_t at, T v) { memcpy(reinterpret_cast<void*>(header() + at), &v, sizeof v); }

struct Known { uint32_t rva, size; };
constexpr int kKnownMax = 320;
Known g_known[kKnownMax];
int g_known_count;
constexpr int kCodePages = 256;
uint32_t g_code[kCodePages];
int g_code_count;
constexpr uint64_t kPage = 0x1000;

bool inside(uint64_t rva, uint64_t n, uint64_t begin, uint64_t size) {
    return rva >= begin && n <= size && rva - begin <= size - n;
}

}

void pc_show_header() {
    put<uint16_t>(0, 0x5a4d);
    put<uint32_t>(0x3c, kPeAt);
    put<uint32_t>(kPeAt, 0x4550);
    put<uint16_t>(kPeAt + 4, 0x8664);
    put<uint32_t>(kPeAt + 8, kPcBuild);
    put<uint16_t>(kPeAt + 20, 0xf0);
    put<uint16_t>(kPeAt + 24, 0x20b);
    put<uint64_t>(kPeAt + 48, header());
    put<uint32_t>(kPeAt + 80, static_cast<uint32_t>(pc_size()));
    put<uint32_t>(kPeAt + 84, static_cast<uint32_t>(kHeaderSize));
    put<uint32_t>(kPeAt + 132, 16);
    g_has_header = true;
}
uint64_t pc_base() { return g_has_header ? header() : kNowhere; }
uint64_t pc_size() { return g_placed ? kPcRealSize : kPcImageSize; }
void pc_place(uint64_t base) { g_placed = base; }
void pc_known(uint32_t rva, uint32_t size) {
    for (int i = 0; i < g_known_count;) {
        const Known k = g_known[i];
        if (rva > k.rva + k.size || k.rva > rva + size) { i++; continue; }
        const uint32_t from = rva < k.rva ? rva : k.rva;
        const uint32_t end = rva + size > k.rva + k.size ? rva + size : k.rva + k.size;
        rva = from, size = end - from;
        g_known[i] = g_known[--g_known_count];
        i = 0;
    }
    if (g_known_count < kKnownMax) g_known[g_known_count++] = {rva, size};
}

void pc_code_page(uint32_t rva) {
    if (g_code_count < kCodePages) g_code[g_code_count++] = rva;
}
bool pc_page_runs(uint64_t address) {
    if (!g_placed || !pc_holds(address)) return false;
    const uint64_t page = (address - pc_base()) & ~(kPage - 1);
    for (int i = 0; i < g_code_count; i++)
        if (g_code[i] == page) return true;
    return false;
}

uint64_t pc_translate(uint64_t address, uint64_t n) {
    if (!pc_holds(address)) return address;
    const uint64_t rva = address - pc_base();
    if (g_has_header && inside(rva, n, 0, kHeaderSize)) return address;
    if (inside(rva, n, kPcDoorTable, kDoorTableSize)) return VP_DOOR_TABLE + (rva - kPcDoorTable);
    for (int i = 0; g_placed && i < g_known_count; i++)
        if (inside(rva, n, g_known[i].rva, g_known[i].size)) return address;
    return 0;
}

bool pc_page_exists(uint64_t address) {
    if (!pc_holds(address)) return false;
    if (pc_page_runs(address)) return true;
    const uint64_t page = (address - pc_base()) & ~(kPage - 1);
    if (g_has_header && page < kHeaderSize) return true;
    for (int i = 0; g_placed && i < g_known_count; i++)
        if (g_known[i].rva < page + kPage && g_known[i].rva + g_known[i].size > page) return true;
    return false;
}
uint64_t pc_next_page(uint64_t address) {
    const uint64_t after = ((address - pc_base()) & ~(kPage - 1)) + kPage;
    uint64_t next = pc_size();
    for (int i = 0; g_placed && i < g_known_count; i++) {
        const uint64_t from = g_known[i].rva & ~(kPage - 1), end = uint64_t{g_known[i].rva} + g_known[i].size;
        if (end <= after) continue;
        const uint64_t page = from > after ? from : after;
        next = page < next ? page : next;
    }
    for (int i = 0; g_placed && i < g_code_count; i++)
        if (g_code[i] >= after && g_code[i] < next) next = g_code[i];
    return pc_base() + next;
}

}
