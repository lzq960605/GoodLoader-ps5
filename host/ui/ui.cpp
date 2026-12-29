#include "ui.h"

#include <string.h>

#include "app_icons.h"
#include "backdrop.h"
#include "cells.h"
#include "drawn.h"
#include "drawlist.h"
#include "extra.h"
#include "faces.h"
#include "gradient.h"
#include "images.h"
#include "menu.h"
#include "notify.h"
#include "overlay.h"
#include "pad.h"
#include "padgate.h"
#include "page_sheet.h"
#include "surface.h"
#include "phone.h"
#include "phone_screen.h"
#include "pixels.h"
#include "runs.h"
#include "strips.h"
#include "tick.h"
#include "ui_natives.h"

namespace vp {
namespace ui {
namespace {

bool g_running;
NativeBackendStats g_nb;

constexpr uint32_t kMaxPlausiblePx = 16384;
SpriteTex g_rect_tex;

SpriteTex g_font_tex;
SpriteTex g_image_tex;
TexLookup g_font_lookup;
constexpr int kMaxSprites = 360;
int g_sprites_left;
bool g_extra;
bool g_late;
bool g_hidden;
bool g_synced;
bool g_painting;

int sprites_room() { // the list has 400 places, and others may have taken some already
    const int left = static_cast<int>(kDrawItems) - static_cast<int>(drawlist_count());
    return left < 0 ? 0 : left < kMaxSprites ? left : kMaxSprites;
}

bool rect_usable() { return sprite_tex_set(g_rect_tex) && nat_usable(Nat::SpriteDict); }

const Box* g_clip;

bool crop(float* at, float* size, float* u0, float* u1, float from, float to) {
    const float a = *at > from ? *at : from, b = *at + *size < to ? *at + *size : to;
    if (b <= a) return false;
    const float per = (*u1 - *u0) / *size, start = *u0;
    *u0 = start + (a - *at) * per, *u1 = start + (b - *at) * per;
    *at = a, *size = b - a;
    return true;
}

bool draw_sprite(SpriteTex t, float x, float y, float w, float h, UvRect uv, Rgba c, float turn = 0.f) {
    if (g_sprites_left <= 0) return false;
    if (g_clip && !(crop(&x, &w, &uv.u0, &uv.u1, g_clip->x0, g_clip->x1) && crop(&y, &h, &uv.v0, &uv.v1, g_clip->y0, g_clip->y1))) return true;
    uint64_t a[kSpriteArgc];
    sprite_args(t, x, y, w, h, uv, c.r, c.g, c.b, c.a, a, turn);
    if (nat_call(Nat::SpriteDict, a, kSpriteArgc, nullptr) != CallStatus::Ok) return false;
    g_sprites_left--;
    if (g_extra) extra_take();
    return true;
}

void draw_rect(const Elem& e) {
    if (rect_usable() && draw_sprite(g_rect_tex, e.x, e.y, e.w, e.h, {0.f, 0.f, 1.f, 1.f}, e.colour, e.turn)) g_nb.rects++;
    else g_nb.skipped_rects++;
}

bool font_usable() { return g_font_lookup && nat_usable(Nat::SpriteDict); }

void begin_frame(ScreenSize, uint64_t, void*) {
    g_painting = true;
    g_sprites_left = g_extra ? kExtraMax : sprites_room();
    if (g_synced && g_late) return;
    g_synced = true;
    backdrop_frame();
    if (font_usable()) font_sync(g_font_lookup, g_font_tex.dict, g_font_tex.tex), strips_sync();
    if (font_usable()) images_sync(g_font_lookup, g_image_tex), cells_frame(g_font_lookup);
}

void draw_text(const Elem& e, ScreenSize size, bool strips) {
    if (!font_usable() || !font_ready()) {
        g_nb.skipped_texts++;
        return;
    }
    const float aspect = static_cast<float>(size.w) / static_cast<float>(size.h);
    const float h = e.scale * kLinePerScale, px = font_px(e.scale, aspect);
    float x = e.centre ? e.x - font_width(e.text, e.scale, aspect) * 0.5f : e.x;
    const char* s = e.text;
    Strip piece;
    while (strips && strip_take(&s, &piece)) {
        draw_sprite(g_font_tex, x - piece.pad * px, e.y + piece.edge * h, (piece.width + 2 * piece.pad) * px, h * (1.f - 2 * piece.edge), piece.uv, e.colour);
        x += piece.width * px;
    }
    for (int g = font_next(&s); g >= 0; g = font_next(&s)) {
        Glyph q;
        const float advance = font_place(g, e.scale, aspect, &q);
        const bool seen = x + q.x < 1.f && x + q.x + q.w > 0.f;
        ImagePart p;
        if (g != 0 && seen && font_on_sheet(g)) draw_sprite(g_font_tex, x + q.x, e.y + q.y, q.w, q.h, UvRect{q.u0, q.v0, q.u1, q.v1}, e.colour);
        else if (g != 0 && seen && glyph_cell(g, static_cast<int>(q.w * static_cast<float>(size.w) + 0.5f), static_cast<int>(q.h * static_cast<float>(size.h) + 0.5f), &p)) draw_sprite(p.tex, x + q.x, e.y + q.y, q.w, q.h, p.uv, e.colour);
        x += advance;
    }
    g_nb.texts++;
}

void draw_face(const Elem& e, ScreenSize size) {
    const float wide = static_cast<float>(size.w), high = static_cast<float>(size.h), px = e.scale * high;
    const float base = static_cast<float>(static_cast<int>(e.y * high + face_up(e.font) * px + 0.5f));
    float pen = e.x * wide;
    const char* s = e.text;
    while (const uint32_t code = text_code(&s)) {
        FaceLetter l;
        ImagePart p;
        const bool there = face_letter(e.font, code, px, &l);
        const float x = pen + static_cast<float>(l.x), y = base + static_cast<float>(l.y), w = static_cast<float>(l.w), h = static_cast<float>(l.h);
        if (there && x < wide && x + w > 0.f && face_cell(e.font, code, px, l, &p)) draw_sprite(p.tex, x / wide, y / high, w / wide, h / high, p.uv, e.colour);
        pen += l.advance;
    }
    g_nb.texts++;
}

bool find_image(const Elem& e, ScreenSize size, ImagePart* out) {
    if (e.image == kBackdropImage) return backdrop_part(e.x, e.y, e.w, e.h, out);
    const int id = image_plain(e.image);
    if (!drawn_is(id)) return image_part(e.image, out);
    DrawnAs as;
    memcpy(&as, e.text, sizeof as);
    return drawn_take(id, as.part, as.spread, e.w * static_cast<float>(size.w), e.h * static_cast<float>(size.h), id != e.image, out);
}

void draw_image(const Elem& e, ScreenSize size) {
    ImagePart p;
    if (!nat_usable(Nat::SpriteDict) || !find_image(e, size, &p)) return;
    const uint8_t alpha = static_cast<uint8_t>(static_cast<float>(e.colour.a) * p.opacity + 0.5f);
    if (draw_sprite(p.tex, e.x + p.x * e.w, e.y + p.y * e.h, p.w * e.w, p.h * e.h, p.uv, {e.colour.r, e.colour.g, e.colour.b, alpha})) g_nb.images++;
}

void draw_layer(const GradientLayer& l, bool vertical) {
    const float top = l.from > l.to ? l.from : l.to;
    if (top <= 0.f) return;
    Rgba c = l.colour;
    c.a = static_cast<uint8_t>(top + 0.5f);
    if (l.from >= 255.f && l.to >= 255.f) draw_sprite(g_rect_tex, l.x, l.y, l.w, l.h, {0.f, 0.f, 1.f, 1.f}, c);
    else draw_sprite(g_font_tex, l.x, l.y, l.w, l.h, ramp_uv(l.from / top, l.to / top, vertical), c);
}

void draw_elem(const Elem& e, ScreenSize size, bool strips) {
    g_clip = e.cut ? &e.clip : nullptr;
    if (e.kind == Kind::Rect) draw_rect(e);
    else if (e.kind == Kind::Image) draw_image(e, size);
    else if (e.font) draw_face(e, size);
    else draw_text(e, size, strips);
    g_clip = nullptr;
}

void draw_part(const ImagePart& p, float x, float y, float w, float h, Rgba c, const Box* clip) {
    g_clip = clip;
    draw_sprite(p.tex, x, y, w, h, p.uv, c);
    g_clip = nullptr;
}
void native_list(const Elem* const* e, size_t n, ScreenSize size, void*) {
    runs_draw(e, n, size, g_sprites_left, {&draw_elem, &draw_layer, &draw_part, &find_image, rect_usable() && font_usable() && font_ready()});
}

void frame_cb(void*) {
    if (!g_running) return;
    ui_frame();
    if (!vp::queue_push(frame_cb, nullptr)) g_running = false;
}

}

UiCaps ui_caps() {
    UiCaps c{};
    c.rect = rect_usable();
    c.text = font_usable();
    c.feed = false;
    c.aspect = nat_usable(Nat::GetAspectRatio);
    c.resolution = nat_usable(Nat::GetActualScreenResolution);
    c.pad = nat_usable(Nat::IsControlPressed);
    return c;
}

Backend native_backend() {
    Backend b{};
    b.begin = begin_frame;
    b.list = native_list;
    return b;
}

NativeBackendStats native_backend_stats() { return g_nb; }

void ui_refresh_screen_size() {
    const UiCaps c = ui_caps();
    ScreenSize s = screen_size();
    if (c.resolution) {
        int32_t w = 0, h = 0;
        const uint64_t a[2] = {cell_p(&w), cell_p(&h)};
        if (nat_call(Nat::GetActualScreenResolution, a, 2, nullptr) == CallStatus::Ok &&
            w > 0 && h > 0 && static_cast<uint32_t>(w) <= kMaxPlausiblePx &&
            static_cast<uint32_t>(h) <= kMaxPlausiblePx) {
            screen_set_size({static_cast<uint32_t>(w), static_cast<uint32_t>(h)});
            return;
        }
    }
    if (c.aspect) {
        uint64_t ret[kRetCells];
        if (nat_call(Nat::GetAspectRatio, nullptr, 0, ret) == CallStatus::Ok) {
            const float ar = cell_to_f(ret[0]);
            if (ar > 0.5f && ar < 5.f) {
                s.w = static_cast<uint32_t>(static_cast<float>(s.h) * ar + 0.5f);
                screen_set_size(s);
            }
        }
    }
}

static void finish_frame() {
    overlay_frame();
    notify_frame();
    screen_submit();
}

void ui_paint_begin() {
    if (!g_painting) begin_frame(screen_size(), vp::frame(), nullptr);
}

void ui_paint_elem(const Elem& e, ScreenSize size) { draw_elem(e, size, false); }

static bool paint_surface(SpriteTex t, float x, float y, float w, float h, UvRect uv, uint8_t alpha) {
    return nat_usable(Nat::SpriteDict) && draw_sprite(t, x, y, w, h, uv, {255, 255, 255, alpha});
}

static bool paint_screen() {
    g_painting = false;
    if (g_hidden) return false;
    g_extra = extra_ready();
    if (g_extra) extra_begin();
    g_sprites_left = g_extra ? kExtraMax : sprites_room();
    screen_repaint();
    surface_paint(&paint_surface);
    if (!g_extra) return false;
    extra_end();
    g_extra = false;
    return true;
}

void ui_repaint() {
    g_synced = false;
    if (app_icons_any()) app_icons_frame(vp::phone_open());
    if (paint_screen()) g_sprites_left = sprites_room();
    phone_screen_paint();
}

void ui_new_frame(bool kept) {
    g_synced = false;
    extra_frame(kept);
}

void ui_set_late(bool on) { g_late = on; }
void ui_hide(bool on) { g_hidden = on; }

void ui_after_scripts() {
    if (!g_running || !g_late) return;
    finish_frame();
    if (extra_ready()) paint_screen();
}

void ui_set_rect_texture(SpriteTex t) { g_rect_tex = t; }
void ui_set_image_texture(SpriteTex t) { g_image_tex = t; }
SpriteTex ui_rect_texture() { return g_rect_tex; }
TexLookup ui_texture_lookup() { return g_font_lookup; }

void ui_set_font(SpriteTex t, TexLookup lookup) {
    g_font_tex = t;
    g_font_lookup = lookup;
    MenuLayout l = menu_layout();
    l.draw_text = font_usable();
    menu_set_layout(l);
    notify_set_text_enabled(l.draw_text);
}

bool ui_start(const Backend* backend) {
    install_host_resolver();
    natives_resolve_all();
    const UiCaps c = ui_caps();
    const Backend nb = native_backend();
    screen_set_backend(backend ? backend : &nb);
    MenuLayout l = menu_layout();
    l.draw_text = backend ? l.draw_text : c.text;
    menu_set_layout(l);
    notify_set_text_enabled(l.draw_text);
    if (g_running) return true;
    if (!vp::queue_push(frame_cb, nullptr)) return false;
    g_running = true;
    return true;
}

void ui_stop() { g_running = false; }
bool ui_running() { return g_running; }

void ui_frame() {
    screen_begin();
    if (vp::tick_after_stall()) pad_ignore_held();
    pad_poll();
    menu_frame();
    if (!g_late) finish_frame();
}

void ui_reset() {
    g_running = g_late = g_extra = g_synced = g_hidden = false;
    extra_reset();
    memset(&g_nb, 0, sizeof g_nb);
    g_rect_tex = SpriteTex{0, 0};
    g_font_tex = SpriteTex{0, 0};
    g_image_tex = SpriteTex{0, 0};
    g_font_lookup = nullptr;
    font_reset();
    strips_reset();
    runs_reset();
    images_reset();
    padgate_reset();
    cells_reset();
    drawn_reset();
    faces_reset();
    pixels_reset();
    screen_reset();
    pad_reset();
    menu_reset();
    notify_reset();
    overlay_reset();
    phone_screen_reset();
    page_sheet_reset();
    surface_reset();
    natives_reset();
}

}
}
