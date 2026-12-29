#include "look.h"

#include <string.h>

namespace vp {
namespace {

LookGame g_game;

template <class T> T at(uint64_t p) { T v; memcpy(&v, reinterpret_cast<const void*>(p), sizeof v); return v; }
template <class F> F* fn(uint64_t p) { return reinterpret_cast<F*>(p); }
bool known() { return g_game.pieces != 0; }

constexpr uint64_t kModel = 0x20, kUsual = 0x2A;
uint64_t ped(const WorldRef& who) { return known() ? world_object(who, g_game.ped_class) : 0; }

struct Bucket { uint32_t room, count; uint64_t names, spare; uint64_t numbers; uint32_t gone_room, gone_count; uint64_t gone; uint8_t rest[0x28]; };
static_assert(sizeof(Bucket) == 0x58, "bucket of models");

struct Later { const void* context; uint64_t run, copy, drop; };
struct WearContext { uint32_t ped, outfit; uint8_t how, pad[3]; uint32_t none[2]; };
static_assert(sizeof(Later) == 32 && sizeof(WearContext) == 20, "orders of the game");

constexpr uint32_t kIndex = 0x1FFFF;
uint32_t pool_number(uint64_t who) {
    const uint64_t pool = at<uint64_t>(g_game.ped_pool);
    if (!pool) return kIndex;
    const uint64_t first = at<uint64_t>(pool), lives = at<uint64_t>(pool + 0x20);
    const uint32_t size = at<uint32_t>(pool + 8);
    if (!first || !lives || !size || who < first) return kIndex;
    const uint32_t i = static_cast<uint32_t>((who - first) / size) & kIndex;
    return (at<uint32_t>(lives + uint64_t{i} * 4) & ~kIndex) | i;
}
}

void look_install(const LookGame& game) { g_game = game; }

bool look_ped(const WorldRef& who) { return ped(who) != 0; }
uint64_t look_model_of(const WorldRef& who) {
    const uint64_t p = ped(who);
    return p ? at<uint64_t>(p + kModel) : 0;
}
uint64_t look_model(uint64_t name, uint32_t* number) {
    const uint32_t buckets = g_game.models ? at<uint32_t>(g_game.models + 4) : 0;
    if (!name || !buckets) return 0;
    const Bucket b = at<Bucket>(g_game.models + 8 + name % buckets * sizeof(Bucket));
    uint32_t i = 0;
    while (i < b.count && at<uint64_t>(b.names + uint64_t{i} * 8) != name) i++;
    if (i >= b.count) return 0;
    const uint32_t n = at<uint32_t>(b.numbers + uint64_t{i} * 4) & kNoModel;
    for (uint32_t k = 0; k < b.gone_count; k++)
        if ((at<uint32_t>(b.gone + uint64_t{k} * 4) & kNoModel) == n) return 0;
    const uint64_t there = at<uint64_t>(g_game.model_there), files = at<uint64_t>(g_game.model_files);
    if (n == kNoModel || !there || !files || !(at<uint8_t>(there + n / 8) >> n % 8 & 1)) return 0;
    if (number) *number = n;
    return at<uint64_t>(files + uint64_t{n} * at<uint32_t>(g_game.model_apart));
}
uint64_t look_pieces(uint32_t entity) { return known() && entity != kNobody ? fn<uint64_t(uint32_t)>(g_game.pieces)(entity) : 0; }

void look_take_off(uint32_t entity, const uint32_t* categories, uint32_t count, uint8_t how) {
    const uint64_t pieces = look_pieces(entity), info = pieces ? fn<uint64_t(uint32_t)>(g_game.ped_info)(entity) : 0;
    if (!info || !categories || !count) return;
    fn<void(uint64_t, const uint32_t*, uint32_t, uint32_t, void*)>(g_game.take_off)(pieces, categories, count, how ? how : at<uint8_t>(info + kUsual), nullptr);
}
void look_take_off_item(uint32_t entity, uint32_t item, uint32_t how) {
    if (look_pieces(entity)) fn<void(uint32_t, uint32_t, uint32_t)>(g_game.take_off_item)(entity, item, how);
}

void look_key(PieceKey* out, uint32_t item, uint32_t sex, uint32_t pack) {
    *out = {};
    if (known()) fn<void(PieceKey*, uint32_t, uint32_t, uint32_t)>(g_game.piece_key)(out, item, sex, pack);
}
bool look_ready(const PieceKey& key) {
    const PieceKey copy = key;
    return known() && fn<bool(const PieceKey*)>(g_game.piece_ready)(&copy);
}
bool look_load(const PieceKey& key) {
    if (!known()) return false;
    const PieceKey copy = key;
    alignas(16) const float nowhere[4] = {};
    const Later nothing = {};
    return fn<uint64_t(const PieceKey*, uint32_t, const float*, Later, Later)>(g_game.piece_load)(&copy, 0, nowhere, nothing, nothing) != 0;
}

void look_whole(PieceKey* out, uint32_t model, uint32_t which) {
    *out = {};
    if (known()) fn<void(PieceKey*, uint32_t, uint32_t)>(g_game.whole_key)(out, model, which);
}
uint64_t look_file(const PieceKey& key) {
    uint64_t low;
    uint32_t high;
    memcpy(&low, &key, 8), memcpy(&high, &key.body, 4);
    return known() ? fn<uint64_t(uint64_t, uint32_t)>(g_game.whole_file)(low, high) : 0;
}
bool look_put_on(const WorldRef& who, const PieceKey& key, uint8_t how, uint64_t mark) {
    const uint64_t p = ped(who);
    if (!p || !look_file(key)) return false;
    uint64_t low;
    uint32_t high;
    memcpy(&low, &key, 8), memcpy(&high, &key.body, 4);
    const Later nothing = {};
    return fn<bool(uint64_t, uint64_t, uint32_t, uint32_t, uint32_t, uint64_t, uint64_t, Later, Later)>(g_game.put_on)(p, low, high, how, 0, mark, 0, nothing, nothing);
}

// The named numbers the game shapes a body from (fat and muscle of each part, breasts, hips ...) lie in a store of the person's own: a list of names, each with the place of its value.
namespace {
constexpr uint64_t kStores = 0xD8, kStoreOf = 0xC0, kStoreList = 0x10, kNames = 0x20, kNameCount = 0x50, kValues = 0x68, kLive = 0xF0, kAtOnce = 0xF1;
constexpr uint32_t kBodyName = 0x2DEEFADD, kMostNames = 4096;
struct BodyName { uint32_t id, kind; uint16_t none, place; };
static_assert(sizeof(BodyName) == 12, "a control's name");
bool pointer(uint64_t p) { return p >= 0x10000 && !(p >> 47); }
uint64_t body_of(const WorldRef& who) {
    const uint64_t p = g_game.body_set ? ped(who) : 0, stores = p ? at<uint64_t>(p + kStores) : 0;
    const uint8_t place = pointer(stores) ? at<uint8_t>(stores + kStoreOf + at<uint8_t>(g_game.body_kind)) : 0xFF;
    const uint64_t store = place == 0xFF ? 0 : at<uint64_t>(stores + kStoreList + uint64_t{place} * 8);
    return pointer(store) && at<uint8_t>(store + kLive) == 1 && pointer(at<uint64_t>(store + kNames)) && pointer(at<uint64_t>(store + kValues)) ? store : 0;
}
template <class F> void each_control(uint64_t store, F f) {
    const uint64_t names = at<uint64_t>(store + kNames), values = at<uint64_t>(store + kValues);
    const uint32_t count = at<uint32_t>(store + kNameCount);
    for (uint32_t i = 0; i < count && count <= kMostNames; i++) {
        const BodyName n = at<BodyName>(names + uint64_t{i} * sizeof(BodyName));
        if (n.kind == kBodyName && f(BodyControl{n.id, at<float>(values + uint64_t{n.place} * 4)})) return;
    }
}
}
int look_body(const WorldRef& who, BodyControl* out, int room) {
    const uint64_t store = body_of(who);
    int n = 0;
    if (!store) return kNoBody;
    each_control(store, [&](const BodyControl& c) {
        if (n < room) out[n] = c;
        n++;
        return false;
    });
    return n;
}
bool look_body_get(const WorldRef& who, uint32_t id, float* value) {
    const uint64_t store = body_of(who);
    bool found = false;
    if (!store) return false;
    each_control(store, [&](const BodyControl& c) {
        if (c.id == id) *value = c.value, found = true;
        return found;
    });
    return found;
}
bool look_body_set(const WorldRef& who, uint32_t id, float value) {
    float now;
    if (!look_body_get(who, id, &now)) return false;
    const uint64_t store = body_of(who);
    fn<void(uint64_t, uint32_t, float)>(g_game.body_set)(store, id, value);
    if (!at<uint8_t>(store + kAtOnce)) return true;  // the game notes it down and puts it in with its next update
    return look_body_get(who, id, &now) && now - value < 1e-3f && value - now < 1e-3f;
}

uint32_t look_outfit(uint8_t kind, uint8_t* created) {
    uint32_t outfit = kNoOutfit;
    uint8_t is_new = 0;
    if (known()) fn<void(uint32_t*, uint8_t*, uint32_t)>(g_game.outfit_new)(&outfit, &is_new, kind);
    if (created) *created = is_new;
    return outfit;
}
bool look_tie(const WorldRef& who, uint32_t outfit, uint8_t how) {
    const uint64_t p = ped(who);
    return p && fn<bool(uint64_t, uint32_t, uint32_t)>(g_game.outfit_tie)(p, outfit, how);
}
void look_fill(uint32_t outfit, const WorldRef& who, const uint32_t* item) {
    const uint64_t p = ped(who);
    if (p) fn<void(uint32_t, uint64_t, const uint32_t*, uint64_t, uint64_t, uint32_t)>(g_game.outfit_fill)(outfit, p, item, 0, 0, 0);
}
bool look_wear(uint32_t outfit, const WorldRef& who, uint8_t how) {
    const uint64_t p = ped(who);
    const uint32_t number = p ? pool_number(p) : kIndex;
    if (number == kIndex) return false;
    const WearContext wear = {number, outfit, how, {}, {}};
    const Later built = {&wear, g_game.built, g_game.built_copy, g_game.nothing}, failed = {&outfit, g_game.failed, g_game.failed_copy, g_game.nothing};
    return fn<bool(uint32_t, uint32_t, Later, Later)>(g_game.outfit_build)(outfit, 1, built, failed);
}
bool look_outfit_load(uint32_t outfit) {
    constexpr uint32_t kFromScripts = 6;
    const Later nothing = {};
    return known() && (outfit & 0xFFFF) != 0xFFFF && fn<bool(uint32_t, uint32_t, Later, Later)>(g_game.outfit_build)(outfit, kFromScripts, nothing, nothing);
}
void look_drop(uint32_t outfit) {
    if (known() && (outfit & 0xFFFF) != 0xFFFF) fn<void(uint32_t)>(g_game.outfit_free)(outfit);
}

}
