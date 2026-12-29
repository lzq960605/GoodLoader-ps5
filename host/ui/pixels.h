// Pictures a mod made from memory that are too large for the sheet of small ones (made_images.h), kept whole and shown in parts; and distance fields.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace vp {
namespace ui {

constexpr int kPixelsMost = 64;

int pixels_put(int id, const uint32_t* px, int w, int h, void* (*take)(size_t), void (*give)(void*));
int pixels_field(int made);
void pixels_reset();

}
}
