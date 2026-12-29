#pragma once
#include <stdint.h>

namespace vp {

// Rows of ours in the list of the game's pause menu. Its layout file (RBF0) is edited in memory as the game reads it: each row is a copy of the list's Settings row with a name, a text label
// and an event of its own. Picked, the game sends ITEM_SELECTED with the hash of that name on the channel PAUSE_MENU, as its own rows "Restart mission" and "Skip stage" do.
struct PauseRow { const char *name, *label; bool settings; }; // settings: a pick also opens the game's Settings, as the copied row does
constexpr uint32_t kPauseChannel = 0x01C46AD2, kItemSelected = 0xB841988C;
constexpr uint32_t kPauseRowRoom = 16384; // a row takes about 7 KB

constexpr uint32_t label_hash_of(const char* s) { // as the game makes it of a name
    uint32_t h = 0;
    for (; *s; s++) h += static_cast<uint8_t>(*s >= 'A' && *s <= 'Z' ? *s + 32 : *s), h += h << 10, h ^= h >> 6;
    return h += h << 3, h ^= h >> 11, h + (h << 15);
}
uint32_t label_hash(const char* s);
// The new size, or 0 and why the file stays as it is. `out` has room for the file and kPauseRowRoom for each row.
uint32_t pause_layout(const uint8_t* in, uint32_t size, const PauseRow* rows, int count, uint8_t* out, const char** why);

}
