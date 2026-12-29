#pragma once
#include <stddef.h>
#include <stdint.h>

namespace vp {

struct RadioGame {
    uint64_t manager;             // where the game keeps the pointer to its radio manager
    uint64_t alloc, make;         // void* (size), void (station, record): how the game makes its own stations
    uint64_t of_player, request;  // radio* (manager, create), bool (radio, request): what the radio wheel calls
};
void radio_install(const RadioGame& game);

// NAME is the station's hash, LABEL the text the wheel shows. Null when it is on the wheel, else why not.
const char* radio_add(uint32_t name, uint32_t label);
bool radio_remove(uint32_t name);
bool radio_picture(uint32_t name, uint64_t picture);
// The player's radio to NAME, one of the game's or ours, switched on or off as it is; 0 gives back what it had. WHO: the
// one who asks. Null when it worked, else why not.
const char* radio_tune(uint32_t name, const void* who);
// Now and then: our stations stay on the wheel when the game or another menu puts its own list back.
void radio_look();

}
