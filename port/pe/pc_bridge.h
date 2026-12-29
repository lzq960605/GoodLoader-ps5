#pragma once
#include <stdint.h>

namespace vp {
namespace pe {

// The way of a mod's call into one of the console game's own functions. One letter for each argument, in the PC's order:
// i a whole number or a pointer; b w only its lowest 8 or 16 bits (c s with their sign): Windows leaves rubbish above them, the console's functions rely on them being widened; f a real number;
// H 16 bytes by value: the PC hands over a pointer to them, here they go into two registers; V the same in a vector register;
// k a function of the mod's own that the console's function calls (pc_back.h); 0 X the PC's pointer to where the result goes: here the function gives those 16 bytes back in two registers (0) or in a vector register (X).
struct Way { uint64_t to; char kinds[16]; };
bool way_fits(const char* kinds);
uint64_t pc_bridge();   // to be jumped to with the Way in rax and everything else as the mod's call left it
const Way* way_open();  // the call this thread is in now, nullptr: none

}
}
