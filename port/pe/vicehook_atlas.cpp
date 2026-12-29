#include "../../host/core/gamefile.h"
#include "../../host/ui/drawn.h"
#include "letters.h"
#include "pictures.h"
#include "vicehook.h"

#include <memory>

namespace vp {
namespace pe {
namespace {

constexpr float kEm = 32.f, kLeastEm = 8.f, kMostEm = 512.f;

struct Entry {
    std::string font;  // "": every font and the icons
    float em, spread;
    int state, texture;  // state: 0 being made, 1 ready, -1 failed
    Atlas atlas;
    std::string error;
};
std::vector<std::unique_ptr<Entry>> g_entries;
Movies g_movies;
std::vector<int> g_faces;
int g_state;  // of the movies: 0 not there yet, 1 read, -1 failed
std::string g_error;
bool g_working;

// The movies are not to be had from the game's store of them: once they are loaded it puts away the tables of the archives they came from
std::string read_movie(const char* archive, const char* name, std::vector<uint8_t>* out) {
    const std::string path = std::string("platform:/data/ui/scaleform/") + archive + ".rpf";
    GameFile file;
    uint64_t size;
    if (!gamefile_archive(path.c_str(), &file, &size)) return path + " cannot be opened";
    const std::string why = movie_in([](void* from, uint64_t at, void* to, uint32_t n) { return gamefile_read(*static_cast<GameFile*>(from), at, to, n); }, &file, size, name, out, &rest_now_and_then);
    gamefile_close(&file);
    return why.empty() ? why : path + ": " + why;
}

bool paint_letter(int font, const ui::CellKey& key, uint8_t* blocks) { return !blocks || (g_movies.paint(font, key, blocks), true); }
bool letter_of(int font, uint32_t code, float px, ui::FaceLetter* out) { return g_movies.box(font, code, px, out); }
constexpr ui::FaceKind kGameFace = {&letter_of, &paint_letter};
bool paint_atlas(int entry, const ui::CellKey& key, uint8_t* blocks) { return !blocks || (g_entries[static_cast<size_t>(entry)]->atlas.paint(key, blocks), true); }
constexpr ui::DrawnKind kAtlas = {nullptr, &paint_atlas};

void read_movies() {
    std::vector<uint8_t> fonts, icons;
    g_error = read_movie("scaleform_fontlib", "gfxfontlib_efigs", &fonts);
    if (g_error.empty()) g_error = read_movie("scaleform_platform_ps5", "input_icons", &icons);
    if (g_error.empty()) g_error = g_movies.open(std::move(fonts), icons, &rest_now_and_then);
    if (!g_error.empty()) return logf("[pictures] game letters: %s", g_error.c_str()), static_cast<void>(g_state = -1);
    size_t letters = 0;
    for (size_t i = 0; i < g_movies.fonts.size(); i++) {
        const LetterFont& f = g_movies.fonts[i];
        g_faces.push_back(ui::face_add(&kGameFace, static_cast<int>(i), f.up, f.down)), letters += f.letters.size();
    }
    logf("[pictures] game letters: %u fonts, %u letters, %u icons", static_cast<unsigned>(g_movies.fonts.size()), static_cast<unsigned>(letters), static_cast<unsigned>(g_movies.icons.size()));
    g_state = 1;
}

void make(size_t n) {
    Entry& e = *g_entries[n];
    const int font = e.font.empty() ? -1 : g_movies.font(e.font.c_str());
    if (g_state < 0) e.error = g_error;
    else if (!e.font.empty() && font < 0) e.error = "no font " + e.font + " in the game's font movie";
    else if (!e.atlas.make(g_movies, font, e.em, e.spread, &rest_now_and_then)) e.error = "the picture would be over 8192 x 8192 pixels";
    else if ((e.texture = ui::drawn_add(&kAtlas, static_cast<int>(n), e.atlas.w, e.atlas.h)) < 0) e.error = "the picture couldn't be made a texture";
    e.state = e.error.empty() ? 1 : -1;
    if (e.state < 0 && g_state > 0) logf("[pictures] gameAtlas: %s", e.error.c_str());
}
void work() {
    if (!g_state) read_movies();
    for (size_t n = 0; n < g_entries.size(); n++)
        if (!g_entries[n]->state) make(n), rest_now_and_then();
    g_working = false;
}
void start() {
    if (!g_working) g_working = host_start_script(&work);
}

Entry* entry(const char* font, float em, float spread) {
    if (!(em >= kLeastEm && em <= kMostEm)) return nullptr;
    std::string name = font && text_size(font, 100) <= 100 ? font : "";
    for (char& c : name) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    Entry* found = nullptr;
    for (const auto& e : g_entries)
        if (e->font == name && e->em == em && e->spread == spread) found = e.get();
    if (!found) g_entries.push_back(std::make_unique<Entry>(Entry{name, em, spread, 0, -1, {}, {}})), found = g_entries.back().get();
    if (!found->state) start();
    return found;
}
Entry* whole() { return entry(nullptr, kEm, 0); }
Entry* field(const char* font) { return font && *font ? entry(font, 48.f, 6.f) : entry(nullptr, kEm, 4.f); }

int state_of(const Entry* e, int* texture, int* w, int* h, float* em) {
    if (!e || e->state != 1) return e ? e->state : -1;
    if (texture) *texture = e->texture;
    if (w) *w = e->atlas.w;
    if (h) *h = e->atlas.h;
    if (em) *em = e->em;
    return 1;
}
int why(const Entry* e, char* out, int cap) {
    if (!e) return give_text("the size is out of range (8 to 512 pixels to the em)", out, cap), -1;
    return e->state == -1 ? give_text(e->error.c_str(), out, cap) : 0;
}
int place(bool there, const AtlasPlace& p, AtlasPlace* out) { return there && out ? *out = p, 1 : there; }
int letter_in(const Entry* e, const char* font, uint32_t code, AtlasPlace* out) {
    AtlasPlace p;
    return e && e->state == 1 && font && place(e->atlas.letter(g_movies.font(font), code, &p), p, out);
}
int icon_in(const Entry* e, const char* name, AtlasPlace* out) {
    AtlasPlace p;
    return e && e->state == 1 && name && place(e->atlas.icon(name, &p), p, out);
}

int atlas(int* texture, int* w, int* h, float* em) { return state_of(whole(), texture, w, h, em); }
int atlas_error(char* out, int cap) { return why(whole(), out, cap); }
int atlas_font(int index, char* name, int cap, float* ascent, float* descent) {
    const Entry* const e = whole();
    if (e->state != 1 || index < 0 || index >= static_cast<int>(g_movies.fonts.size())) return 0;
    const LetterFont& f = g_movies.fonts[static_cast<size_t>(index)];
    give_text(f.name.c_str(), name, cap);
    if (ascent) *ascent = f.up * e->em;
    if (descent) *descent = f.down * e->em;
    return 1;
}
int atlas_glyph(const char* font, uint32_t code, AtlasPlace* out) { return letter_in(whole(), font, code, out); }
int atlas_icon(const char* name, AtlasPlace* out) { return icon_in(whole(), name, out); }
int atlas_icon_name(int index, char* name, int cap) {
    if (whole()->state != 1 || index < 0 || index >= static_cast<int>(g_movies.icons.size()) || !name || cap <= 0) return 0;
    return give_text(g_movies.icons[static_cast<size_t>(index)].name.c_str(), name, cap), 1;
}
int atlas_at(const char* font, float em, int* texture, int* w, int* h) { return state_of(entry(font, em, 0), texture, w, h, nullptr); }
int atlas_at_error(const char* font, float em, char* out, int cap) { return why(entry(font, em, 0), out, cap); }
int atlas_at_glyph(const char* in, float em, const char* font, uint32_t code, AtlasPlace* out) { return letter_in(entry(in, em, 0), font, code, out); }
int atlas_at_icon(float em, const char* name, AtlasPlace* out) { return icon_in(entry(nullptr, em, 0), name, out); }
int atlas_sdf(const char* font, int* texture, int* w, int* h, float* em, float* spread) {
    const Entry* const e = field(font);
    const int state = state_of(e, texture, w, h, em);
    if (state == 1 && spread) *spread = e->spread;
    return state;
}
int atlas_sdf_error(const char* font, char* out, int cap) { return why(field(font), out, cap); }
int atlas_sdf_glyph(const char* in, const char* font, uint32_t code, AtlasPlace* out) { return letter_in(field(in), font, code, out); }

const Row kRows[] = {
    VP_ROW_AS("gameAtlas", atlas), VP_ROW_AS("gameAtlasError", atlas_error), VP_ROW_AS("gameAtlasFont", atlas_font), VP_ROW_AS("gameAtlasGlyph", atlas_glyph),
    VP_ROW_AS("gameAtlasIcon", atlas_icon), VP_ROW_AS("gameAtlasIconName", atlas_icon_name), VP_ROW_AS("gameAtlasAt", atlas_at), VP_ROW_AS("gameAtlasAtError", atlas_at_error),
    VP_ROW_AS("gameAtlasAtGlyph", atlas_at_glyph), VP_ROW_AS("gameAtlasAtIcon", atlas_at_icon), VP_ROW_AS("gameAtlasSdf", atlas_sdf),
    VP_ROW_AS("gameAtlasSdfError", atlas_sdf_error), VP_ROW_AS("gameAtlasSdfGlyph", atlas_sdf_glyph),
};
}

int game_face(const char* font) {
    if (!g_state) return start(), 0;
    const int n = g_state > 0 ? g_movies.font(font) : -1;
    return n < 0 ? -1 : g_faces[static_cast<size_t>(n)];
}
void rest_now_and_then() {
    constexpr uint64_t kSlice = 3'000'000;
    static uint64_t since;
    if (__builtin_ia32_rdtsc() - since < kSlice) return;
    host_wait(0);
    since = __builtin_ia32_rdtsc();
}

const Family kAtlasFamily = {table_of(kRows), nullptr, nullptr};

}
}
