#pragma once
#include <stdint.h>

namespace vp {
namespace pe {

// Rows of mods in the list of the game's pause menu. `picked` runs in the next turn of the mods, also while the game is paused; true: it did all there is to do, false: a page with the label
// and the text opens. A new row shows the next time the game reads the menu's layout.
using PausePicked = bool (*)(int row, void* who);
int pause_row_add(const char* label, const char* text, PausePicked picked, void* who); // its id, 0: no room
bool pause_row_remove(int id);

bool pause_rows_wanted();
uint8_t* pause_rows_layout(const void* data, uint32_t size, uint32_t* now); // any thread of the game: the layout with our rows (to be freed), or null
bool pause_rows_event(uint32_t channel, uint32_t what, uint32_t who);       // any thread of the game: true, it was ours
bool pc_menu_on();                                                          // the menu's layouts and events reach us

}
}
