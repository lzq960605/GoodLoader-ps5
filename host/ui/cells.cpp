#include "cells.h"

#include <string.h>

#include "bc7.h"
#include "texobj.h"

namespace vp {
namespace ui {
namespace {

constexpr uint32_t kBlock = 16, kRow = 16;
constexpr uint64_t kRest = 4, kSettle = 2;
constexpr int kCells = 2048, kIndex = 2 * kCells, kMovesAFrame = 48;
constexpr uint32_t kColumn = 8, kColumns = kCellSide / kColumn;
constexpr size_t kStage = static_cast<size_t>(kCellMost / 4 + 1) * (kCellMost / 4 + 1) * kBlock;

struct Place { uint16_t x, y; int8_t sheet; };
struct Cell { CellKey key; Place at, was; uint64_t used, from, moved; };  // from: the frame it may be shown from; moved: the one it is shown from AT, until then from WAS
struct Sheet { SpriteTex tex; uint8_t* pixels; uint16_t full[kColumns]; uint64_t used; };  // full: how far down each column is taken

Sheet g_sheets[kCellSheets];
Cell* g_cells;
int g_count, g_now, g_moves;
int16_t g_index[kIndex];
uint8_t* g_stage;
uint64_t g_draw;
void* (*g_take)(size_t);
TexLookup g_lookup;
CellStats g_stats;

uint32_t hash_of(const CellKey& key) {
    uint32_t words[sizeof key / 4], h = 2166136261u;
    memcpy(words, &key, sizeof words);
    for (const uint32_t w : words) h = (h ^ w) * 16777619u, h ^= h >> 15;
    return h;
}
int16_t& index_of(const CellKey& key) {
    uint32_t i = hash_of(key) % kIndex;
    while (g_index[i] && memcmp(&g_cells[g_index[i] - 1].key, &key, sizeof key)) i = (i + 1) % kIndex;
    return g_index[i];
}
Cell* find(const CellKey& key) {  // what stayed on the other sheet and was not on the screen since counts as gone: used again, it would keep that sheet from ever being emptied
    const int n = index_of(key);
    Cell* const c = n ? &g_cells[n - 1] : nullptr;
    return c && (c->at.sheet == g_now || c->used + kRest > g_draw) ? c : nullptr;
}
void index_all() {
    memset(g_index, 0, sizeof g_index);
    for (int i = 0; i < g_count; i++) index_of(g_cells[i].key) = static_cast<int16_t>(i + 1);
}

void wipe(int sheet) {
    memset(g_sheets[sheet].full, 0, sizeof g_sheets[sheet].full);
    int n = 0;
    for (int i = 0; i < g_count; i++)
        if (g_cells[i].at.sheet != sheet) g_cells[n++] = g_cells[i];
    g_count = n;
    index_all();
}

bool room_on(Sheet& s, uint32_t w, uint32_t h, uint16_t* x, uint16_t* y) {  // the highest place that is wide enough
    const uint32_t n = (w + kColumn - 1) / kColumn;
    uint32_t best = kCellSide, at = 0;
    for (uint32_t c = 0; c + n <= kColumns; c++) {
        uint32_t top = 0;
        for (uint32_t i = 0; i < n && top < best; i++) top = s.full[c + i] > top ? s.full[c + i] : top;
        if (top < best) best = top, at = c;
    }
    if (best + h > kCellSide) return false;
    for (uint32_t i = 0; i < n; i++) s.full[at + i] = static_cast<uint16_t>(best + h);
    return *x = static_cast<uint16_t>(at * kColumn), *y = static_cast<uint16_t>(best), true;
}
bool find_room(uint32_t w, uint32_t h, uint16_t* x, uint16_t* y) {
    if (g_count < kCells && room_on(g_sheets[g_now], w, h, x, y)) return true;
    const int other = 1 - g_now;
    if (g_draw - g_sheets[other].used < kRest && g_sheets[other].used) return g_stats.full++, false;
    wipe(other);
    g_now = other, g_stats.turns++;
    return g_count < kCells && room_on(g_sheets[g_now], w, h, x, y);
}

uint8_t* pixels_of(Sheet& s) {
    if (s.pixels) return s.pixels;
    const uint64_t obj = g_lookup && sprite_tex_set(s.tex) ? g_lookup(s.tex.dict, s.tex.tex) : 0;
    return s.pixels = obj ? reinterpret_cast<uint8_t*>(bc7_pixels(obj, kCellSide)) : nullptr;
}

uint32_t blocks_wide(const CellKey& key) { return (key.w + 2 * key.edge + 3) / 4; }
uint32_t blocks_high(const CellKey& key) { return (key.h + 2 * key.edge + 3) / 4; }
uint8_t* block_of(const Place& p, uint32_t bx, uint32_t by) { return g_sheets[p.sheet].pixels + block16_offset(p.x / 4u + bx, p.y / 4u + by, kCellSide); }
bool room_for(const CellKey& key, Place* out) {
    if (!find_room(blocks_wide(key) * 4, (key.h + 2 * key.edge + kRow - 1) / kRow * kRow, &out->x, &out->y) || !pixels_of(g_sheets[g_now])) return false;
    return out->sheet = static_cast<int8_t>(g_now), true;
}
Cell* add(const CellKey& key, const Place& at, uint64_t from) {
    int16_t& n = index_of(key);
    if (!n) n = static_cast<int16_t>(++g_count);
    return &(g_cells[n - 1] = {key, at, at, g_draw, from, 0});
}
void put_row(const Cell& c, uint32_t by, const uint8_t* blocks) {
    const uint32_t bw = blocks_wide(c.key);
    for (uint32_t bx = 0; bx < bw; bx++) memcpy(block_of(c.at, bx, by), blocks + bx * kBlock, kBlock);
    if (by % 4 == 3 || by + 1 == blocks_high(c.key))
        for (uint32_t bx = 0; bx < bw; bx++) tex_line(block_of(c.at, bx, by & ~3u));  // one line of memory holds 4 x 4 of them
}

bool make(const CellKey& key, CellPaint paint, int user) {
    if (!key.w || !key.h || key.w > kCellMost || key.h > kCellMost || !paint(user, key, nullptr)) return false;
    if (!g_stage) {
        uint8_t* const block = static_cast<uint8_t*>(g_take(kStage + kBlock));
        if (!block) return false;
        g_stage = block + (kBlock - reinterpret_cast<uint64_t>(block) % kBlock) % kBlock;
    }
    Place at;
    if (!room_for(key, &at) || !paint(user, key, g_stage)) return false;
    const Cell* const c = add(key, at, 0);
    for (uint32_t by = 0; by < blocks_high(key); by++) put_row(*c, by, g_stage + by * blocks_wide(key) * kBlock);
    tex_fence();
    return g_stats.made++, true;
}
void move(Cell* c) {  // to the sheet that is being filled, as it is
    Place to;
    if (!room_for(c->key, &to)) return;
    c->was = c->at, c->at = to, c->moved = g_draw + kSettle;
    uint8_t row[(kCellMost / 4 + 1) * kBlock];
    for (uint32_t by = 0; by < blocks_high(c->key); by++) {
        for (uint32_t bx = 0; bx < blocks_wide(c->key); bx++) memcpy(row + bx * kBlock, block_of(c->was, bx, by), kBlock);
        put_row(*c, by, row);
    }
    tex_fence();
    g_stats.moved++;
}
void give(Cell* c, ImagePart* out) {
    g_sheets[c->at.sheet].used = c->used = g_draw;  // before it moves: its old sheet must not be emptied for that
    if (c->at.sheet != g_now && g_moves > 0) g_moves--, move(c);
    const Place& at = c->moved > g_draw ? c->was : c->at;
    Sheet& s = g_sheets[at.sheet];
    s.used = g_draw;
    const float side = kCellSide, in = c->key.edge ? 0.f : 0.5f, left = static_cast<float>(at.x + c->key.edge), top = static_cast<float>(at.y + c->key.edge);
    *out = {s.tex, {(left + in) / side, (top + in) / side, (left + c->key.w - in) / side, (top + c->key.h - in) / side}, 0.f, 0.f, 1.f, 1.f, 1.f};
}

}

void cells_install(const SpriteTex tex[kCellSheets], void* (*take)(size_t)) {
    if (g_cells) return;
    g_take = take;
    g_cells = static_cast<Cell*>(take(sizeof(Cell) * kCells));
    for (int i = 0; i < kCellSheets; i++) g_sheets[i].tex = tex[i];
}
bool cells_ready() { return g_cells != nullptr; }

void cells_frame(TexLookup lookup) { g_draw++, g_lookup = lookup, g_moves = kMovesAFrame; }

bool cell_take(const CellKey& key, CellPaint paint, int user, ImagePart* out) {
    if (!g_cells) return false;
    if (!find(key)) make(key, paint, user);
    Cell* const c = find(key);
    return c && (give(c, out), true);
}

bool cell_begin(const CellKey& key) {
    Place at;
    if (!g_cells || !key.w || !key.h || key.w > kCellMost || key.h > kCellMost || find(key) || !room_for(key, &at)) return false;
    return add(key, at, ~0ull), true;
}
bool cell_put(const CellKey& key, uint32_t row, const uint8_t* blocks) {
    const Cell* const c = g_cells ? find(key) : nullptr;
    return c && (put_row(*c, row, blocks), true);
}
void cell_done(const CellKey& key) {
    tex_fence();
    if (Cell* const c = find(key)) c->from = g_draw + kSettle, g_stats.made++;
}
CellIs cell_look(const CellKey& key, ImagePart* out) {
    Cell* const c = g_cells ? find(key) : nullptr;
    if (!c) return CellIs::Missing;
    if (c->from > g_draw) return g_sheets[c->at.sheet].used = c->used = g_draw, CellIs::Coming;
    return give(c, out), CellIs::There;
}
bool cell_flat(const ImagePart& part, uint8_t* out, int most, int* w, int* h, uint32_t* rgb) {
    constexpr uint32_t kFaint = 64, kNear = 32;  // the colour of what is hardly there is not exact
    uint32_t low[3] = {255, 255, 255}, high[3] = {}, sum[3] = {}, n = 0;
    for (Sheet& s : g_sheets) {
        if (!s.pixels || s.tex.dict != part.tex.dict || s.tex.tex != part.tex.tex) continue;
        const auto texel = [](float v) { return static_cast<int>(v * kCellSide + 0.25f); };
        const int x0 = texel(part.uv.u0), y0 = texel(part.uv.v0);
        *w = static_cast<int>(part.uv.u1 * kCellSide + 0.75f) - x0, *h = static_cast<int>(part.uv.v1 * kCellSide + 0.75f) - y0;
        if (*w < 1 || *h < 1 || *w * *h > most) return false;
        for (int by = y0 / 4; by <= (y0 + *h - 1) / 4; by++)
            for (int bx = x0 / 4; bx <= (x0 + *w - 1) / 4; bx++) {
                uint32_t px[16];
                bc7_decode(s.pixels + block16_offset(static_cast<uint32_t>(bx), static_cast<uint32_t>(by), kCellSide), px);
                for (int i = 0; i < 16; i++) {
                    const uint32_t a = px[i] >> 24;
                    const int x = bx * 4 + i % 4 - x0, y = by * 4 + i / 4 - y0;
                    if (x < 0 || y < 0 || x >= *w || y >= *h) continue;
                    out[y * *w + x] = static_cast<uint8_t>(a);
                    if (a < kFaint) continue;
                    n += a;
                    for (int c = 0; c < 3; c++) {
                        const uint32_t v = px[i] >> (16 - 8 * c) & 255;
                        low[c] = v < low[c] ? v : low[c], high[c] = v > high[c] ? v : high[c], sum[c] += v * a;
                        if (high[c] - low[c] > kNear) return false;
                    }
                }
            }
        *rgb = n ? (sum[0] + n / 2) / n << 16 | (sum[1] + n / 2) / n << 8 | (sum[2] + n / 2) / n : 0xffffffu;
        return true;
    }
    return false;
}

CellStats cell_stats() { return g_stats.kept = g_count, g_stats; }
void cells_reset() {
    memset(static_cast<void*>(g_sheets), 0, sizeof g_sheets);
    memset(g_index, 0, sizeof g_index);
    g_cells = nullptr, g_stage = nullptr, g_take = nullptr, g_lookup = nullptr;
    g_count = g_now = g_moves = 0, g_draw = 0, g_stats = CellStats{};
}

}
}
