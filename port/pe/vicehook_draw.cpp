#include "../../host/ui/asked.h"
#include "../../host/ui/backdrop.h"
#include "../../host/ui/decor.h"
#include "../../host/ui/drawn.h"
#include "../../host/ui/faces.h"
#include "../../host/ui/images.h"
#include "../../host/ui/mask.h"
#include "../../host/ui/overlay.h"
#include "../../host/ui/pixels.h"
#include "pictures.h"
#include "vicehook.h"
#include "win_files.h"

extern "C" {
void showNotification(const char* s);
void drawRect(float x, float y, float w, float h, uint32_t rgba);
void drawText(const char* s, float x, float y, float size, uint32_t rgba, int align);
void drawPoly(const float* xy, int n, uint32_t rgba);
void drawLine(float x1, float y1, float x2, float y2, float width, uint32_t rgba);
void preloadTextures(const int* ids, int n);
int createTexture(const char* path);
void drawImage(int id, float x, float y, float w, float h, float opacity);
int layerBegin(int layer);
void layerEnd();
void layerDraw(int layer, float dx, float dy);
void layerFree(int layer);
}

namespace vp {
namespace pe {
namespace {

constexpr float kFar = 1e6f;
template <class... F> bool sane(F... v) { return ((v > -kFar && v < kFar) && ...); }

void draw_rect(float x, float y, float w, float h, uint32_t rgba) { if (sane(x, y, w, h)) ::drawRect(x, y, w, h, rgba); }
void draw_text(const char* s, float x, float y, float size, uint32_t rgba, int align) { if (sane(x, y, size)) ::drawText(s, x, y, size, rgba, align); }
void draw_image(int id, float x, float y, float w, float h, float opacity) { if (sane(x, y, w, h, opacity)) ::drawImage(id, x, y, w, h, opacity); }
void layer_draw(int layer, float dx, float dy) { if (sane(dx, dy)) ::layerDraw(layer, dx, dy); }

int create_texture(const char* path) {
    wchar_t wide[kPathMax];
    char local[kPathMax], name[kVfsName];
    int id;
    if (path && game_picture(path, &id)) return id;
    if (!path || MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, kPathMax) <= 0 || !local_path(wide, local, sizeof local)) return -1;
    const VfsFile* const written = vfs_find(local);
    id = written && written->version ? -1 : ::createTexture(local);  // the loader prepared the pictures that lay there when the game was started, but made the larger ones small
    if (to_local(wide, name)) id = file_picture(name, id);
    static int told;
    VfsStat there;
    if (id < 0 && told < 40) told++, logf("[pictures] createTexture %s: %s", path, vfs_stat(local, &there) ? "not a picture that can be read" : "no such file");
    return id;
}
int texture_from_pixels(const uint32_t* px, int w, int h) { return host_image_make(-1, px, w, h); }
int texture_pixels(int id, const uint32_t* px, int w, int h) { return id >= 0 && host_image_make(id, px, w, h) >= 0; }
void release_texture(int id) { file_picture_release(id); }

void text_font(const char* s, float x, float y, float size, uint32_t rgba, int align, int font) {
    const int face = ui::face_of_font(font);
    if (!face) return ui::asked_font(font), draw_text(s, x, y, size, rgba, align);
    char shown[256];
    if (s && sane(x, y, size)) ui::overlay_text(host_button_names(s, shown, sizeof shown, false), x, y, size, rgba, align, face);
}
float text_width_font(const char* s, float size, int font) {
    const int face = ui::face_of_font(font);
    char shown[256];
    return !face ? host_text_width(s, size) : s && sane(size) ? ui::overlay_text_width(host_button_names(s, shown, sizeof shown, false), size, face) : 0.f;
}
int create_font(const char* name, int weight, int italic) { return mod_font(name, weight, italic != 0); }
int image_info(int id, int* w, int* h, int* frames, int* ms) {
    uint16_t width, height;
    if (id < 0 || !ui::image_size(id, &width, &height)) return 0;
    if (w) *w = width;
    if (h) *h = height;
    if (frames) *frames = 1;
    if (ms) *ms = 0;
    return 1;
}
void image_frame(int id, int frame, float x, float y, float w, float h, float opacity) { if (frame >= 0) draw_image(id, x, y, w, h, opacity); }
void image_part(int id, float sx, float sy, float sw, float sh, float x, float y, float w, float h, float opacity) {
    if (!sane(sx, sy, sw, sh, x, y, w, h, opacity)) return;
    ui::asked(ui::Ask::Image, id, 0, 0, x, y, w, h, &opacity, sizeof opacity);
    ui::overlay_image_part(id, sx, sy, sw, sh, x, y, w, h, opacity);
}
void image_part_sdf(int id, float sx, float sy, float sw, float sh, float x, float y, float w, float h, uint32_t rgba, float spread) {
    if (id < 0 || !sane(sx, sy, sw, sh, x, y, w, h, spread) || !(h > 0.f) || !(spread > 0.f)) return;
    const int field = ui::drawn_is(id) ? id : ui::pixels_field(id);
    if (field >= 0) ui::overlay_image_field(field, sx, sy, sw, sh, x, y, w, h, rgba, spread);
}
void image_add(int id, float x, float y, float w, float h, uint32_t tint) {
    if (!sane(x, y, w, h)) return;
    ui::asked(ui::Ask::Add, id, 0, tint, x, y, w, h);
    ui::overlay_image_add(id, x, y, w, h, tint);
}

void begin_mask(const uint8_t* alpha, int w, int h) {
    const bool good = alpha && w > 0 && h > 0 && w <= 512 && h <= 512;
    ui::asked(ui::Ask::MaskOn, w, h, 0, 0.f, 0.f, 0.f, 0.f, alpha, good ? static_cast<uint32_t>(w * h) : 0);
    ui::mask_begin(good ? alpha : nullptr, w, h);
}
void end_mask() {
    ui::asked(ui::Ask::MaskOff, 0, 0, 0, 0.f, 0.f, 0.f, 0.f);
    ui::mask_end();
}

void gradient(float x, float y, float w, float h, uint32_t from, uint32_t to, int across, float radius, float line) {
    ui::decor_gradient(x, y, w, h, from, to, across != 0, radius, line);
}
void blur(float x, float y, float w, float h, float strength, uint32_t tint) {
    constexpr float kFull = 0.01f;  // shortcut: the game blurs its picture in one strength; less than this lets the sharp one through, more looks no different
    if (!sane(x, y, w, h) || !(w > 0.f) || !(h > 0.f)) return;
    if (strength > 0.f) ui::overlay_image(ui::kBackdropImage, x, y, w, h, strength / kFull);
    if (tint & 255) ::drawRect(x, y, w, h, tint);
}
void game_text(const char* font, const char* s, float x, float y, float w, float h, int style) {
    const int face = good_text(font, 100) ? game_face(font) : 0;
    if (face > 0) ui::text_styled(s, x, y, w, h, style, face);
}

void styled(const char* s, float x, float y, float w, float h, int style) { ui::text_styled(s, x, y, w, h, style); }

const Row kRows[] = {
    VP_ROW_AS("showNotification", ::showNotification), VP_ROW_AS("drawRect", draw_rect), VP_ROW_AS("drawText", draw_text), VP_ROW_AS("getTextWidth", host_text_width),
    VP_ROW_AS("createTexture", create_texture), VP_ROW_AS("drawImage", draw_image), VP_ROW_AS("createTextureFromPixels", texture_from_pixels),
    VP_ROW_AS("setTexturePixels", texture_pixels), VP_ROW_AS("drawPoly", ::drawPoly), VP_ROW_AS("drawLine", ::drawLine), VP_ROW_AS("preloadTextures", ::preloadTextures),
    VP_ROW_AS("releaseTexture", release_texture), VP_ROW_AS("layerBegin", ::layerBegin), VP_ROW_AS("layerEnd", ::layerEnd), VP_ROW_AS("layerDraw", layer_draw),
    VP_ROW_AS("layerFree", ::layerFree), VP_ROW_AS("drawTextFont", text_font), VP_ROW_AS("getTextWidthFont", text_width_font), VP_ROW_AS("beginMask", begin_mask),
    VP_ROW_AS("endMask", end_mask), VP_ROW_AS("createFont", create_font), VP_ROW_AS("getImageInfo", image_info), VP_ROW_AS("drawImageFrame", image_frame),
    VP_ROW_AS("drawImagePart", image_part), VP_ROW_AS("drawImagePartSdf", image_part_sdf), VP_ROW_AS("drawImageAdd", image_add), VP_ROW_AS("clipBegin", ui::clip_begin),
    VP_ROW_AS("clipEnd", ui::clip_end), VP_ROW_AS("drawGradient", gradient), VP_ROW_AS("drawBlur", blur), VP_ROW_AS("textStyleCreate", ui::text_style),
    VP_ROW_AS("drawTextStyled", styled), VP_ROW_AS("drawGameText", game_text),
};
}

const Family kDrawFamily = {table_of(kRows), nullptr, nullptr};

}
}
