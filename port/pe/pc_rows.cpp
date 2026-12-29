#include "pc_rows.h"

#include <string.h>

#include "guard.h"
#include "host_api.h"
#include "pc_back.h"
#include "win.h"

namespace vp {
namespace pe {
void logf(const char* format, ...) __attribute__((format(printf, 1, 2)));
namespace {

struct Head { char magic[4]; uint32_t rows, blocks, kinds, body, body_size; };
struct Block { uint32_t first, at; };
constexpr uint32_t kInBlock = 64, kKind = 16, kImageBase = 0x400000;
const uint8_t* g_table;
Head g_head_of;
uint64_t g_game;

constexpr int kMostOff = 512;
uint32_t g_off[kMostOff];
int g_off_count;

// Rows that were called since the start, found by their offset; a row stays where it is once it is in.
struct Used { uint32_t rva, ready; PcRow row; bool off; uint8_t told; uint64_t calls; };
constexpr uint32_t kMostUsed = 2048;
Used g_used[kMostUsed];
uint32_t g_used_count;

const char* const kWhy[] = {"", "it is not certain which of the console's functions it is", "it is not certain how its arguments go over", "it takes a lock", "it frees memory", "it deletes something",
                            "it has not been found in this version of the game", "somebody looked and it does not fit"};

template <class T> T at(const uint8_t* p) { T v; memcpy(&v, p, sizeof v); return v; }
Block block(uint32_t i) { return at<Block>(g_table + sizeof(Head) + i * sizeof(Block)); }
struct Reader {
    const uint8_t *p, *end;
    uint32_t number() {
        uint32_t v = 0;
        for (int shift = 0; p < end && shift < 35; shift += 7) {
            const uint8_t b = *p++;
            v |= static_cast<uint32_t>(b & 127) << shift;
            if (b < 128) break;
        }
        return v;
    }
};

bool address(uint64_t v) { return v > 0xffff && !(v >> 47); }

// Does what a mod hands over bring code that the console's function cannot call: a function, a record with functions in it (what to run, to copy and to drop), an object with a class table of the mod's
// or of the PC game's?
bool brings_code(uint64_t v) {
    uint64_t cell[4], first;
    if (back_is_windows(v)) return true;
    if (v % 8 || !address(v) || !host_readable(v, sizeof cell)) return false;
    memcpy(cell, reinterpret_cast<const void*>(v), sizeof cell);
    for (const uint64_t c : cell)
        if (back_is_windows(c)) return true;
    if (pc_row_class(cell[0])) return true;
    if (cell[0] % 8 || !module_at(reinterpret_cast<const void*>(cell[0])) || !host_readable(cell[0], sizeof first)) return false;
    memcpy(&first, reinterpret_cast<const void*>(cell[0]), sizeof first);
    return back_is_windows(first);
}

enum Wrong { kFine = -1, kForeign, kCode, kNoRoom };
const char* const kWrong[] = {"it is a stand-in of ours or lies in the PC game, the console's function would not know it",
                              "it brings a function of the mod's own, and nobody has looked yet at how the console's function calls it", "there is no room for one more function of a mod's"};
Wrong argument(char kind, uint64_t v) {
    if (kind != 'i' && kind != 'k') return kFine; // a number, or 16 bytes that the bridge reads itself wherever they lie
    if (kind == 'k' && back_is_windows(v)) return back_for(v) ? kFine : kNoRoom;
    if (pc_row_foreign(v)) return kForeign;
    return kind == 'i' && brings_code(v) ? kCode : kFine;
}

void read_off(const char* s, const char* end) {
    g_off_count = 0;
    while (s < end) {
        while (s < end && (*s == ' ' || *s == '\t' || *s == '+')) s++;
        if (end - s > 1 && s[0] == '0' && (s[1] | 32) == 'x') s += 2;
        uint32_t v = 0;
        int digits = 0;
        for (; s < end; s++, digits++) {
            const char c = static_cast<char>(*s | 32);
            const int d = *s >= '0' && *s <= '9' ? *s - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
            if (d < 0) break;
            v = v << 4 | static_cast<uint32_t>(d);
        }
        if (digits && digits <= 8 && g_off_count < kMostOff) g_off[g_off_count++] = v;
        while (s < end && *s++ != '\n') {} // the rest is a remark
    }
}
bool switched_off(uint32_t rva) {
    for (int i = 0; i < g_off_count; i++)
        if (g_off[i] == rva) return true;
    return false;
}

void tell(const Used& u) {
    const PcRow& r = u.row;
    const VpMod* const mod = who_mod(who());
    const char* const file = mod ? mod->file : "a mod";
    if (u.off) logf("%s calls +%#x of the PC game: that row is switched off in rows_off.txt, the call fails", file, r.rva);
    else if (r.state == RowState::Off) logf("%s calls +%#x of the PC game: known, but not used, because %s. The call fails", file, r.rva, kWhy[r.why < sizeof kWhy / sizeof *kWhy ? r.why : 0]);
    else if (r.state == RowState::Sure) logf("%s calls +%#x of the PC game: %#llx of the console's does it (level %u, \"%s\"), a row nobody has looked at yet. If the game closes now, write %#x into rows_off.txt", file, r.rva, static_cast<unsigned long long>(r.way.to - g_game + kImageBase), r.level, r.way.kinds, r.rva);
}
Used* used(uint32_t rva) {
    uint32_t i = rva / 16 * 2654435761u >> 21;
    static_assert(kMostUsed == 1u << (32 - 21), "the hash");
    for (uint32_t n = 0; n < kMostUsed; n++, i = (i + 1) % kMostUsed) {
        Used& u = g_used[i];
        uint32_t have = __atomic_load_n(&u.rva, __ATOMIC_ACQUIRE);
        PcRow row;
        if (!have && !pc_row_at(rva, &row)) return nullptr;
        if (!have && __atomic_compare_exchange_n(&u.rva, &have, rva, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            u.row = row, u.off = switched_off(rva);
            __atomic_store_n(&u.ready, 1, __ATOMIC_RELEASE), __atomic_fetch_add(&g_used_count, 1, __ATOMIC_RELAXED);
            return tell(u), &u;
        }
        if (have != rva) continue;
        while (!__atomic_load_n(&u.ready, __ATOMIC_ACQUIRE)) __builtin_ia32_pause();
        return &u;
    }
    return nullptr;
}

}

bool pc_rows_install(const uint8_t* table, size_t size, uint64_t game, const char* off, size_t off_size) {
    g_table = nullptr, g_game = game, g_used_count = 0;
    memset(static_cast<void*>(g_used), 0, sizeof g_used);
    read_off(off, off + off_size);
    if (!table || size < sizeof(Head)) return false;
    memcpy(&g_head_of, table, sizeof g_head_of);
    const uint64_t body = sizeof(Head) + uint64_t{g_head_of.blocks} * sizeof(Block) + uint64_t{g_head_of.kinds} * kKind;
    if (memcmp(g_head_of.magic, "PCR1", 4) || !g_head_of.blocks || g_head_of.blocks != (g_head_of.rows + kInBlock - 1) / kInBlock || g_head_of.body != body || body + g_head_of.body_size != size) return false;
    return g_table = table, true;
}
bool pc_row_at(uint32_t rva, PcRow* out) {
    if (!g_table || rva < block(0).first) return false;
    uint32_t lo = 0, hi = g_head_of.blocks;
    while (hi - lo > 1) {
        const uint32_t mid = (lo + hi) / 2;
        if (block(mid).first <= rva) lo = mid;
        else hi = mid;
    }
    const Block b = block(lo);
    const uint8_t *const body = g_table + g_head_of.body, *const kinds = body - g_head_of.kinds * kKind;
    Reader read = {body + b.at, body + g_head_of.body_size};
    uint32_t now = b.first, to = 0;
    for (uint32_t i = 0; i < kInBlock && read.p < read.end && now <= rva; i++) {
        const uint8_t what = *read.p++;
        now += read.number();
        uint32_t kind = 0;
        const RowState state = static_cast<RowState>(what & 3);
        if (state != RowState::Off) {
            const uint32_t step = read.number();
            to += step & 1 ? ~(step >> 1) : step >> 1;
            kind = read.number();
        }
        if (now != rva) continue;
        *out = {{0, {}}, rva, state, static_cast<uint8_t>(what >> 2 & 7), static_cast<uint8_t>(what >> 5)};
        if (state == RowState::Off) return true;
        if (kind >= g_head_of.kinds) return false;
        memcpy(out->way.kinds, kinds + kind * kKind, kKind - 1);
        out->way.to = g_game + (uint64_t{to} * 16 - kImageBase);
        return way_fits(out->way.kinds);
    }
    return false;
}
RowTurn pc_row_turn(uint32_t rva, const uint64_t first[4], const uint64_t* more, const PcRow** out) {
    Used* const u = used(rva);
    if (!u) return RowTurn::Unknown;
    __atomic_fetch_add(&u->calls, 1, __ATOMIC_RELAXED);
    if (u->off || u->row.state == RowState::Off) return RowTurn::Refused;
    for (int i = 0; u->row.way.kinds[i]; i++) {
        const char kind = u->row.way.kinds[i];
        const uint64_t v = i < 4 ? first[i] : more[i - 4];
        if (strchr("HV0X", kind) && !address(v)) return RowTurn::Refused; // the bridge itself would fall over it, on the PC the mod gets the error
        const Wrong wrong = argument(kind, v);
        if (wrong == kFine) continue;
        if (!(u->told & 1 << wrong)) u->told = static_cast<uint8_t>(u->told | 1 << wrong), logf("+%#x of the PC game cannot be called with this argument (%d): %s. The call fails", rva, i + 1, kWrong[wrong]);
        return RowTurn::Refused;
    }
    return *out = &u->row, RowTurn::Goes;
}
const PcRow* pc_row_open() { return reinterpret_cast<const PcRow*>(way_open()); }
PcRowStats pc_row_stats() {
    PcRowStats s = {g_table ? g_head_of.rows : 0, g_used_count, static_cast<uint32_t>(g_off_count), 0};
    for (const Used& u : g_used) s.calls += u.calls;
    return s;
}

}
}
