// The picture on the television as the console keeps it (3840 x 2160, tiles of 128 x 128 in 64 KB, 8:8:8:8 or HDR10's 10:10:10:2), read into one of 1920 x 1080.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace vp {
namespace pe {

constexpr int kShotWide = 1920, kShotHigh = 1080;
constexpr size_t kScreenBytes = 0x1fe0000;

struct ScreenEyes { uint8_t was[12][64]; };
bool screen_look(const uint8_t* screen, ScreenEyes* eyes);          // whether something changed since the last look at a few places of it
bool screen_is_hdr(const uint8_t* screen);
void screen_halve(const uint8_t* screen, bool hdr, uint32_t* out);  // each pixel the mean of four; screen: of 64 KB pages
void screen_colours(uint32_t* px, bool hdr);                        // those as three bytes a pixel, red first, in the same place

}
}
