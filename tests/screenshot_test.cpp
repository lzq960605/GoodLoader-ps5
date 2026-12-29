// Check that both tiled screen formats decode at half resolution.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include <vector>

#include "../port/pe/screenshot.h"

using namespace vp::pe;

static size_t tiled(uint32_t x, uint32_t y) {
    const uint32_t o = ((x & 3) << 2) | ((y & 7) << 4) | (((x >> 2) & 1) << 7) | ((((x >> 3) ^ (y >> 3)) & 1) << 8) | ((((x >> 4) ^ (y >> 4)) & 1) << 9) |
                       ((((x >> 6) ^ (y >> 5)) & 1) << 10) | ((((x >> 5) ^ (y >> 6)) & 1) << 11) | (((y >> 3) & 1) << 12) | (((x >> 4) & 1) << 13) | (((y >> 6) & 1) << 14) |
                       (((x >> 6) & 1) << 15);
    return size_t((y >> 7) * 30 + (x >> 7)) * 0x10000 + o;
}
static uint32_t field(uint32_t x, uint32_t y, int c, uint32_t most) { return (x * (3 + c) + y * (7 - 2 * c) + ((x / 4 * 131 + y / 4 * 577) & 63)) % (most + 1); }

int main() {
    uint8_t* const screen = static_cast<uint8_t*>(aligned_alloc(0x10000, kScreenBytes));
    std::vector<uint32_t> small(size_t(kShotWide) * kShotHigh);
    for (const bool hdr : {false, true}) {
        const uint32_t most = hdr ? 1023 : 255;
        const int bits = hdr ? 10 : 8;
        for (uint32_t y = 0; y < 2160; y++)
            for (uint32_t x = 0; x < 3840; x++) {
                const uint32_t p = field(x, y, 0, most) | field(x, y, 1, most) << bits | field(x, y, 2, most) << 2 * bits | (hdr ? 0 : 0xaa000000u);
                *reinterpret_cast<uint32_t*>(screen + tiled(x, y)) = p;
            }
        assert(screen_is_hdr(screen) == hdr);
        ScreenEyes eyes = {};
        assert(screen_look(screen, &eyes) && !screen_look(screen, &eyes));
        screen_halve(screen, hdr, small.data());
        int worst = 0;
        for (uint32_t y = 0; y < 1080; y++)
            for (uint32_t x = 0; x < 1920; x++)
                for (int c = 0; c < 3; c++) {
                    const uint32_t sum = field(2 * x, 2 * y, c, most) + field(2 * x + 1, 2 * y, c, most) + field(2 * x, 2 * y + 1, c, most) + field(2 * x + 1, 2 * y + 1, c, most);
                    worst = std::max(worst, abs(static_cast<int>(small[y * 1920 + x] >> c * bits & most) - static_cast<int>((sum + 2) / 4)));
                }
        assert(worst <= 1);
        printf("%s: halved, off by %d at most\n", hdr ? "10:10:10:2" : "8:8:8:8", worst);
        memset(screen + 15 * 30 * 0x10000, 1, 30 * 0x10000);
        assert(screen_look(screen, &eyes));
    }
    // white of an ordinary picture in HDR (203 nits: code 594) is a light grey after the shoulder, black is black, a red stays red
    const uint32_t some[4] = {594u | 594u << 10 | 594u << 20, 0, 500u, 1023u | 1023u << 10 | 1023u << 20};
    for (size_t i = 0; i < small.size(); i++) small[i] = some[i % 4];
    screen_colours(small.data(), true);
    const uint8_t* const rgb = reinterpret_cast<const uint8_t*>(small.data());
    printf("hdr: 203 nits %d %d %d, black %d, red %d %d %d, 10000 nits %d\n", rgb[0], rgb[1], rgb[2], rgb[3], rgb[6], rgb[7], rgb[8], rgb[9]);
    assert(abs(rgb[0] - rgb[1]) < 3 && abs(rgb[1] - rgb[2]) < 3 && rgb[0] > 170 && rgb[0] < 200 && !rgb[3] && rgb[6] > 90 && !rgb[7] && !rgb[8] && rgb[9] == 255);
    for (size_t i = 0; i < small.size(); i++) small[i] = 0xaa000000u | static_cast<uint32_t>(i % 0xffffff);
    screen_colours(small.data(), false);
    for (size_t i = 0; i < small.size(); i += 777) assert((rgb[3 * i] | rgb[3 * i + 1] << 8 | rgb[3 * i + 2] << 16) == static_cast<int>(i % 0xffffff));
    puts("screenshot: ok");
}
