#include "../../host/core/gamepics.h"
#include "../../host/ui/bc7.h"
#include "../../host/ui/swaps.h"
#include "../../host/ui/texobj.h"
#include "../../host/ui/ui.h"
#include "../../payload/blockorder.h"
#include "../dll/loose_files.h"
#include "../web/picture.h"
#include "gamestore.h"
#include "pictures.h"
#include "store.h"
#include "vfs.h"
#include "vicehook.h"

#include <strings.h>

#include <algorithm>
#include <memory>

// The game's own pictures answered with a mod's: uiPicture*, mapSprite*, textureSwap*, textureReplace; and streamFiles, the loose files it reads from mods
namespace vp {
namespace pe {
namespace {

constexpr uint64_t kTxdExists = 0x883D2D2F45FE9C4Dull, kTxdRequest = 0x4B9BA7B224E42F80ull, kTxdLoaded = 0xEAF6001B418DA6E2ull;
constexpr uint32_t kBankSprite = ui::joaat("blip_location_bank");
constexpr size_t kMostFile = 32u << 20, kGroup = BLOCK_GROUP;
constexpr uint32_t kMostPiece = 16u << 20;

int dictionary(const char* name) {  // 1 loaded, 0 on its way, -1 the game has none of that name
    if (!tick_thread() || !good_text(name, 200)) return -1;
    const uint64_t key = name64(name);
    if (!(ask(kTxdExists, key)[0] & 0xff)) return -1;
    ask(kTxdRequest, key, 0);
    return ask(kTxdLoaded, key)[0] & 0xff ? 1 : 0;
}
uint64_t texture_of(const char* what, const char* dict, const char* texture) {
    const int state = dictionary(dict);
    if (!good_text(texture, 200)) return 0;
    if (state <= 0) return logf("[pictures] %s: %s %s", what, dict ? dict : "(none)", state ? "is no texture dictionary of the game" : "is still loading: pictureDictionaryLoad it first"), 0;
    const ui::TexLookup lookup = ui::ui_texture_lookup();
    const uint64_t found = lookup ? lookup(name64(dict), ui::joaat(texture)) : 0;
    if (!found) logf("[pictures] %s: %s has no texture %s", what, dict, texture);
    return found;
}

// uiPictureSwap: a texture of the game's stores, by its key, shown as a texture of a dictionary
std::vector<uint64_t> g_ui_pictures;
struct SpriteSwap { uint32_t sprite; uint64_t dict; uint32_t name; uint64_t texture; };
std::vector<SpriteSwap> g_sprites;  // the last one of a picture shows
uint64_t as_it_is(uint64_t, void* user) { return reinterpret_cast<uint64_t>(user); }
int ui_picture_swap(uint64_t key, const char* dict, const char* texture) {
    const uint64_t t = key ? texture_of("uiPictureSwap", dict, texture) : 0;
    if (!t || !ui::tile_swap(key, &as_it_is, reinterpret_cast<void*>(t))) return 0;
    if (std::find(g_ui_pictures.begin(), g_ui_pictures.end(), key) == g_ui_pictures.end()) g_ui_pictures.push_back(key);
    return 1;
}
void ui_picture_restore(uint64_t key) {
    for (size_t i = 0; i < g_ui_pictures.size();) {
        if (key && g_ui_pictures[i] != key) { i++; continue; }
        ui::tile_restore(g_ui_pictures[i]), g_ui_pictures.erase(g_ui_pictures.begin() + static_cast<long>(i));
    }
}

uint32_t map_sprite_add(const char* dict, const char* texture) {
    if (!texture_of("mapSpriteAdd", dict, texture)) return 0;
    const uint32_t sprite = ui::joaat((std::string("vh:") + dict + "/" + texture).c_str());
    if (ui::sprite_add(sprite, kBankSprite, name64(dict), ui::joaat(texture))) return sprite;
    return logf("[pictures] mapSpriteAdd: the game's list of sprites is not as expected"), 0;
}
int map_sprite_swap(uint32_t sprite, const char* dict, const char* texture) {
    const uint64_t t = sprite ? texture_of("mapSpriteSwap", dict, texture) : 0;
    SpriteSwap s = {sprite, 0, 0, t};
    if (!t) return 0;
    if (!ui::sprite_picture(sprite, &s.dict, &s.name)) return logf("[pictures] mapSpriteSwap: the game has no map sprite %08x, or one without a picture of its own", sprite), 0;
    if (!ui::picture_swap(s.dict, s.name, t)) return logf("[pictures] mapSpriteSwap: the picture of %08x is not loaded, or too many are swapped", sprite), 0;
    g_sprites.erase(std::remove_if(g_sprites.begin(), g_sprites.end(), [&](const SpriteSwap& o) { return o.sprite == sprite; }), g_sprites.end());
    return g_sprites.push_back(s), 1;
}
void map_sprite_restore(uint32_t sprite) {  // an added sprite stays in the game's list: a marker may still show it
    for (size_t i = 0; i < g_sprites.size();) {
        if (sprite && g_sprites[i].sprite != sprite) { i++; continue; }
        const SpriteSwap was = g_sprites[i];
        g_sprites.erase(g_sprites.begin() + static_cast<long>(i));
        const auto other = std::find_if(g_sprites.rbegin(), g_sprites.rend(), [&](const SpriteSwap& o) { return o.dict == was.dict && o.name == was.name; });
        if (other == g_sprites.rend()) ui::picture_restore(was.dict, was.name);
        else ui::picture_swap(was.dict, was.name, other->texture);
    }
}

// textureSwapAdd: other bytes for a piece of the store's file; textureReplace: a PNG for a whole texture. Both end as one texture of ours per key.
struct Swap {
    int id;
    uint64_t at;     // of a piece: its first byte among the textures' own
    uint64_t key;    // of a whole texture
    std::string bytes;  // of the piece, in a PC's order; or the PNG until it is read
    std::vector<uint64_t> keys;
};
struct Answer {
    uint64_t key, texture;
    Blocks blocks;
    bool told;
};
std::vector<std::unique_ptr<Swap>> g_swaps;
std::vector<std::unique_ptr<Answer>> g_answers;
int g_next_id;
bool g_working, g_changed;
int g_kind;  // how the bytes of the texture that is being read are ordered inside a group

uint64_t make_answer(uint64_t theirs, void* user) {
    Answer& a = *static_cast<Answer*>(user);
    if (!a.texture && !a.blocks.bytes.empty()) {
        const int w = ui::tex_field<uint16_t>(theirs, ui::kTexWidth), h = ui::tex_field<uint16_t>(theirs, ui::kTexHeight);
        if (a.blocks.w * h != a.blocks.h * w) {
            logf("[pictures] texture %016llx: the picture is %d x %d, the game's %d x %d: left alone", static_cast<unsigned long long>(a.key), a.blocks.w, a.blocks.h, w, h);
            return a.blocks.bytes = {}, 0;
        }
        a.texture = ui::texture_like(theirs, a.blocks.bytes.data(), a.blocks.w, a.blocks.h);
        a.blocks.bytes = {};
        if (!a.told) a.told = true, logf("[pictures] texture %016llx: %s, %d x %d", static_cast<unsigned long long>(a.key), a.texture ? "swapped" : "cannot be swapped", a.blocks.w, a.blocks.h);
    }
    return a.texture;
}
Answer* answer_of(uint64_t key) {
    for (const auto& a : g_answers)
        if (a->key == key) return a.get();
    return nullptr;
}
void give(uint64_t key, Blocks blocks) {
    Answer* a = answer_of(key);
    if (!a) g_answers.push_back(std::make_unique<Answer>(Answer{key, 0, {}, false})), a = g_answers.back().get();
    ui::texture_drop(a->texture);
    a->blocks = std::move(blocks), a->texture = 0;
    if (!ui::tile_swap(key, &make_answer, a)) logf("[pictures] texture %016llx: the game has no such texture, or too many are swapped", static_cast<unsigned long long>(key));
}

int64_t read_swapped(void*, uint64_t at, void* out, uint32_t n) {
    const Store* const store = picture_store();
    if (!store || !picture_store_read(at, out, n)) return -1;
    const uint64_t from = at - store->body();
    for (const auto& s : g_swaps) {
        if (s->key || s->at >= from + n || s->at + s->bytes.size() <= from) continue;
        for (uint64_t g = std::max(from, s->at) / kGroup * kGroup; g < from + n && g < s->at + s->bytes.size(); g += kGroup) {
            uint8_t pc[kGroup] = {}, here[kGroup];
            const uint64_t in = g - s->at, left = s->bytes.size() - in;
            memcpy(pc, s->bytes.data() + in, static_cast<size_t>(std::min<uint64_t>(kGroup, left)));
            const uint32_t size = g_kind == BLOCKS_OF_8 ? 8 : 16;
            for (uint32_t i = 0; i < kGroup / size; i++) memcpy(here + (g_kind == BLOCKS_SAME ? i : block_from(i, g_kind)) * size, pc + i * size, size);
            const uint64_t low = std::max(g, from), high = std::min(g + std::min<uint64_t>(kGroup, left), from + n);
            if (high > low) memcpy(static_cast<uint8_t*>(out) + (low - from), here + (low - g), static_cast<size_t>(high - low));
        }
    }
    return n;
}

void look_at_pieces() {
    const Store* const store = picture_store();
    std::vector<uint64_t> keys;
    if (!store) return;
    for (const auto& s : g_swaps)
        if (!s->key) s->keys.clear(), store->within(s->at, s->bytes.size(), &s->keys), keys.insert(keys.end(), s->keys.begin(), s->keys.end());
    std::sort(keys.begin(), keys.end()), keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
    std::vector<uint64_t> same;
    for (const uint64_t key : keys) {
        Blocks was, now;
        StoreShape shape;
        if (!store->shape(*store->find(key), &shape)) continue;
        g_kind = !shape.large ? BLOCKS_SAME : shape.block == 8 ? BLOCKS_OF_8 : BLOCKS_OF_16;
        if (!store->load(key, &was, &rest_now_and_then).empty() || !store->load(key, &now, &rest_now_and_then, &read_swapped, nullptr).empty()) continue;
        if (was.bytes == now.bytes) same.push_back(key);
        else give(key, std::move(now));
    }
    for (const auto& s : g_swaps)  // a piece is about more than one texture: only those it changes count as its own
        s->keys.erase(std::remove_if(s->keys.begin(), s->keys.end(), [&](uint64_t k) { return std::binary_search(same.begin(), same.end(), k); }), s->keys.end());
}
void read_png(Swap* s) {
    int w = 0, h = 0;
    uint32_t* const px = web::picture_decode(s->bytes, &w, &h, &rest_now_and_then);
    s->bytes = {};
    if (!px) return logf("[pictures] textureReplace: the picture for %016llx cannot be read", static_cast<unsigned long long>(s->key));
    Blocks b;
    b.w = w, b.h = h, b.bytes.resize(static_cast<size_t>(b.across()) * static_cast<size_t>((h + 3) / 4) * 16);
    for (int y = 0; y < h; y += 4, rest_now_and_then())
        for (int x = 0; x < w; x += 4) {
            uint32_t some[16];
            for (int i = 0; i < 16; i++) {
                const uint32_t p = px[static_cast<size_t>(std::min(y + i / 4, h - 1)) * static_cast<size_t>(w) + static_cast<size_t>(std::min(x + i % 4, w - 1))], a = p >> 24;
                const auto part = [&](int from) { return ((p >> from & 255) * a + 127) / 255; };
                some[i] = a << 24 | part(0) << 16 | part(8) << 8 | part(16);
            }
            ui::bc7_encode(some, &b.bytes[static_cast<size_t>(y / 4 * b.across() + x / 4) * 16]);
        }
    free(px);
    give(s->key, std::move(b));
}
void work() {
    while (g_changed) {
        g_changed = false;
        bool pieces = false;
        for (size_t i = 0; i < g_swaps.size(); i++) {
            if (g_swaps[i]->key && !g_swaps[i]->bytes.empty()) read_png(g_swaps[i].get());
            pieces = pieces || !g_swaps[i]->key;
        }
        for (int tries = 0; pieces && tries < 100 && !picture_store(); tries++)
            if (!host_wait(100)) break;
        if (pieces) look_at_pieces();
        for (const auto& a : g_answers) {
            bool wanted = false;
            for (const auto& s : g_swaps) wanted = wanted || std::find(s->keys.begin(), s->keys.end(), a->key) != s->keys.end();
            if (!wanted) ui::tile_restore(a->key), ui::texture_drop(a->texture), a->texture = 0;
        }
    }
    g_working = false;
}
int change(std::unique_ptr<Swap> s) {
    const int id = s ? s->id = ++g_next_id : 0;
    if (s) g_swaps.push_back(std::move(s));
    g_changed = true;
    if (!g_working) g_working = host_start_script(&work);
    return id;
}

bool is_ui_store(const char* store) {
    constexpr char kName[] = "ttdb_ui.ttpf";
    const size_t n = store ? strlen(store) : 0;
    return !store || (n >= sizeof kName - 1 && !strcasecmp(store + n - (sizeof kName - 1), kName));
}
int texture_swap_add(const char* store, uint64_t offset, uint32_t stored, uint32_t size, const void* bytes) {
    const int64_t at = bytes && size && size <= kMostPiece && is_ui_store(store) ? gamestore_place(offset) : -1;
    if (at < 0) return logf("[pictures] textureSwapAdd %s, %llx, %u bytes: %s", store ? store : "(any store)", static_cast<unsigned long long>(offset), stored,
                            is_ui_store(store) ? "no piece begins there in the file as mods read it here" : "on the PS5 mods can only read the store ttdb_ui.ttpf"), 0;
    return change(std::make_unique<Swap>(Swap{0, static_cast<uint64_t>(at), 0, std::string(static_cast<const char*>(bytes), size), {}}));
}
int texture_replace(const char* store, uint64_t key, const char* png) {
    wchar_t wide[kPathMax];
    char local[kPathMax];
    VfsStat there;
    size_t size = 0;
    int w = 0, h = 0;
    if (!good_text(store, 300) || !good_text(png, kPathMax) || !tile_known(key)) return logf("[pictures] textureReplace: the game has no texture %016llx", static_cast<unsigned long long>(key)), 0;
    if (MultiByteToWideChar(CP_UTF8, 0, png, -1, wide, kPathMax) <= 0 || !local_path(wide, local, sizeof local) || !vfs_stat(local, &there) || there.size > kMostFile)
        return logf("[pictures] textureReplace %s: no such file", png), 0;
    char* const bytes = vfs_load(local, &size);
    std::string file = bytes ? std::string(bytes, size) : std::string();
    free(bytes);
    if (!web::picture_size(file, &w, &h)) return logf("[pictures] textureReplace %s: not a picture that can be read", png), 0;
    StoreShape shape;
    if (const Store* const ours = is_ui_store(store) ? picture_store() : nullptr)
        if (const StoreRow* const row = ours->find(key); row && ours->shape(*row, &shape) && (shape.w != w || shape.h != h))
            return logf("[pictures] textureReplace %s: it is %d x %d, the texture %d x %d", png, w, h, shape.w, shape.h), 0;
    return change(std::make_unique<Swap>(Swap{0, 0, key, std::move(file), {key}}));
}
int texture_swap_remove(int id) {
    for (size_t i = 0; i < g_swaps.size(); i++)
        if (g_swaps[i]->id == id) return g_swaps.erase(g_swaps.begin() + static_cast<long>(i)), change(nullptr), 1;
    return 0;
}
int texture_swap_reads(int id) {
    for (const auto& s : g_swaps) {
        if (s->id != id) continue;
        int n = 0;
        for (const uint64_t key : s->keys) n += std::max(0, ui::tile_answers(key));
        return n;
    }
    return -1;
}

struct StreamFile { char name[256]; uint32_t hash, type; uint64_t key; uint32_t index, flags; };
static_assert(sizeof(StreamFile) == 280, "VhStreamFile");
int stream_files(uint32_t type, StreamFile* out, int cap) {
    constexpr uint32_t kClips = 67, kReplaced = 1, kAdded = 2;  // the number a mod asks for clip dictionaries by; the other kinds have the PS5's numbers
    int n = 0;
    LooseItem item;
    for (int i = 0; loose_item(i, &item); i++) {
        const uint32_t kind = item.clips ? kClips : item.kind;
        if (type && type != kind) continue;
        if (out && n < cap) {
            StreamFile& f = out[n];
            const char *const slash = strrchr(item.path, '/'), *const name = slash ? slash + 1 : item.path, *const dot = strrchr(name, '.');
            snprintf(f.name, sizeof f.name, "%.*s", static_cast<int>(dot ? dot - name : static_cast<ptrdiff_t>(strlen(name))), name);
            f.hash = ui::joaat(f.name), f.type = kind, f.key = name64(f.name), f.index = item.index, f.flags = item.added ? kAdded : kReplaced;
        }
        n++;
    }
    return n;
}

const Row kRows[] = {
    VP_ROW_AS("streamFiles", stream_files), VP_ROW_AS("pictureDictionaryLoad", dictionary), VP_ROW_AS("uiPictureSwap", ui_picture_swap), VP_ROW_AS("uiPictureRestore", ui_picture_restore),
    VP_ROW_AS("mapSpriteAdd", map_sprite_add), VP_ROW_AS("mapSpriteSwap", map_sprite_swap), VP_ROW_AS("mapSpriteRestore", map_sprite_restore),
    VP_ROW_AS("textureSwapAdd", texture_swap_add), VP_ROW_AS("textureSwapRemove", texture_swap_remove), VP_ROW_AS("textureReplace", texture_replace),
    VP_ROW_AS("textureSwapReads", texture_swap_reads),
};
}

const Family kSwapFamily = {table_of(kRows), nullptr, &ui::swaps_frame};

}
}
