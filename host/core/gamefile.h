// The game's own files by their path ("platform:/ttdb/ui/ttdb_ui.ttpf"), read through its own file devices, as its texture stores are opened.
#pragma once
#include <stdint.h>

namespace vp {

void gamefile_install(uint64_t get_device);

struct GameFile { uint64_t device = 0, file = 0, start = 0; };
bool gamefile_open(const char* path, GameFile* out);
bool gamefile_archive(const char* path, GameFile* out, uint64_t* size);  // one of its archives, also one that lies in another: opened as the game does it when it starts
int64_t gamefile_read(const GameFile& from, uint64_t at, void* out, uint32_t n);  // how much was read, or below 0
void gamefile_close(GameFile* file);

}
