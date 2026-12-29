// A picture file of a mod that is larger than the loader packs it (port/pe/vicehook_photos: file_picture): it keeps its own size, so that a part of it, one letter of a sheet of letters,
// is found where the mod says it is; and what the loader packed whole stays as it is. No game, a made-up texture stands in for ours.
//   tests/run.sh sheet_test
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <map>
#include <string>
#include <vector>

#include "../port/pe/pictures.h"
#include "../port/pe/png_write.h"
#include "../port/pe/vicehook.h"
#include "../port/web/base.h"
#include "bc7.h"
#include "cells.h"
#include "drawn.h"
#include "gamefile.h"
#include "images.h"
#include "texobj.h"
#include "vfs.h"

namespace {
std::map<std::string, std::string> g_files;
int g_reads;
void (*g_work)();
struct Texture { uint8_t body[0x100]; std::vector<uint8_t> px; } g_tex[2];
}

namespace web { Host host; void logf(const char*, ...) {} }
namespace vp {
bool vfs_stat(const char* name, VfsStat* out) { const auto it = g_files.find(name); return it != g_files.end() && (*out = {static_cast<uint32_t>(it->second.size()), 0, -1}, true); }
char* vfs_load(const char* name, size_t* n) {
    const std::string& s = g_files.at(name);
    char* const p = static_cast<char*>(malloc(s.size() + 1));
    return g_reads++, *n = s.size(), memcpy(p, s.data(), s.size()), p;
}
bool gamefile_open(const char*, GameFile*) { return false; }
int64_t gamefile_read(const GameFile&, uint64_t, void*, uint32_t) { return -1; }
bool host_start_script(void (*main)(), bool) { return g_work = main, true; }
namespace ui {
bool image_size(int id, uint16_t* w, uint16_t* h) {  // as the loader packs them: 256 pixels at most
    if (id == 5) return *w = 189, *h = 256, true;
    return *w = 40, *h = 30, id == 6 || id == 7;
}
}
namespace pe {
void rest_now_and_then() {}
void logf(const char* f, ...) { va_list a; va_start(a, f), vprintf(f, a), va_end(a), puts(""); }
size_t text_size(const char* s, size_t most) { return s ? strnlen(s, most) : 0; }
int give_text(const char*, char*, int) { return 0; }
}
}

using namespace vp::ui;
namespace {

constexpr int kWide = 1024, kHigh = 1385, kBlockHigh = 277, kAcross = 24, kDown = 41;
constexpr uint32_t kColours[5] = {0xf9f9f9, 0x26103a, 0xe286d2, 0xc2aad6, 0xffcd3c};
bool in_letter(int x, int y) { return x % kAcross >= 3 && x % kAcross < 17 && y % kBlockHigh % kDown >= 6 && y % kBlockHigh % kDown < 34; }

std::string png(int w, int h, uint32_t (*at)(int, int)) {  // straight colours and opacity, 0xAARRGGBB
    std::string rows, out = "\x89PNG\r\n\x1a\n";
    for (int y = 0; y < h; y++) {
        rows += '\0';
        for (int x = 0; x < w; x++) { const uint32_t p = at(x, y); for (const int s : {16, 8, 0, 24}) rows += static_cast<char>(p >> s); }
    }
    const auto number = [](uint32_t v) { std::string s; for (const int k : {24, 16, 8, 0}) s += static_cast<char>(v >> k); return s; };
    const auto chunk = [&](const char* name, const std::string& body) { out += number(static_cast<uint32_t>(body.size())) + name + body + number(0); };  // nobody checks the sum
    const std::vector<uint8_t> packed = vp::pe::deflate(reinterpret_cast<const uint8_t*>(rows.data()), rows.size());
    chunk("IHDR", number(static_cast<uint32_t>(w)) + number(static_cast<uint32_t>(h)) + std::string("\x08\x06\0\0\0", 5));
    chunk("IDAT", std::string(packed.begin(), packed.end())), chunk("IEND", "");
    return out;
}
uint64_t lookup(uint64_t, uint32_t name) {
    Texture& t = g_tex[name - 1];
    if (t.px.empty()) {
        t.px.resize(size_t{kCellSide} * kCellSide);
        const uint16_t side = kCellSide;
        const uint8_t mips = 1, format = 98;
        const uint32_t bytes = uint32_t{kCellSide} * kCellSide;
        uint8_t* const at = t.px.data();
        memcpy(t.body + kTexWidth, &side, 2), memcpy(t.body + kTexHeight, &side, 2), memcpy(t.body + kTexMips, &mips, 1), memcpy(t.body + kTexFormat, &format, 1), memcpy(t.body + kTexBytes, &bytes, 4), memcpy(t.body + kTexPixels, &at, 8);
    }
    return reinterpret_cast<uint64_t>(t.body);
}
uint32_t pixel(const ImagePart& p, int x, int y) {
    const int left = static_cast<int>(p.uv.u0 * kCellSide) + x, top = static_cast<int>(p.uv.v0 * kCellSide) + y;
    uint32_t px[16];
    bc7_decode(g_tex[p.tex.tex - 1].px.data() + block16_offset(static_cast<uint32_t>(left / 4), static_cast<uint32_t>(top / 4), kCellSide), px);
    return px[top % 4 * 4 + left % 4];
}
bool near(uint32_t a, uint32_t b) {
    for (int s = 0; s < 32; s += 8)
        if (abs(static_cast<int>(a >> s & 255) - static_cast<int>(b >> s & 255)) > 6) return false;
    return true;
}
void work() { while (g_work) { void (*const now)() = g_work; g_work = nullptr, now(); } }

}

int main() {
    using vp::pe::file_picture;
    g_files["mods/a/letters.png"] = png(kWide, kHigh, [](int x, int y) { return in_letter(x, y) ? 0xff000000u | kColours[y / kBlockHigh] : 0u; });
    g_files["mods/a/icon.png"] = png(40, 30, [](int, int) { return 0xff112233u; });
    const SpriteTex tex[kCellSheets] = {{1, 1}, {1, 2}};
    cells_install(tex, &malloc), cells_frame(&lookup);

    const int sheet = file_picture("mods/a/letters.png", 5);
    uint16_t w, h;
    assert(sheet > 7 && drawn_size(sheet, &w, &h) && w == kWide && h == kHigh);
    const int reads = g_reads;
    for (int i = 0; i < 100; i++) assert(file_picture("mods/a/letters.png", 5) == sheet);
    assert(g_reads == reads);                                                                     // some mods open their pictures in every frame
    assert(file_picture("mods/a/letters.png", -1) == sheet);                                      // written anew: the same picture
    assert(file_picture("mods/a/icon.png", 6) == 6);                                              // the loader packed it whole
    assert(file_picture("mods/a/gone.png", 7) == 7 && file_picture("mods/a/gone.png", -1) == -1);

    ImagePart p;
    const float first[4] = {0, 0, 20, 41};
    assert(!drawn_take(sheet, first, 0.f, 12, 25, false, &p));  // not read yet
    work();
    for (int block = 0; block < 5; block++)
        for (const int column : {0, 17, 41}) {  // a letter of each colour, the last ones far outside of what was packed
            const float part[4] = {static_cast<float>(column * kAcross), static_cast<float>(block * kBlockHigh + 5 * kDown), 20, 41};
            assert(drawn_take(sheet, part, 0.f, 12, 25, false, &p));
            assert(near(pixel(p, 10, 20), 0xff000000u | kColours[block]) && pixel(p, 1, 20) >> 24 == 0 && pixel(p, 10, 2) >> 24 == 0 && pixel(p, 18, 38) >> 24 == 0);
            uint8_t solid[64 * 64];
            int cw, ch;
            uint32_t rgb;
            assert(cell_flat(p, solid, sizeof solid, &cw, &ch, &rgb) && cw == 20 && ch == 41 && near(rgb, kColours[block]) && solid[20 * 20 + 10] > 250 && solid[0] == 0);
        }
    const float field[4] = {41.f * kAcross, 4.f * kBlockHigh + 5 * kDown, 20, 41};  // the same letter taken as a distance field: white, and as large as it is shown
    assert(drawn_take(sheet, field, 4.f, 100, 205, false, &p) && near(pixel(p, 50, 100), 0xffffffffu) && pixel(p, 5, 100) >> 24 == 0);
    puts("sheet: ok");
}
