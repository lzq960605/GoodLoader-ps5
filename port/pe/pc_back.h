#pragma once
#include <stdint.h>

namespace vp {
namespace pe {

// Functions of a mod's that reach the game as an argument: Windows code, which the console's functions cannot call as it is.
bool back_is_windows(uint64_t p); // the start of such a function, or one of the Windows functions we serve
// What the game may call in its place, the same for a function each time: it turns a call of the console's into one of Windows, with up to six whole numbers or pointers (more than the function takes do
// no harm). What is no Windows code comes back as it is. 0: no room left.
uint64_t back_for(uint64_t function);

}
}
