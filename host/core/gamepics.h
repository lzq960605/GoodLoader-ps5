// The game's own pictures and items in its memory. All of it is data and calls: nothing here changes the game's code, so it is the same where that is locked.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace vp {

struct GamePics {
    uint64_t items;                                                    // the item registry
    uint64_t tile_find, tile_slots, tile_hold, tile_holder, tile_free;  // the textures of its stores (*.ttpf), by their 64-bit names
    uint64_t blur_users, blur;                                         // how many of its panels want the blurred picture, and that picture
    uint64_t screens;                                                  // the two pictures the television is fed from
    uint64_t sprites;                                                  // the map's sprites: rows by number, and how many
};
void gamepics_install(const GamePics& game);
const GamePics& gamepics();

struct ItemRow { uint32_t item, group; };
uint32_t items_registered();  // 0 while there is no game
ItemRow item_registered(uint32_t n);

bool tile_known(uint64_t key);
uint32_t tile_hold(uint64_t key);    // has the game load the texture and keep it: 0 refused, else for tile_let_go. The game has room for 100 of these, its own included
void tile_let_go(uint32_t held);
uint64_t* tile_slot(uint64_t key);  // where the game keeps the texture once it is loaded, else null

}
