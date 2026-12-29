// A PNG file from pixels. Everything it needs lies on the heap: it runs on a thread with a small stack.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include <vector>

namespace vp {
namespace pe {

std::vector<uint8_t> png_write(const uint8_t* rgb, int w, int h);  // three bytes a pixel, row after row
std::vector<uint8_t> deflate(const uint8_t* from, size_t n);       // as a PNG holds it: a zlib stream

}
}
