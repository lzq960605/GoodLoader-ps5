// The game's own letters and button icons, from the outlines in two of its Scaleform movies (gfxfontlib_efigs.gfx, input_icons.gfx). The movies stay as
// they are in memory; a letter is read and painted when it is shown, at the size it is shown. Reads the movies with ViceHook's gameatlas.h.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>

#include "../../host/ui/faces.h"
#include "outlines.h"

namespace vp {
namespace pe {

struct Letter { uint32_t code, at; float advance, x0, y0, x1, y1; };  // 1/20480 of the size; at: where its outline starts in the movie; x1 <= x0: a space
struct LetterFont {
    std::string name;
    float up = 0, down = 0;
    std::vector<Letter> letters;  // by code
    const Letter* find(uint32_t code) const;
};
struct Icon {
    std::string name;  // "Main_Button_23"
    std::vector<std::pair<const gameatlas::detail::Shape*, gameatlas::detail::Placed>> parts;
    float x0, y0, x1, y1;  // 1/20 of a pixel
};
struct Movies {
    std::vector<uint8_t> file;  // the fonts' movie
    std::vector<LetterFont> fonts;
    gameatlas::detail::Movie shapes;  // the icons' movie
    std::vector<Icon> icons;          // by name

    std::string open(std::vector<uint8_t> letters, const std::vector<uint8_t>& pictures, void (*rest)());  // "" or why it does not read
    int font(const char* name) const;
    gameatlas::detail::Shape outline(const Letter& l) const;
    bool box(int font, uint32_t code, float px, ui::FaceLetter* out) const;
    void paint(int font, const ui::CellKey& key, uint8_t* blocks) const;  // a letter of a face: key.part = code, px, x, y
};

// One of the movies that lie unpacked in an archive of SIZE bytes: found by its head, which has its name in it. "" or why not
using ReadArchive = int64_t (*)(void* user, uint64_t at, void* out, uint32_t n);
std::string movie_in(ReadArchive read, void* user, uint64_t size, const char* name, std::vector<uint8_t>* out, void (*rest)());

struct AtlasPlace { int x, y, w, h; float origin_x, origin_y, advance; };  // VhAtlasPlace
// Where each letter would lie in one picture of a whole font, or of all of them and the icons, at EM pixels: the picture itself is never made
struct Atlas {
    const Movies* from = nullptr;
    int only = -1, w = 0, h = 0;  // only: one font alone, without icons
    float em = 0, spread = 0;     // spread: every letter has so many more pixels on each side, and there are no icons
    struct Spot { uint16_t x, y, w, h; };
    std::vector<Spot> spots;      // the letters font after font, then the icons
    std::vector<uint32_t> first;  // the first spot of each font, then of the icons

    bool make(const Movies& movies, int font, float size, float reach, void (*rest)());  // false: larger than 8192 x 8192
    bool letter(int font, uint32_t code, AtlasPlace* out) const;
    bool icon(const char* name, AtlasPlace* out) const;
    void paint(const ui::CellKey& key, uint8_t* blocks) const;
};

}
}
