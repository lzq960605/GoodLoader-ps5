#pragma once
#include <stdint.h>

namespace vp {
namespace pe {

// The numbers of a weapon type in the game's own data: whoever holds that weapon, player or not, gets them. The table and the numbers of its rows (from 1) are those of VISE (weapon_tuning.hpp, MIT).
enum WeaponBlock : uint8_t { Info, Spec, Accuracy, Clip, Mode, Shot, Ranges, Force };
enum WeaponNumber : uint8_t { Real, Count, Whole };
struct WeaponField { const char* name; WeaponBlock block; WeaponNumber type; uint16_t at; double low, high; };
constexpr int kWeaponFields = 33;
const WeaponField& weapon_field(int id);

// A change is held for an owner. The newest one counts, and the game's own number is back when the last owner lets go.
enum class Tuned { Ok, NoGame, NoWeapon, NoPlace, NotHeld, NoRoom };
Tuned weapon_get(uint32_t weapon, int id, uint32_t* bits, bool the_games_own = false);
Tuned weapon_set(uint64_t owner, uint32_t weapon, int id, uint32_t bits);
int weapon_let_go(uint64_t owner, uint32_t weapon, int id); // 0 stands for all of them; how many changes went
struct WeaponCount { int changes, places, owners; };
WeaponCount weapon_changes();

}
}
