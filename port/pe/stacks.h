#pragma once
#include <stddef.h>
#include <stdint.h>

// The stacks mods run on. They come from the game's heap, so the lowest page of each is one that nobody may touch: endless recursion ends there, with a fault that can be named (signals.cpp),
// and not in the game's own data.
namespace vp {
namespace pe {

constexpr size_t kStackGuard = 0x4000; // of the size that is asked for
using ProtectFn = int (*)(const void* at, size_t size, int rights); // sceKernelMprotect
void stacks_install(ProtectFn fn);
uint8_t* stack_new(size_t size); // null: no memory
void stack_done(uint8_t* stack); // kept, as it is, for the next one who wants such a stack
uint64_t stack_end(uint64_t sp); // of the stack that holds it, 0 = none of these
uint64_t stack_open(uint64_t sp); // the first address from there on that may be read

}
}
