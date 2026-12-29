#pragma once
// Small streamed files as a PC mod brings them, made here from nothing (no file of a game or a mod is needed): drawables, dictionaries of them, fragments, texture dictionaries. Lists of pieces that reach too
// far back for the PS5, texture objects of 0x70 bytes with their view at +0x50, a block map without any room behind it.
#include <math.h>

#include "../tools/model_rules.h"

using convert::Bytes;

struct Shape {
    int wide = 40, high = 6, levels = 1, own = 1; /* own: textures of its own */
    bool palette = true, bones = false, rubbish = false, twins = false; /* rubbish: old data nobody points at; twins: two objects of one buffer */
};
struct Raw { Bytes system, graphics; };

struct Maker {
    Raw raw;
    uint32_t room(Bytes& in, uint32_t n, uint32_t align) {
        const uint32_t at = (static_cast<uint32_t>(in.size()) + align - 1) & ~(align - 1);
        return in.resize(at + n), at;
    }
    /* nothing lies across two blocks: the last border of 64 KB before the end may be anywhere */
    uint32_t whole(Bytes& in, uint32_t n, uint32_t align) {
        const uint32_t at = (static_cast<uint32_t>(in.size()) + align - 1) & ~(align - 1);
        if (n && at >> 16 != (at + n - 1) >> 16) align = 0x10000;
        const uint32_t start = room(in, n, align);
        if (n > 0x10000) in.resize((in.size() + 0xFFFF) & ~size_t{0xFFFF});
        return start;
    }
    uint32_t sys(uint32_t n) { return whole(raw.system, n, 16); }
    uint32_t gfx(uint32_t n, uint32_t align) { return whole(raw.graphics, n, align); }
    template <class T> void put(uint32_t at, T v) { convert::store(&raw.system[at], v); }
    void point(uint32_t at, uint32_t to) { put(at, uint64_t{0x50000000} + to); }
    void data(uint32_t at, uint32_t to) { put(at, uint64_t{0x60000000} + to); }
    void text(uint32_t at, const char* s) { memcpy(&raw.system[at], s, strlen(s) + 1); }

    uint32_t texture(uint32_t number, uint32_t wide, uint32_t high, uint8_t format, uint8_t tiles, uint32_t flags = 0x980) {
        const uint32_t bytes = tiles ? 4096 * (1 + number % 3) : 768, at = sys(0x70), key = sys(0x20), pixels = gfx(bytes, tiles ? 4096 : 256);
        put<uint32_t>(at + 8, bytes / 8), put<uint16_t>(at + 12, 8), put<uint16_t>(at + 14, 8), put(at + 0x10, flags), data(at + 0x18, pixels);
        point(at + 0x28, at + 0x50), point(at + 0x30, key + 0x10), put<uint16_t>(at + 0x38, static_cast<uint16_t>(wide)), put<uint16_t>(at + 0x3A, static_cast<uint16_t>(high)), put<uint16_t>(at + 0x3C, 1);
        put<uint8_t>(at + 0x3E, 1), put(at + 0x3F, format), put(at + 0x40, tiles), put<uint8_t>(at + 0x42, 1), put<uint16_t>(at + 0x46, 1), put<uint32_t>(at + 0x4C, 2), put(at + 0x60, ~uint64_t{0} << 16 | 0x0241);
        put<uint64_t>(key + 0x18, 0x1234567800000000ull + number);
        for (uint32_t i = 0; i < bytes; i++) raw.graphics[pixels + i] = static_cast<uint8_t>(i * 7 + number * 31 + 1);
        return at;
    }
    /* hashes, pointers and their numbers, as every dictionary has them */
    void dictionary(uint32_t at, const std::vector<uint32_t>& items) {
        const uint16_t n = static_cast<uint16_t>(items.size());
        put<uint32_t>(at + 0x18, 1);
        if (!n) return;
        const uint32_t list = sys(8 * n), hashes = sys(4 * n);
        for (uint32_t i = 0; i < n; i++) point(list + 8 * i, items[i]), put(hashes + 4 * i, 0x50000000 + i * 64); /* hashes that look like pointers */
        point(at + 0x20, hashes), point(at + 0x30, list), put(at + 0x28, n), put(at + 0x2A, n), put(at + 0x38, n), put(at + 0x3A, n);
    }
    uint32_t geometry(const Shape& s) {
        const uint32_t vertices = static_cast<uint32_t>((s.wide + 1) * (s.high + 1)), stride = s.bones ? 13 : 12;
        const uint32_t at = sys(0xA0), vertex = at + 0x50, layout = sys(0x140), record = sys(0x40), index = sys(0x60);
        const uint32_t points = gfx(0x80 + stride * vertices, 16);
        for (uint32_t i = 0; i < 0x80 + stride * vertices; i++) raw.graphics[points + i] = static_cast<uint8_t>(i * 13 + i / 256 + points / 16);
        for (uint32_t i = 0; s.bones && i < vertices; i++) raw.graphics[points + 0x80 + 12 * vertices + i] = static_cast<uint8_t>(i / 60 % 3);
        point(at + 8, vertex), point(at + 0x40, record), put(at + 0x30, 0x5000000000000500ull);
        put<uint32_t>(vertex + 8, 0x20 + (stride * vertices + 3) / 4), put<uint16_t>(vertex + 12, 4), put<uint16_t>(vertex + 14, 9), put<uint32_t>(vertex + 0x10, 0x1601), data(vertex + 0x18, points), point(vertex + 0x40, layout);
        raw.graphics.resize((raw.graphics.size() + 3) & ~size_t{3});
        for (uint32_t k = 0; k < 52; k++) put<uint32_t>(layout + 4 * k, 0x80);
        put<uint8_t>(layout + 0xD0, 8), put<uint8_t>(layout + 0x104, 0x10), put<uint32_t>(layout + 16, 0x80 + 8 * vertices), put<uint8_t>(layout + 0xD4, 4), put<uint8_t>(layout + 0x108, 0x29);
        if (s.bones) put<uint32_t>(layout + 80, 0x80 + 12 * vertices), put<uint8_t>(layout + 0xD0 + 20, 1), put<uint8_t>(layout + 0x104 + 20, 0x3E);
        put<uint32_t>(layout + 0x138, vertices << 10 | stride << 2 | 1);
        if (s.rubbish) memset(&raw.graphics[gfx(400, 16)], 0xAB, 400);

        /* row by row: the row above lies as far back as the grid is wide */
        std::vector<uint32_t> head = {0, 0, 0}, rows, faces, corners;
        std::vector<uint32_t> piece;
        std::vector<uint32_t> own;
        uint32_t from_face = 0, from_corner = 0;
        const auto close = [&] {
            if (own.empty()) return;
            rows.insert(rows.end(), {static_cast<uint32_t>(piece.size() - 1) | static_cast<uint32_t>(own.size() - 1) << 7 | 0x3C000000u | (from_corner >> 16) << 14 | (from_face >> 16) << 15, (from_corner & 0xFFFF) | from_face << 16, 0x007ff7ff, 0x7ff});
            for (const uint32_t f : own) faces.push_back(f | (head[0] & 0x7FF) << 21);
            corners.insert(corners.end(), piece.begin(), piece.end()), from_face += static_cast<uint32_t>(own.size()), from_corner += static_cast<uint32_t>(piece.size()), head[0]++;
            piece.clear(), own.clear();
        };
        const auto face = [&](uint32_t a, uint32_t b, uint32_t c) {
            const uint32_t v[3] = {a, b, c};
            uint32_t made = 0, word = 0;
            for (const uint32_t x : v) made += std::find(piece.begin(), piece.end(), x) == piece.end();
            if (own.size() == 128 || piece.size() + made > 128) close();
            for (int k = 0; k < 3; k++) {
                auto spot = std::find(piece.begin(), piece.end(), v[k]);
                if (spot == piece.end()) piece.push_back(v[k]), spot = piece.end() - 1;
                word |= static_cast<uint32_t>(spot - piece.begin()) << 7 * k;
            }
            own.push_back(word);
        };
        const uint32_t line = static_cast<uint32_t>(s.wide + 1);
        for (uint32_t y = 0; y < static_cast<uint32_t>(s.high); y++)
            for (uint32_t x = 0; x < static_cast<uint32_t>(s.wide); x++) face(y * line + x, y * line + x + 1, (y + 1) * line + x), face(y * line + x + 1, (y + 1) * line + x + 1, (y + 1) * line + x);
        close();
        const uint32_t pieces = head[0];
        head[0] = pieces | (s.bones ? 0xC0000000u : 0x80000000u), head[1] = static_cast<uint32_t>(faces.size()), head[2] = static_cast<uint32_t>(corners.size());
        std::vector<uint32_t> words = head;
        words.insert(words.end(), rows.begin(), rows.end()), words.insert(words.end(), faces.begin(), faces.end());
        for (size_t i = 0; i < corners.size(); i += 2) words.push_back(corners[i] | (i + 1 < corners.size() ? corners[i + 1] << 16 : 0));
        for (uint32_t i = 0; s.bones && i < pieces; i += 2) words.push_back(0xFFFFFFFF);
        words.resize((words.size() + 3) & ~size_t{3});
        const uint32_t list = gfx(static_cast<uint32_t>(words.size() * 4), 16);
        memcpy(&raw.graphics[list], words.data(), words.size() * 4);
        put<uint32_t>(index + 8, static_cast<uint32_t>(words.size())), put<uint16_t>(index + 12, 4), put<uint16_t>(index + 14, 8), put<uint32_t>(index + 0x10, 0x1380), data(index + 0x18, list), point(index + 0x28, index + 0x40);
        point(record, index), put<uint16_t>(record + 8, static_cast<uint16_t>(pieces)), put<uint16_t>(record + 10, static_cast<uint16_t>(head[1])), put<uint32_t>(record + 12, head[2] << 8 | (s.bones ? 0x80000080u : 0));
        return at;
    }
    void drawable(uint32_t at, const Shape& s) {
        const uint32_t group = sys(0x40), dictionary_at = sys(0x40), shader = sys(0x40), shaders = sys(8), slots = sys(8 * static_cast<uint32_t>(s.own + 1)), name = sys(32);
        point(at + 0x10, group), point(at + 0xA8, name), text(name, "made_here.#dr"), point(group + 8, dictionary_at), point(group + 0x10, shaders), put<uint16_t>(group + 0x18, 1), put<uint16_t>(group + 0x1A, 1);
        point(shaders, shader), put<uint32_t>(shader, 0x1234), point(shader + 0x10, slots);
        std::vector<uint32_t> own;
        for (int i = 0; i < s.own; i++) own.push_back(texture(static_cast<uint32_t>(i), 64, 64, 71, 5)), point(slots + 8 * static_cast<uint32_t>(i), own.back());
        const uint32_t reference = sys(0x50);
        put<uint32_t>(reference + 0x10, 0x980), point(slots + 8 * static_cast<uint32_t>(s.own), reference), put<uint16_t>(reference + 0x46, 1), dictionary(dictionary_at, own);
        for (int level = 0; level < s.levels; level++) {
            Shape less = s;
            less.wide = std::max(1, s.wide >> level);
            const uint32_t list = sys(0x20), models = sys(8), model = sys(0x40), geometries = sys(16), indices = sys(16), a = geometry(less), b = geometry(less);
            point(at + 0x50 + 8 * static_cast<uint32_t>(level), list), point(list, models), put<uint16_t>(list + 8, 1), put<uint16_t>(list + 10, 1), point(models, model);
            point(model + 8, geometries), put<uint16_t>(model + 0x10, 2), put<uint16_t>(model + 0x12, 2), point(model + 0x20, indices), point(geometries, a), point(geometries + 8, b);
            if (s.twins) { /* the second geometry has its own records, and the buffers of the first */
                const auto of = [&](uint32_t g, bool index) { return convert::load<uint32_t>(&raw.system[index ? convert::load<uint32_t>(&raw.system[g + 0x40]) - 0x50000000 : g + 8]) - 0x50000000; };
                for (const bool index : {false, true}) memcpy(&raw.system[of(b, index) + 0x18], &raw.system[of(a, index) + 0x18], 8);
            }
        }
        if (s.palette) {
            const uint32_t table = sys(0x10), palette = texture(77, 129, 1, 29, 0, 0x982);
            point(group + 0x30, table), point(table, palette);
        }
    }
    void map() { point(8, sys(32)), sys(16), raw.system[raw.system.size() - 16] = 0x77; }
};

inline Raw pc_drawable(const Shape& s) {
    Maker m;
    m.sys(0xC0), m.map(), m.drawable(0, s);
    return m.raw;
}
inline Raw pc_dictionary(const Shape& s, int n) {
    Maker m;
    std::vector<uint32_t> all;
    m.sys(0x40), m.map();
    for (int i = 0; i < n; i++) all.push_back(m.sys(0xC0)), m.drawable(all.back(), s);
    return m.dictionary(0, all), m.raw;
}
inline Raw pc_fragment(const Shape& s) {
    Maker m;
    const uint32_t root = m.sys(0xB0), drawable = m.sys(0xC0), skeleton = m.sys(0x70);
    m.map(), m.point(root + 0x18, drawable), m.point(drawable + 0x18, skeleton), m.put<uint16_t>(skeleton + 0x6C, 3), m.drawable(drawable, s);
    return m.raw;
}
inline Raw pc_textures(int n, uint8_t tiles = 5) {
    Maker m;
    std::vector<uint32_t> all;
    m.sys(0x40), m.map();
    for (int i = 0; i < n; i++) all.push_back(m.texture(static_cast<uint32_t>(i), 32, 32, 71, tiles));
    return m.dictionary(0, all), m.raw;
}

struct Parts { Bytes body; uint32_t system, graphics; };
inline Parts pc_parts(Raw raw, uint32_t version) {
    raw.system.resize((raw.system.size() + 15) & ~size_t{15}), raw.graphics.resize((raw.graphics.size() + 15) & ~size_t{15});
    Parts p = {raw.system, static_cast<uint32_t>(raw.system.size()) | version >> 4, static_cast<uint32_t>(raw.graphics.size()) | (version & 15)};
    const uint32_t map = convert::load<uint32_t>(&p.body[8]) - 0x50000000;
    const auto blocks = [](size_t n) { return static_cast<uint8_t>((n >> 16 ? 1 : 0) + (n & 0xFFFF ? 1 : 0)); };
    p.body[map + 8] = blocks(raw.system.size()), p.body[map + 9] = blocks(raw.graphics.size());
    p.body.insert(p.body.end(), raw.graphics.begin(), raw.graphics.end());
    return p;
}
inline Bytes pc_file(const Raw& raw, uint32_t version) {
    const Parts p = pc_parts(raw, version);
    const uint32_t head[4] = {0x38435352, 0x1F00 | version, p.system, p.graphics};
    Bytes out(reinterpret_cast<const uint8_t*>(head), reinterpret_cast<const uint8_t*>(head + 4));
    return out.insert(out.end(), p.body.begin(), p.body.end()), out;
}
