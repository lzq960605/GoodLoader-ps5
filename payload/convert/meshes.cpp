#include <algorithm>
#include <map>

#include "body.h"
#include "reuse.h"

namespace convert {
namespace {

constexpr uint32_t kHasWords = 1u << 31, kHasBones = 1u << 30, kOneBone = 1u << 29;
constexpr uint32_t kRecordBones = 1u << 31, kRigid = 1u << 7;
constexpr uint32_t kBounds = 0xFFFF0000;
constexpr int kHighVertex = 14, kHighTriangle = 15, kTagShift = 21;
constexpr uint32_t kMostListed = 1 << 17, kTagMask = 0x7FF;

using Words = std::vector<uint32_t>;
using Bones = std::vector<uint32_t>;

/* only a fragment has its own skeleton for certain; a dictionary has one for each drawable, a part of a person the one of another file */
uint32_t bone_limit(const Body& body, bool fragment) {
    const uint32_t drawable = fragment ? body.follow(0x18) : kNone, skeleton = drawable == kNone ? kNone : body.follow(uint64_t{drawable} + 0x18);
    return skeleton == kNone ? kMany : body.get<uint16_t>(uint64_t{skeleton} + 0x6C);
}

Why vertex_bones(const Body& body, const Geometry& g, Bones* out) {
    out->clear();
    const Lane &joints = g.lanes[kJoints], &weights = g.lanes[kWeights];
    if (!joints.form) return nullptr;
    struct Form { uint8_t form; int count, bytes; uint32_t mask; };
    static constexpr Form kForms[] = {{0x3E, 1, 1, 0xFF}, {0x39, 1, 2, 0xFFFF}, {0x0C, 4, 2, 0xFFFF}, {0x1E, 4, 1, 0xFF}, {0x03, 4, 4, 0xFFF}};
    const Form* const f = std::find_if(std::begin(kForms), std::end(kForms), [&](const Form& one) { return one.form == joints.form; });
    if (f == std::end(kForms) || f->count * f->bytes != joints.size) return "bone indices in an unknown form";
    if (f->count > 1 && !weights.form) return "several bones per vertex and no weights";
    Span span;
    if (!body.buffer(g.vertex, &span)) return "a buffer lies outside the physical section";
    if (uint64_t{joints.offset} + uint64_t{joints.size} * g.vertices > span.size || (f->count > 1 && uint64_t{weights.offset} + uint64_t{4} * g.vertices > span.size))
        return "the bones run out of their buffer";
    const uint8_t *at = body.physical(span.start) + joints.offset, *weight = body.physical(span.start) + weights.offset;
    out->resize(g.vertices);
    for (uint32_t& bone : *out) {
        if (f->count == 1) {
            bone = f->bytes == 1 ? *at : load<uint16_t>(at);
        } else {
            uint32_t only = kNone;
            for (int k = 0; k < 4; k++) {
                if (!weight[k]) continue;
                const uint32_t one = (f->bytes == 1 ? at[k] : f->bytes == 2 ? load<uint16_t>(at + 2 * k) : load<uint32_t>(at + 4 * k)) & f->mask;
                only = only == kNone || only == one ? one : kMany;
                if (only == kMany) break;
            }
            bone = only == kNone ? kMany : only;
            weight += 4;
        }
        at += joints.size;
    }
    return nullptr;
}

Why unpacked(const uint32_t* words, uint32_t n, uint32_t vertices, Meshlets* out) {
    if (n < 3 || !(words[0] & kHasWords)) return "the list of pieces does not start with its header";
    const uint32_t meshlets = words[0] & 0xFFFF, tris = words[1], listed = words[2];
    const uint64_t first_tri = 3 + uint64_t{4} * meshlets, first_vert = first_tri + tris;
    if (first_vert + (uint64_t{listed} + 1) / 2 > n) return "the list of pieces is shorter than it says";
    const uint8_t* const names = reinterpret_cast<const uint8_t*>(words + first_vert);
    uint32_t tri = 0, vert = 0;
    out->reserve(meshlets + 16);
    for (uint32_t k = 0; k < meshlets; k++) {
        const uint32_t *const row = words + 3 + 4 * k, counts = row[0], nv = (counts & 0x7F) + 1, nt = (counts >> 7 & 0x7F) + 1;
        if ((counts & ~kBounds & ~0x3FFFu) != (vert >> 16 << kHighVertex | tri >> 16 << kHighTriangle) || row[1] != ((vert & 0xFFFF) | tri << 16) || tri + nt > tris || vert + nv > listed)
            return "a piece does not start where the one before it ends";
        out->emplace_back();
        Meshlet& m = out->back();
        m.bounds[0] = counts & kBounds, m.bounds[1] = row[2], m.bounds[2] = row[3], m.nv = static_cast<int>(nv), m.nt = static_cast<int>(nt);
        for (uint32_t i = 0; i < nv; i++) {
            m.vertices[i] = load<uint16_t>(names + 2 * (vert + i));
            if (m.vertices[i] >= vertices) return "the list names a vertex that does not exist";
        }
        for (uint32_t i = 0; i < nt; i++) {
            const uint32_t w = words[first_tri + tri + i];
            for (int c = 0; c < 3; c++)
                if ((m.triangles[i].v[c] = w >> 7 * c & 0x7F) >= nv) return "a triangle uses a vertex of another piece";
        }
        tri += nt, vert += nv;
    }
    return tri == tris && vert == listed ? nullptr : "the pieces do not add up to what the header says";
}

Why meshlet_bones(uint32_t head, const Meshlets& all, const Bones& bones, Bones* out) {
    out->clear();
    if (bones.empty() && !(head & kOneBone)) return "neither the vertices nor the header name the bone";
    for (const Meshlet& m : all) out->push_back(bones.empty() ? head >> 17 & 0xFFF : only_bone(m, bones));
    return nullptr;
}
bool all_equal(const Bones& b) { return std::adjacent_find(b.begin(), b.end(), [](uint32_t x, uint32_t y) { return x != y; }) == b.end(); }

void halves(const std::vector<uint16_t>& from, Words* out) {
    for (size_t i = 0; i < from.size(); i += 2) out->push_back(from[i] | (i + 1 < from.size() ? uint32_t{from[i + 1]} << 16 : 0));
}

Why mended(const uint32_t* words, uint32_t n, uint32_t vertices, const Bones& bones, uint32_t limit, Words* out) {
    Meshlets were, all;
    if (Why why = unpacked(words, n, vertices, &were)) return why;
    all.reserve(were.size() + were.size() / 4 + 8);
    for (const Meshlet& m : were) fitted(m, &all);
    const uint32_t head = words[0];
    Bones stated;
    if (head & kHasBones) {
        if (!evened(&all) && !bones.empty()) {
            if (Why why = meshlet_bones(head, all, bones, &stated)) return why;
            if (!all_equal(stated)) mixed(&all, bones);
        }
        if (Why why = meshlet_bones(head, all, bones, &stated)) return why;
    }
    if (all.size() > 0xFFFF) return "too many pieces";
    uint32_t listed = 0, corners = 0;
    for (const Meshlet& m : all) listed += static_cast<uint32_t>(m.nv), corners += static_cast<uint32_t>(m.nt);
    if (std::max(listed, corners) > kMostListed) return "the list of vertices or triangles does not fit into 17 bits";
    for (const uint32_t b : stated) if (b != kMany && b >= limit) return "a piece belongs to a bone that does not exist";
    if (listed % 2 && !all_equal(stated)) return "the number of vertices cannot be made even";

    out->clear(), out->reserve(3 + 4 * all.size() + corners + listed / 2 + all.size() / 2 + 8);
    out->push_back((head & ~0xFFFFu) | static_cast<uint32_t>(all.size())), out->push_back(corners), out->push_back(listed);
    uint32_t vert = 0, tri = 0;
    for (const Meshlet& m : all) {
        const uint32_t high = vert >> 16 << kHighVertex | tri >> 16 << kHighTriangle;
        out->push_back(m.bounds[0] | high | static_cast<uint32_t>(m.nv - 1) | static_cast<uint32_t>(m.nt - 1) << 7);
        out->push_back((vert & 0xFFFF) | tri << 16), out->push_back(m.bounds[1]), out->push_back(m.bounds[2]);
        vert += static_cast<uint32_t>(m.nv), tri += static_cast<uint32_t>(m.nt);
    }
    std::vector<uint16_t> names;
    names.reserve(listed + 1);
    for (size_t k = 0; k < all.size(); k++) {
        const Meshlet& m = all[k];
        for (int i = 0; i < m.nt; i++) out->push_back(m.triangles[i].v[0] | m.triangles[i].v[1] << 7 | m.triangles[i].v[2] << 14 | (static_cast<uint32_t>(k) & kTagMask) << kTagShift);
        names.insert(names.end(), m.vertices, m.vertices + m.nv);
    }
    if (listed % 2) names.push_back(static_cast<uint16_t>(stated.empty() ? 0 : stated[0]));
    halves(names, out);
    names.assign(stated.begin(), stated.end());
    halves(names, out);
    out->resize((out->size() + 3) & ~size_t{3});
    return nullptr;
}

struct Record { uint16_t meshlets, triangles; uint32_t stated; };
struct Placed { Span span; uint32_t owner, align; bool twin; };

bool same(const Span& a, const Span& b) { return a.start == b.start && a.size == b.size; }

/* a list of pieces that no geometry was found for would stay as the PC wants it */
bool is_list(const Body& body, const Span& span) {
    if (span.size < 12) return false;
    const uint8_t* const p = body.physical(span.start);
    const uint64_t head = load<uint32_t>(p), all = 3 + 4 * (head & 0xFFFF) + load<uint32_t>(p + 4) + (uint64_t{load<uint32_t>(p + 8)} + 1) / 2;
    return head & kHasWords && head & 0xFFFF && all <= span.size / 4 && all + (head & 0xFFFF) + 8 > span.size / 4;
}

/* the lists change their size: everything from the first mesh on is laid out anew, in its old order. What nobody points at is left out */
Why relaid(const Body& body, const std::map<uint32_t, Words>& fresh, uint32_t first, const std::map<uint32_t, Record>& records, uint32_t* lacks) {
    std::vector<Placed> spans;
    for (const Object& o : objects(body)) {
        const uint64_t behind = uint64_t{o.span.start} + o.span.size;
        if (behind > body.gfx) return "a buffer lies outside the physical section";
        if (o.span.start < first && behind > first) return "two buffers lie over each other";
        if (o.span.start < first) continue;
        spans.push_back({o.span, o.at, o.align, false});
    }
    std::sort(spans.begin(), spans.end(), [](const Placed& a, const Placed& b) { return a.span.start != b.span.start ? a.span.start < b.span.start : a.span.size < b.span.size; });
    std::vector<uint32_t> targets;
    for (uint32_t at = 0; at + 8 <= body.size; at += 8) if (const uint32_t to = body.follow(at, kPhysical); to != kNone) targets.push_back(to);
    std::sort(targets.begin(), targets.end());
    const auto free = [&](uint32_t from, uint32_t to) {
        const auto pointed = std::lower_bound(targets.begin(), targets.end(), from);
        return pointed == targets.end() || *pointed >= to || std::all_of(body.data.begin() + body.size + from, body.data.begin() + body.size + to, [](uint8_t b) { return !b; });
    };
    const auto list_of = [&](const Placed& p) { const auto made = fresh.find(p.owner); return made == fresh.end() ? nullptr : &made->second; };
    const auto size_of = [&](const Placed& p) { const Words* const list = list_of(p); return list ? static_cast<uint32_t>(list->size() * 4) : p.span.size; };
    uint32_t end = first;
    uint64_t at = first;
    std::vector<uint32_t> starts;
    for (Placed& p : spans) {
        const Placed* const before = starts.empty() ? nullptr : &p - 1;
        if (before && same(before->span, p.span)) {
            const Words *const a = list_of(*before), *const b = list_of(p);
            if (!a != !b || (a && *a != *b)) return "two objects share a buffer and want it different";
            p.twin = true, starts.push_back(starts.back());
            continue;
        }
        if (p.span.start < end || !free(end, p.span.start)) return "there is something else between the mesh buffers";
        end = p.span.start + p.span.size;
        const uint64_t size = size_of(p);
        uint64_t to = (at + p.align - 1) & ~uint64_t{p.align - 1};
        if (to < body.cut && body.cut < to + size) to = body.cut;
        starts.push_back(static_cast<uint32_t>(to)), at = to + size;
    }
    if (!free(end, body.gfx)) return "there is something else behind the meshes";
    if (at > body.gfx) return *lacks = static_cast<uint32_t>(at - body.gfx), "no room for the meshes";
    for (const auto& one : records) {
        uint8_t* const to = &body.data[one.first + 8];
        store(to, one.second.meshlets), store(to + 2, one.second.triangles), store(to + 4, one.second.stated);
    }
    const size_t n = spans.size();
    const auto shift = [&](size_t i) { if (!spans[i].twin && !list_of(spans[i])) memmove(body.data.data() + body.size + starts[i], body.data.data() + body.size + spans[i].span.start, spans[i].span.size); };
    for (size_t i = 0; i < n; i++) if (starts[i] < spans[i].span.start) shift(i);
    for (size_t i = n; i-- > 0;) if (starts[i] > spans[i].span.start) shift(i);
    uint32_t done = first;
    for (size_t i = 0; i < n; i++) {
        const Words* const list = list_of(spans[i]);
        const uint32_t size = size_of(spans[i]);
        std::fill(body.data.begin() + body.size + done, body.data.begin() + body.size + std::max(done, starts[i]), 0);
        done = std::max(done, starts[i] + size);
        store(&body.data[spans[i].owner + 0x18], uint64_t{kPhysical} << 28 | starts[i]);
        if (!list) continue;
        store(&body.data[spans[i].owner + 8], static_cast<uint32_t>(list->size()));
        memcpy(body.data.data() + body.size + starts[i], list->data(), size);
    }
    std::fill(body.data.begin() + body.size + done, body.data.end(), 0);
    return nullptr;
}

}

Why meshes(Bytes& data, uint32_t* sysinfo, uint32_t* gfxinfo, uint32_t* changed) {
    std::map<uint32_t, Words> fresh;
    std::map<uint32_t, Record> records;
    uint32_t first = kNone;
    *changed = 0;
    {
        const Body body(data, *sysinfo, *gfxinfo);
        const bool fragment = version_of(*sysinfo, *gfxinfo) == kFragment;
        const uint32_t limit = bone_limit(body, fragment);
        std::vector<Geometry> all;
        geometries(body, &all);
        for (const Object& o : fragment ? std::vector<Object>() : objects(body))
            if (uint64_t{o.span.start} + o.span.size <= body.gfx && is_list(body, o.span) && std::none_of(all.begin(), all.end(), [&](const Geometry& g) { return g.index == o.at || g.vertex == o.at; }))
                return "a list of pieces without its geometry";
        for (const Geometry& g : all) {
            Span span, points;
            if (!body.buffer(g.index, &span) || !body.buffer(g.vertex, &points)) return "a buffer lies outside the physical section";
            Words words(span.size / 4), made;
            memcpy(words.data(), body.physical(span.start), words.size() * 4);
            const uint16_t meshlets = body.get<uint16_t>(g.record + 8), triangles = body.get<uint16_t>(g.record + 10);
            const uint32_t stated = body.get<uint32_t>(g.record + 12);
            if (words.size() < 3 || meshlets != (words[0] & 0xFFFF) || triangles != (words[1] & 0xFFFF) || (stated >> 8 & 0x7FFFFF) != words[2]) return "the record of pieces does not match the list";
            Bones bones;
            if (words[0] & kHasBones) {
                if (Why why = vertex_bones(body, g, &bones)) return why;
                for (const uint32_t b : bones) if (b != kMany && b >= limit) return "a vertex belongs to a bone that does not exist";
            }
            if (Why why = mended(words.data(), static_cast<uint32_t>(words.size()), g.vertices, bones, limit, &made)) return why;
            const auto before = fresh.find(g.index);
            if (before != fresh.end() && before->second != made) return "two geometries share a list and want different bones";
            const bool rigid = !g.lanes[kWeights].form && (words[0] & kHasBones || g.lanes[kJoints].form);
            const uint32_t marks = (words[0] & kHasBones ? kRecordBones : 0) | (rigid ? kRigid : 0);
            const Record record = {static_cast<uint16_t>(made[0]), static_cast<uint16_t>(made[1]), made[2] << 8 | (stated & (kRigid - 1)) | marks};
            *changed += before == fresh.end() && (made != words || record.meshlets != meshlets || record.triangles != triangles || record.stated != stated);
            records[g.record] = record, first = std::min({first, span.start, points.start});
            if (before == fresh.end()) fresh.emplace(g.index, std::move(made));
        }
    }
    while (*changed) {
        uint32_t lacks = 0;
        const Body body(data, *sysinfo, *gfxinfo);
        const Why why = relaid(body, fresh, first, records, &lacks);
        if (!lacks) return why;
        if (Why no = resize(&data, sysinfo, gfxinfo, body.size, body.gfx + ((lacks + 15) & ~15u))) return no;
    }
    return nullptr;
}

Why model(Bytes& body, uint32_t sysinfo, uint32_t gfxinfo, Changed* out) {
    *out = {sysinfo, gfxinfo, 0, 0, 0};
    if (!Body(body, sysinfo, gfxinfo).whole()) return "the body does not have the size its sections say";
    if (Why why = textures(body, &out->sysinfo, &out->gfxinfo, &out->textures)) return why;
    const uint32_t version = version_of(sysinfo, gfxinfo);
    if (version != kDrawable && version != kFragment) return nullptr;
    /* the meshes a car was made from may still lie in the file and tell where its cages are: before they are cleared away */
    if (version == kFragment) if (Why why = cages(body, out->sysinfo, out->gfxinfo, &out->vertices)) return why;
    return meshes(body, &out->sysinfo, &out->gfxinfo, &out->meshes);
}

}
