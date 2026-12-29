#include "inventory.h"

namespace vp {
namespace inventory {
namespace {

constexpr uint64_t kPlayerHandle = 0x9c, kOwnerInventory = 0x18, kInventoryStore = 0x10, kStoreReady = 0x70, kChangeCount = 0x16c;

struct Removal { uint64_t type, zero; uint32_t reason, flag; ItemId item; int64_t amount; uint32_t what, pad; uint64_t spare; };
static_assert(offsetof(Removal, reason) == 0x10 && offsetof(Removal, item) == 0x18 && offsetof(Removal, amount) == 0x28 &&
              offsetof(Removal, what) == 0x30, "removal");

MoneyGame g_game;
void (*g_log)(const char*);
}

void install(const MoneyGame& game, void (*log)(const char*)) { g_game = game, g_log = log; }
const MoneyGame& game() { return g_game; }
void (*log())(const char*) { return g_log; }

static uint64_t of(uint32_t entity) {
    const uint64_t owner = entity && g_game.owner_of ? fn<uint64_t(uint32_t)>(g_game.owner_of)(entity) : 0;
    return owner ? at<uint64_t>(owner + kOwnerInventory) : 0;
}
uint64_t mine() {
    const uint64_t player = at<uint64_t>(g_game.player);
    const uint64_t inv = player ? of(at<uint32_t>(player + kPlayerHandle)) : 0;
    const uint64_t store = inv ? at<uint64_t>(inv + kInventoryStore) : 0;
    return store && at<uint64_t>(store + kStoreReady) ? inv : 0;
}

// What the game's own give native does before it wraps a script Task around it. The Task needs a type of the running script: a wrong one breaks the script collector seconds later.
bool give_weapon(uint32_t entity, uint32_t weapon, int32_t rounds, uint32_t reason) {
    struct Give { uint8_t none[0x28]; uint32_t placed, place; uint8_t more[0x34]; uint32_t weapon; uint64_t owner; uint32_t reason; int32_t rounds; uint32_t slot, spare; uint64_t flags; };
    static_assert(sizeof(Give) == 0x88 && offsetof(Give, weapon) == 0x64 && offsetof(Give, reason) == 0x70 && offsetof(Give, slot) == 0x78, "a give");
    constexpr uint64_t kAsked = 0x190;
    constexpr uint32_t kInHand = 1, kAnySlot = 0xA1212100;
    alignas(16) static Give what;  // static, as all the game may look at after the call
    alignas(16) static uint8_t told[0x70];
    static uint32_t change;
    const uint64_t inv = g_game.add_weapon && weapon ? of(entity) : 0;
    if (!inv) return false;
    what = {{}, 1, kInHand, {}, weapon, 0, reason, rounds, kAnySlot, 0, 0};
    memset(told, 0, sizeof told), change = 0;
    fn<void(uint64_t)>(g_game.lock_take)(g_game.lock);
    fn<void(uint32_t*, uint64_t, Give*, void*)>(g_game.add_weapon)(&change, inv + kAsked, &what, told);
    fn<void(uint64_t)>(g_game.lock_release)(g_game.lock);
    return change && change != at<uint32_t>(g_game.none);
}

// The weapon of that name a person has on them that is not theirs for good (given or picked up): its number as scripts pass it. A weapon the save owns is never the answer.
bool carried(uint32_t entity, uint32_t weapon, uint32_t number[4]) {
    constexpr uint64_t kId = 8, kCount = 0x3B4, kItems = 0x3B8, kNumber = 0x20, kAbout = 0x38, kPlace = 0x48, kWhere = 0x58, kOwner = 0x5C;
    constexpr uint32_t kMost = 1024;
    const uint64_t inv = g_game.item_place && weapon ? of(entity) : 0, items = inv ? at<uint64_t>(inv + kItems) : 0;
    const uint32_t count = items ? at<uint32_t>(inv + kCount) : 0;
    for (uint32_t i = 0; i < count && i < kMost; i++) {
        const uint64_t item = at<uint64_t>(items + uint64_t{i} * 8), about = item ? at<uint64_t>(item + kAbout) : 0;
        if (!about || at<uint32_t>(about + 8) != weapon || at<uint64_t>(item + kPlace) != g_game.item_place) continue;
        if (at<uint32_t>(item + kWhere) != at<uint32_t>(inv + kId) || at<uint32_t>(item + kOwner)) continue;
        const ItemId n = at<ItemId>(item + kNumber);
        number[0] = static_cast<uint32_t>(n.a >> 32), number[1] = static_cast<uint32_t>(n.a), number[2] = static_cast<uint32_t>(n.b >> 32), number[3] = static_cast<uint32_t>(n.b);
        return true;
    }
    return false;
}

Search::Search(uint64_t find, uint64_t inv, uint32_t item, int64_t amount, const void* def) {
    list.data = list.inside;
    ok = (fn<uint32_t(uint64_t, uint32_t, int64_t, SlotList*, const void*, void*)>(find)(inv, item, amount, &list, def, nullptr) & 0xff) &&
         list.data && list.count && list.count <= kSlotsMax;
}
Search::~Search() {
    if (list.data && list.data != list.inside) fn<void(void*)>(g_game.release)(list.data);
}

uint64_t open(uint64_t inv, uint32_t reason) { return fn<uint64_t(uint64_t, uint32_t, uint32_t, uint32_t)>(g_game.open)(inv, 0, reason, 0); }

void add(uint64_t tx, uint32_t item, int64_t amount, const Slot& where, uint32_t reason) {
    alignas(16) static uint8_t change[0x200];  // static: the game still looked at a booking's memory after the call (menu, 29 Nov 2026)
    memset(change, 0, sizeof change);
    fn<void(void*, uint32_t, int64_t, const Slot*, uint32_t, uint32_t, uint32_t, ItemId, uint64_t, uint32_t)>(g_game.make_change)(
        change, item, amount, &where, where.slot, 0, reason, at<ItemId>(g_game.new_id), 0, 1);
    fn<void(uint64_t, void*, uint32_t)>(g_game.add_change)(tx, change, 0);
    fn<void(void*)>(g_game.free_change)(change);
}

bool remove(uint64_t tx, uint32_t item, const ItemId& which, int64_t amount, uint32_t reason) {
    static Removal r;
    r = {g_game.removal_type, 0, reason, 0, which, amount, item, 0, 0};
    return fn<uint32_t(uint64_t, const Removal*, uint32_t)>(g_game.remove)(tx, &r, 0) & 0xff;
}

bool finish(uint64_t inv, uint64_t tx, bool complete) {
    const bool any = at<uint32_t>(tx + kChangeCount) != 0;
    if (complete && any && (fn<uint32_t(uint64_t, uint64_t)>(g_game.commit)(inv, tx) & 0xff)) return true;
    if (any) fn<void(uint64_t)>(g_game.abort)(tx);
    fn<void(uint64_t)>(g_game.destroy)(tx);
    return false;
}

}
}
