#pragma once
#include <stddef.h>
#include <stdint.h>

namespace vp {

// Texts of ours for labels, the game's own and new ones. The game finds a text by the 32-bit hash of its label, in hash tables that lie in its memory, one for each text file it has loaded.
// An entry of ours goes in there as data, under the game's own lock; no code of the game is changed.
struct LabelGame { uint64_t store, take, release; };
constexpr int kLabels = 1024, kLabelsKept = 128; // the kept ones are for our own rows and pages
constexpr size_t kLabelText = 512;               // bytes, with the end

void labels_install(const LabelGame& game, bool (*writable)(uint64_t at, uint64_t size));
bool label_set(uint32_t label, const char* text, bool ours = false); // false: too long, or no room
void label_clear(uint32_t label);                                    // the game's own text is back
void labels_frame();                                                 // text files come and go: ours go into the new ones

}
