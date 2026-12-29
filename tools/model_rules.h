#pragma once
// What a streamed model, texture dictionary or particle file holds, and whether it keeps the rules of the PS5's own files. Used by tools/model.cpp and tests/models_test.cpp; nothing of the converter is used
// here except the bounds-checked reading in body.h, so that a mistake there is not repeated here. The rules come from the game's own PS5 files: `tools/model.sh -q <files>` over a folder of them shows no broken one.
#include <stdarg.h>
#include <stdio.h>

#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include "../payload/convert/body.h"

namespace rules {
using namespace convert;

struct Piece { uint32_t vertices, triangles; float radius; };
struct List {
    uint32_t pieces = 0, triangles = 0, refs = 0, flags = 0, most_vertices = 0, most_triangles = 0;
    int reach = 0;
    bool readable = false, ordered = true, tagged = true;
    uint64_t faces = 0; // the same for the same triangles, whatever their order and pieces
};
struct Mesh { uint32_t level, vertices, stride; List list; uint64_t points; uint32_t shader; uint32_t record_flags; };
struct Texture { uint32_t at, view, width, height, depth, format, tiles, levels, bytes; uint64_t pixels; };
struct Seen {
    std::vector<Mesh> meshes;
    std::vector<Texture> textures;
    std::vector<std::string> broken; // of the PS5's rules
    uint32_t drawables = 0, others = 0, system = 0, graphics = 0;
};

inline uint64_t mix(uint64_t h) { return h ^= h >> 33, h *= 0xff51afd7ed558ccdull, h ^= h >> 33, h *= 0xc4ceb9fe1a85ec53ull, h ^ h >> 33; }
inline uint64_t hash(const uint8_t* p, size_t n) {
    uint64_t h = 0xcbf29ce484222325ull;
    while (n--) h = (h ^ *p++) * 0x100000001b3ull;
    return h;
}
__attribute__((format(printf, 2, 3))) inline void broken(Seen* s, const char* format, ...) {
    char text[300];
    va_list args;
    va_start(args, format), vsnprintf(text, sizeof text, format, args), va_end(args);
    if (s->broken.size() < 40) s->broken.push_back(text);
}

inline List list_at(const uint8_t* p, uint32_t bytes, uint32_t vertices) {
    List out;
    const auto word = [&](uint64_t i) { return load<uint32_t>(p + 4 * i); };
    if (bytes < 12 || !(word(0) >> 31)) return out;
    out.pieces = word(0) & 0xFFFF, out.flags = word(0) >> 16, out.triangles = word(1), out.refs = word(2);
    const uint64_t tri_at = 3 + uint64_t{4} * out.pieces, ref_at = tri_at + out.triangles;
    if ((ref_at + (uint64_t{out.refs} + 1) / 2) * 4 > bytes) return out;
    for (uint32_t k = 0; k < out.pieces; k++) {
        const uint32_t a = word(3 + 4 * k), b = word(4 + 4 * k), nv = (a & 127) + 1, nt = (a >> 7 & 127) + 1;
        const uint32_t ref = (b & 0xFFFF) | (a >> 14 & 1) << 16, tri = b >> 16 | (a >> 15 & 1) << 16;
        if (ref + nv > out.refs || tri + nt > out.triangles) return out;
        int top = -1;
        for (uint32_t t = tri; t < tri + nt; t++) {
            const uint32_t w = word(tri_at + t);
            uint32_t face[3];
            int low = 127;
            for (int c = 0; c < 3; c++) {
                const int v = w >> 7 * c & 127;
                if (static_cast<uint32_t>(v) >= nv) return out;
                if (v > top + 1) out.ordered = false;
                top = std::max(top, v), low = std::min(low, v), face[c] = load<uint16_t>(p + 4 * ref_at + 2 * (ref + v));
                if (face[c] >= vertices) return out;
            }
            out.reach = std::max(out.reach, top - low), out.tagged = out.tagged && w >> 21 == (k & 0x7FF);
            std::rotate(face, std::min_element(face, face + 3), face + 3);
            out.faces += mix(uint64_t{face[0]} << 32 ^ uint64_t{face[1]} << 16 ^ face[2]);
        }
        if (top + 1 != static_cast<int>(nv)) out.ordered = false;
        out.most_vertices = std::max(out.most_vertices, nv), out.most_triangles = std::max(out.most_triangles, nt);
    }
    return out.readable = true, out;
}

inline void drawable_at(const Body& b, uint32_t d, Seen* s) {
    s->drawables++;
    for (uint32_t level = 0; level < 4; level++) {
        const uint32_t list = b.follow(d + 0x50 + 8 * level), models = list == kNone ? kNone : b.follow(list);
        for (uint32_t m = 0; models != kNone && m < b.get<uint16_t>(list + 8); m++) {
            const uint32_t model = b.follow(models + 8 * m), geometries = model == kNone ? kNone : b.follow(model + 8), shaders = model == kNone ? kNone : b.follow(model + 0x20);
            for (uint32_t g = 0; geometries != kNone && g < b.get<uint16_t>(model + 0x10); g++) {
                const uint32_t at = b.follow(geometries + 8 * g), vertex = at == kNone ? kNone : b.follow(at + 8), record = at == kNone ? kNone : b.follow(at + 0x40);
                const uint32_t index = record == kNone ? kNone : b.follow(record), layout = vertex == kNone ? kNone : b.follow(vertex + 0x40);
                Span points, pieces;
                if (index == kNone || layout == kNone || !b.buffer(vertex, &points) || !b.buffer(index, &pieces)) { broken(s, "level %u, geometry %u: its buffers cannot be read", level, g); continue; }
                Mesh one = {level, b.get<uint32_t>(layout + 0x138) >> 10, b.get<uint32_t>(layout + 0x138) >> 2 & 0xFF, {}, hash(b.physical(points.start), points.size),
                            shaders == kNone ? 0u : b.get<uint16_t>(shaders + 2 * g), b.get<uint32_t>(record + 12) & 0x800000FF};
                const List& l = one.list = list_at(b.physical(pieces.start), pieces.size, one.vertices);
                s->meshes.push_back(one);
                if (!l.readable) { broken(s, "level %u, geometry %u: the list of pieces cannot be read", level, g); continue; }
                if (!l.ordered) broken(s, "level %u, geometry %u: corners are not in the order of first use", level, g);
                if (l.reach > 31) broken(s, "level %u, geometry %u: a corner lies %d back, the PS5 keeps 31", level, g, l.reach);
                if (!l.tagged) broken(s, "level %u, geometry %u: a triangle is marked for another piece", level, g);
                if (b.get<uint16_t>(record + 8) != l.pieces || b.get<uint16_t>(record + 10) != (l.triangles & 0xFFFF) || (b.get<uint32_t>(record + 12) >> 8 & 0x7FFFFF) != l.refs)
                    broken(s, "level %u, geometry %u: its record says other numbers than its list", level, g);
                const bool joints = b.data[layout + 0x104 + kJoints], weights = b.data[layout + 0x104 + kWeights];
                if (!joints && !(l.flags & 0x4000) && one.record_flags) broken(s, "level %u, geometry %u: marks of a skinned mesh (%x) without bones", level, g, one.record_flags);
                if (one.record_flags & 0x80 && weights) broken(s, "level %u, geometry %u: marked rigid and has weights", level, g);
            }
        }
    }
}

inline Seen look(const Bytes& data, uint32_t sysinfo, uint32_t gfxinfo) {
    Seen s;
    const Body b(const_cast<Bytes&>(data), sysinfo, gfxinfo);
    s.system = b.size, s.graphics = b.gfx;
    if (!b.whole()) return broken(&s, "it is not as long as its head says"), s;
    const uint32_t version = version_of(sysinfo, gfxinfo), map = b.follow(8);
    const auto count = [](uint32_t n) { return !!(n >> 16) + !!(n & 0xFFFF); };
    if (map == kNone || !b.holds(map, 16 + 8 * (count(b.size) + count(b.gfx)))) broken(&s, "no block map, or no room in it");
    else if (b.data[map + 8] < count(b.size) || b.data[map + 9] < count(b.gfx)) broken(&s, "the block map says %u and %u blocks, it has %d and %d", b.data[map + 8], b.data[map + 9], count(b.size), count(b.gfx));
    if (version == kFragment) { if (b.follow(0x18) != kNone) drawable_at(b, b.follow(0x18), &s); }
    else if (version == kDrawable) {
        const uint32_t n = b.get<uint16_t>(0x38), list = b.follow(0x30);
        const bool many = n && list != kNone && b.follow(0x20) != kNone && b.get<uint16_t>(0x28) == n && b.get<uint16_t>(0x3A) >= n && b.get<uint32_t>(0x3C) == 0;
        for (uint32_t i = 0; many && i < n; i++) if (b.follow(list + 8 * i) != kNone) drawable_at(b, b.follow(list + 8 * i), &s);
        if (!many) drawable_at(b, 0, &s);
    }
    std::map<uint32_t, std::pair<uint32_t, const char*>> spans;
    for (uint32_t at = 0; b.holds(at, 0x70); at += 8) {
        if (b.get<uint64_t>(at) || b.get<uint64_t>(at + 0x20) || b.follow(at + 0x18, kPhysical) == kNone) continue;
        const uint32_t kind = b.get<uint16_t>(at + 0x0E), flags = b.get<uint32_t>(at + 0x10), start = b.follow(at + 0x18, kPhysical), bytes = b.get<uint32_t>(at + 8) * b.get<uint16_t>(at + 12);
        const bool texture = kind == 8 && (flags & ~2u) == 0x980;
        if (!texture && !(kind == 9 && flags == 0x1601) && !(kind == 8 && flags == 0x1380) && !(kind == 4 && flags == 0x1600)) continue;
        const char* const what = texture ? "a texture" : kind == 9 ? "vertices" : kind == 8 ? "a list" : "a buffer";
        if (uint64_t{start} + bytes > b.gfx) { broken(&s, "%s at %x runs out of the graphics part", what, at); continue; }
        if (start < b.cut && b.cut < start + bytes) broken(&s, "%s at %x lies across two blocks of memory", what, at);
        const uint32_t tiles = b.data[at + 0x40], align = !texture ? 16 : tiles ? 4096 : 256;
        if (start % align) broken(&s, "%s at %x starts at %x, not at a multiple of %u", what, at, start, align);
        spans[start] = {bytes, what}, s.others += !texture && kind == 4;
        if (!texture) continue;
        const uint32_t view = b.follow(at + 0x28);
        s.textures.push_back({at, view - at, b.get<uint16_t>(at + 0x38), b.get<uint16_t>(at + 0x3A), b.get<uint16_t>(at + 0x3C), b.data[at + 0x3F], tiles, b.data[at + 0x42], bytes, hash(b.physical(start), bytes)});
        if (view != at + 0x60) broken(&s, "the view of the texture at %x lies at +%x, on the PS5 at +60", at, view - at);
        const uint32_t cut = b.size & ~0xFFFFu;
        if (at < cut && cut < at + 0x80) broken(&s, "the texture at %x lies across two blocks of memory", at);
    }
    uint32_t end = 0;
    for (const auto& one : spans) {
        if (one.first < end) broken(&s, "%s at %x of the graphics part lies over the one before it", one.second.second, one.first);
        end = std::max(end, one.first + one.second.first);
    }
    return s;
}

/* the same meshes and pictures, in the same order; empty = yes. moved: corners were put into other cages of a car, so the vertices are other ones */
inline std::string differs(const Seen& a, const Seen& b, bool moved = false) {
    if (a.drawables != b.drawables || a.meshes.size() != b.meshes.size() || a.textures.size() != b.textures.size() || a.others != b.others) return "another number of drawables, meshes or textures";
    for (size_t i = 0; i < a.meshes.size(); i++) {
        const Mesh &x = a.meshes[i], &y = b.meshes[i];
        if (x.level != y.level || x.vertices != y.vertices || (x.points != y.points && !moved) || x.shader != y.shader) return "mesh " + std::to_string(i) + " has other vertices";
        if (x.list.faces != y.list.faces || x.list.triangles != y.list.triangles) return "mesh " + std::to_string(i) + " has other triangles";
    }
    for (size_t i = 0; i < a.textures.size(); i++) {
        const Texture &x = a.textures[i], &y = b.textures[i];
        if (x.width != y.width || x.height != y.height || x.depth != y.depth || x.format != y.format || x.tiles != y.tiles || x.levels != y.levels || x.bytes != y.bytes || x.pixels != y.pixels)
            return "texture " + std::to_string(i) + " is another one";
    }
    return {};
}

}
