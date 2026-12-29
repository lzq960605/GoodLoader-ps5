#pragma once
#include <stdint.h>

namespace vp {

struct LooseGame {
    uint64_t raw;
    uint64_t get_entry;
    uint64_t modules;
    uint64_t manager;
    uint64_t handles;
    uint64_t resources;
    uint64_t order;
    uint64_t can_drop;
    uint64_t drop;
    uint64_t uses;
    uint64_t store_add;
    uint64_t clip_add;
    uint64_t enlist;
    uint64_t model_add;   // of the stores of models, dictionaries of them, fragments, textures: names of 64 bits
    uint64_t types_add;   // of the store of archetypes (.ztyp)
    uint64_t fx_add;      // of the store of particles
    uint64_t types_hold;  // takes the name of an archetype file: the game loads it and keeps it, as it does with those of its own extra packs
};
void loose_install(const LooseGame& game);

enum class Loose {
    Done,
    Busy,
    Off,
    NoFile,
    BadFile,
    BadKind,
    NoSlot,
    Full,
    Graphics,
};
struct LooseFacts { uint32_t handle, index, before, version, wanted; uint64_t pages, size; int32_t uses; bool dropped, added; uint32_t kind; bool clips, types; };
struct LooseFile { const char* path; uint32_t flags; uint64_t pages, size, time; };
Loose loose_put(const LooseFile& file, LooseFacts* facts, bool may_drop = true);
bool loose_holds(const LooseFacts& facts);
bool loose_is_types(const LooseFacts& facts);  // a new archetype file: what it describes exists only once the game holds it
void loose_hold_types(const char* path);
bool loose_loaded(const LooseFacts& facts);
const char* loose_text(Loose r);

}
