// The game's own picture, blurred, as its panels show it: for behind a mod's panel
#pragma once
#include "images.h"

namespace vp {
namespace ui {

constexpr int kBackdropImage = (1 << 21) - 1;  // the number to draw it by, as an image

bool backdrop_part(float x, float y, float w, float h, ImagePart* out);  // what of it lies behind this place of the screen; false: not there (yet)
void backdrop_frame();

}
}
