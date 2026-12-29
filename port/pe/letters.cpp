#include "letters.h"

#include <math.h>
#include <strings.h>

#include <algorithm>

#include "../../host/ui/drawn.h"

namespace vp {
namespace pe {
namespace {

using namespace gameatlas::detail;

constexpr float kUnits = 20480.f, kTwips = 20.f;
constexpr int kApart = 2, kLargest = 8192;
constexpr float kLargestIcon = 1024.f;

int down(float v) { return static_cast<int>(floorf(v)); }
int up(float v) { return static_cast<int>(ceilf(v)); }

bool read_font(const std::vector<uint8_t>& file, const uint8_t* body, size_t size, LetterFont* out, void (*rest)()) {
    Bits r(body, size, 0);
    r.u16();
    const uint8_t flags = r.u8();
    r.u8();
    const int named = r.u8();
    for (int i = 0; i < named && r.ok; i++)
        if (const char c = static_cast<char>(r.u8())) out->name += c;
    const unsigned count = r.u16();
    const size_t table = r.byte();
    std::vector<uint32_t> starts(count + 1);
    for (uint32_t& at : starts) at = flags & 8 ? r.u32() : r.u16();
    if (!r.ok) return false;
    r = Bits(body, size, table + starts[count]);
    out->letters.resize(count);
    for (unsigned i = 0; i < count; i++) out->letters[i] = {flags & 4 ? uint32_t{r.u16()} : uint32_t{r.u8()}, static_cast<uint32_t>(static_cast<size_t>(body - file.data()) + table + starts[i]), 0, 0, 0, 0, 0};
    if (flags & 0x80) {
        out->up = r.u16() / kUnits, out->down = r.u16() / kUnits, r.u16();
        for (Letter& l : out->letters) l.advance = static_cast<int16_t>(r.u16());
    }
    if (!r.ok) return false;
    for (unsigned i = 0; i < count; i++) {
        Shape s;
        Bits records(body, size, table + starts[i]);
        s.fills.push_back(~0u);
        readRecords(records, 1, false, s);
        if (!records.ok) return false;
        Letter& l = out->letters[i];
        if (!s.segs.empty()) bounds(s), l.x0 = s.x0, l.y0 = s.y0, l.x1 = s.x1, l.y1 = s.y1;
        if (rest) rest();
    }
    std::stable_sort(out->letters.begin(), out->letters.end(), [](const Letter& a, const Letter& b) { return a.code < b.code; });
    return true;
}

// PARTS over a picture of W x H, each shape painted in its own box
template <class Parts> void paint_parts(const Parts& parts, const Matrix& to, int w, int h, std::vector<uint32_t>* out) {
    std::vector<uint32_t> px;
    for (const auto& part : parts) {
        const Shape& s = *part.first;
        const Matrix m = part.second.m.then(to);
        float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
        for (int c = 0; c < 4; c++) {
            float x, y;
            m.apply(c & 1 ? s.x1 : s.x0, c & 2 ? s.y1 : s.y0, &x, &y);
            x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
        }
        const int left = std::max(0, down(x0) - 1), top = std::max(0, down(y0) - 1), right = std::min(w, up(x1) + 1), bottom = std::min(h, up(y1) + 1);
        if (right <= left || bottom <= top) continue;
        const int wide = right - left, high = bottom - top;
        px.assign(static_cast<size_t>(wide) * static_cast<size_t>(high), 0);
        draw(s, m.then(Matrix{1, 0, 0, 1, -static_cast<float>(left), -static_cast<float>(top)}), part.second.cx, wide, high, px);
        for (int y = 0; y < high; y++)
            for (int x = 0; x < wide; x++) {
                const uint32_t p = px[static_cast<size_t>(y) * static_cast<size_t>(wide) + static_cast<size_t>(x)], keep = 255 - (p >> 24);
                uint32_t& under = (*out)[static_cast<size_t>(top + y) * static_cast<size_t>(w) + static_cast<size_t>(left + x)];
                uint32_t sum = 0;
                for (int c = 0; c < 32; c += 8) sum |= std::min<uint32_t>(255, (p >> c & 255) + ((under >> c & 255) * keep + 127) / 255) << c;
                under = p ? sum : under;
            }
    }
}
using Parts = std::vector<std::pair<const Shape*, Placed>>;

struct Canvas {  // the pixels of a cell and its edge
    const ui::CellKey& key;
    int edge, w, h;
    std::vector<uint32_t> px;
    explicit Canvas(const ui::CellKey& k) : key(k), edge(static_cast<int>(k.edge)), w(k.w + 2 * edge), h(k.h + 2 * edge), px(static_cast<size_t>(w) * static_cast<size_t>(h)) {}
    void give(uint8_t* blocks) const {
        ui::blocks_by(key, blocks, [&](int x, int y) { return px[static_cast<size_t>(y + edge) * static_cast<size_t>(w) + static_cast<size_t>(x + edge)]; });
    }
};

}

const Letter* LetterFont::find(uint32_t code) const {
    const auto at = std::lower_bound(letters.begin(), letters.end(), code, [](const Letter& l, uint32_t c) { return l.code < c; });
    return at != letters.end() && at->code == code ? &*at : nullptr;
}

std::string movie_in(ReadArchive read, void* user, uint64_t size, const char* name, std::vector<uint8_t>* out, void (*rest)()) {
    constexpr uint32_t kPiece = 64u << 10, kHead = 128, kApart = 16, kMostMovie = 16u << 20;
    const std::string known_by = std::string(name) + '\0';
    std::vector<uint8_t> piece(kPiece + kHead);
    const auto failed = [&](uint64_t at) { return "it cannot be read at " + std::to_string(at) + " of " + std::to_string(size) + " bytes"; };
    for (uint64_t at = 0; at + kHead <= size;) {
        const uint32_t n = static_cast<uint32_t>(std::min<uint64_t>(size - at, piece.size()));
        if (read(user, at, piece.data(), n) != n) return failed(at);
        uint64_t next = at + kPiece;
        for (uint32_t i = 0; i < kPiece && i + kHead <= n; i += kApart) {
            uint32_t length;
            memcpy(&length, &piece[i + 4], sizeof length);
            if (memcmp(&piece[i], "GFX", 3) || piece[i + 3] < 5 || piece[i + 3] > 64 || length < kHead || length > kMostMovie || length > size - at - i) continue;
            const uint8_t* const head = &piece[i];
            if (std::search(head, head + kHead, known_by.begin(), known_by.end()) == head + kHead) { next = at + (i + length + kApart - 1) / kApart * kApart; break; }
            out->resize(length);
            for (uint32_t got = 0; got < length; got += kPiece) {
                const uint32_t some = std::min(length - got, kPiece);
                if (read(user, at + i + got, &(*out)[got], some) != some) return failed(at + i + got);
                if (rest) rest();
            }
            return "";
        }
        at = next;
        if (rest) rest();
    }
    return "it has no movie " + std::string(name) + " in its " + std::to_string(size) + " bytes";
}

std::string Movies::open(std::vector<uint8_t> letters, const std::vector<uint8_t>& pictures, void (*rest)()) {
    std::string why;
    if (!readMovie(pictures.data(), pictures.size(), shapes, &why)) return "icons: " + why;
    for (const auto& e : shapes.exports) {
        Icon i{e.first.substr(e.first.find_last_of('.') + 1), {}, 1e30f, 1e30f, -1e30f, -1e30f};
        flatten(shapes, e.second, Matrix{}, Cx{}, i.parts);
        for (const auto& part : i.parts)
            for (int c = 0; c < 4; c++) {
                float x, y;
                part.second.m.apply(c & 1 ? part.first->x1 : part.first->x0, c & 2 ? part.first->y1 : part.first->y0, &x, &y);
                i.x0 = std::min(i.x0, x), i.y0 = std::min(i.y0, y), i.x1 = std::max(i.x1, x), i.y1 = std::max(i.y1, y);
            }
        if (i.x1 > i.x0 && i.y1 > i.y0) icons.push_back(std::move(i));
    }
    std::sort(icons.begin(), icons.end(), [](const Icon& a, const Icon& b) { return a.name < b.name; });
    file = std::move(letters);
    if (file.size() < 12 || (memcmp(file.data(), "GFX", 3) && memcmp(file.data(), "FWS", 3))) return "fonts: not an uncompressed GFX or SWF movie";
    Bits r(file.data(), file.size(), 8);
    const int k = r.u(5);
    r.u(k * 4);
    bool bad = false;
    const bool ended = tags(file.data(), file.size(), r.byte() + 4, [&](int code, const uint8_t* body, size_t size) {
        if (code != 75) return true;
        LetterFont f;
        bad = !read_font(file, body, size, &f, rest);
        fonts.push_back(std::move(f));
        return !bad;
    });
    return bad || !ended || fonts.empty() ? "fonts: a letter that does not read" : "";
}

int Movies::font(const char* name) const {
    for (size_t i = 0; name && i < fonts.size(); i++)
        if (!strcasecmp(fonts[i].name.c_str(), name)) return static_cast<int>(i);
    return -1;
}
Shape Movies::outline(const Letter& l) const {
    Shape s;
    Bits records(file.data(), file.size(), l.at);
    s.fills.push_back(~0u);
    readRecords(records, 1, false, s);
    bounds(s);
    return s;
}

bool Movies::box(int font, uint32_t code, float px, ui::FaceLetter* out) const {
    const Letter* const l = fonts[static_cast<size_t>(font)].find(code);
    if (!l) return false;
    const float k = px / kUnits;
    const int x = down(l->x0 * k), y = down(l->y0 * k);
    *out = {l->advance * k, x, y, l->x1 > l->x0 ? up(l->x1 * k) - x : 0, l->x1 > l->x0 ? up(l->y1 * k) - y : 0};
    return true;
}
void Movies::paint(int font, const ui::CellKey& key, uint8_t* blocks) const {
    Canvas c(key);
    if (const Letter* const l = fonts[static_cast<size_t>(font)].find(static_cast<uint32_t>(key.part[0]))) {
        const float k = key.part[1] / kUnits, edge = static_cast<float>(c.edge);
        const Shape s = outline(*l);
        paint_parts(Parts{{&s, Placed{}}}, Matrix{k, 0, 0, k, edge - key.part[2], edge - key.part[3]}, c.w, c.h, &c.px);
    }
    c.give(blocks);
}

namespace {
struct Box { int left, top, w, h; };
Box letter_box(const Letter& l, float em, float spread) {
    if (l.x1 <= l.x0) return {0, 0, 0, 0};
    const float k = em / kUnits;
    const int pad = up(spread), left = down(l.x0 * k) - pad, top = down(l.y0 * k) - pad;
    return {left, top, up(l.x1 * k) + pad - left + 1, up(l.y1 * k) + pad - top + 1};
}
Box icon_box(const Icon& i, float em) {
    const float k = em / 32.f / kTwips;
    const int left = down(i.x0 * k), top = down(i.y0 * k);
    return {left, top, up(i.x1 * k) - left + 1, up(i.y1 * k) - top + 1};
}
}

bool Atlas::make(const Movies& movies, int font, float size, float reach, void (*rest)()) {
    from = &movies, only = font, em = size, spread = reach;
    for (size_t f = 0; f < movies.fonts.size(); f++) {
        first.push_back(static_cast<uint32_t>(spots.size()));
        for (const Letter& l : movies.fonts[f].letters) {
            if (only >= 0 && f != static_cast<size_t>(only)) break;
            const Box b = letter_box(l, em, spread);
            spots.push_back({0, 0, static_cast<uint16_t>(b.w), static_cast<uint16_t>(b.h)});
        }
    }
    first.push_back(static_cast<uint32_t>(spots.size()));
    for (const Icon& i : movies.icons) {
        if (only >= 0 || spread > 0) break;
        const Box b = icon_box(i, em);
        const bool fits = b.w <= kLargestIcon && b.h <= kLargestIcon;
        spots.push_back({0, 0, static_cast<uint16_t>(fits ? b.w : 0), static_cast<uint16_t>(fits ? b.h : 0)});
    }
    if (rest) rest();
    std::vector<uint32_t> order(spots.size());
    for (size_t i = 0; i < order.size(); i++) order[i] = static_cast<uint32_t>(i);
    std::stable_sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return spots[a].h > spots[b].h; });
    for (w = 2048; w <= kLargest; w *= 2) {  // shelves, the tallest first
        int x = 0, y = 0, shelf = 0;
        bool fits = true;
        for (const uint32_t n : order) {
            Spot& s = spots[n];
            if (x + s.w + kApart > w) x = 0, y += shelf, shelf = 0;
            fits = fits && s.w + kApart <= w && y + s.h + kApart <= kLargest;
            if (!fits) break;
            s.x = static_cast<uint16_t>(x + 1), s.y = static_cast<uint16_t>(y + 1);
            x += s.w + kApart, shelf = std::max(shelf, s.h + kApart);
        }
        h = y + shelf;
        if (fits) return true;
        if (rest) rest();
    }
    return false;
}

bool Atlas::letter(int font, uint32_t code, AtlasPlace* out) const {
    if (font < 0 || (only >= 0 && font != only)) return false;
    const LetterFont& f = from->fonts[static_cast<size_t>(font)];
    const Letter* const l = f.find(code);
    if (!l) return false;
    const Spot& s = spots[first[static_cast<size_t>(font)] + static_cast<size_t>(l - f.letters.data())];
    const Box b = letter_box(*l, em, spread);
    *out = {s.x, s.y, s.w, s.h, -static_cast<float>(b.left), -static_cast<float>(b.top), l->advance * em / kUnits};
    return true;
}
bool Atlas::icon(const char* name, AtlasPlace* out) const {
    for (size_t i = 0; name && first.back() + i < spots.size(); i++) {
        const Spot& s = spots[first.back() + i];
        if (from->icons[i].name == name && s.w) return *out = {s.x, s.y, s.w, s.h, 0, 0, 0}, true;
    }
    return false;
}

void Atlas::paint(const ui::CellKey& key, uint8_t* blocks) const {
    Canvas c(key);
    const float sx = key.w / key.part[2], sy = key.h / key.part[3], edge = static_cast<float>(c.edge);
    const float left = key.part[0] - edge / sx, top = key.part[1] - edge / sy, right = key.part[0] + key.part[2] + edge / sx, bottom = key.part[1] + key.part[3] + edge / sy;
    size_t font = 0;
    for (size_t n = 0; n < spots.size(); n++) {
        const Spot& s = spots[n];
        while (font + 1 < first.size() && n >= first[font + 1]) font++;
        if (!s.w || s.x >= right || s.y >= bottom || s.x + s.w <= left || s.y + s.h <= top) continue;
        const bool is_icon = n >= first.back();
        const size_t in = n - first[is_icon ? first.size() - 1 : font];
        const float k = is_icon ? em / 32.f / kTwips : em / kUnits;
        const Box b = is_icon ? icon_box(from->icons[in], em) : letter_box(from->fonts[font].letters[in], em, spread);
        const Matrix to = {k * sx, 0, 0, k * sy, (static_cast<float>(s.x - b.left) - left) * sx, (static_cast<float>(s.y - b.top) - top) * sy};
        if (is_icon) {
            paint_parts(from->icons[in].parts, to, c.w, c.h, &c.px);
        } else {
            const Shape outline = from->outline(from->fonts[font].letters[in]);
            paint_parts(Parts{{&outline, Placed{}}}, to, c.w, c.h, &c.px);
        }
    }
    c.give(blocks);
}

}
}
