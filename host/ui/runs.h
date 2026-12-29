// A frame in as few items of the game's 2D list as can be: the list has 400 places for everybody, and a letter drawn alone takes one. So
// - a text that is there for some frames gets a cell of its own (cells.h), white and found by its words: one item, wherever it goes and in whatever colour;
// - things of one colour that hold still (the rows of a menu, a letter's outline and shadow, dots) share a cell: one item for all of them;
// - what changes all the time is drawn as before, and only that: "frames 5898" is a word in a cell and four letters.
// If it is too much even so, what matters least is left out: shadows, then the panels in the back. The mod in front keeps everything.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "gradient.h"
#include "images.h"
#include "screen.h"

namespace vp {
namespace ui {

struct RunDraw {
    void (*elem)(const Elem& e, ScreenSize size, bool strips);  // as it is; a text letter by letter, or in strips
    void (*layer)(const GradientLayer& l, bool vertical);
    void (*part)(const ImagePart& p, float x, float y, float w, float h, Rgba c, const Box* clip);
    bool (*image)(const Elem& e, ScreenSize size, ImagePart* out);  // where a picture lies on our sheets now
    bool ramps;                                                     // a gradient can be one item
};
void runs_draw(const Elem* const* e, size_t n, ScreenSize size, int room, const RunDraw& draw);

struct RunStats {  // of the last frame
    uint32_t items, shared, runs, letters, dropped;  // all items; cells for several things; texts in cells; letters; things left out
    uint32_t made, draws;                            // ever: cells, frames
};
RunStats run_stats();
void runs_reset();

}
}
