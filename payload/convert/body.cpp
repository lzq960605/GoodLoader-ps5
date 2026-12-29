#include "body.h"

#include <algorithm>

namespace convert {
namespace {

constexpr uint64_t kIndexKind = uint64_t{0x1380} << 32 | 8 << 16 | 4;
constexpr uint32_t kForms = 0x104, kSizes = 0xD0, kPacked = 0x138, kLayout = 0x140;
constexpr uint32_t kMapPointer = 8, kMapHead = 16, kMapEntry = 8, kMapGfx = 9, kMapMost = kMapHead + 4 * kMapEntry;
constexpr uint32_t kBlock = 1 << 16;

struct Link { uint32_t to, at; };
bool operator<(const Link& a, const Link& b) { return a.to != b.to ? a.to < b.to : a.at < b.at; }

struct Range { const Link *first, *last; };
Range links_to(const std::vector<Link>& all, uint32_t to) {
    const auto low = std::lower_bound(all.begin(), all.end(), Link{to, 0});
    const Link *const first = all.data() + (low - all.begin()), *const end = all.data() + all.size(), *last = first;
    while (last != end && last->to == to) last++;
    return {first, last};
}

bool lanes_of(const Body& body, uint32_t vertex, Geometry* out) {
    const uint32_t at = body.follow(uint64_t{vertex} + 0x40);
    if (at == kNone || !body.holds(at, kLayout)) return false;
    const uint64_t packed = body.get<uint64_t>(at + kPacked);
    if (!(packed & 1)) return false;
    out->vertices = static_cast<uint32_t>(packed >> 10);
    for (uint32_t k = 0; k < kChannels; k++) out->lanes[k] = {body.get<uint32_t>(at + 4 * k), body.data[at + kSizes + k], body.data[at + kForms + k]};
    return true;
}

uint32_t pieces(uint32_t size) { return !!(size & kFirstPiece) + !!(size & ~kFirstPiece); }

bool map_fits(const Body& body, uint32_t at, uint32_t slots) {
    uint8_t expected[kMapHead] = {};
    expected[8] = static_cast<uint8_t>(pieces(body.size)), expected[kMapGfx] = static_cast<uint8_t>(pieces(body.gfx));
    if (!body.holds(at, kMapHead) || memcmp(&body.data[at], expected, sizeof expected)) return false;
    if (slots <= pieces(body.size) + pieces(body.gfx)) return true;
    const uint32_t end = at + kMapHead + kMapEntry * slots;
    bool free = end <= body.size;
    for (uint32_t i = at + kMapHead; free && i < end; i++) free = !body.data[i];
    for (uint32_t i = 0; free && i + 8 <= body.size; i += 8) {
        const uint64_t word = body.get<uint64_t>(i);
        free = word >> 28 != kVirtual || (word & kOffset) <= at || (word & kOffset) >= end;
    }
    return free;
}

}

uint32_t Body::follow(uint64_t at, Kind kind) const {
    const uint64_t word = get<uint64_t>(at);
    const uint32_t to = static_cast<uint32_t>(word & kOffset);
    return word >> 28 == kind && to < (kind == kVirtual ? size : gfx) ? to : kNone;
}

bool Body::buffer(uint32_t object, Span* out) const {
    const uint32_t start = follow(uint64_t{object} + 0x18, kPhysical);
    const uint64_t bytes = uint64_t{get<uint32_t>(uint64_t{object} + 8)} * get<uint16_t>(uint64_t{object} + 12);
    if (start == kNone || start + bytes > gfx) return false;
    return *out = {start, static_cast<uint32_t>(bytes)}, true;
}

bool geometries(const Body& body, std::vector<Geometry>* out) {
    std::vector<Link> links;
    for (uint32_t at = 0; at + 8 <= body.size; at += 8) {
        const uint32_t to = body.follow(at);
        if (to != kNone) links.push_back({to, at});
    }
    std::sort(links.begin(), links.end());
    for (uint32_t index = 0; body.holds(uint64_t{index} + 0x20, 0); index += 8) {
        if (body.get<uint64_t>(index + 0x0C) != kIndexKind || body.follow(index + 0x18, kPhysical) == kNone) continue;
        const Range records = links_to(links, index);
        for (const Link* r = records.first; r != records.last; r++) {
            const Range owners = links_to(links, r->at);
            for (const Link* o = owners.first; o != owners.last; o++) {
                const uint32_t vertex = o->at >= 0x40 ? body.follow(o->at - 0x40 + 8) : kNone;
                Geometry g = {index, vertex, r->at, 0, {}};
                if (vertex != kNone && body.holds(vertex, 0x48) && lanes_of(body, vertex, &g)) out->push_back(g);
            }
        }
    }
    return !out->empty();
}

std::vector<Object> objects(const Body& body) {
    struct Kind { uint16_t sub; uint32_t flags; };
    static constexpr Kind kKinds[] = {{9, 0x1601}, {8, 0x1380}, {4, 0x1600}, {8, 0x980}, {8, 0x982}};
    std::vector<Object> out;
    for (uint32_t at = 0; body.holds(at, 0x50); at += 8) {
        if (body.get<uint64_t>(at) || body.get<uint64_t>(at + 0x20) || body.follow(at + 0x18, kPhysical) == kNone) continue;
        const Kind mine = {body.get<uint16_t>(at + 0x0E), body.get<uint32_t>(at + 0x10)};
        if (std::none_of(std::begin(kKinds), std::end(kKinds), [&](const Kind& k) { return k.sub == mine.sub && k.flags == mine.flags; })) continue;
        const uint8_t tiles = (mine.flags & ~2u) == 0x980 ? body.data[at + 0x40] : 0xFF;
        out.push_back({at, {body.follow(at + 0x18, kPhysical), body.get<uint32_t>(at + 8) * (body.get<uint16_t>(at + 12) & 0xFFFu)}, tiles == 0xFF ? 16u : tiles ? 4096u : 256u});
    }
    return out;
}

Why resize(Bytes* data, uint32_t* sysinfo, uint32_t* gfxinfo, uint32_t system, uint32_t graphics) {
    const Body was(*data, *sysinfo, *gfxinfo);
    uint32_t at = was.follow(kMapPointer);
    if (at == kNone) return "it has no block map";
    if (!map_fits(was, at, pieces(system) + pieces(graphics))) {
        at = (system + 15) & ~15u;
        if (at % kBlock + kMapMost > kBlock) at = (at + kBlock - 1) & ~(kBlock - 1);
        system = at + kMapMost;
    }
    if (system > kSize || graphics > kSize) return "it is too large";
    const uint32_t old = was.size;
    data->reserve(size_t{system} + graphics);
    data->insert(data->begin() + old, system - old, 0), data->resize(size_t{system} + graphics);
    *sysinfo = (*sysinfo & ~kSize) | system, *gfxinfo = (*gfxinfo & ~kSize) | graphics;
    store(&(*data)[kMapPointer], uint64_t{kVirtual} << 28 | at);
    (*data)[at + 8] = static_cast<uint8_t>(pieces(system)), (*data)[at + kMapGfx] = static_cast<uint8_t>(pieces(graphics));
    return nullptr;
}

}
