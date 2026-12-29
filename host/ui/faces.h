// Letters painted from their outlines at the size they are shown: the game's own fonts and the fonts mods bring. A face's number is 1 and up; 0 is the
// layer's own font (font.h).
#pragma once
#include <stdint.h>

#include "cells.h"
#include "font.h"

namespace vp {
namespace ui {

constexpr int kFaces = 128, kFontFirst = 64;  // ViceHook numbers a mod's fonts from 64 on: 63 + the face

struct FaceLetter { float advance; int x, y, w, h, spare = 0; };  // pixels; its box from where the pen stands on the base line (y down). spare: 1 + the glyph of the usual font (font.h) that stands in for a letter this one lacks
struct FaceKind {
    bool (*letter)(int user, uint32_t code, float px, FaceLetter* out);  // false: no such letter
    CellPaint paint;                                                     // key.part: the letter's code, px, x, y
};
int face_add(const FaceKind* kind, int user, float up, float down);  // up, down: above and below the base line, in parts of the size; 0: no room
bool face_there(int face);
inline int face_of_font(int font) { return font >= kFontFirst && face_there(font - kFontFirst + 1) ? font - kFontFirst + 1 : 0; }
inline int font_of_face(int face) { return face + kFontFirst - 1; }
float face_up(int face);
float face_line(int face);
float face_width(int face, const char* s, float px);
bool face_letter(int face, uint32_t code, float px, FaceLetter* out);  // false: a gap of out->advance
bool face_cell(int face, uint32_t code, float px, const FaceLetter& at, ImagePart* out);
bool glyph_cell(int glyph, int w, int h, ImagePart* out);  // a letter of the usual font or a sign, alone, shown that large

void faces_reset();

}
}
