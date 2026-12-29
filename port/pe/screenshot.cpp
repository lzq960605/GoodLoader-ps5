#include "screenshot.h"

#include <math.h>
#include <smmintrin.h>
#include <stdlib.h>
#include <string.h>

namespace vp {
namespace pe {
namespace {

constexpr int kWide = 2 * kShotWide, kHigh = 2 * kShotHigh, kTile = 128, kAcross = kWide / kTile, kDown = (kHigh + kTile - 1) / kTile, kLine = 64;
constexpr size_t kTileBytes = 1 << 16;

constexpr uint32_t bit(uint32_t v, int from, int to) { return (v >> from & 1) << to; }
constexpr uint32_t along(uint32_t x) { return (x & 3) << 2 | bit(x, 2, 7) | bit(x, 3, 8) | bit(x, 4, 9) | bit(x, 6, 10) | bit(x, 5, 11) | bit(x, 4, 13) | bit(x, 6, 15); }
constexpr uint32_t down(uint32_t y) { return (y & 7) << 4 | bit(y, 3, 8) | bit(y, 4, 9) | bit(y, 5, 10) | bit(y, 6, 11) | bit(y, 3, 12) | bit(y, 6, 14); }

void fresh(const uint8_t* at, size_t n) {  // the graphics chip wrote it: what the processor remembers of it may be old
    for (size_t i = 0; i < n; i += kLine) _mm_clflush(at + i);
    _mm_mfence();
}

// Two rows of two pixels, each the mean of four, out of the 4 x 4 pixels that lie side by side
__m128i mean_of_8(const __m128i r[4]) {
    const __m128i a = _mm_avg_epu8(r[0], r[1]), b = _mm_avg_epu8(r[2], r[3]);
    const __m128 low = _mm_castsi128_ps(_mm_unpacklo_epi64(a, b)), high = _mm_castsi128_ps(_mm_unpackhi_epi64(a, b));
    return _mm_avg_epu8(_mm_castps_si128(_mm_shuffle_ps(low, high, 0x88)), _mm_castps_si128(_mm_shuffle_ps(low, high, 0xdd)));
}
__m128i mean_of_10(const __m128i r[4]) {
    const __m128i outer = _mm_set1_epi32(0x3ff003ff), middle = _mm_set1_epi32(0x3ff);
    const auto four = [&](__m128i p0, __m128i p1, __m128i p2, __m128i p3, __m128i half) {
        const __m128i a = _mm_add_epi32(p0, p1), b = _mm_add_epi32(p2, p3);
        const __m128 low = _mm_castsi128_ps(_mm_unpacklo_epi64(a, b)), high = _mm_castsi128_ps(_mm_unpackhi_epi64(a, b));
        return _mm_srli_epi32(_mm_add_epi32(_mm_add_epi32(_mm_castps_si128(_mm_shuffle_ps(low, high, 0x88)), _mm_castps_si128(_mm_shuffle_ps(low, high, 0xdd))), half), 2);
    };
    const auto green = [&](__m128i p) { return _mm_and_si128(_mm_srli_epi32(p, 10), middle); };
    const __m128i rb = four(_mm_and_si128(r[0], outer), _mm_and_si128(r[1], outer), _mm_and_si128(r[2], outer), _mm_and_si128(r[3], outer), _mm_set1_epi32(0x00200002));
    const __m128i g = four(green(r[0]), green(r[1]), green(r[2]), green(r[3]), _mm_set1_epi32(2));
    return _mm_or_si128(_mm_and_si128(rb, outer), _mm_slli_epi32(g, 10));
}

// HDR10 to an ordinary picture: its light (203 nits = 1), the colours of BT.709, a soft shoulder, sRGB
constexpr float kMostLight = 64.f, kSteps = 512.f;
struct Light {
    float of[3][1024][3];  // what one code of red, green and blue adds to red, green and blue
    uint8_t curve[4097];
};
void make(Light* light) {
    constexpr float kTo709[3][3] = {{1.6605f, -0.1246f, -0.0182f}, {-0.5876f, 1.1329f, -0.1006f}, {-0.0728f, -0.0083f, 1.1187f}};
    for (int v = 0; v < 1024; v++) {
        const double n = pow(v / 1023., 1 / 78.84375), above = n > 0.8359375 ? n - 0.8359375 : 0.;
        const float l = static_cast<float>(pow(above / (18.8515625 - 18.6875 * n), 1 / 0.1593017578125) * 10000 / 203);
        for (int from = 0; from < 3; from++)
            for (int to = 0; to < 3; to++) light->of[from][v][to] = l * kTo709[from][to];
    }
    for (int i = 0; i <= 4096; i++) {
        double x = i / static_cast<double>(kSteps) * (i / static_cast<double>(kSteps));
        x = x * (1 + x / 16) / (1 + x);
        x = 255 * (x <= 0.0031308 ? 12.92 * x : 1.055 * pow(x, 1 / 2.4) - 0.055);
        light->curve[i] = static_cast<uint8_t>(x > 255 ? 255 : x + 0.5);
    }
}

}

bool screen_look(const uint8_t* screen, ScreenEyes* eyes) {
    constexpr int kEyes = sizeof eyes->was / sizeof *eyes->was;
    bool changed = false;
    for (int i = 0; i < kEyes; i++) {
        const size_t tile = static_cast<size_t>(kDown * i / kEyes * kAcross + i * 5 % kAcross);
        const uint8_t* const at = screen + tile * kTileBytes + static_cast<size_t>(i * 7 % 16) * 0x1000 + 0x7c0;
        fresh(at, kLine);
        if (memcmp(at, eyes->was[i], kLine)) memcpy(eyes->was[i], at, kLine), changed = true;
    }
    return changed;
}

bool screen_is_hdr(const uint8_t* screen) {  // the game's last pass leaves 00, 55, aa or ff in the fourth byte of an 8:8:8:8 pixel; of 10:10:10:2 that byte is mostly blue
    int plain = 0, n = 0;
    for (uint32_t y = 45; y < kHigh; y += 90)
        for (uint32_t x = 60; x < kWide; x += 120, n++) {
            const uint8_t* const at = screen + (y / kTile * kAcross + x / kTile) * kTileBytes + (along(x % kTile) ^ down(y % kTile));
            fresh(at, 1);
            plain += at[3] % 0x55 == 0;
        }
    return plain * 2 <= n;
}

void screen_halve(const uint8_t* screen, bool hdr, uint32_t* out) {
    for (int ty = 0; ty < kDown; ty++)
        for (int tx = 0; tx < kAcross; tx++) {
            const uint8_t* const tile = screen + static_cast<size_t>(ty * kAcross + tx) * kTileBytes;
            const int rows = kHigh - ty * kTile < kTile ? kHigh - ty * kTile : kTile;
            fresh(tile, kTileBytes);
            for (int y = 0; y < rows; y += 4)
                for (int x = 0; x < kTile; x += 4) {
                    const auto* const at = reinterpret_cast<const __m128i*>(tile + (along(static_cast<uint32_t>(x)) ^ down(static_cast<uint32_t>(y))));
                    __m128i r[4];
                    for (int i = 0; i < 4; i++) r[i] = _mm_stream_load_si128(const_cast<__m128i*>(at + i));
                    const __m128i four = hdr ? mean_of_10(r) : mean_of_8(r);  // left of the first row, left of the second, right of the first, right of the second
                    uint32_t* const to = out + static_cast<size_t>((ty * kTile + y) / 2) * kShotWide + (tx * kTile + x) / 2;
                    const __m128i in_rows = _mm_shuffle_epi32(four, 0xd8);
                    _mm_storel_epi64(reinterpret_cast<__m128i*>(to), in_rows);
                    _mm_storel_epi64(reinterpret_cast<__m128i*>(to + kShotWide), _mm_unpackhi_epi64(in_rows, in_rows));
                }
        }
}

void screen_colours(uint32_t* px, bool hdr) {
    uint8_t* out = reinterpret_cast<uint8_t*>(px);
    Light* const light = hdr ? static_cast<Light*>(malloc(sizeof(Light))) : nullptr;
    if (light) make(light);
    for (size_t i = 0; i < static_cast<size_t>(kShotWide) * kShotHigh; i++, out += 3) {
        const uint32_t p = px[i];
        if (light) {
            const float *const r = light->of[0][p & 1023], *const g = light->of[1][p >> 10 & 1023], *const b = light->of[2][p >> 20 & 1023];
            for (int c = 0; c < 3; c++) {
                const float l = r[c] + g[c] + b[c];
                out[c] = light->curve[static_cast<int>(sqrtf(l < 0 ? 0 : l > kMostLight ? kMostLight : l) * kSteps + 0.5f)];
            }
        } else if (hdr) {
            out[0] = static_cast<uint8_t>(p >> 2), out[1] = static_cast<uint8_t>(p >> 12), out[2] = static_cast<uint8_t>(p >> 22);
        } else {
            memcpy(out, &p, 3);
        }
    }
    free(light);
}

}
}
