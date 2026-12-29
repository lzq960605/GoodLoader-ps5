// Whole frames of menus as mods draw them, from overlay_text() to the game's 2D list, which is made up here: 400 places, and others in it already. The items that come out
// are also painted, from the very textures, beside the same frame drawn letter by letter: it must look the same.
//   tests/run.sh runs_test        with AIRBOAT_LOOK=<folder> it leaves the pictures there
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include <vector>

#include "../host/ui/ui.cpp"
#include "assets.h"
#include "bc7.h"
#include "gamepics.h"
#include "native_bridge.h"
#include "native_call.h"
#include "phone.h"
#include "spawn.h"
#include "texobj.h"
#include "watch.h"

using namespace vp::ui;

namespace {
uint64_t g_frame = 1;
int g_slot;
}

namespace vp {  // what the drawing asks the rest of the in-game part
int asset_find(const char*) { return -1; }
const AssetEntry* asset_at(int) { return nullptr; }
int fetch_begin(int, void*) { return -1; }
FetchState fetch_take(int) { return kFetchFailed; }
bool phone_open() { return false; }
bool queue_push(WorkFn, void*) { return true; }
bool tile_known(uint64_t) { return false; }
uint32_t tile_hold(uint64_t) { return 0; }
void tile_let_go(uint32_t) {}
uint64_t* tile_slot(uint64_t) { return nullptr; }
const GamePics& gamepics() { static GamePics none; return none; }
uint64_t thread_base() { return 1; }
int script_slot() { return g_slot; }
bool script_in_host(int) { return false; }
bool tick_after_stall() { return false; }
bool in_call() { return false; }
bool in_tick() { return true; }
uint32_t tick_ms() { return static_cast<uint32_t>(g_frame * 33); }
uint64_t frame() { return g_frame; }
BridgeStats bridge_stats() { return {}; }
LockOf bridge_lock_of() { return nullptr; }
void bridge_set_resolver(Resolver) {}
bool bridge_resolve_default(uint64_t, NativeTarget*) { return false; }
WatchState watch_function(uint64_t, uint64_t) { return kWatchFailed; }  // so there is only the game's own list
uint64_t watch_original(uint64_t) { return 0; }
}
extern "C" {
void vp_impl_nativeInit(uint64_t) {}
void vp_impl_nativePush64(uint64_t) {}
uint64_t* vp_impl_nativeCall() { return nullptr; }
}

namespace {

constexpr int kFontSide = 512;
constexpr uint32_t kWhiteTex = 9, kFontTex = 8;
struct Texture { uint8_t body[0x100]; std::vector<uint8_t> px; } g_tex[10];
uint64_t lookup(uint64_t, uint32_t name) {
    if (name != 1 && name != 2 && name != kFontTex) return 0;
    Texture& t = g_tex[name];
    if (t.px.empty()) {
        const uint16_t side = name == kFontTex ? kFontSide : kCellSide;
        t.px.resize(size_t{side} * side + 64);
        const uint8_t mips = 1, format = name == kFontTex ? 77 : 98;
        const uint32_t bytes = uint32_t{side} * side;
        uint8_t* const at = t.px.data() + (64 - reinterpret_cast<uint64_t>(t.px.data()) % 64) % 64;
        memcpy(t.body + kTexWidth, &side, 2), memcpy(t.body + kTexHeight, &side, 2), memcpy(t.body + kTexMips, &mips, 1), memcpy(t.body + kTexFormat, &format, 1);
        memcpy(t.body + kTexBytes, &bytes, 4), memcpy(t.body + kTexPixels, &at, 8);
    }
    return reinterpret_cast<uint64_t>(t.body);
}
const uint8_t* pixels(uint32_t name) { return reinterpret_cast<const uint8_t*>(tex_field<uint64_t>(lookup(1, name), kTexPixels)); }

// The game's list
struct Block { uint8_t item[400][0x50]; uint32_t count; uint32_t more; } g_block[2];
uint32_t g_active;
struct Drawn { uint32_t tex; float x, y, w, h; int r, g, b, a; UvRect uv; };
std::vector<Drawn> g_list;
bool g_reference;
int g_lost;

// Our own sheets, line by line of memory: nothing is written that was shown lately, and what is shown has been complete for two frames
constexpr int kLines = kCellSide * kCellSide / 64;
uint64_t g_written[3][kLines], g_shown[3][kLines];
void on_line(const void* at) {
    for (const uint32_t t : {1u, 2u}) {
        const int64_t line = (static_cast<const uint8_t*>(at) - pixels(t)) / 64;
        if (g_tex[t].px.empty() || static_cast<const uint8_t*>(at) < pixels(t) || line >= kLines) continue;
        assert(!g_shown[t][line] || g_shown[t][line] + 4 <= g_frame);
        g_written[t][line] = g_frame;
    }
}
void show(const Drawn& d) {
    if (d.tex != 1 && d.tex != 2) return;
    const float left = d.uv.u0 * kCellSide;
    const bool picture = left - floorf(left) < 0.25f;  // a mod's picture has an edge of its own, and is shown at once: there is nothing to show instead
    for (int by = static_cast<int>(d.uv.v0 * kCellSide) / 4; by <= static_cast<int>(d.uv.v1 * kCellSide - 0.01f) / 4; by++)
        for (int bx = static_cast<int>(d.uv.u0 * kCellSide) / 4; bx <= static_cast<int>(d.uv.u1 * kCellSide - 0.01f) / 4; bx++) {
            const uint32_t line = block16_offset(static_cast<uint32_t>(bx), static_cast<uint32_t>(by), kCellSide) / 64;
            assert(picture || g_written[d.tex][line] + 2 <= g_frame);
            g_shown[d.tex][line] = g_frame;
        }
}

bool resolve(const char*, uint64_t* id, void*) { return *id = 1, true; }
bool call(uint64_t, const uint64_t* a, size_t argc, uint64_t* ret, void*) {
    if (ret) memset(ret, 0, kRetCells * 8);
    if (argc != kSpriteArgc) return true;
    const auto f = [&](int i) { return cell_to_f(a[i]); };
    const Drawn d = {static_cast<uint32_t>(a[1]), f(2) - f(4) * 0.5f, f(3) - f(5) * 0.5f, f(4), f(5), static_cast<int>(a[7]), static_cast<int>(a[8]), static_cast<int>(a[9]), static_cast<int>(a[10]), {f(11), f(12), f(13), f(14)}};
    if (g_reference) return g_list.push_back(d), true;
    Block& b = g_block[g_active];
    if (b.count == 400) return g_lost++, true;
    b.count++, g_list.push_back(d), show(d);
    return true;
}

void list(const Elem* const* e, size_t n, ScreenSize size, void* user) {
    if (!g_reference) return native_list(e, n, size, user);
    g_sprites_left = 1 << 20;
    for (size_t i = 0; i < n; i++) draw_elem(*e[i], size, false);
}

// ---- the picture the items make
struct Picture { int k, w, h; std::vector<float> px; };
constexpr int kLookW = 700, kLookH = 960;
void texel(uint32_t tex, int side, int x, int y, float out[4]) {
    const uint8_t* const b = pixels(tex) + block16_offset(static_cast<uint32_t>(x / 4), static_cast<uint32_t>(y / 4), static_cast<uint32_t>(side));
    const int i = y % 4 * 4 + x % 4;
    if (tex != kFontTex) {
        uint32_t px[16];
        bc7_decode(b, px);
        for (int c = 0; c < 4; c++) out[c] = static_cast<float>(px[i] >> (c == 3 ? 24 : 16 - 8 * c) & 255) / 255.f;
        return;
    }
    uint64_t bits = 0;
    memcpy(&bits, b + 2, 6);
    const int n = static_cast<int>(bits >> (3 * i) & 7), a0 = b[0], a1 = b[1];
    out[0] = out[1] = out[2] = 1.f, out[3] = static_cast<float>(n == 0 ? a0 : n == 1 ? a1 : ((8 - n) * a0 + (n - 1) * a1) / 7) / 255.f;
}
Picture painted(const std::vector<Drawn>& items, int k) {
    Picture p = {k, kLookW * k, kLookH * k, std::vector<float>(static_cast<size_t>(kLookW * k * kLookH * k * 3), 0.35f)};
    std::vector<float> part;
    for (const Drawn& d : items) {
        const float X = d.x * 1920.f * static_cast<float>(k), Y = d.y * 1080.f * static_cast<float>(k), W = d.w * 1920.f * static_cast<float>(k), H = d.h * 1080.f * static_cast<float>(k);
        const int x0 = std::max(0, static_cast<int>(ceilf(X - 0.5f))), x1 = std::min(p.w, static_cast<int>(ceilf(X + W - 0.5f))), y0 = std::max(0, static_cast<int>(ceilf(Y - 0.5f))), y1 = std::min(p.h, static_cast<int>(ceilf(Y + H - 0.5f)));
        const int side = d.tex == kWhiteTex ? 1 : d.tex == kFontTex ? kFontSide : kCellSide;
        const float s = static_cast<float>(side);
        const int u0 = std::max(0, static_cast<int>(d.uv.u0 * s) - 1), u1 = std::min(side - 1, static_cast<int>(d.uv.u1 * s) + 1), v0 = std::max(0, static_cast<int>(d.uv.v0 * s) - 1), v1 = std::min(side - 1, static_cast<int>(d.uv.v1 * s) + 1), pw = u1 - u0 + 1;
        if (side > 1) {
            part.resize(static_cast<size_t>(pw * (v1 - v0 + 1) * 4));
            for (int v = v0; v <= v1; v++)
                for (int u = u0; u <= u1; u++) texel(d.tex, side, u, v, &part[static_cast<size_t>(((v - v0) * pw + u - u0) * 4)]);
        }
        for (int y = y0; y < y1; y++)
            for (int x = x0; x < x1; x++) {
                float c[4] = {1.f, 1.f, 1.f, 1.f};
                if (side > 1) {
                    const float tu = std::min(std::max((d.uv.u0 + (static_cast<float>(x) + 0.5f - X) / W * (d.uv.u1 - d.uv.u0)) * s - 0.5f, static_cast<float>(u0)), static_cast<float>(u1));
                    const float tv = std::min(std::max((d.uv.v0 + (static_cast<float>(y) + 0.5f - Y) / H * (d.uv.v1 - d.uv.v0)) * s - 0.5f, static_cast<float>(v0)), static_cast<float>(v1));
                    const int iu = std::min(static_cast<int>(tu), u1 - 1), iv = std::min(static_cast<int>(tv), v1 - 1);
                    const float fu = tu - static_cast<float>(iu), fv = tv - static_cast<float>(iv);
                    const float* const q = &part[static_cast<size_t>(((iv - v0) * pw + iu - u0) * 4)];
                    for (int i = 0; i < 4; i++) c[i] = (q[i] * (1 - fu) + q[i + 4] * fu) * (1 - fv) + (q[pw * 4 + i] * (1 - fu) + q[pw * 4 + i + 4] * fu) * fv;
                }
                const float a = c[3] * static_cast<float>(d.a) / 255.f;
                float* const to = &p.px[static_cast<size_t>((y * p.w + x) * 3)];
                to[0] += (c[0] * static_cast<float>(d.r) / 255.f - to[0]) * a, to[1] += (c[1] * static_cast<float>(d.g) / 255.f - to[1]) * a, to[2] += (c[2] * static_cast<float>(d.b) / 255.f - to[2]) * a;
            }
    }
    return p;
}
void keep(const Picture& p, const char* name) {
    const char* const folder = getenv("AIRBOAT_LOOK");
    if (!folder) return;
    char path[512];
    snprintf(path, sizeof path, "%s/%s.ppm", folder, name);
    FILE* const f = fopen(path, "wb");
    fprintf(f, "P6 %d %d 255\n", p.w, p.h);
    for (const float v : p.px) fputc(static_cast<int>(v * 255.f + 0.5f), f);
    fclose(f);
}
struct Difference { float mean, far; };  // of 255; far: how many of a thousand pixels are more than a fifth off
Difference difference(const Picture& a, const Picture& b) {
    double sum = 0;
    size_t far = 0;
    for (size_t i = 0; i < a.px.size(); i++) {
        const float d = fabsf(a.px[i] - b.px[i]);
        sum += d, far += d > 0.2f;
    }
    return {static_cast<float>(sum / static_cast<double>(a.px.size()) * 255), static_cast<float>(far) * 1000.f / static_cast<float>(a.px.size())};
}

// ---- what the mods draw
float X(float px) { return px / 1920.f; }
float Y(float px) { return px / 1080.f; }
void box(float x, float y, float w, float h, uint32_t rgba) { overlay_rect(X(x), Y(y), X(w), Y(h), rgba); }
void words(const char* s, float x, float y, float px, uint32_t rgba, int align = 0) { overlay_text(s, X(x), Y(y), Y(px), rgba, align); }
bool paint_letters(int, const CellKey& key, uint8_t* blocks) {  // a white letter with a soft edge, another one for each part of the picture
    return !blocks || (blocks_by(key, blocks, [&](int x, int y) {
        const float u = (static_cast<float>(x) + 0.5f) / key.w, v = (static_cast<float>(y) + 0.5f) / key.h, bar = 0.18f + key.part[0] / 4000.f;
        const float in = std::min(std::min(std::min(u, 1 - u) - 0.1f, std::min(v, 1 - v) - 0.1f), std::max(fabsf(u - 0.5f) - bar, 0.25f - fabsf(v - 0.4f)));
        const uint32_t a = static_cast<uint32_t>(std::min(1.f, std::max(0.f, in * key.w * 0.7f + 0.5f)) * 255.f);
        return a << 24 | a << 16 | a << 8 | a;
    }), true);
}
constexpr DrawnKind kLetters = {nullptr, &paint_letters};
int g_letters;

constexpr const char* kRowText[16] = {"Search All", "Favorites", "Player", "Weapons", "Vehicle", "Teleport", "Spawner", "World", "NPC Inspector", "Visuals", "Creator & Freecam", "Online", "Recovery", "Settings", "Protections", "About"};
void menu(int page, int chosen, float x, float y) {
    constexpr float kRow = 36.f, kW = 480.f;
    box(x, y, kW, 92, 0x5A0F1CFF);
    for (int i = 0; i < 40; i++) box(x + static_cast<float>(i) * 12, y + 90, 12, 2, 0xFF3B4EFFu - (static_cast<uint32_t>(i * 5) << 24) + (static_cast<uint32_t>(i * 3) << 16));
    words("example.org", x + 13, y + 72, 15, 0x000000B0);
    for (const auto& o : {std::pair{-1, 0}, {1, 0}, {0, -1}, {0, 1}}) words("example.org", x + 12 + static_cast<float>(o.first), y + 71 + static_cast<float>(o.second), 15, 0xFF3B4E4A);
    words("example.org", x + 12, y + 71, 15, 0xFF8A96FF), words("example", x + 12, y + 71, 15, 0xFFFFFFFF);
    words("v0.15.0-alpha", x + kW - 11, y + 72, 15, 0x000000B0, 2), words("v0.15.0-alpha", x + kW - 12, y + 71, 15, 0xB9B2C8FF, 2);
    y += 92;
    box(x, y, kW, 42, 0x07060FF0);
    for (int k = 0; k < 7; k++) box(x, y + 8 + static_cast<float>(k) * 4, 3, k < 6 ? 4 : 2, k & 1 ? 0xFFFFFFFF : 0xFF3B4EFF);
    const auto title = [&](float dx, float dy, uint32_t rgba) {
        for (int i = 0; i < 8; i++) overlay_image_field(g_letters, static_cast<float>((page * 8 + i) * 40), 0, 40, 56, X(x + 22 + dx + static_cast<float>(i) * 17 + (i > 3 ? 8 : 0)), Y(y + 7 + dy), X(20), Y(28), rgba, 4.f);
    };
    title(1.5f, 1.5f, 0x00000099);
    for (int k = 0; k < 8; k++) title(cosf(static_cast<float>(k) * 0.785f), sinf(static_cast<float>(k) * 0.785f), 0x000000FF);
    title(0, 0, 0xFFFFFFFF);
    char count[16];
    snprintf(count, sizeof count, "%d / 16", chosen + 1);
    words(count, x + kW - 23, y + 10, 17, 0xB9B2C8FF, 2);
    y += 42;
    box(x, y, kW, 25, 0x14102AF0), words("HOME", x + 23, y + 5, 15, 0x9A93B0FF);
    y += 25;
    for (int i = 0; i < 16; i++) box(x, y + static_cast<float>(i) * kRow, kW, kRow, i & 1 ? 0x141222D8 : 0x0C0A16D8);
    box(x, y + static_cast<float>(chosen) * kRow, kW, kRow, 0xC8283CA0), box(x, y + static_cast<float>(chosen) * kRow, 5, kRow, 0xFF3B4EFF);
    for (int i = 0; i < 16; i++) {
        const float at = y + static_cast<float>(i) * kRow;
        const bool on = i == chosen;
        char label[40];
        snprintf(label, sizeof label, page ? "%s %d" : "%s", kRowText[(i + page * 3) % 16], page);
        words(label, x + (on ? 27 : 23), at + 7, 19, on ? 0xFFFFFFFF : 0xE8E4F2FF);
        words(">", x + kW - 33, at + 9, 17, on ? 0xFF3B4EFF : 0x9A93B0FF, 2);
        if (i % 5 == 2) box(x + 86, at + 15, 6, 6, 0xFF3B4EFF);
        if (i % 7 == 1) words("0", x + kW - 50, at + 9, 16, 0x9A93B0FF, 2);
    }
    box(x + kW - 7, y + 3, 3, 16 * kRow - 6, 0x2A2438FF), box(x + kW - 7, y + 3, 3, 280, 0xFF3B4EFF);
    y += 16 * kRow;
    box(x, y, kW, 82, 0x0C0A16F0), box(x, y + 8, 2, 66, 0x3FBF6EFF);
    words("Find anything as you type: every option and page, plus", x + 27, y + 9, 17, 0xB9B2C8FF);
    words("vehicles, peds, animations and places. Use a result there", x + 27, y + 31, 17, 0xB9B2C8FF);
    words("or press Right to go to it. / opens it anywhere.", x + 27, y + 53, 17, 0xB9B2C8FF);
    y += 82;
    box(x, y, kW, 50, 0x07060FF0);
    words("D-Pad: Navigate", x + 120, y + 6, 14, 0x9A93B0FF, 1), words("\xe2\x97\x80 \xe2\x96\xb6 \xe2\x86\x90 \xe2\x86\x92: Page", x + 360, y + 6, 14, 0x9A93B0FF, 1);
    words("\xe2\x9c\x95: Select", x + 80, y + 28, 14, 0x9A93B0FF, 1), words("\xe2\x97\x8b \xe2\x96\xa1 \xe2\x96\xb3: Back", x + 240, y + 28, 14, 0x9A93B0FF, 1), words("\xe2\x96\xb2\xe2\x96\xbc \xe2\x9c\x93 \xe4\xb8\x96: Close", x + 400, y + 28, 14, 0x9A93B0FF, 1);
}
void panel(int which) {  // two small ones: the first says one line, the second counts
    char line[80];
    if (which == 0) {
        box(39, 112, 576, 120, 0x0A0A14E0), box(39, 108, 576, 4, 0x3F7FBFFF);
        words("one call takes: by the row 5.25 us, by the native 0.14 us", 58, 160, 22, 0xFFFFFFFF);
        return;
    }
    box(39, 170, 518, 170, 0x0A0A1EE0);
    snprintf(line, sizeof line, "frames %d, seconds %d", static_cast<int>(g_frame), static_cast<int>(g_frame / 30));
    words(line, 58, 168, 22, 0xC8C8DCFF), words("player e5a9b1d202cf5076", 58, 198, 22, 0xC8C8DCFF), words("pad 0", 58, 228, 22, 0xC8C8DCFF);
    snprintf(line, sizeof line, "second script %d", static_cast<int>(g_frame / 3));
    words(line, 58, 258, 22, 0xC8C8DCFF), words("file: written and read back", 58, 288, 22, 0xC8C8DCFF);
}
void chatter(int lines) {  // text that is new in every frame, more than the list can take
    char line[101];
    for (int i = 0; i < lines; i++) {
        for (int k = 0; k < 100; k++) line[k] = static_cast<char>('a' + (g_frame * 7 + static_cast<uint64_t>(i * 31 + k * k)) % 26);
        line[100] = 0;
        words(line, 60, 60 + static_cast<float>(i) * 24, 20, 0xFFD080FF);
    }
}

void nonsense() {  // whatever a mod passes, it is its own loss
    for (const float v : {NAN, INFINITY, -INFINITY, 1e30f, -1e30f, 0.f}) {
        box(v, 10, 20, 20, 0x112233FF), box(10, 10, v, 20, 0x112233FF), words("words", v, 10, 20, 0x112233FF), words("words", 10, v, 20, 0x112233FF), words("words", 10, 10, v, 0x112233FF);
        overlay_image_field(g_letters, 0, 0, 40, 56, v, 0, 0.01f, 0.01f, 0x112233FF, 4.f), overlay_image_field(g_letters, 0, 0, 40, 56, 0, 0, v, v, 0x112233FF, 4.f);
    }
}

struct Scene { int page, chosen; float x, y; int noise; bool panels, nonsense = false, second = false; };
struct Cost { double ms; };
Cost frame(const Scene& s, bool reference = false) {
    g_reference = reference;
    if (!reference) g_frame++, g_active ^= 1, g_block[g_active].count = 12;  // others draw something too
    g_list.clear();
    ui_new_frame(false);
    ui_frame();
    if (s.panels) g_slot = 0, panel(0), g_slot = 1, panel(1);
    if (s.noise) g_slot = 1, chatter(s.noise);
    if (s.nonsense) g_slot = 1, nonsense();
    if (s.second) g_slot = 1, menu(7, 3, 640, 76);
    g_slot = 2, menu(s.page, s.chosen, s.x, s.y);
    ui_after_scripts();
    const clock_t from = clock();
    ui_repaint();
    return {static_cast<double>(clock() - from) * 1000 / CLOCKS_PER_SEC};
}
Difference look(const Scene& s, const char* name, int k) {  // the frame that was just drawn, beside the same one with every letter drawn
    const Picture got = painted(g_list, k);
    const RunStats stats = run_stats();
    frame(s, true);
    const Picture want = painted(g_list, k);
    const Difference d = difference(got, want);
    char file[80];
    snprintf(file, sizeof file, "%s_%d", name, k), keep(got, file);
    snprintf(file, sizeof file, "%s_%d_letters", name, k), keep(want, file);
    printf("%-9s x%d: %3u items (%2u for several things, %2u texts as one, %3u letters, %u left out), %zu one by one; differs by %.2f of 255, %.2f of 1000 pixels by much\n", name, k, stats.items, stats.shared, stats.runs, stats.letters, stats.dropped, g_list.size(), d.mean, d.far);
    return d;
}

void white_blocks() {
    int worst = 0;
    for (int n = 0; n < 20000; n++) {
        uint8_t a[16], block[16];
        const int from = rand() % 256, to = rand() % 256;
        for (uint8_t& v : a) v = static_cast<uint8_t>(from + (to - from) * (rand() % 16) / 15);
        bc7_white(a, block);
        uint32_t px[16];
        bc7_decode(block, px);
        for (int i = 0; i < 16; i++) worst = std::max(worst, abs(static_cast<int>(px[i] >> 24) - a[i])), assert((px[i] & 0xfefefe) == 0xfefefe);
    }
    printf("white blocks: at most %d of 255 off\n", worst);
    assert(worst <= 9);  // 16 steps between the least and the most of a block
}

}

int main() {
    static_assert(sizeof(Block) == 0x7d08, "the game's own size");
    white_blocks();
    const NativeIf nif = {&resolve, &call, 16, nullptr};
    set_native_if(&nif);
    Backend b = native_backend();
    b.list = list;
    assert(ui_start(&b));
    ui_set_late(true);
    nat_force(Nat::SpriteDict, true);
    drawlist_install({reinterpret_cast<uint64_t>(g_block), reinterpret_cast<uint64_t>(&g_active), sizeof(Block), offsetof(Block, count)}, [] { return false; });
    ui_set_rect_texture({1, kWhiteTex}), ui_set_font({1, kFontTex}, &lookup);
    const SpriteTex cells[kCellSheets] = {{1, 1}, {1, 2}};
    cells_install(cells, [](size_t n) { return calloc(1, n); });
    g_letters = drawn_add(&kLetters, 0, 2000, 56);
    g_tex_watch = &on_line;

    Scene s = {0, 0, 58, 76, 0, true};
    double longest = 0, all = 0;
    const auto run = [&](int frames) {
        for (int i = 0; i < frames; i++) {
            const double ms = frame(s).ms;
            longest = std::max(longest, ms), all += ms;
            assert(g_lost == 0 && run_stats().items <= 360);  // more would be cut off at the end, where the front one is
        }
    };
    run(1);  // nothing is in a cell yet: the front one is whole all the same
    look(s, "first", 1);
    longest = all = 0, run(62);
    if (getenv("AIRBOAT_LOOK")) for (const Drawn& d : g_list) printf("  %u  %6.1f %6.1f  %6.1f x %5.1f  %02x%02x%02x %02x\n", d.tex, d.x * 1920, d.y * 1080, d.w * 1920, d.h * 1080, d.r, d.g, d.b, d.a);
    assert(run_stats().items < 60 && run_stats().dropped == 0);
    assert(look(s, "still", 1).mean < 0.6f), run(1);
    const Difference fine = look(s, "still", 2);
    assert(fine.mean < 0.6f && fine.far < 2.f);
    printf("time: %.2f ms the longest, %.2f ms on average\n", longest, all / 62), longest = all = 0;

    uint32_t most = 0;
    for (int step = 0; step < 32; step++) {  // up and down the menu, the menu moves too
        s.chosen = step % 16, s.x = 58 + static_cast<float>(step % 3);
        for (int i = 0; i < 6; i++) run(1), most = std::max(most, run_stats().items), assert(run_stats().dropped == 0);
    }
    assert(look(s, "moving", 1).mean < 0.6f);
    printf("while the choice moves: at most %u items, %.2f ms the longest, %.2f ms on average\n", most, longest, all / 192), longest = all = 0;

    for (int step = 0; step < 150; step++) s.page = step % 6, s.chosen = step * 5 % 16, run(step % 4 ? 14 : 40);  // pages come and go until the sheets have turned some times
    run(40);
    const CellStats c = cell_stats();
    printf("cells: %llu made, %llu brought over, %llu turns, %llu times full, %d kept; %.2f ms the longest, %.2f ms on average\n", (unsigned long long)run_stats().made, (unsigned long long)c.moved, (unsigned long long)c.turns, (unsigned long long)c.full, c.kept, longest, all / 3100);
    assert(c.turns >= 3 && run_stats().items < 60 && look(s, "later", 1).mean < 0.6f);

    for (int turn = 0; turn < 12; turn++) {  // things come and go behind while the rows are painted into a cell, which takes some frames: none may be missing in it
        s.chosen = turn;
        for (int i = 0; i < 24; i++) s.noise = (i * 7 + turn) % 3, run(1);
        s.noise = 0, run(1);
        const Picture some = painted(g_list, 1);
        frame(s, true);
        const Difference d = difference(some, painted(g_list, 1));
        if (d.far > 0.3f) printf("turn %d: %.2f of 1000 pixels are off by much\n", turn, d.far);
        assert(d.far <= 0.3f);
    }

    s.noise = 40;  // the mod behind draws 4000 letters, new ones in every frame: they give way, the front one is whole
    run(40);
    printf("full: %u items (%u letters), %u left out\n", run_stats().items, run_stats().letters, run_stats().dropped);
    assert(run_stats().dropped > 0 && run_stats().items <= 360);
    const Picture got = painted(g_list, 1);
    keep(got, "full_1");
    s.noise = 0, frame(s, true);  // the same without the mod behind it: below its first lines the menu must look the same
    const Picture want = painted(g_list, 1);
    double off = 0;
    for (int y = 700; y < 900; y++)
        for (int x = 80; x < 500; x++) off += fabsf(got.px[static_cast<size_t>((y * kLookW + x) * 3)] - want.px[static_cast<size_t>((y * kLookW + x) * 3)]);
    printf("full: %u items, %u left out, the front one differs by %.2f of 255\n", run_stats().items, run_stats().dropped, off / (200 * 420) * 255);
    assert(off / (200 * 420) * 255 < 2);
    s.nonsense = true, run(40), s.nonsense = false;

    s.page = 8, s.second = true;  // another menu opens behind this one in the very same frame, and this one turns to a page that was never there
    int whole = 0;
    for (int i = 1; i <= 30; i++) {
        run(1);
        if (run_stats().dropped) whole = i;
    }
    printf("two menus open at once: something of the one behind is missing for %d frames, then %u items\n", whole, run_stats().items);
    assert(whole <= 8 && run_stats().items < 100);
    puts("runs_test: ok");
}
