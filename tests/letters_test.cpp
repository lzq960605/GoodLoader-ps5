// The game's letters and icons (port/pe/letters): their places are those of ViceHook's own gameAtlas, and what is painted looks like it.
// Needs the two movies of your own copy of the game: AIRBOAT_MOVIES=<folder with gfxfontlib_efigs.gfx and input_icons.gfx>, else it only says so.
//   AIRBOAT_LOOK=<file.ppm> also writes a picture of some of them
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <chrono>

#include "../host/ui/bc7.h"
#include "../port/pe/letters.h"

using namespace vp::pe;
using vp::ui::CellKey;

namespace {

std::vector<uint8_t> load(const std::string& path) {
    std::vector<uint8_t> v;
    if (FILE* const f = fopen(path.c_str(), "rb")) {
        for (int c; (c = fgetc(f)) != EOF;) v.push_back(static_cast<uint8_t>(c));
        fclose(f);
    }
    return v;
}
double ms() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

struct Image {
    int w, h;
    std::vector<uint32_t> px;
    Image(int w_, int h_, uint32_t c) : w(w_), h(h_), px(static_cast<size_t>(w_) * h_, c) {}
    template <class Paint> void put(int x, int y, const CellKey& key, uint32_t tint, Paint paint) {  // as the sprite does: straight colours, over what is there
        const int cw = key.w + 2 * key.edge, ch = key.h + 2 * key.edge, across = (cw + 3) / 4;
        std::vector<uint8_t> blocks(static_cast<size_t>(across) * ((ch + 3) / 4) * 16);
        paint(key, blocks.data());
        for (int v = 0; v < ch; v++)
            for (int u = 0; u < cw; u++) {
                uint32_t p[16];
                vp::ui::bc7_decode(&blocks[static_cast<size_t>(v / 4 * across + u / 4) * 16], p);
                const uint32_t c = p[v % 4 * 4 + u % 4], a = c >> 24;
                const int dx = x + u - key.edge, dy = y + v - key.edge;
                if (dx < 0 || dy < 0 || dx >= w || dy >= h) continue;
                uint32_t& d = px[static_cast<size_t>(dy) * w + dx];
                uint32_t out = 0xff000000u;
                for (int s = 0; s < 24; s += 8) out |= ((c >> s & 255) * (tint >> s & 255) / 255 * a + (d >> s & 255) * (255 - a)) / 255 << s;
                d = out;
            }
    }
    void save(const char* path) const {
        FILE* const f = fopen(path, "wb");
        fprintf(f, "P6 %d %d 255\n", w, h);
        for (const uint32_t p : px) fputc(p >> 16 & 255, f), fputc(p >> 8 & 255, f), fputc(p & 255, f);
        fclose(f);
    }
};

void same_places(const Movies& m, const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, const char* font, float em, float spread) {
    gameatlas::Atlas theirs;
    std::string why;
    assert(gameatlas::build(a, b, em, em / 32.f, theirs, &why, font, spread));
    Atlas ours;
    const double t = ms();
    assert(ours.make(m, m.font(font), em, spread, nullptr));
    printf("atlas %s %.0f: %d x %d (theirs %d x %d), %.2f ms\n", font ? font : "all", em, ours.w, ours.h, theirs.w, theirs.h, ms() - t);
    assert(ours.w == theirs.w && ours.h == theirs.h);
    size_t letters = 0;
    for (const gameatlas::Font& f : theirs.fonts)
        for (const auto& g : f.glyphs) {
            AtlasPlace p;
            assert(ours.letter(m.font(f.name.c_str()), g.first, &p));
            const gameatlas::Place& q = g.second;
            assert(p.x == q.x && p.y == q.y && p.w == q.w && p.h == q.h && fabsf(p.advance - q.advance) < 0.01f);
            if (p.w) assert(p.origin_x == q.originX && p.origin_y == q.originY);
            letters++;
        }
    for (const auto& i : theirs.icons) {
        AtlasPlace p;
        assert(ours.icon(i.first.c_str(), &p) && p.x == i.second.x && p.y == i.second.y && p.w == i.second.w && p.h == i.second.h);
    }
    printf("  %zu letters and %zu icons lie in the same places\n", letters, theirs.icons.size());
    // the same pixels when shown at the atlas' own size, but for the block encoder
    if (spread > 0) return;
    double off = 0, n = 0;
    for (const char c : std::string("AgQ8&")) {
        AtlasPlace p;
        const std::string name = font ? font : "futura_book";
        if (!ours.letter(m.font(name.c_str()), static_cast<uint8_t>(c), &p) || p.w > 500) continue;
        const CellKey key = {1, 0, {float(p.x), float(p.y), float(p.w), float(p.h)}, 0, static_cast<uint16_t>(p.w), static_cast<uint16_t>(p.h), 0, 0};
        std::vector<uint8_t> blocks(static_cast<size_t>((p.w + 3) / 4) * ((p.h + 3) / 4) * 16);
        ours.paint(key, blocks.data());
        for (int y = 0; y < p.h; y++)
            for (int x = 0; x < p.w; x++) {
                uint32_t px[16];
                vp::ui::bc7_decode(&blocks[static_cast<size_t>(y / 4 * ((p.w + 3) / 4) + x / 4) * 16], px);
                off += abs(static_cast<int>(px[y % 4 * 4 + x % 4] >> 24) - static_cast<int>(theirs.px[static_cast<size_t>(p.y + y) * theirs.w + p.x + x] >> 24)), n++;
            }
    }
    printf("  painted letters differ by %.2f of 255 a pixel\n", off / n);
    assert(off / n < 3);
}

}

// movies one after another in an archive, as the game's lie: found by the name in the head, those before it jumped over, none half read
static uint64_t g_read;
static int64_t from_archive(void* archive, uint64_t at, void* out, uint32_t n) {
    const auto& all = *static_cast<const std::vector<uint8_t>*>(archive);
    if (at + n > all.size()) return -1;
    return g_read += n, memcpy(out, &all[at], n), n;
}
static void put_movie(std::vector<uint8_t>* archive, size_t at, uint32_t size, const char* name) {
    if (archive->size() < at + size) archive->resize(at + size, 0x47);
    uint8_t* const p = &(*archive)[at];
    memset(p, static_cast<int>(size & 255), size), memcpy(p, "GFX*", 4), memcpy(p + 4, &size, 4), strcpy(reinterpret_cast<char*>(p) + 34, name);
}
static void movies_in_an_archive() {
    std::vector<uint8_t> archive(70000, 0x47), got;
    put_movie(&archive, 0x20000, 3000000, "gfxfontlib_jefigs"), put_movie(&archive, 0x20000 + 3000000 + 64, 900001, "gfxfontlib_efigs"), put_movie(&archive, archive.size() / 16 * 16 + 16, 28011, "input_icons");
    assert(movie_in(&from_archive, &archive, archive.size(), "gfxfontlib_efigs", &got, nullptr).empty() && got.size() == 900001 && got[900000] == (900001 & 255) && g_read < 1400000);
    assert(movie_in(&from_archive, &archive, archive.size(), "input_icons", &got, nullptr).empty() && got.size() == 28011);
    const std::string none = movie_in(&from_archive, &archive, archive.size(), "gfxfontlib", &got, nullptr), cut = movie_in(&from_archive, &archive, archive.size() + 5, "nothing", &got, nullptr);
    printf("movies: %s / %s\n", none.c_str(), cut.c_str());
    assert(none.find("no movie gfxfontlib ") != std::string::npos && cut.find("cannot be read at") != std::string::npos);
}

int main() {
    movies_in_an_archive();
    const char* const folder = getenv("AIRBOAT_MOVIES");
    const auto a = load(std::string(folder ? folder : "") + "/gfxfontlib_efigs.gfx"), b = load(std::string(folder ? folder : "") + "/input_icons.gfx");
    Movies broken;
    assert(!broken.open(std::vector<uint8_t>(100, 7), std::vector<uint8_t>(100, 9), nullptr).empty());
    if (a.empty() || b.empty()) return puts("letters: no movies here, only the refusal was tested"), 0;
    for (const size_t cut : {size_t{13}, size_t{5000}, a.size() - 7}) {
        Movies half;
        assert(!half.open(std::vector<uint8_t>(a.begin(), a.begin() + static_cast<long>(cut)), b, nullptr).empty());
    }
    Movies m;
    const double t = ms();
    const std::string why = m.open(a, b, nullptr);
    printf("%s%zu fonts, %zu icons in %.1f ms\n", why.c_str(), m.fonts.size(), m.icons.size(), ms() - t);
    assert(why.empty() && m.fonts.size() == 17 && m.icons.size() == 38 && m.font("PRICEDOWN") == m.font("pricedown") && m.font("no") == -1);
    same_places(m, a, b, nullptr, 32, 0);
    same_places(m, a, b, "pricedown", 180, 0);
    same_places(m, a, b, "pricedown", 48, 6);
    same_places(m, a, b, nullptr, 32, 4);
    if (const char* const look = getenv("AIRBOAT_LOOK")) {
        Image out(1100, 760, 0xff335577u);
        int y = 70;
        for (const char* name : {"pricedown", "gta_art_deco_bold", "futura_book", "rage_italic", "bookman_oldstyle_bold"}) {
            float pen = 20;
            const char* s = "Vice City 1986: \xc5\xbb\xc3\xb3\xc5\x82w & \xc3\x91";
            const double t1 = ms();
            while (const uint32_t code = vp::ui::text_code(&s)) {
                vp::ui::FaceLetter l = {28, 0, 0, 0, 0};
                if (m.box(m.font(name), code, 56, &l) && l.w) {
                    const CellKey key = {1, 0, {float(code), 56, float(l.x), float(l.y)}, 0, static_cast<uint16_t>(l.w), static_cast<uint16_t>(l.h), 1, 0};
                    out.put(static_cast<int>(pen) + l.x, y + l.y, key, 0xffffffffu, [&](const CellKey& k, uint8_t* to) { m.paint(m.font(name), k, to); });
                }
                pen += l.advance;
            }
            printf("%s: a line in %.2f ms\n", name, ms() - t1);
            y += 75;
        }
        Atlas all;
        all.make(m, -1, 32, 0, nullptr);
        for (size_t i = 0; i < m.icons.size(); i++) {
            AtlasPlace p;
            assert(all.icon(m.icons[i].name.c_str(), &p));
            const int side = 50;
            const CellKey key = {1, 0, {float(p.x), float(p.y), float(p.w), float(p.h)}, 0, static_cast<uint16_t>(side * p.w / std::max(p.w, p.h)), static_cast<uint16_t>(side * p.h / std::max(p.w, p.h)), 1, 0};
            out.put(20 + static_cast<int>(i % 19) * 56, 400 + static_cast<int>(i / 19) * 60, key, 0xffffffffu, [&](const CellKey& k, uint8_t* to) { all.paint(k, to); });
        }
        const CellKey whole = {1, 0, {0, 0, float(all.w), float(all.h)}, 0, 300, static_cast<uint16_t>(300 * all.h / all.w), 0, 0};
        const double t2 = ms();
        out.put(20, 520, whole, 0xffffffffu, [&](const CellKey& k, uint8_t* to) { all.paint(k, to); });
        printf("the whole atlas at 300 px: %.1f ms\n", ms() - t2);
        out.save(look);
    }
    puts("letters: ok");
}
