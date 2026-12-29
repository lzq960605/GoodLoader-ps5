#include <algorithm>

#include "body.h"

/* A texture with its pixels in the file: 0x50 bytes, and right behind them the 0x20 of its view. The PS5's has 0x10 more in between. The pixels are the same: rows, or tiles of 4 KB. */
namespace convert {
namespace {

constexpr uint32_t kHead = 0x50, kMore = 0x10, kView = 0x20, kWhole = kHead + kMore + kView;
constexpr uint32_t kFlags = 0x980, kReadable = 2, kViewAt = 0x28, kTiles = 0x40, kBlock = 1 << 16;
enum Tiles { kRows = 0, kFourKb = 5 };

bool is_texture(const Body& body, uint32_t at) {
    return !body.get<uint64_t>(at) && body.get<uint16_t>(at + 0x0E) == 8 && (body.get<uint32_t>(at + 0x10) & ~kReadable) == kFlags && !body.get<uint32_t>(at + 0x14) &&
           body.follow(at + 0x18, kPhysical) != kNone && !body.get<uint64_t>(at + 0x20);
}

struct Moved { uint32_t from, to; };

}

Why textures(Bytes& data, uint32_t* sysinfo, uint32_t* gfxinfo, uint32_t* changed) {
    std::vector<Moved> moved;
    const Body was(data, *sysinfo, *gfxinfo);
    uint32_t end = was.size;
    for (uint32_t at = 0; was.holds(at, kHead + kView); at += 8) {
        if (!is_texture(was, at)) continue;
        const uint32_t view = was.follow(at + kViewAt);
        const uint8_t tiles = data[at + kTiles];
        if (tiles != kRows && tiles != kFourKb) return "a texture in tiles the PS5 lays out in another way";
        if (view == at + kHead + kMore) continue;
        if (view != at + kHead) return "a texture whose view lies elsewhere";
        if (end % kBlock + kWhole > kBlock) end = (end + kBlock - 1) & ~(kBlock - 1);
        moved.push_back({at, end}), end += kWhole, at += kHead + kView - 8;
    }
    *changed = static_cast<uint32_t>(moved.size());
    if (moved.empty()) return nullptr;
    const uint32_t old = was.size;
    if (Why why = resize(&data, sysinfo, gfxinfo, end, was.gfx)) return why;
    const Body body(data, *sysinfo, *gfxinfo);
    for (const Moved& m : moved) {
        memcpy(&data[m.to], &data[m.from], kHead), memcpy(&data[m.to + kHead + kMore], &data[m.from + kHead], kView);
        memset(&data[m.from], 0, kHead + kView);
        store(&data[m.to + kViewAt], uint64_t{kVirtual} << 28 | (m.to + kHead + kMore));
    }
    for (uint32_t at = 0; at + 8 <= old; at += 8) {
        const uint32_t to = body.follow(at);
        const auto next = to == kNone ? moved.end() : std::upper_bound(moved.begin(), moved.end(), to, [](uint32_t v, const Moved& m) { return v < m.from; });
        if (to == kNone || next == moved.begin()) continue;
        const Moved& m = next[-1];
        if (to == m.from || to == m.from + kHead) store(&data[at], uint64_t{kVirtual} << 28 | (m.to + (to == m.from ? 0 : kHead + kMore)));
    }
    return nullptr;
}

}
