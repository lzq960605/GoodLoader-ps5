#pragma once
#include "pc_money.h"

namespace vp {
namespace pe {

constexpr uint32_t kPcLockTake = 0x4B40, kPcLockFree = 0x4D9DAB0, kPcLock = 0xAAD44E0, kPcLockSize = 0x20;

void pc_lock_install(uint64_t image);
uint64_t pc_lock_call(PcCall which);
void pc_lock_rest();  // a mod's turn ends: the console's game goes on without waiting for it
void pc_lock_again(); // and the next one begins

}
}
