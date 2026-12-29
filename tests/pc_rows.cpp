// The table of the PC game's functions (tools/pcmap.py makes it, port/pe/pc_rows.cpp reads it): a small one with every case, both profiles row by row against their text tables, and rows_off.txt. O: a folder for the result
// python3 tests/pc_rows.py $O && xcrun clang++ -std=c++17 -O1 -g -arch x86_64 -Wall -Wextra -Wno-ignored-attributes -fsanitize=undefined -Iport/pe -Iport/win32 -Iport/rt -Ihost/core -o $O/pc_rows tests/pc_rows.cpp port/pe/pc_rows.cpp && $O/pc_rows $O
#include "../port/pe/pc_rows.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#include <string>
#include <vector>

#include "../host/core/who.h"
#include "../port/pe/pc_back.h"
#include "../port/pe/win.h"
VpGuard vp_guard;
static std::vector<std::string> g_said;
static const vp::pe::Way* g_open;
namespace vp {
uint64_t thread_base() { return 1; }
bool host_readable(uint64_t p, uint64_t) { return p > 0x100000000 && p >> 32 != 0xDEAD; }
namespace pe {
void logf(const char* format, ...) { char line[600]; va_list a; va_start(a, format), vsnprintf(line, sizeof line, format, a), va_end(a), g_said.push_back(line); }
bool way_fits(const char* kinds) { return kinds[0] != '?'; }
const Way* way_open() { return g_open; }
bool pc_row_foreign(uint64_t p) { return p >> 32 == 0xBAD; }
bool pc_row_class(uint64_t p) { return p >> 32 == 0xBADC1A55; }
bool back_is_windows(uint64_t p) { return p >> 32 == 0xC0DE; } // the last one of them finds no room
uint64_t back_for(uint64_t p) { return p == 0xC0DEFFFFFFFF ? 0 : back_is_windows(p) ? 0x5000 : p; }
static uint64_t g_module[8]; // the mod's own data
const Module* module_at(const void* p) { static const Module m = {}; return p >= g_module && p < g_module + 8 ? &m : nullptr; }
}
}
using namespace vp::pe;
static int g_wrong;
#define CHECK(...) ((__VA_ARGS__) ? void() : void((g_wrong++, printf("%d: %s\n", __LINE__, #__VA_ARGS__))))
static std::vector<uint8_t> file(const std::string& path) {
    std::vector<uint8_t> all;
    if (FILE* const f = fopen(path.c_str(), "rb")) { uint8_t b[65536]; for (size_t n; (n = fread(b, 1, sizeof b, f));) all.insert(all.end(), b, b + n); fclose(f); }
    return all;
}
constexpr uint64_t kGame = 0x7000400000; // the game does not lie where its file says

int main(int, char** argv) {
    const std::string dir = argv[1];
    int tables = 0, rows = 0;
    for (const char* name : {"small", "01.002.001", "01.003.001"}) {
        const std::vector<uint8_t> table = file(dir + "/" + name + ".bin");
        FILE* const list = fopen((dir + "/" + name + ".txt").c_str(), "r");
        if (!list) continue;
        CHECK(pc_rows_install(table.data(), table.size(), kGame, nullptr, 0));
        unsigned rva, state, level, why, before = 0;
        unsigned long long to;
        char kinds[32];
        PcRow row;
        for (tables++; fscanf(list, "%x %u %u %u %llx %31s", &rva, &state, &level, &why, &to, kinds) == 6; rows++, before = rva) {
            const bool there = pc_row_at(rva, &row);
            CHECK(there && row.rva == rva && static_cast<unsigned>(row.state) == state && row.level == level && row.why == why);
            CHECK(state == 3 || (row.way.to == kGame + (to - 0x400000) && std::string("-") + row.way.kinds == kinds));
            if (rva - before > 1) CHECK(!pc_row_at(rva - 1, &row));
            if (g_wrong > 5) return printf("%s: too many wrong, at %#x\n", name, rva), 1;
        }
        fclose(list);
        CHECK(!pc_row_at(rva + 1, &row) && !pc_row_at(0, &row) && !pc_row_at(~0u, &row));
        for (size_t cut : {size_t{0}, size_t{8}, table.size() - 1}) CHECK(!pc_rows_install(table.data(), cut, kGame, nullptr, 0));
    }
    // a mod calls: small.txt has 0x1000 looked at, 0x1010 sure, 0x1020 with a lock, 0x5000 sure, 0x6000 with a pair by value
    const std::vector<uint8_t> table = file(dir + "/small.bin");
    const char off[] = "# taken out on the player's console\r\n0x5000   # closed the game\n  1234\n+0X77 remark\n\nrubbish\n0xffffffffff\n";
    CHECK(pc_rows_install(table.data(), table.size(), kGame, off, sizeof off - 1) && pc_row_stats().off == 3);
    strcpy(vp_guard.mod[2].file, "mods/thing.asi"), vp_guard.now = 3, vp_guard.thread = 1;
    const PcRow *row = nullptr, *again = nullptr;
    uint64_t first[4] = {0x10001, 0x20000, 3, 4}, more[8] = {};
    const auto turn = [&](uint32_t rva, const PcRow** out) { return pc_row_turn(rva, first, more, out); };
    CHECK(turn(0x1000, &row) == RowTurn::Goes && row->rva == 0x1000 && g_said.empty()); // looked at: nothing to say
    CHECK(turn(0x1010, &row) == RowTurn::Goes && turn(0x1010, &again) == RowTurn::Goes && row == again && g_said.size() == 1);
    CHECK(g_said[0].find("mods/thing.asi") == 0 && g_said[0].find("+0x1010 ") != std::string::npos && g_said[0].find("0x401230 ") != std::string::npos && g_said[0].find("\"iHb\"") != std::string::npos && g_said[0].find("write 0x1010 into rows_off.txt") != std::string::npos);
    CHECK(turn(0x1020, &row) == RowTurn::Refused && turn(0x1020, &row) == RowTurn::Refused && g_said.size() == 2 && g_said[1].find("because it takes a lock") != std::string::npos);
    CHECK(turn(0x5000, &row) == RowTurn::Refused && g_said.size() == 3 && g_said[2].find("switched off in rows_off.txt") != std::string::npos);
    CHECK(turn(0x1011, &row) == RowTurn::Unknown && g_said.size() == 3);
    // a stand-in of ours as an argument: only a whole number can be one, and the row says it once.
    first[0] = 0xBAD00000000, CHECK(turn(0x1010, &row) == RowTurn::Refused && turn(0x1010, &row) == RowTurn::Refused && g_said.size() == 4 && g_said[3].find("this argument (1)") != std::string::npos);
    first[0] = 0x10001, first[1] = first[2] = 0xBAD00000000, CHECK(turn(0x1010, &row) == RowTurn::Goes), first[1] = 0x20000; // "iHb": the second goes over by value, the third is a byte
    first[2] = 3, more[0] = 0xBAD00000000, CHECK(turn(0x1010, &row) == RowTurn::Goes);
    CHECK(turn(0x10000 + 0x130 * 5, &row) == RowTurn::Refused && g_said.back().find("this argument (5)") != std::string::npos && (more[0] = 0, turn(0x10000 + 0x130 * 5, &row) == RowTurn::Goes));
    // 16 bytes by value come through a pointer: when there is none, the call is refused before the bridge
    CHECK(turn(0x6000, &row) == RowTurn::Goes && (first[0] = 0, turn(0x6000, &row) == RowTurn::Refused) && (first[0] = ~0ull, turn(0x6000, &row) == RowTurn::Refused) && (first[0] = 0x20000, turn(0x6000, &row) == RowTurn::Goes));
    // code of the mod's: where the row knows how it is called it goes over, anywhere else the call is refused, also when it stands in a record or a class table
    const auto why = [&](const char* text) { return turn(0x7000, &row) == RowTurn::Refused && g_said.back().find(text) != std::string::npos; };
    alignas(8) uint64_t record[5] = {5, 6, 7, 8, 0xC0DE00000010};
    first[0] = reinterpret_cast<uint64_t>(record), first[1] = 0, first[2] = 0xC0DE00000010, first[3] = 9; // small.txt: 0x7000 is "iik"
    CHECK(turn(0x7000, &row) == RowTurn::Goes && (first[2] = 0, turn(0x7000, &row) == RowTurn::Goes)); // the fifth word is not looked at; no function at all is fine
    first[2] = 0xC0DEFFFFFFFF, CHECK(why("(3): there is no room")), first[2] = 0xBAD00000000, CHECK(why("(3): it is a stand-in")), first[2] = 0;
    first[1] = 0xC0DE00000010, CHECK(why("(2): it brings a function of the mod's own")), first[1] = 0;
    const size_t said = g_said.size();
    record[3] = 0xC0DE00000010, CHECK(turn(0x7000, &row) == RowTurn::Refused), record[3] = 8; // {what, run, copy, drop}
    record[0] = reinterpret_cast<uint64_t>(g_module), CHECK(turn(0x7000, &row) == RowTurn::Goes), g_module[0] = 0xC0DE00000010, CHECK(turn(0x7000, &row) == RowTurn::Refused); // an object of the mod's
    record[0] = 0xBADC1A5500000000, CHECK(turn(0x7000, &row) == RowTurn::Refused), record[0] = 0x7ADC1A5500000000, CHECK(turn(0x7000, &row) == RowTurn::Goes), record[0] = 5; // with a class table of the PC game's; no address
    first[0]++, record[1] = 0xC0DE00000010, CHECK(turn(0x7000, &row) == RowTurn::Goes), first[0] = 0xDEAD00000000, CHECK(turn(0x7000, &row) == RowTurn::Goes); // not a record; nothing to read there
    CHECK(g_said.size() == said); // each reason once
    first[0] = 0x10001, first[1] = 0x20000, first[2] = 3;
    g_open = &again->way;
    CHECK(pc_row_open() == again && pc_row_stats().used == 7 && pc_row_stats().calls == 28);
    if (g_wrong) return printf("%d wrong\n", g_wrong), 1;
    return printf("pc_rows: all good, %d tables, %d rows\n", tables, rows), 0;
}
