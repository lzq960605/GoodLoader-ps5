#include "store.h"

#include <string.h>

#include <algorithm>

#include "../../host/ui/bc7.h"

// ViceHook's reader of the PC's stores (MIT) as it is, for its block decoders, its table of levels and its 64-bit names
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wsign-compare"
#include "../../ref/vicehook/src/ttpf.cpp"
#pragma clang diagnostic pop

namespace vp {
namespace pe {
namespace {

constexpr uint32_t kMagic = 0x46505445, kVersion = 624, kMostTextures = 1u << 20, kPage = 4096, kPageMask = 0x1fffff, kPiece = 64u << 10;
constexpr size_t kMostBytes = 32u << 20;
constexpr int kBlock = 16;
enum { kBc1 = 71, kBc3 = 77, kBc4 = 80, kBc7 = 98 };

uint32_t bit(uint32_t v, int n) { return v >> n & 1; }

int block_of(int format) { return format == kBc1 || format == kBc1 + 1 || format == kBc4 ? 8 : 16; }
bool known(int format) { return format == kBc1 || format == kBc1 + 1 || format == kBc3 || format == kBc3 + 1 || format == kBc4 || format == kBc7 || format == kBc7 + 1; }

void alphas(const uint8_t* b, uint8_t out[16]) {  // BC3's and BC4's eight levels
    uint64_t bits = 0;
    memcpy(&bits, b + 2, 6);
    const int a = b[0], c = b[1];
    for (int i = 0; i < 16; i++, bits >>= 3) {
        const int k = static_cast<int>(bits & 7);
        out[i] = static_cast<uint8_t>(k == 0 ? a : k == 1 ? c : a > c ? ((8 - k) * a + (k - 1) * c) / 7 : k == 6 ? 0 : k == 7 ? 255 : ((6 - k) * a + (k - 1) * c) / 5);
    }
}
void to_pixels(const uint8_t* b, int format, uint32_t px[16]) {
    if (format == kBc7 || format == kBc7 + 1) return ttpf::bc7Block(b, px);
    if (format == kBc1 || format == kBc1 + 1) return ttpf::bc1Block(b, px);
    uint8_t a[16];
    alphas(b, a);
    if (format == kBc4) {
        for (int i = 0; i < 16; i++) px[i] = uint32_t{a[i]} << 24 | 0xffffffu;
        return;
    }
    uint8_t colours[8];
    memcpy(colours, b + 8, sizeof colours);
    uint16_t c0, c1;
    memcpy(&c0, colours, 2), memcpy(&c1, colours + 2, 2);
    if (c0 <= c1) {  // here always four colours, which BC1 only has with the larger one first
        memcpy(colours, &c1, 2), memcpy(colours + 2, &c0, 2);
        for (int i = 4; i < 8; i++) colours[i] ^= c0 == c1 ? 0 : 0x55;
        if (c0 == c1) memset(colours + 4, 0, 4);
    }
    ttpf::bc1Block(colours, px);
    for (int i = 0; i < 16; i++) px[i] = (px[i] & 0xffffffu) | uint32_t{a[i]} << 24;
}
uint32_t times_opacity(uint32_t p) {
    const uint32_t a = p >> 24;
    const auto part = [&](int s) { return ((p >> s & 255) * a + 127) / 255 << s; };
    return a << 24 | part(16) | part(8) | part(0);
}

}

uint64_t name64(const char* name) { return ttpf::name64(name); }

void Blocks::read(int bx, int by, uint32_t px[16]) const { ttpf::bc7Block(&bytes[(static_cast<size_t>(by) * static_cast<size_t>(across()) + static_cast<size_t>(bx)) * kBlock], px); }

// The PS5 fills a tile y0 y1 x0 x1, then y and x in turns (blocks of 16 bytes), or x0 y0 y1 x1 x2, then y and x in turns (8 bytes)
uint32_t tile_place(uint32_t bx, uint32_t by, uint32_t across, int block, bool large) {
    const int wide = large ? 6 : 4, tall = large ? 6 : 4, more = block == 8;  // a tile is 2^(wide + more) x 2^tall blocks
    uint32_t in = 0;
    int at = 0;
    if (more) in = bit(bx, 0) | bit(by, 0) << 1 | bit(by, 1) << 2 | bit(bx, 1) << 3 | bit(bx, 2) << 4, at = 5;
    else in = bit(by, 0) | bit(by, 1) << 1 | bit(bx, 0) << 2 | bit(bx, 1) << 3, at = 4;
    for (int k = 2; k < tall; k++) in |= bit(by, k) << at++, in |= bit(bx, k + more) << at++;
    const uint32_t tw = 1u << (wide + more), th = 1u << tall;
    return (by / th * (across / tw) + bx / tw) * tw * th + in;
}

std::string Store::open(Read read, void* user, void (*rest)()) {
    uint32_t head[4];
    if (read(user, 0, head, sizeof head) != sizeof head) return "the store cannot be read";
    if (head[0] != kMagic || head[1] != kVersion || !head[2] || head[2] > kMostTextures) return "not a texture store of the PS5";
    const uint32_t n = head[2];
    std::vector<uint8_t> table(size_t{n} * 24);
    for (size_t at = 0; at < table.size(); at += kPiece) {
        const uint32_t part = static_cast<uint32_t>(std::min<size_t>(kPiece, table.size() - at));
        if (read(user, sizeof head + at, &table[at], part) != part) return "its table cannot be read";
        if (rest) rest();
    }
    std::vector<StoreRow> rows(n);
    uint32_t low = ~0u;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t d[4];
        memcpy(d, &table[size_t{i} * 16], sizeof d);
        rows[i] = {0, d[0], d[1], d[2] & kPageMask};
        memcpy(&rows[i].key, &table[size_t{n} * 16 + size_t{i} * 8], 8);
        low = std::min(low, rows[i].page);
    }
    std::sort(rows.begin(), rows.end(), [](const StoreRow& a, const StoreRow& b) { return a.key < b.key; });
    read_ = read, user_ = user, rows_ = std::move(rows);
    body_ = low ? 0 : (sizeof head + table.size() + head[3] + kPage - 1) / kPage * kPage;
    return "";
}
const StoreRow* Store::find(uint64_t key) const {
    const auto at = std::lower_bound(rows_.begin(), rows_.end(), key, [](const StoreRow& r, uint64_t k) { return r.key < k; });
    return at != rows_.end() && at->key == key ? &*at : nullptr;
}

bool Store::shape(const StoreRow& row, StoreShape* out) const {
    const uint32_t w = (row.d0 & 0x3fff) + 1, h = (row.d0 >> 14 & 0x3fff) + 1, apart = row.d1 & 7, levels = std::max<uint32_t>((row.d0 >> 28) + apart, 1);
    const uint32_t format = row.d1 >> 3 & 0x7f, layers = row.d1 >> 10 & 0x7ff, flat = row.d1 >> 21 & 3, mode = row.d1 >> 24 & 15;
    ttpf::Place p{};
    uint64_t whole = 0;
    if (!known(static_cast<int>(format)) || layers || flat != 1 || mode > 3) return false;
    const int block = block_of(static_cast<int>(format));
    if (!ttpf::mipLevel0(static_cast<unsigned>(block), mode, w, h, levels, apart, &p, &whole) || p.len > kMostBytes) return false;
    *out = {static_cast<int>(w), static_cast<int>(h), static_cast<int>(format), block, mode == 0, p.pw / 4, p.ph / 4, p.ox / 4, p.oy / 4, body_ + uint64_t{row.page} * kPage + p.off, static_cast<size_t>(p.len)};
    return true;
}

void Store::within(uint64_t at, uint64_t size, std::vector<uint64_t>* keys) const {
    for (const StoreRow& r : rows_) {
        StoreShape s;
        if (uint64_t{r.page} * kPage >= at + size || !shape(r, &s)) continue;
        const uint64_t from = s.at - body_;
        if (from < at + size && from + s.bytes > at) keys->push_back(r.key);
    }
}
std::string Store::load(uint64_t key, Blocks* out, void (*rest)(), Read read, void* user) const {
    const StoreRow* const row = find(key);
    StoreShape s;
    if (!row) return "no such picture";
    if (!shape(*row, &s)) return "a picture of a kind that is not read";
    std::vector<uint8_t> raw(s.bytes);
    for (size_t at = 0; at < raw.size(); at += kPiece) {
        const uint32_t part = static_cast<uint32_t>(std::min<size_t>(kPiece, raw.size() - at));
        if (read(user, s.at + at, &raw[at], part) != part) return "the store cannot be read";
        if (rest) rest();
    }
    out->w = s.w, out->h = s.h;
    const uint32_t bw = static_cast<uint32_t>(out->across()), bh = static_cast<uint32_t>(s.h + 3) / 4;
    out->bytes.resize(size_t{bw} * bh * kBlock);
    for (uint32_t y = 0; y < bh; y++) {
        for (uint32_t x = 0; x < bw; x++) {
            const uint8_t* const from = &raw[size_t{tile_place(x + s.left, y + s.top, s.across, s.block, s.large)} * static_cast<size_t>(s.block)];
            uint8_t* const to = &out->bytes[(size_t{y} * bw + x) * kBlock];
            if (s.format == kBc7 || s.format == kBc7 + 1) {
                memcpy(to, from, kBlock);
                continue;
            }
            uint32_t px[16];
            to_pixels(from, s.format, px);
            for (uint32_t& p : px) p = times_opacity(p);
            ui::bc7_encode(px, to);
        }
        if (rest) rest();
    }
    return "";
}

}
}
