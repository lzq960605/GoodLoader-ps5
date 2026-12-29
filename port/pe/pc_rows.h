#pragma once
#include <stddef.h>
#include <stdint.h>

#include "pc_bridge.h"

namespace vp {
namespace pe {

// The functions of the PC game and their counterparts in the console's (game/<version>/pc_rows.tsv, packed by tools/pcmap.py). A mod that calls one of them at its place in the PC game gets the console's.
enum class RowState : uint8_t { Looked = 1, Sure, Off }; // sure: both programs agree on it, but nobody has looked at it yet
struct PcRow {
    Way way; // first: a Way of a row is the row
    uint32_t rva;
    RowState state;
    uint8_t level, why;
};
bool pc_rows_install(const uint8_t* table, size_t size, uint64_t game, const char* off, size_t off_size); // game: where its 0x400000 lies; off: rows_off.txt, offsets that are not to be used
bool pc_row_at(uint32_t rva, PcRow* out);

enum class RowTurn { Unknown, Refused, Goes };
// For a call: `first` the four registers with arguments, `more` the cells with the others. The first call of each row is logged. Refused as well: a call that hands over a stand-in of ours or a place
// of the PC game, which the console's function would take for something of its own, and one that brings a function of the mod's where the row does not say how it is called ("k").
// shortcut: every call comes through a fault. When good_rows.asi shows on a console that this costs too much, lay a jump to the bridge at the place after the first call.
RowTurn pc_row_turn(uint32_t rva, const uint64_t first[4], const uint64_t* more, const PcRow** out);
const PcRow* pc_row_open();                        // the call this thread is in
struct PcRowStats { uint32_t rows, used, off; uint64_t calls; };
PcRowStats pc_row_stats();
bool pc_row_foreign(uint64_t p); // is it one of those? (loader.cpp)
bool pc_row_class(uint64_t p);   // does it lie where the PC game has its class tables? (loader.cpp)

}
}
