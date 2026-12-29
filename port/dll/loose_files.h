#pragma once
#include <stdint.h>

namespace vp {

struct LooseItem { const char* path; uint32_t kind, index; bool clips, added; };  // clips: of the game's store of clip dictionaries
bool loose_item(int n, LooseItem* out);  // the mods' files the game has now, in place of its own or beside them; false: no more of them

}
