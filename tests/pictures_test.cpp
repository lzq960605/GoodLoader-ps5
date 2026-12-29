// The pictures painted at the size they are shown (host/ui/cells, drawn, faces, pixels), without a game: a made-up texture stands in for ours.
//   tests/run.sh pictures
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vector>

#include "bc7.h"
#include "cells.h"
#include "drawn.h"
#include "faces.h"
#include "made_images.h"
#include "pixels.h"
#include "texobj.h"

using namespace vp::ui;

namespace {

struct Texture { uint8_t body[0x100]; std::vector<uint8_t> px; } g_tex[kCellSheets];
uint64_t lookup(uint64_t, uint32_t name) {
    Texture& t = g_tex[name - 1];
    if (t.px.empty()) {
        t.px.resize(size_t{kCellSide} * kCellSide);
        const uint16_t side = kCellSide;
        const uint8_t mips = 1, format = 98;
        const uint32_t bytes = uint32_t{kCellSide} * kCellSide;
        uint8_t* const at = t.px.data();
        memcpy(t.body + kTexWidth, &side, 2), memcpy(t.body + kTexHeight, &side, 2), memcpy(t.body + kTexMips, &mips, 1), memcpy(t.body + kTexFormat, &format, 1);
        memcpy(t.body + kTexBytes, &bytes, 4), memcpy(t.body + kTexPixels, &at, 8);
    }
    return reinterpret_cast<uint64_t>(t.body);
}
void* take(size_t n) { return malloc(n); }
void give(void* p) { free(p); }

uint32_t pixel(const ImagePart& p, int x, int y, bool inset) {  // a pixel of what was painted, counted from its place on the sheet
    const float side = kCellSide, in = inset ? 0.5f : 0.f;
    const int left = static_cast<int>(p.uv.u0 * side - in + 0.5f) + x, top = static_cast<int>(p.uv.v0 * side - in + 0.5f) + y;
    uint32_t px[16];
    bc7_decode(g_tex[p.tex.tex - 1].px.data() + block16_offset(static_cast<uint32_t>(left / 4), static_cast<uint32_t>(top / 4), kCellSide), px);
    return px[top % 4 * 4 + left % 4];
}
bool near(uint32_t a, uint32_t b, int most = 6) {
    for (int s = 0; s < 32; s += 8)
        if (abs(static_cast<int>(a >> s & 255) - static_cast<int>(b >> s & 255)) > most) return false;
    return true;
}

uint32_t colour_of(int source) { return 0xff000000u | static_cast<uint32_t>(source * 2654435761u >> 8); }
bool paint_flat(int user, const CellKey& key, uint8_t* blocks) {
    return !blocks || (blocks_by(key, blocks, [&](int, int) { return colour_of(user * 7919 + key.w); }), true);
}

void sheets_turn() {
    const SpriteTex tex[kCellSheets] = {{1, 1}, {1, 2}};
    cells_install(tex, &take);
    // each frame shows the last 60 of an endless row of sizes: the sheets must turn, and nothing shown may ever be written over
    for (int frame = 0; frame < 3000; frame++) {
        cells_frame(&lookup);
        for (int k = 0; k < 60; k++) {
            const int n = frame + k;
            const CellKey key = {n, 0, {0, 0, 1, 1}, 0.f, static_cast<uint16_t>(8 + n * 37 % 180), static_cast<uint16_t>(8 + n * 53 % 160), 0, 0};
            ImagePart p;
            assert(cell_take(key, &paint_flat, n, &p));
            const uint32_t want = colour_of(n * 7919 + key.w);
            assert(near(pixel(p, 0, 0, true), want) && near(pixel(p, key.w - 1, key.h - 1, true), want) && near(pixel(p, key.w - 1, 0, true), want) && near(pixel(p, 0, key.h - 1, true), want));
        }
    }
    const CellStats s = cell_stats();
    printf("cells: %llu made, %llu brought over, %llu turns, %llu times full, %d kept\n", (unsigned long long)s.made, (unsigned long long)s.moved, (unsigned long long)s.turns, (unsigned long long)s.full, s.kept);
    assert(s.turns > 5 && s.full == 0);
    // too much at once: some are not shown, none wrong
    cells_frame(&lookup);
    int shown = 0;
    for (int n = 0; n < 60; n++) {
        const CellKey key = {100000 + n, 0, {0, 0, 1, 1}, 0.f, 1000, 500, 0, 0};
        ImagePart p;
        if (cell_take(key, &paint_flat, n, &p)) shown++, assert(near(pixel(p, 500, 250, true), colour_of(n * 7919 + 1000)));
    }
    printf("cells: %d of 60 large ones at once\n", shown);
    assert(shown >= 8 && shown < 60 && cell_stats().full > 0);
}

void large_pictures() {
    const int w = 1024, h = 768;
    std::vector<uint32_t> px(static_cast<size_t>(w) * h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) px[static_cast<size_t>(y) * w + x] = 0xff000000u | static_cast<uint32_t>(x / 64 * 16) << 16 | static_cast<uint32_t>(y / 64 * 20) << 8 | 40;
    const int id = pixels_put(-1, px.data(), w, h, &take, &give);
    uint16_t iw, ih;
    assert(id >= 0 && drawn_size(id, &iw, &ih) && iw == w && ih == h);
    ImagePart p;
    for (int i = 0; i < 8; i++) cells_frame(&lookup);
    const float part[4] = {256, 128, 64, 64};
    assert(drawn_take(id, part, 0.f, 200.f, 200.f, false, &p));  // shown larger than it is: kept at its own size
    assert(p.uv.u1 - p.uv.u0 < 64.f / kCellSide && near(pixel(p, 10, 10, true), px[128 * w + 256]) && near(pixel(p, 60, 60, true), px[128 * w + 256]));
    const float whole[4] = {};
    assert(drawn_take(id, whole, 0.f, 256.f, 192.f, false, &p) && near(pixel(p, 8, 8, true), px[0]) && near(pixel(p, 250, 190, true), px[760 * w + 1000]));
    for (uint32_t& v : px) v = 0xff102030u;
    assert(pixels_put(id, px.data(), w, h, &take, &give) == id && drawn_take(id, part, 0.f, 200.f, 200.f, false, &p) && near(pixel(p, 10, 10, true), 0xff102030u));
    assert(pixels_put(12345, px.data(), w, h, &take, &give) == -1 && pixels_put(-1, px.data(), 0, h, &take, &give) == -1);
    std::vector<uint32_t> huge(size_t{4096} * 2048, 0xff406080u);
    const int big = pixels_put(-1, huge.data(), 4096, 2048, &take, &give);
    const float far_part[4] = {4000, 2000, 90, 40};
    assert(big > id && drawn_take(big, far_part, 0.f, 90.f, 40.f, false, &p) && near(pixel(p, 3, 3, true), 0xff406080u));
}

void fields() {  // a round spot as a distance field, made sharp four times larger than it is
    const int side = 64, spread = 8;
    std::vector<uint32_t> px(side * side);
    for (int y = 0; y < side; y++)
        for (int x = 0; x < side; x++) {
            const float dx = x + 0.5f - 32, dy = y + 0.5f - 32, d = 20.f - sqrtf(dx * dx + dy * dy), v = 0.5f + d / (2 * spread);
            const uint32_t a = static_cast<uint32_t>((v < 0 ? 0 : v > 1 ? 1 : v) * 255);
            px[y * side + x] = a * 0x01010101u;
        }
    made_memory(&take);
    const int made = made_put(-1, px.data(), side, side), id = pixels_field(made);
    assert(made >= 0 && id >= 0 && pixels_field(made) == id && pixels_field(12) == -1);
    const float part[4] = {0, 0, 64, 64};
    ImagePart p;
    assert(drawn_take(id, part, spread, 256.f, 256.f, false, &p));
    const auto alpha = [&](int x, int y) { return static_cast<int>(pixel(p, x, y, false) >> 24); };
    assert(alpha(128, 128) > 250 && alpha(128 + 74, 128) > 250 && alpha(128 + 87, 128) < 5 && alpha(2, 2) < 5);  // the edge at 80, a pixel or so wide
    int soft = 0;
    for (int x = 128; x < 256; x++) soft += alpha(x, 128) > 10 && alpha(x, 128) < 245;
    assert(soft <= 3);
}

bool letter(int, uint32_t code, float px, FaceLetter* out) {
    if (code == 'x') return false;
    return *out = {px / 2, 1, -static_cast<int>(px), static_cast<int>(px / 2), static_cast<int>(px)}, true;
}
const FaceKind kFace = {&letter, &paint_flat};
void faces() {
    const int face = face_add(&kFace, 5, 0.8f, 0.2f);
    assert(face == 1 && face_of_font(64) == 1 && face_of_font(65) == 0 && face_of_font(3) == 0 && font_of_face(face) == 64);
    assert(face_width(face, "ab", 40.f) == 40.f);
    const GlyphCell usual = font_cell(font_glyph('x'));  // this font has no x: the usual one's stands in for it
    assert(fabsf(face_width(face, "x\xc3\xb3", 40.f) - usual.advance * 40 / static_cast<float>(usual.em) - 20.f) < 0.01f);
    const char* s = "\xe2\x82\xac" "z";
    assert(text_code(&s) == 0x20ac && text_code(&s) == 'z' && text_code(&s) == 0);
    FaceLetter l;
    ImagePart p;
    assert(face_letter(face, 'a', 40.f, &l) && face_cell(face, 'a', 40.f, l, &p) && near(pixel(p, 0, 0, false), colour_of(5 * 7919 + 20)));
    assert(face_letter(face, 'x', 40.f, &l) && l.spare == font_glyph('x') + 1 && face_cell(face, 'x', 40.f, l, &p));
}

void signs() {
    const char* s = "\xe2\x80\x8d" "a\xef\xb8\x8f\xcc\x81";  // a joiner, a letter, two marks nobody sees alone
    assert(text_code(&s) == 'a' && text_code(&s) == 0 && *s == 0);
    const int nowhere = font_glyph(0x4e16), space = font_glyph(0xa0);
    assert(space == font_glyph(' ') && nowhere == font_glyph(0x1f600) && nowhere != font_glyph('?') && !font_on_sheet(nowhere) && font_on_sheet(font_glyph(0x2190)));
    const auto ink = [](int glyph) {
        float all = 0;
        const GlyphCell c = font_cell(glyph);
        for (int y = 0; y < c.h; y++)
            for (int x = 0; x < c.w; x++) {
                all += font_alpha(glyph, x, y) / 255.f;
                assert(font_alpha(glyph, x, y) == 0 || (x > 0 && y > 0 && x < c.w - 1 && y < c.h - 1));  // nothing is cut off
            }
        return all;
    };
    for (const uint32_t code : {0x2715u, 0x25cbu, 0x25a1u, 0x25b3u, 0x25b2u, 0x25bcu, 0x25c0u, 0x25b6u, 0x25cfu, 0x25a0u, 0x2713u}) {
        const int g = font_glyph(code);
        ImagePart p;
        assert(g != nowhere && !font_on_sheet(g) && ink(g) > 30 && glyph_cell(g, 20, 28, &p));
    }
    const auto at = [](uint32_t code, int x, int y) { return font_alpha(font_glyph(code), x, y); };
    assert(at(0x25cb, 14, 18) == 0 && at(0x25cf, 14, 18) == 255 && at(0x2715, 14, 18) > 200 && at(0x2715, 14, 11) == 0);  // round and empty, round and full, a cross
    assert(at(0x25b2, 14, 11) > at(0x25b2, 6, 11) && at(0x25bc, 14, 25) > at(0x25bc, 6, 25) && at(0x25c0, 7, 18) > at(0x25c0, 7, 10) && at(0x25b6, 22, 18) > at(0x25b6, 22, 10));  // each points its way
    assert(ink(nowhere) > 20 && at(0x4e16, 9, 19) == 0);  // a frame with nothing in it
    assert(ink(font_glyph(0x25b3)) < ink(font_glyph(0x25b2)));
}

}

int main() {
    sheets_turn();
    large_pictures();
    fields();
    faces();
    signs();
    puts("pictures: ok");
}
