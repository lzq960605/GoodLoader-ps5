#include "../../host/core/gamefile.h"
#include "../../host/ui/bc7.h"
#include "../../host/ui/drawn.h"
#include "../../host/ui/paint_part.h"
#include "../dll/game_names.h"
#include "../web/picture.h"
#include "pictures.h"
#include "store.h"
#include "vfs.h"
#include "vicehook.h"

#include <memory>
#include <unordered_map>

// The game's own photos and icons out of its UI store: createTexture's "game-picture:" and "game-preview:", and thumbGet; and createTexture's files that the
// loader has not prepared, because a mod wrote them since the game was started, or made smaller than they are: a part of them is counted in their own pixels
namespace vp {
namespace pe {
namespace {

constexpr char kStorePath[] = "platform:/ttdb/ui/ttdb_ui.ttpf", kPicture[] = "game-picture:", kPreview[] = "game-preview:";
constexpr int kCardWide = 512, kCardHigh = 256, kLongest = 2048, kLargest = 8192, kNone = -1;
constexpr uint32_t kCard = 0xff1b1c25;
constexpr size_t kBudget = 12u << 20, kPlain = 1u << 20;

enum class Look : uint8_t { AsItIs, Solid, Card, Square };  // Solid: without its opacity; Card: in the middle of a dark card; Square: whole, in a square
enum class State : uint8_t { Wanted, There, LetGo, Failed };
struct Photo {
    uint64_t key;
    Look look;
    State state;
    int side, w, id;  // side: of the square; w: as wide as it says it is
    uint32_t used;
    Blocks blocks;
    std::string file;        // of a mod: its picture, not one of the game's
    uint32_t* px = nullptr;  // that picture's pixels, times their opacity

    size_t size() const { return px ? static_cast<size_t>(blocks.w) * static_cast<size_t>(blocks.h) * 4 : blocks.bytes.size(); }
    void let_go() { free(px), px = nullptr, blocks.bytes = {}, state = State::LetGo; }
};
std::vector<std::unique_ptr<Photo>> g_photos;
Store g_store;
GameFile g_file;
std::string g_store_error, g_thumb_error;
bool g_store_wanted, g_store_tried, g_working;
uint32_t g_turn;
size_t g_held;

int64_t read_store(void*, uint64_t at, void* out, uint32_t n) { return gamefile_read(g_file, at, out, n); }
void open_store() {
    g_store_error = gamefile_open(kStorePath, &g_file) ? g_store.open(&read_store, nullptr, &rest_now_and_then) : "the game's picture store cannot be opened";
    g_store_tried = true;
    logf("[pictures] game photos: %s", g_store_error.empty() ? "the store is open" : g_store_error.c_str());
}

uint32_t over(uint32_t p, uint32_t under) {  // straight colours over a solid one
    const uint32_t a = p >> 24;
    uint32_t out = 0xff000000u;
    for (int s = 0; s < 24; s += 8) out |= ((p >> s & 255) * a + (under >> s & 255) * (255 - a) + 127) / 255 << s;
    return out;
}
void solid(Blocks* b) {
    for (size_t i = 0; i < b->bytes.size(); i += 16) {
        if (b->bytes[i] & 15) continue;  // the first four kinds of block have no opacity
        uint32_t px[16];
        const int n = static_cast<int>(i / 16);
        b->read(n % b->across(), n / b->across(), px);
        for (uint32_t& p : px) p |= 0xff000000u;
        ui::bc7_encode(px, &b->bytes[i]);
        rest_now_and_then();
    }
}
void on_card(Blocks* b) {
    Blocks card;
    card.w = kCardWide, card.h = kCardHigh, card.bytes.resize(static_cast<size_t>(kCardWide * kCardHigh));
    const int left = (kCardWide - b->w) / 2, top = (kCardHigh - b->h) / 2;
    uint32_t had[16];
    int which = kNone;
    for (int y = 0; y < kCardHigh; y += 4, rest_now_and_then())
        for (int x = 0; x < kCardWide; x += 4) {
            uint32_t px[16];
            for (int i = 0; i < 16; i++) {
                const int u = x + i % 4 - left, v = y + i / 4 - top;
                px[i] = kCard;
                if (u < 0 || v < 0 || u >= b->w || v >= b->h) continue;
                if (const int n = v / 4 * b->across() + u / 4; n != which) b->read(u / 4, v / 4, had), which = n;
                px[i] = over(had[v % 4 * 4 + u % 4], kCard);
            }
            ui::bc7_encode(px, &card.bytes[static_cast<size_t>(y / 4 * (kCardWide / 4) + x / 4) * 16]);
        }
    *b = std::move(card);
}

void make_room(size_t more) {
    while (g_held + more > kBudget) {
        Photo* oldest = nullptr;
        for (const auto& p : g_photos)
            if (p->state == State::There && (!oldest || p->used < oldest->used)) oldest = p.get();
        if (!oldest) return;
        g_held -= oldest->size(), oldest->let_go();
    }
}
std::string read_file(const std::string& name) {
    constexpr size_t kMostFile = 32u << 20;
    VfsStat there;
    size_t size = 0;
    char* const bytes = vfs_stat(name.c_str(), &there) && there.size <= kMostFile ? vfs_load(name.c_str(), &size) : nullptr;
    const std::string file = bytes ? std::string(bytes, size) : std::string();
    return free(bytes), file;
}
std::string load_file(Photo* p) {
    p->px = web::picture_decode(read_file(p->file), &p->blocks.w, &p->blocks.h, &rest_now_and_then);
    if (!p->px) return "the picture cannot be read";
    for (size_t i = 0; i < p->size() / 4; i++) {  // red first and straight, as in the file
        const uint32_t c = p->px[i], a = c >> 24;
        const auto part = [&](int from) { return ((c >> from & 255) * a + 127) / 255; };
        p->px[i] = a << 24 | part(0) << 16 | part(8) << 8 | part(16);
        if (i % 4096 == 0) rest_now_and_then();
    }
    if (p->size() <= kPlain) return "";
    Blocks& b = p->blocks;  // a large one is kept as blocks, a quarter of its pixels
    b.bytes.resize(static_cast<size_t>(b.across()) * static_cast<size_t>((b.h + 3) / 4) * 16);
    for (int y = 0, n = 0; y < b.h; y += 4, rest_now_and_then())
        for (int x = 0; x < b.w; x += 4, n++) {
            uint32_t px[16];
            for (int i = 0; i < 16; i++) px[i] = p->px[static_cast<size_t>(ui::least(y + i / 4, b.h - 1)) * static_cast<size_t>(b.w) + static_cast<size_t>(ui::least(x + i % 4, b.w - 1))];
            ui::bc7_encode(px, &b.bytes[static_cast<size_t>(n) * 16]);
        }
    return free(p->px), p->px = nullptr, "";
}
void load(Photo* p) {
    const std::string why = p->file.empty() ? g_store.load(p->key, &p->blocks, &rest_now_and_then) : load_file(p);
    if (!why.empty() && p->file.empty()) logf("[pictures] game photo %016llx: %s", static_cast<unsigned long long>(p->key), why.c_str());
    else if (!why.empty()) logf("[pictures] %s: %s", p->file.c_str(), why.c_str());
    if (!why.empty()) return static_cast<void>(p->state = State::Failed);
    if (p->look == Look::Solid) solid(&p->blocks);
    if (p->look == Look::Card) on_card(&p->blocks);
    make_room(p->size());
    g_held += p->size(), p->used = ++g_turn, p->state = State::There;
}
void work() {
    if (g_store_wanted && !g_store_tried) open_store();
    for (size_t i = 0; i < g_photos.size(); i++)
        if (Photo* const p = g_photos[g_photos.size() - 1 - i].get(); p->state == State::Wanted) load(p), i = static_cast<size_t>(-1);  // the newest wish first
    g_working = false;
}
void start() {
    if (!g_working) g_working = host_start_script(&work);
}

bool fit(int n, const ui::DrawnPart& asked, ui::DrawnFit* out) {
    Photo& p = *g_photos[static_cast<size_t>(n)];
    if (p.state == State::Failed) return false;
    ui::CellKey& key = out->key;
    if (key.spread > 0.f && !p.file.empty()) return p.used = ++g_turn, true;  // a distance field is painted as large as it is shown
    const float step = p.look == Look::Square ? 1.f : static_cast<float>(p.blocks.w) / static_cast<float>(p.w);
    float x = asked.part[0] * step, y = asked.part[1] * step, w = asked.part[2] * step, h = asked.part[3] * step, wide = asked.wide, high = asked.high;
    if (p.look == Look::Square) {  // the photo lies in the middle of its square: what of it the part shows, and where
        const float k = static_cast<float>(p.blocks.w > p.blocks.h ? p.blocks.w : p.blocks.h) / static_cast<float>(p.side);
        const float ox = (static_cast<float>(p.side) * k - static_cast<float>(p.blocks.w)) / 2, oy = (static_cast<float>(p.side) * k - static_cast<float>(p.blocks.h)) / 2;
        const float x0 = x * k - ox, y0 = y * k - oy, x1 = x0 + w * k, y1 = y0 + h * k;
        const float l = ui::within(x0, 0, static_cast<float>(p.blocks.w)), t = ui::within(y0, 0, static_cast<float>(p.blocks.h));
        const float r = ui::within(x1, 0, static_cast<float>(p.blocks.w)), b = ui::within(y1, 0, static_cast<float>(p.blocks.h));
        if (r - l < 1.f || b - t < 1.f) return false;
        out->x = (l - x0) / (x1 - x0), out->y = (t - y0) / (y1 - y0), out->w = (r - l) / (x1 - x0), out->h = (b - t) / (y1 - y0);
        wide *= out->w, high *= out->h, x = l, y = t, w = r - l, h = b - t;
    }
    key.part[0] = x, key.part[1] = y, key.part[2] = w, key.part[3] = h, key.spread = 0, key.edge = 0;
    const float most = ui::kCellMost, whole_w = ui::within(w, 1, most), whole_h = ui::within(h, 1, most);
    const bool enough = wide >= w / 2 && high >= h / 2;  // at most halved by the console itself, which takes the mean of four
    key.w = static_cast<uint16_t>(enough || wide > whole_w ? whole_w : wide < 1.f ? 1.f : wide);
    key.h = static_cast<uint16_t>(enough || high > whole_h ? whole_h : high < 1.f ? 1.f : high);
    p.used = ++g_turn;
    return true;
}
bool paint(int n, const ui::CellKey& key, uint8_t* blocks) {
    Photo& p = *g_photos[static_cast<size_t>(n)];
    if (p.state == State::LetGo) p.state = State::Wanted;
    if (p.state == State::Wanted) start();
    if (p.state != State::There || !blocks) return p.state == State::There;
    const Blocks& b = p.blocks;
    if (p.px) return ui::paint_part(key, blocks, b.w, b.h, 1.f, [&](int u, int v) { return p.px[static_cast<size_t>(v) * static_cast<size_t>(b.w) + static_cast<size_t>(u)]; }), true;
    const int x = static_cast<int>(key.part[0]), y = static_cast<int>(key.part[1]);
    const auto whole = [](float v) { return v == static_cast<float>(static_cast<int>(v)); };
    if (!key.light && key.spread <= 0.f && whole(key.part[0]) && whole(key.part[1]) && x % 4 == 0 && y % 4 == 0 && static_cast<float>(key.w) == key.part[2] && static_cast<float>(key.h) == key.part[3]) {
        const size_t across = static_cast<size_t>(key.w + 3) / 4 * 16;
        for (int v = 0; v < (key.h + 3) / 4; v++) memcpy(blocks + static_cast<size_t>(v) * across, &b.bytes[static_cast<size_t>((y / 4 + v) * b.across() + x / 4) * 16], across);
        return true;
    }
    const int left = x / 4, top = y / 4, right = ui::least(b.across(), static_cast<int>(key.part[0] + key.part[2]) / 4 + 1), bottom = ui::least((b.h + 3) / 4, static_cast<int>(key.part[1] + key.part[3]) / 4 + 1);
    const size_t across = static_cast<size_t>(right - left) * 4;
    std::vector<uint32_t> px(across * static_cast<size_t>(bottom - top) * 4);
    for (int v = top; v < bottom; v++)
        for (int u = left; u < right; u++) {
            uint32_t some[16];
            b.read(u, v, some);
            for (int i = 0; i < 16; i++) {
                const uint32_t a = some[i] >> 24, c = some[i];
                px[static_cast<size_t>((v - top) * 4 + i / 4) * across + static_cast<size_t>((u - left) * 4 + i % 4)] =
                    a << 24 | ((c >> 16 & 255) * a + 127) / 255 << 16 | ((c >> 8 & 255) * a + 127) / 255 << 8 | ((c & 255) * a + 127) / 255;
            }
        }
    ui::paint_part(key, blocks, b.w, b.h, 1.f, [&](int u, int v) {
        const size_t at = static_cast<size_t>(ui::least(v, bottom * 4 - 1) - top * 4) * across + static_cast<size_t>(ui::least(u, right * 4 - 1) - left * 4);
        return px[at];
    });
    return true;
}
constexpr ui::DrawnKind kPhoto = {&fit, &paint};

// kStillMaking while the store opens; -1: no such picture, WHY says so
int photo(uint64_t key, Look look, int side, bool wait, std::string* why) {
    if (!g_store_tried) return g_store_wanted = true, start(), kStillMaking;
    const StoreRow* const row = g_store.ready() ? g_store.find(key) : nullptr;
    StoreShape s;
    if (!g_store.ready()) return *why = g_store_error, kNone;
    if (!row || !g_store.shape(*row, &s)) return *why = row ? "the game's picture of it is of a kind that is not read" : "the game has no picture of it", kNone;
    if (look == Look::Card && (s.w > kCardWide || s.h > kCardHigh)) return *why = "the picture is larger than a card", kNone;
    for (const auto& p : g_photos) {
        if (p->key != key || p->look != look || p->side != side) continue;
        if (p->state == State::Failed) return *why = "the picture could not be read", kNone;
        return wait && p->state == State::Wanted ? start(), kStillMaking : p->id;
    }
    int w = look == Look::Card ? kCardWide : look == Look::Square ? side : s.w, h = look == Look::Card ? kCardHigh : look == Look::Square ? side : s.h;
    while (look == Look::AsItIs && (w > kLongest || h > kLongest)) w /= 2, h /= 2;
    const int id = ui::drawn_add(&kPhoto, static_cast<int>(g_photos.size()), w, h);
    if (id < 0) return *why = "too many pictures", kNone;
    g_photos.push_back(std::make_unique<Photo>(Photo{key, look, State::Wanted, side, w, id, 0, {}, {}}));
    Blocks& b = g_photos.back()->blocks;
    b.w = look == Look::Card ? kCardWide : s.w, b.h = look == Look::Card ? kCardHigh : s.h;
    return start(), wait ? kStillMaking : id;
}

bool hex_key(const char* s, size_t letters, uint64_t* out) {
    *out = 0;
    for (size_t i = 0; i < letters; i++) {
        const char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
        *out = *out << 4 | static_cast<uint64_t>(c <= '9' ? c - '0' : c - 'a' + 10);
    }
    return !s[letters];
}
uint64_t vehicle_picture(uint64_t model) {
    for (const char *n = vehicle_names(), *end; *n; n = end + 1) {
        end = strchr(n, '\n');
        const std::string name(n, end);
        if (name64(name.c_str()) != model) continue;
        const char* const odd = odd_picture(name.c_str());
        return name64(("GRID_SML_L_VEH_" + (odd ? std::string(odd) : name)).c_str());
    }
    return 0;
}

int thumb_get(const char* kind, const char* key, int size) {
    constexpr int kLeast = 16, kMost = 1024;
    std::string why;
    uint64_t number = 0, picture = 0;
    const size_t letters = key ? text_size(key, 16) : 0;
    const bool vehicle = kind && !strcmp(kind, "vehicle"), ped = kind && !strcmp(kind, "ped");
    if (!vehicle && !ped && (!kind || strcmp(kind, "weapon"))) why = "no pictures of that kind (vehicle, weapon and ped so far)";  // so also on the PC
    else if ((letters != 8 && letters != 16) || !hex_key(key, letters, &number)) why = "a key is 8 or 16 lower-case hex digits, as catalogGet gives it";
    else if (size < kLeast || size > kMost) why = "a size is 16 to 1024 pixels";
    else picture = vehicle ? vehicle_picture(number) : ped ? thing_picture(number) : letters == 8 ? item_picture(static_cast<uint32_t>(number)) : 0;
    const int id = why.empty() && picture ? photo(picture, Look::Square, size, true, &why) : kNone;
    if (id == kNone) g_thumb_error = std::string(kind ? kind : "(none)") + " " + (key ? std::string(key, letters) : "(none)") + ": " + (why.empty() ? ped ? "the game has pictures of its animals only" : "the game has no picture of it" : why);
    return id;
}
int thumb_error(char* out, int cap) { return give_text(g_thumb_error.c_str(), out, cap); }

const Row kRows[] = {VP_ROW_AS("thumbGet", thumb_get), VP_ROW_AS("thumbGetError", thumb_error)};
}

int file_picture(const char* name, int packed) {
    static std::unordered_map<int, int> answers;  // for packed ones: some mods open their pictures in every frame
    static size_t ahead;
    if (const auto it = answers.find(packed); it != answers.end()) return it->second;
    int id = kNone, w = 0, h = 0;
    uint16_t packed_w = 0, packed_h = 0;
    for (const auto& p : g_photos)
        if (p->file == name) id = p->id;
    if (id == kNone && web::picture_size(read_file(name), &w, &h) && w > 0 && h > 0 && w <= kLargest && h <= kLargest &&
        !(packed >= 0 && ui::image_size(packed, &packed_w, &packed_h) && packed_w == w && packed_h == h) && (id = ui::drawn_add(&kPhoto, static_cast<int>(g_photos.size()), w, h)) >= 0) {
        ahead += static_cast<size_t>(w) * static_cast<size_t>(h) * 4;  // what there is room for is read now, the rest when it is drawn
        g_photos.push_back(std::make_unique<Photo>(Photo{0, Look::AsItIs, ahead <= kBudget ? State::Wanted : State::LetGo, 0, w, id, 0, {}, name}));
        g_photos.back()->blocks.w = w, g_photos.back()->blocks.h = h;
        start();
    }
    if (id < 0) id = packed;
    if (packed >= 0) answers[packed] = id;
    return id;
}
void file_picture_release(int id) {
    for (const auto& p : g_photos) {
        if (p->id != id || p->file.empty() || p->state == State::Wanted) continue;
        if (p->state == State::There) g_held -= p->size();
        p->let_go();
        int w = 0, h = 0;
        if (web::picture_size(read_file(p->file), &w, &h)) p->w = p->blocks.w = w, p->blocks.h = h;  // the mod may have written another one
        ui::drawn_changed(id, p->w, p->blocks.h);
    }
}
const Store* picture_store() {
    if (!g_store_tried) g_store_wanted = true, start();
    return g_store_tried && g_store.ready() ? &g_store : nullptr;
}
bool picture_store_read(uint64_t at, void* out, uint32_t n) { return read_store(nullptr, at, out, n) == n; }
bool game_picture(const char* path, int* id) {
    constexpr size_t kLongestName = 200;
    const bool picture = !strncmp(path, kPicture, sizeof kPicture - 1), preview = !strncmp(path, kPreview, sizeof kPreview - 1);
    if (!picture && !preview) return false;
    const char* const name = path + (picture ? sizeof kPicture : sizeof kPreview) - 1;
    uint64_t key = 0;
    std::string why = "a request that is not understood";
    *id = kNone;
    if (picture && *name == '#') {
        if (!hex_key(name + 1, 16, &key)) key = 0;
    } else if (picture) {
        if (good_text(name, kLongestName)) key = name64(name);
    } else if ((*name != 'v' && *name != 'i') || name[1] != '/' || !hex_key(name + 2, 16, &key)) {
        key = 0;
    }
    if (key) *id = photo(key, picture ? Look::AsItIs : *name == 'v' ? Look::Solid : Look::Card, 0, false, &why);
    static int told;
    if (*id == kNone && told < 40) told++, logf("[pictures] %s: %s", path, why.c_str());
    return true;
}
const Family kPhotoFamily = {table_of(kRows), nullptr, nullptr};

}
}
