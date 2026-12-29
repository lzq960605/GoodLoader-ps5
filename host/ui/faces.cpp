#include "faces.h"

#include <string.h>

#include "drawn.h"

namespace vp {
namespace ui {
namespace {

struct Face { const FaceKind* kind; int user; float up, down; };
Face g_faces[kFaces];
int g_count;
constexpr float kSteps = 4.f;

const Face* at(int face) { return face > 0 && face <= g_count ? &g_faces[face - 1] : nullptr; }
float even(float px) { return static_cast<float>(static_cast<int>(px * kSteps + 0.5f)) / kSteps; }
int whole(float v) { return static_cast<int>(v + (v < 0 ? -0.5f : 0.5f)); }

bool paint_glyph(int, const CellKey& key, uint8_t* blocks) {
    const int glyph = static_cast<int>(key.part[0]);
    const GlyphCell c = font_cell(glyph);
    const float sx = static_cast<float>(c.w) / key.w, sy = static_cast<float>(c.h) / key.h;
    return !blocks || (blocks_by(key, blocks, [&](int x, int y) { return static_cast<uint32_t>(font_ink(glyph, (static_cast<float>(x) + 0.5f) * sx, (static_cast<float>(y) + 0.5f) * sy, sx) * 255.f + 0.5f) * 0x01010101u; }), true);
}

}

int face_add(const FaceKind* kind, int user, float up, float down) {
    if (g_count == kFaces) return 0;
    g_faces[g_count++] = {kind, user, up, down};
    return g_count;
}
bool face_there(int face) { return at(face) != nullptr; }
float face_up(int face) { return at(face)->up; }
float face_line(int face) { return at(face)->up + at(face)->down; }

bool face_letter(int face, uint32_t code, float px, FaceLetter* out) {
    const Face* const f = at(face);
    *out = {}, px = even(px);
    if (f && f->kind->letter(f->user, code, px, out)) return out->w > 0;
    const int glyph = font_glyph(code);
    const GlyphCell c = font_cell(glyph);
    const float k = px / static_cast<float>(c.em);
    *out = {c.advance * k, whole(static_cast<float>(-c.pad) * k), whole(static_cast<float>(-c.base) * k), glyph ? whole(static_cast<float>(c.w) * k) : 0, whole(static_cast<float>(c.h) * k), glyph + 1};
    return out->w > 0;
}
bool face_cell(int face, uint32_t code, float px, const FaceLetter& l, ImagePart* out) {
    const Face* const f = at(face);
    if (!f || l.w < 1 || l.h < 1 || l.w > kCellMost || l.h > kCellMost) return false;
    if (l.spare) return glyph_cell(l.spare - 1, l.w, l.h, out);
    const CellKey key = {-face, 0, {static_cast<float>(code), even(px), static_cast<float>(l.x), static_cast<float>(l.y)}, 0.f, static_cast<uint16_t>(l.w), static_cast<uint16_t>(l.h), 1, 0};
    return cell_take(key, f->kind->paint, f->user, out);
}
bool glyph_cell(int glyph, int w, int h, ImagePart* out) {
    constexpr int kSource = INT32_MIN + 1, kFine = 2;  // the pixels of a 4K screen
    const auto side = [](int v) { return static_cast<uint16_t>(v < 1 ? 1 : v * kFine < kCellMost ? v * kFine : kCellMost); };
    return cell_take({kSource, 0, {static_cast<float>(glyph), 0.f, 0.f, 0.f}, 0.f, side(w), side(h), 1, 0}, &paint_glyph, 0, out);
}

float face_width(int face, const char* s, float px) {
    float w = 0.f;
    FaceLetter l;
    while (const uint32_t code = text_code(&s)) face_letter(face, code, px, &l), w += l.advance;
    return w;
}

void faces_reset() { memset(static_cast<void*>(g_faces), 0, sizeof g_faces), g_count = 0; }

}
}
