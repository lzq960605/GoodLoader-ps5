#pragma once
#include <stdint.h>

namespace vp {

struct GunGame { uint64_t on, in, objects; };
void guns_install(const GunGame& game);

// A weapon the game has an object of on a person: in a hand, in a holster, on the back. TOTAL counts the rounds in the magazine too.
struct Gun { uint32_t weapon; int32_t size, rounds, total; uint64_t record; };
constexpr int kMostGuns = 6;
int guns_on(uint32_t ped, Gun out[kMostGuns]);
bool gun_write(const Gun& was, int32_t rounds, int32_t total);

}
