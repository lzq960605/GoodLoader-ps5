// The PC the mods are on: one answer for everybody who asks. Windows 11 23H2 Pro, a processor with one core, 16 GB.
#pragma once
#include <stdint.h>

namespace vp {
namespace pe {

constexpr uint32_t kWinMajor = 10, kWinMinor = 0, kWinBuild = 22631, kWinPlatform = 2;
// One: all threads of the mods take turns on one thread of the game, so code that spins for another core would wait for good.
constexpr uint32_t kCores = 1;
constexpr uint64_t kCoreMask = (1u << kCores) - 1;
constexpr uint64_t kMemory = 16ull << 30;
constexpr char kComputer[] = "GAMEPC";

}
}
