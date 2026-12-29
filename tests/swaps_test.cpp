// The game's own pictures answered with others (host/ui/swaps), against made-up game memory: put in, put in again after the game loaded its own once more, put back.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gamepics.h"
#include "swaps.h"
#include "texobj.h"

using namespace vp;
using namespace vp::ui;

struct Picture {
    alignas(16) uint8_t object[0x100] = {};
    alignas(16) uint32_t card[8] = {};
    Picture(int w, int h) {
        const uint64_t view = reinterpret_cast<uint64_t>(object) + 0x60, its_card = reinterpret_cast<uint64_t>(card);
        const uint16_t size[2] = {static_cast<uint16_t>(w), static_cast<uint16_t>(h)};
        memcpy(object + 0x28, &view, 8), memcpy(object + kTexCard, &its_card, 8), memcpy(object + kTexWidth, size, 4);
        card[1] = (kCardBc1 + 1) << kFormatAt, card[3] = 0xfac;
    }
    uint64_t at() const { return reinterpret_cast<uint64_t>(object); }
};
static Picture theirs(256, 256), again(256, 256), mine(64, 64), other(64, 64);

static uint64_t slot = theirs.at(), held_key;
static int holds;
static uint32_t names[3] = {0x111, 0x222, 0x333};
static uint64_t pictures[3] = {theirs.at(), theirs.at(), theirs.at()};
static uint8_t box[0x80];
constexpr uint64_t kDictionary = 0xb11b5;

namespace vp {
bool tile_known(uint64_t key) { return key != 5; }
uint32_t tile_hold(uint64_t key) { return held_key = key, holds++, 1; }
void tile_let_go(uint32_t) { holds--, held_key = 0; }
uint64_t* tile_slot(uint64_t key) { return key && key == held_key ? &slot : nullptr; }
namespace ui {
uint64_t texdict_find(const TexDicts&, uint64_t dict, uint32_t*) { return dict == kDictionary ? reinterpret_cast<uint64_t>(box) : 0; }
}
}

static uint64_t made(uint64_t from, void* user) {
    static const uint8_t blocks[64 * 64 * 16] = {0x40};
    ++*static_cast<int*>(user);
    return texture_like(from, blocks, 256, 256);
}
static void frames(int n) {
    for (int i = 0; i < n; i++) swaps_frame();
}

int main() {
    struct Row { uint32_t sprite, pad; uint64_t record; };
    static uint8_t records[3][0x70];
    static Row rows[3];
    static uint64_t list[2] = {reinterpret_cast<uint64_t>(rows), 3};
    const uint32_t sprites[3] = {5, 6, 0x80000000u}, draws[3] = {0x222, 0, 0x80000000u};
    for (int i = 0; i < 3; i++) memcpy(records[i] + 8, &kDictionary, 8), memcpy(records[i] + 0x40, &draws[i], 4), rows[i] = {sprites[i], 0, reinterpret_cast<uint64_t>(records[i])};
    const uint64_t to_names = reinterpret_cast<uint64_t>(names), to_pictures = reinterpret_cast<uint64_t>(pictures);
    const uint16_t count = 3;
    memcpy(box + 0x20, &to_names, 8), memcpy(box + 0x28, &count, 2), memcpy(box + 0x30, &to_pictures, 8);
    swaps_install({{1, 0, 0, 0, 0}, reinterpret_cast<uint64_t>(list), &malloc, [](uint64_t, uint64_t) { return true; }});

    int asked = 0;  // a texture of a store
    assert(!tile_swap(5, &made, &asked) && tile_swap(7, &made, &asked) && tile_answers(7) == 0 && tile_answers(8) == -1);
    frames(2);
    const uint64_t ours = slot;
    uint32_t* card;
    memcpy(&card, reinterpret_cast<const void*>(ours + kTexCard), 8);
    assert(ours != theirs.at() && asked == 1 && holds == 1 && tile_answers(7) == 1 && card_width(card) == 256 && (card[1] >> kFormatAt & 0x1ff) == kCardBc7 + 1);
    slot = again.at(), frames(1);  // the game has loaded its own again
    assert(slot != again.at() && asked == 2 && tile_answers(7) == 2);
    tile_restore(7);
    assert(slot == again.at() && holds == 1 && tile_answers(7) == -1);
    frames(12);
    assert(slot == again.at() && holds == 0);

    uint64_t dict = 0;  // a picture of a dictionary, found by the sprite that draws it
    uint32_t name = 0;
    assert(sprite_picture(5, &dict, &name) && dict == kDictionary && name == 0x222 && !sprite_picture(6, &dict, &name) && !sprite_picture(9, &dict, &name));
    assert(!picture_swap(kDictionary, 0x444, mine.at()) && !picture_swap(1, 0x222, mine.at()) && picture_swap(kDictionary, 0x222, mine.at()) && pictures[1] == mine.at());
    assert(picture_swap(kDictionary, 0x222, other.at()) && pictures[1] == other.at());
    pictures[1] = again.at(), frames(1);
    assert(pictures[1] == other.at());
    picture_restore(kDictionary, 0x222);
    assert(pictures[1] == again.at() && pictures[0] == theirs.at());

    for (int i = 0; i < 2; i++) assert(sprite_add(0x700, 0x80000000u, 0xd1c7, 0x99) && (list[1] & 0xffff) == 4);  // a new sprite, once
    const Row* const now = reinterpret_cast<const Row*>(list[0]);
    for (int i = 1; i < 4; i++) assert(now[i - 1].sprite < now[i].sprite);
    assert(sprite_picture(0x700, &dict, &name) && dict == 0xd1c7 && name == 0x99 && !sprite_add(0x701, 0x1234, 1, 1));
    puts("swaps: ok");
}
