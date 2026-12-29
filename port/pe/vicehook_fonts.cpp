#include "../../host/ui/drawn.h"
#include "../../host/ui/faces.h"
#include "outlines.h"
#include "pictures.h"
#include "vfs.h"
#include "vicehook.h"

#include <strings.h>

#include <memory>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "../../ref/stb/stb_truetype.h"
#pragma clang diagnostic pop

extern "C" const uint8_t vp_letters_400[], vp_letters_600[], vp_letters_700[];

namespace vp {
namespace pe {
namespace {

using namespace gameatlas::detail;

constexpr int kMostFonts = 64;
constexpr size_t kMostFile = 24u << 20;
constexpr float kSlant = 0.2f, kBolder = 0.0001f;  // made up for a face the font lacks: how far it leans, and what each step of weight adds to a line, of the size

struct ModFont {
    std::string name;
    int weight, face;
    bool italic;
    const uint8_t* bytes;
    stbtt_fontinfo info;
    float unit, bold;  // unit: one unit of the font, of the size
    bool lean;
};
std::vector<std::unique_ptr<ModFont>> g_fonts;

// Windows' own families stand in Selawik, the letters this layer brings: it is as wide as Segoe UI
struct Family400 { const char* name; int weight; };
constexpr Family400 kFamilies[] = {{"segoe ui light", 300}, {"segoe ui semilight", 350}, {"segoe ui semibold", 600}, {"segoe ui black", 900}, {"segoe ui", 400}, {"selawik", 400},
                                   {"arial black", 900}, {"arial narrow", 400}, {"arial", 400}, {"tahoma", 400}, {"verdana", 400}, {"calibri", 400}, {"trebuchet ms", 400},
                                   {"bahnschrift", 400}, {"impact", 900}, {"georgia", 400}, {"times new roman", 400}, {"consolas", 400}, {"courier new", 400}, {"comic sans ms", 400}};

uint16_t word(const uint8_t* p) { return static_cast<uint16_t>(p[0] << 8 | p[1]); }
struct FaceIs { int weight; bool italic; };
FaceIs look(const stbtt_fontinfo& info) {
    const uint32_t os2 = stbtt__find_table(info.data, static_cast<uint32_t>(info.fontstart), "OS/2");
    return os2 ? FaceIs{word(info.data + os2 + 4), (word(info.data + os2 + 62) & 1) != 0} : FaceIs{400, false};
}

Shape outline(const ModFont& f, int glyph) {
    Shape s;
    stbtt_vertex* v = nullptr;
    const int n = stbtt_GetGlyphShape(&f.info, glyph, &v);
    float x = 0, y = 0, sx = 0, sy = 0;
    s.fills.push_back(~0u);
    if (f.bold > 0) s.lines.push_back({f.bold / f.unit, ~0u});
    const int line = f.bold > 0;
    const auto to = [&](float nx, float ny) {
        if (nx != x || ny != y) s.segs.push_back({x, y, nx, ny, 0, 1, line});
        x = nx, y = ny;
    };
    for (int i = 0; i < n; i++) {
        const stbtt_vertex& p = v[i];
        const float ex = p.x, ey = -static_cast<float>(p.y), cx = p.cx, cy = -static_cast<float>(p.cy), dx = p.cx1, dy = -static_cast<float>(p.cy1), fx = x, fy = y;
        constexpr int kParts = 8;
        if (p.type == STBTT_vmove) to(sx, sy), x = sx = ex, y = sy = ey;
        else if (p.type == STBTT_vline) to(ex, ey);
        for (int k = 1; k <= kParts && (p.type == STBTT_vcurve || p.type == STBTT_vcubic); k++) {
            const float t = static_cast<float>(k) / kParts, u = 1 - t;
            if (p.type == STBTT_vcurve) to(u * u * fx + 2 * u * t * cx + t * t * ex, u * u * fy + 2 * u * t * cy + t * t * ey);
            else to(u * u * u * fx + 3 * u * u * t * cx + 3 * u * t * t * dx + t * t * t * ex, u * u * u * fy + 3 * u * u * t * cy + 3 * u * t * t * dy + t * t * t * ey);
        }
    }
    if (n) to(sx, sy);
    stbtt_FreeShape(&f.info, v);
    return s;
}
Matrix sized(const ModFont& f, float px) { return {f.unit * px, 0, f.lean ? -kSlant * f.unit * px : 0, f.unit * px, 0, 0}; }

bool letter_of(int n, uint32_t code, float px, ui::FaceLetter* out) {
    const ModFont& f = *g_fonts[static_cast<size_t>(n)];
    const int glyph = stbtt_FindGlyphIndex(&f.info, static_cast<int>(code));
    if (!glyph) return false;
    int wide, left, x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    stbtt_GetGlyphHMetrics(&f.info, glyph, &wide, &left);
    *out = {static_cast<float>(wide) * f.unit * px, 0, 0, 0, 0};
    if (!stbtt_GetGlyphBox(&f.info, glyph, &x0, &y0, &x1, &y1)) return true;
    const float k = f.unit * px, more = f.bold * px / 2 + 0.5f, lean = f.lean ? kSlant * k : 0;
    const float low = lean * static_cast<float>(y0), high = lean * static_cast<float>(y1);
    const float l = static_cast<float>(x0) * k + (low < high ? low : high) - more, r = static_cast<float>(x1) * k + (low < high ? high : low) + more;
    const float t = -static_cast<float>(y1) * k - more, b = -static_cast<float>(y0) * k + more;
    out->x = static_cast<int>(floorf(l)), out->y = static_cast<int>(floorf(t));
    out->w = static_cast<int>(ceilf(r)) - out->x, out->h = static_cast<int>(ceilf(b)) - out->y;
    return true;
}
bool paint_letter(int n, const ui::CellKey& key, uint8_t* blocks) {
    if (!blocks) return true;
    const ModFont& f = *g_fonts[static_cast<size_t>(n)];
    const int edge = static_cast<int>(key.edge), w = key.w + 2 * edge, h = key.h + 2 * edge;
    std::vector<uint32_t> px(static_cast<size_t>(w) * static_cast<size_t>(h));
    Matrix to = sized(f, key.part[1]);
    to.tx = static_cast<float>(edge) - key.part[2], to.ty = static_cast<float>(edge) - key.part[3];
    draw(outline(f, stbtt_FindGlyphIndex(&f.info, static_cast<int>(key.part[0]))), to, Cx{}, w, h, px);
    ui::blocks_by(key, blocks, [&](int x, int y) { return px[static_cast<size_t>(y + edge) * static_cast<size_t>(w) + static_cast<size_t>(x + edge)]; });
    return true;
}
constexpr ui::FaceKind kModFace = {&letter_of, &paint_letter};

const uint8_t* family(const char* name, int* weight) {
    for (const Family400& f : kFamilies) {
        if (strcasecmp(name, f.name)) continue;
        if (!*weight) *weight = f.weight;
        const int want = *weight > f.weight ? *weight : f.weight;
        return want <= 500 ? vp_letters_400 : want <= 600 ? vp_letters_600 : vp_letters_700;
    }
    return nullptr;
}
const uint8_t* file(const char* name) {
    wchar_t wide[kPathMax];
    char local[kPathMax];
    VfsStat there;
    size_t size = 0;
    if (MultiByteToWideChar(CP_UTF8, 0, name, -1, wide, kPathMax) <= 0 || !local_path(wide, local, sizeof local) || !vfs_stat(local, &there) || there.size > kMostFile) return nullptr;
    char* const bytes = vfs_load(local, &size);
    if (bytes && size >= 12 && stbtt_GetNumberOfFonts(reinterpret_cast<const uint8_t*>(bytes)) > 0) return reinterpret_cast<const uint8_t*>(bytes);
    return free(bytes), nullptr;
}

}

int mod_font(const char* name, int weight, bool italic) {
    if (!good_text(name, 400) || weight < 0 || weight > 999) return -1;
    for (const auto& f : g_fonts)
        if (f->name == name && f->weight == weight && f->italic == italic) return ui::font_of_face(f->face);
    if (g_fonts.size() == kMostFonts) return logf("[pictures] createFont %s: 64 fonts are made already", name), -1;
    auto f = std::make_unique<ModFont>(ModFont{name, weight, 0, italic, nullptr, {}, 0, 0, false});
    int want = weight;
    f->bytes = file(name);
    const bool ours = !f->bytes;
    if (ours) f->bytes = family(name, &want);
    if (!f->bytes) return logf("[pictures] createFont %s: no such file, and no family this layer has letters for", name), -1;
    int best = -1, off = 0;
    for (int i = 0; i < stbtt_GetNumberOfFonts(f->bytes); i++) {
        stbtt_fontinfo info;
        if (!stbtt_InitFont(&info, f->bytes, stbtt_GetFontOffsetForIndex(f->bytes, i))) continue;
        const FaceIs is = look(info);
        const int apart = (want ? abs(is.weight - want) : i) + (is.italic != italic ? 1000 : 0);
        if (best >= 0 && apart >= off) continue;
        best = i, off = apart, f->info = info;
        f->bold = want > is.weight + 50 ? static_cast<float>(want - is.weight) * kBolder : 0, f->lean = italic && !is.italic;
    }
    if (best < 0) return logf("[pictures] createFont %s: not a TrueType or OpenType font", name), ours ? void() : free(const_cast<uint8_t*>(f->bytes)), -1;
    f->unit = stbtt_ScaleForMappingEmToPixels(&f->info, 1);
    int up, down, gap;
    stbtt_GetFontVMetrics(&f->info, &up, &down, &gap);
    f->face = ui::face_add(&kModFace, static_cast<int>(g_fonts.size()), static_cast<float>(up) * f->unit, static_cast<float>(-down) * f->unit);
    if (!f->face) return logf("[pictures] createFont %s: no room for another font", name), -1;
    logf("[pictures] createFont %s, %d%s: font %d%s", name, weight, italic ? ", italic" : "", ui::font_of_face(f->face), ours ? " (Selawik stands in for it)" : "");
    g_fonts.push_back(std::move(f));
    return ui::font_of_face(g_fonts.back()->face);
}

}
}
