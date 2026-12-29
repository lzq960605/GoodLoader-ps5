// One of the game's texture stores (data/ttdb/.../*.ttpf) as it lies on the PS5: a table of textures by key, their bytes tiled and not packed.
// The same file has another shape on a PC (chunks in front, another order of the blocks); payload/gamefiles.h turns it into that for the mods' own readers.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>

namespace vp {
namespace pe {

uint64_t name64(const char* name);  // the game's 64-bit name of a texture, a dictionary or a model

struct Blocks {  // a picture as BC7 blocks, row after row, straight colours
    int w = 0, h = 0;
    std::vector<uint8_t> bytes;
    int across() const { return (w + 3) / 4; }
    void read(int bx, int by, uint32_t px[16]) const;  // 0xAARRGGBB
};

struct StoreRow { uint64_t key; uint32_t d0, d1, page; };
struct StoreShape {  // where the largest level of a texture lies
    int w, h, format, block;       // block: bytes of one
    bool large;                    // tiles of 64 KB, else 4 KB
    uint32_t across, down;         // blocks of the whole tiles it takes
    uint32_t left, top;            // blocks: its place in them
    uint64_t at;                   // bytes from the start of the file
    size_t bytes;
};
class Store {
public:
    using Read = int64_t (*)(void* user, uint64_t at, void* out, uint32_t n);
    std::string open(Read read, void* user, void (*rest)());  // "" or why not
    bool ready() const { return !rows_.empty(); }
    const StoreRow* find(uint64_t key) const;
    bool shape(const StoreRow& row, StoreShape* out) const;
    std::string load(uint64_t key, Blocks* out, void (*rest)()) const { return load(key, out, rest, read_, user_); }  // any of BC1, BC3, BC4 and BC7
    std::string load(uint64_t key, Blocks* out, void (*rest)(), Read read, void* user) const;
    void within(uint64_t at, uint64_t size, std::vector<uint64_t>* keys) const;  // the textures some bytes belong to, AT counted from the first page
    uint64_t body() const { return body_; }

private:
    Read read_ = nullptr;
    void* user_ = nullptr;
    uint64_t body_ = 0;
    std::vector<StoreRow> rows_;  // by key
};
uint32_t tile_place(uint32_t bx, uint32_t by, uint32_t across, int block, bool large);  // the block's number in a tiled level

}
}
