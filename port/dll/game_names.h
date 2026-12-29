#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace vp {

const char* vehicle_names();  // each with a line feed after it, in the order of the alphabet
const char* ped_names();
const char* odd_picture(const char* vehicle);  // its picture is GRID_SML_L_VEH_ and this, not its own name; null: its name
const uint32_t* shop_items(int* count);         // the shops' menu items, by number
uint64_t item_picture(uint32_t item);          // the 64-bit name of a picture, 0: none known
uint64_t thing_picture(uint64_t model);        // an animal or a prop

}
