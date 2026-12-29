// The game's own pictures answered with others: a texture of one of its stores, a picture of one of its dictionaries, a sprite of its map. Only the game's
// data is changed, never its code, and each change is put back: the pointer the game finds the picture by, and nothing of the picture itself.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "own_tex.h"

namespace vp {
namespace ui {

struct SwapGame {
    TexDicts dicts;
    uint64_t sprites;  // the map's sprites: rows by number, then how many
    void* (*take)(size_t);
    bool (*writable)(uint64_t at, uint64_t size);
};
void swaps_install(const SwapGame& game);

// The picture to show instead of THEIRS (a texture of the game): asked once THEIRS is loaded, 0: none yet
using SwapMake = uint64_t (*)(uint64_t theirs, void* user);
constexpr int kTileSwaps = 32;
bool tile_swap(uint64_t key, SwapMake make, void* user);
void tile_restore(uint64_t key);
int tile_answers(uint64_t key);  // how often it was put in; -1: it is not swapped
void tile_again(uint64_t key);   // MAKE has another picture now
void swaps_frame();              // on a script of the game, once a frame

uint64_t texture_like(uint64_t theirs, const uint8_t* blocks, int w, int h);  // our own, of BC7 blocks row after row, for what the game uses THEIRS for
void texture_drop(uint64_t ours);                                              // not needed any more: its room is used again once nothing of the game shows it

bool picture_swap(uint64_t dict, uint32_t name, uint64_t texture);  // a picture of a dictionary that is loaded
void picture_restore(uint64_t dict, uint32_t name);
bool sprite_picture(uint32_t sprite, uint64_t* dict, uint32_t* name);  // which picture a sprite of the map draws: several may draw the same. false: none, or no such sprite
bool sprite_add(uint32_t sprite, uint32_t like, uint64_t dict, uint32_t name);  // a new sprite of the map with the looks of LIKE and this picture

}
}
