#pragma once
#include <stdint.h>

namespace vp {

struct TuningGame {
    uint64_t relationship;
    uint64_t weapon_of;
    uint8_t sheet, spread, bloom, recovery, shot;
    uint64_t story_flag;
    uint64_t weapons, weapons_from; // the list of weapons, and the place its offsets count from
    uint64_t gravity, gravity_vector, gravity_rest; // its strength, as a vector, and the three limits under which a thing counts as lying still
};
void tuning_install(const TuningGame& game);

uint64_t tuning_relationship();
uint64_t tuning_weapon(uint32_t weapon); // its accuracy numbers
uint64_t tuning_about(uint32_t weapon);  // the game's definition of that weapon, 0 when it has none
int tuning_weapons(uint32_t* out, int most); // how many the game has now; the first of them go to out
uint8_t tuning_story();
float tuning_gravity(); // the strength of the world's gravity, 0 while the game has not set it up
bool tuning_gravity_set(float strength);
const TuningGame& tuning_game();

}
