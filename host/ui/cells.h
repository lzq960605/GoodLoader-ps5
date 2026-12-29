// Pictures made at the size they are shown (letters, icons, parts of large pictures), kept on two sheets of our own: one is filled, and when
// it is full the other one, which nothing on the screen uses any more by then, is emptied and filled in turn.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "images.h"

namespace vp {
namespace ui {

constexpr int kCellSheets = 2, kCellSide = 2048, kCellMost = 1024;

struct CellKey {
    int source;
    uint32_t version;
    float part[4];
    float spread;
    uint16_t w, h;
    uint32_t edge;   // 1: painted one pixel larger all round, so that a letter ends softly
    uint32_t light;  // 1: the picture's light alone, black is clear (drawImageAdd)
};
static_assert(sizeof(CellKey) == 40, "compared byte by byte");
// (w + 2 edge) x (h + 2 edge) pixels as BC7 blocks, row after row. Without BLOCKS: only whether it can be painted now
using CellPaint = bool (*)(int user, const CellKey& key, uint8_t* blocks);

void cells_install(const SpriteTex tex[kCellSheets], void* (*take)(size_t));
bool cells_ready();
void cells_frame(TexLookup lookup);
bool cell_take(const CellKey& key, CellPaint paint, int user, ImagePart* out);

// Cells their owner writes himself, over some frames: complete for two frames before they are shown
bool cell_begin(const CellKey& key);                                      // room for it; false: none now
bool cell_put(const CellKey& key, uint32_t row, const uint8_t* blocks);   // one row of its blocks; false: it is gone
void cell_done(const CellKey& key);
enum class CellIs : uint8_t { Missing, Coming, There };
CellIs cell_look(const CellKey& key, ImagePart* out);
bool cell_flat(const ImagePart& part, uint8_t* out, int most, int* w, int* h, uint32_t* rgb);  // a cell as it was given out: how solid its pixels are, and their one colour; false: it has several, or more than MOST pixels

struct CellStats { uint64_t made, moved, turns, full; int kept; };
CellStats cell_stats();
void cells_reset();

}
}
