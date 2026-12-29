// A screen of 1920x1080 for tests that draw: boxes and letters go into a picture that can be written to a file and looked at.
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "../host/ui/decor.h"
#include "../port/web/font.h"

#define FONT(name, file) ".globl _vp_letters_" #name "\n.p2align 4\n_vp_letters_" #name ":\n.incbin \"ref/selawik/" file "\"\n"
__asm__(".section __TEXT,__const\n" FONT(400, "selawk.ttf") ".text\n");
extern "C" const uint8_t vp_letters_400[];

constexpr int kPaintW = 1920, kPaintH = 1080;
struct PaintArea { float x0, y0, x1, y1; };
inline uint32_t g_px[kPaintW * kPaintH];
inline std::vector<PaintArea> g_cut;
inline std::vector<std::string> g_texts; // what was written in this frame

inline void paint_dot(int x, int y, const float c[4], float k) {
    if (x < 0 || y < 0 || x >= kPaintW || y >= kPaintH) return;
    if (!g_cut.empty()) { const PaintArea& a = g_cut.back(); if (static_cast<float>(x) < a.x0 || static_cast<float>(y) < a.y0 || static_cast<float>(x) >= a.x1 || static_cast<float>(y) >= a.y1) return; }
    uint32_t& p = g_px[y * kPaintW + x];
    uint32_t out = 0;
    for (int i = 0; i < 3; i++) out |= static_cast<uint32_t>(static_cast<float>(p >> (16 - 8 * i) & 255) * (1 - c[3] * k) + c[i] * 255 * c[3] * k) << (16 - 8 * i);
    p = out;
}
inline void paint_area(float x0, float y0, float x1, float y1, const float c[4]) {
    for (int y = static_cast<int>(y0); y < static_cast<int>(y1); y++) for (int x = static_cast<int>(x0); x < static_cast<int>(x1); x++) paint_dot(x, y, c, 1);
}
inline web::Style paint_style(float px) { static bool ready; if (!ready) ready = true, web::font_add(400, vp_letters_400); web::Style s; s.font = px / (web::kFontUp + web::kFontDown), s.weight = 400; return s; }
inline float paint_wide(const char* s, size_t n, float px) {
    float w = 0;
    for (size_t i = 0; i < n; i++) w += web::char_width(static_cast<uint8_t>(s[i]), paint_style(px));
    return w;
}
inline void paint_letters(float x, float y, const char* s, size_t n, float px, const float c[4]) {
    g_texts.push_back(std::string(s, n));
    const float left = x;
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '\n') { x = left, y += px; continue; }
        if (const web::Mask* const m = web::glyph(static_cast<uint8_t>(s[i]), paint_style(px), 1, 1, x))
            for (int j = 0; j < m->h; j++) for (int k = 0; k < m->w; k++) paint_dot(static_cast<int>(x) + m->x + k, static_cast<int>(y + paint_style(px).font * web::kFontUp) + m->y + j, c, static_cast<float>(m->cover[j * m->w + k]) / 255);
        x += web::char_width(static_cast<uint8_t>(s[i]), paint_style(px));
    }
}
inline void paint_new(uint32_t rgb) { for (uint32_t& p : g_px) p = rgb; g_texts.clear(); }
inline bool wrote(const char* what) { for (const std::string& t : g_texts) if (t == what) return true; return false; }
inline void picture(const std::string& path) {
    if (FILE* const f = fopen(path.c_str(), "wb")) {
        const uint32_t bytes = sizeof g_px, file[3] = {54 + bytes, 0, 54}, info[10] = {40, kPaintW, static_cast<uint32_t>(-kPaintH), 1 | 32 << 16, 0, bytes, 2835, 2835, 0, 0};
        fwrite("BM", 1, 2, f), fwrite(file, 4, 3, f), fwrite(info, 4, 10, f), fwrite(g_px, 1, bytes, f), fclose(f);
    }
}

// The drawing calls of the host, onto this screen
namespace vp {
inline void put_colour(uint32_t rgba, float c[4]) { for (int i = 0; i < 4; i++) c[i] = static_cast<float>(rgba >> (24 - 8 * i) & 255) / 255; }
void host_rect(float x, float y, float w, float h, uint32_t rgba) { float c[4]; put_colour(rgba, c), paint_area(x * kPaintW, y * kPaintH, (x + w) * kPaintW, (y + h) * kPaintH, c); }
float host_text_width(const char* s, float size) { return paint_wide(s, strlen(s), size * kPaintH) / kPaintW; }
void host_text(const char* s, float x, float y, float size, uint32_t rgba, int align) {
    float c[4];
    put_colour(rgba, c), paint_letters((x - (align ? host_text_width(s, size) * (align == 1 ? 0.5f : 1) : 0)) * kPaintW, y * kPaintH, s, strlen(s), size * kPaintH, c);
}
namespace ui {
void decor_gradient(float x, float y, float w, float h, uint32_t from, uint32_t, bool, float, float) { host_rect(x, y, w, h, from); }
void text_drawn(const char* s, float x, float y, float w, float, const TextStyle& t) {
    float size = t.text_size;
    while (host_text_width(s, size) > w && size > 0.005f) size *= 0.95f;
    host_text(s, t.align == 1 ? x + w / 2 : t.align == 2 ? x + w : x, y, size, t.rgba, t.align);
}
}
}
