#include "gamepics.h"

#include <string.h>

namespace vp {
namespace {

GamePics g_game;

constexpr uint32_t kRows = 0x58, kRowCount = 0x60, kRowSize = 0x68, kItem = 0x10, kGroup = 0x18, kLeastItems = 1000;
constexpr uint32_t kNobody = ~0u, kTheirs = 1u << 31, kIndex = 6, kSlotSize = 16, kReady = 0xC, kAlsoReady = 0xE;

template <class T> T at(uint64_t p) { T v; memcpy(&v, reinterpret_cast<const void*>(p), sizeof v); return v; }
bool pointer(uint64_t p) { return p >= 0x10000 && !(p >> 47) && p % 4 == 0; }
uint64_t held(uint64_t where) { const uint64_t p = where ? at<uint64_t>(where) : 0; return pointer(p) ? p : 0; }

struct TextureList { uint64_t none; uint32_t count, pad; uint32_t stride, more; uint64_t rest[2], key; };
static_assert(offsetof(TextureList, count) == 8 && offsetof(TextureList, stride) == 0x10 && offsetof(TextureList, key) == 0x28, "a script's list of textures");

}

void gamepics_install(const GamePics& game) { g_game = game; }
const GamePics& gamepics() { return g_game; }

uint32_t items_registered() {
    const uint64_t registry = held(g_game.items);
    const uint32_t n = registry && pointer(at<uint64_t>(registry + kRows)) ? at<uint16_t>(registry + kRowCount) : 0;
    return n >= kLeastItems ? n : 0;
}
ItemRow item_registered(uint32_t n) {
    if (n >= items_registered()) return {};
    const uint64_t row = at<uint64_t>(held(g_game.items) + kRows) + uint64_t{n} * kRowSize;
    return {at<uint32_t>(row + kItem), at<uint32_t>(row + kGroup)};
}

bool tile_known(uint64_t key) { return key && g_game.tile_find && pointer(reinterpret_cast<uint64_t (*)(uint64_t)>(g_game.tile_find)(key)); }
uint32_t tile_hold(uint64_t key) {
    if (!g_game.tile_hold || !tile_known(key)) return 0;
    if (reinterpret_cast<uint32_t (*)(uint64_t)>(g_game.tile_holder)(key) != kNobody) return kTheirs;  // one of the game's own has it loaded: not ours to give back
    const TextureList one = {0, 1, 0, 8, 0, {0, 0}, key};
    return reinterpret_cast<uint32_t (*)(const TextureList*)>(g_game.tile_hold)(&one) + 1;
}
void tile_let_go(uint32_t held) {
    if (held && held != kTheirs) reinterpret_cast<void (*)(uint32_t)>(g_game.tile_free)(held - 1);
}
uint64_t* tile_slot(uint64_t key) {
    const uint64_t slots = held(g_game.tile_slots), entry = key && slots ? reinterpret_cast<uint64_t (*)(uint64_t)>(g_game.tile_find)(key) : 0;
    if (!pointer(entry)) return nullptr;
    const uint64_t slot = slots + uint64_t{at<uint16_t>(entry + kIndex)} * kSlotSize;
    return at<uint8_t>(slot + kReady) && at<uint8_t>(slot + kAlsoReady) && pointer(at<uint64_t>(slot)) ? reinterpret_cast<uint64_t*>(slot) : nullptr;
}

}
