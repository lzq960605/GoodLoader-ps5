// What the families about pictures (vicehook_atlas, _fonts, _photos, _draw) use of each other
#pragma once
#include <stdint.h>

namespace vp {
namespace pe {

constexpr int kStillMaking = -2;

int game_face(const char* font);                                          // a font of the game as a face (host/ui/faces.h): 0 not yet, -1 no such font
int mod_font(const char* file_or_family, int weight, bool italic);        // createFont: its number, or -1
class Store;
const Store* picture_store();                                             // the UI store once it is open; the first call has it opened. Null: not yet, or it cannot be
bool picture_store_read(uint64_t at, void* out, uint32_t n);                // its bytes, as they lie in the file
int file_picture(const char* name, int packed);                           // a picture file of a mod as it is now (its name inside the layer). PACKED: what the loader made of it, or -1; the answer as long as it is not smaller, or the file cannot be read
void file_picture_release(int id);                                        // it is read again when it is drawn next
bool game_picture(const char* path, int* id);                             // createTexture's "game-picture:" and "game-preview:": false: another path
void rest_now_and_then();                                                 // in long work on a script of ours: gives the frame back every millisecond or two

}
}
