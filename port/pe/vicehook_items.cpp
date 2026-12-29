#include "../../host/core/game_hash.h"
#include "../../host/core/guns.h"
#include "../../host/core/inventory.h"
#include "../../host/core/tuning.h"
#include "people_rules.h"
#include "vicehook.h"
#include "weapon_fields.h"

extern "C" int eventEmit(const char* name, const char* json);

namespace vp {
namespace pe {
namespace {

constexpr uint64_t kInventoryOf = 0x5C09919CEC2DCB5Dull, kCountOf = 0x0368842118780FA2ull, kHasWeapon = 0x770BD74372134FD0ull, kIsWeapon = 0xA30CCB4C6C838EE9ull,
                   kIsItem = 0x77CCC02E92A2AE4Eull, kAmmoOf = 0xCD94608B80152C74ull, kFirstAmmo = 0x70CEED7D1368EFE5ull, kMostAmmo = 0x85DF36CC23E9EDD3ull, kAmmoCount = 0xAA86B93EC62DDFCEull, kSetAmmo = 0xEE189281A02E1E0Full,
                   kInHand = 0x465FE2ABC5781BB4ull, kTakeInHand = 0xAB6883F352096D4Dull, kRemoveNumber = 0x6E7EEB7AAE3C48EAull;
constexpr uint32_t kDefault = 0xE4DF46D5, kGone = 0x3B8F078A;

bool yes(const uint64_t* r) { return r[0] & 0xff; }
int item_count(WorldRef ped, uint32_t item) {
    if (!item || !(ped.a || ped.b) || !tick_thread()) return -1;
    const uint32_t inventory = static_cast<uint32_t>(ask(kInventoryOf, ped.a, ped.b)[0]);
    return static_cast<int32_t>(ask(kCountOf, inventory, item, 1)[0]);
}
bool has_weapon(const WorldRef& ped, uint32_t weapon) { return yes(ask(kHasWeapon, ped.a, ped.b, weapon, 0, 0)); }

int refused(const char* what, uint32_t item, const char* why) {
    static uint32_t last;
    if (last != item) last = item, logf("%s: 0x%08X: %s", what, item, why);
    return 0;
}

constexpr int kFull = -1;
int fitting(const WorldRef& ped, uint32_t weapon, uint32_t ammo, int wanted) {
    alignas(16) int32_t most[4] = {};
    ask(kMostAmmo, ped.a, ped.b, most, weapon);
    const int have = static_cast<int32_t>(ask(kAmmoCount, ped.a, ped.b, ammo)[0]);
    return ammo_that_fits(most[0], have, wanted);
}
// One weapon with its rounds; a weapon the person has already only gets the rounds, a second give would make a second copy of it.
bool hand_over(const WorldRef& ped, uint32_t weapon, int rounds, bool had) {
    const uint32_t ammo = static_cast<uint32_t>((had ? ask(kAmmoOf, ped.a, ped.b, weapon) : ask(kFirstAmmo, weapon))[0]);  // the first one knows only weapons the person carries
    const int more = ammo ? fitting(ped, weapon, ammo, rounds) : 0;
    if (!had) return inventory::give_weapon(world_entity(ped), weapon, more, kDefault);
    if (more > 0) ask(kSetAmmo, ped.a, ped.b, ammo, static_cast<int32_t>(ask(kAmmoCount, ped.a, ped.b, ammo)[0]) + more, 0);
    return true;
}
// The game books a give and carries it out some frames later.
bool lands(const WorldRef& ped, uint32_t item, bool had, int before) {
    constexpr int kFrames = 120;
    for (int i = 0; i < kFrames; i++) {
        if ((!had && has_weapon(ped, item)) || item_count(ped, item) > before) return true;
        if (!thread_yield(0)) return false;
    }
    return false;
}
int give_weapon(WorldRef ped, uint32_t weapon) {
    if (!weapon || !tick_thread() || !entity_there(ped)) return 0;
    if (!yes(ask(kIsWeapon, weapon))) return refused("giveWeapon", weapon, "the game has no weapon of that name");
    const bool had = has_weapon(ped, weapon);
    const int before = item_count(ped, weapon);
    if (!hand_over(ped, weapon, kFull, had)) return refused("giveWeapon", weapon, "the game turned it down (no room for one more of its kind?)");
    return had || lands(ped, weapon, had, before) || refused("giveWeapon", weapon, "it never reached the person");
}
int give_item(WorldRef ped, uint32_t item, int count) {
    constexpr int kMost = 65535;
    if (!item || count < 1 || count > kMost || !tick_thread() || !entity_there(ped)) return 0;
    const bool had = has_weapon(ped, item);
    const int before = item_count(ped, item);
    if (yes(ask(kIsWeapon, item))) {
        if (!hand_over(ped, item, count, had)) return refused("giveItem", item, "the game turned it down (no room for one more of its kind?)");
        return !had && lands(ped, item, had, before);
    }
    if (!yes(ask(kIsItem, item, 0))) return refused("giveItem", item, "the game has no item of that name");
    ItemPlaces where;
    if (!same_entity(ped, player())) return refused("giveItem", item, "only the player's own inventory takes things that are no weapons");
    if (item_places(item, count, &where) != ItemResult::Ok || item_add(item, kHashEarn, where) != ItemResult::Ok) return refused("giveItem", item, "the game turned it down (no place for it)");
    return lands(ped, item, had, before);
}

constexpr int kMostWheel = 32;
constexpr uint32_t kGoneMs = 3000, kAgainMs = 5000, kChosenMs = 2000, kEveryMs = 250;
struct Wheel { uint32_t item; bool ours, leaving; uint32_t gone, tried; };
Wheel g_wheel[kMostWheel];
int g_wheel_count;
uint32_t g_wheel_gave;
int wheel_of(uint32_t item) {
    for (int i = 0; i < g_wheel_count; i++)
        if (g_wheel[i].item == item) return i;
    return -1;
}
uint32_t in_hand(const WorldRef& ped) {
    alignas(16) uint32_t weapon[4] = {};
    ask(kInHand, ped.a, ped.b, weapon, 0, 0);
    return weapon[0];
}
int wheel_give(uint32_t item) {
    const int done = give_weapon(player(), item);
    g_wheel_gave = host_ms();
    return done;
}
int wheel_add(uint32_t item) {
    if (!item || !tick_thread()) return 0;
    int i = wheel_of(item);
    if (i < 0 && g_wheel_count == kMostWheel) return 0;
    if (i >= 0) g_wheel[i].leaving = false;
    const bool had = has_weapon(player(), item);
    if (!had && !wheel_give(item)) return 0;
    i = wheel_of(item);
    if (i < 0) g_wheel[g_wheel_count++] = {item, !had, false, 0, 0};
    else g_wheel[i].ours = g_wheel[i].ours || !had;
    return 1;
}
// Takes ours back out: one nobody owns. The person's own weapon of the same name stays, whatever happened since.
bool wheel_take(uint32_t item) {
    const WorldRef me = player();
    alignas(16) static uint32_t number[4];
    if (!inventory::carried(world_entity(me), item, number)) return true;
    ask(kRemoveNumber, me.a, me.b, number, kGone);
    constexpr int kFrames = 30;
    for (int i = 0; i < kFrames && thread_yield(0); i++) {
        uint32_t still[4];
        if (!inventory::carried(world_entity(player()), item, still)) return true;
    }
    return false;
}
void wheel_drop(uint32_t item) {
    const int i = wheel_of(item);
    if (i >= 0) g_wheel[i] = g_wheel[--g_wheel_count];
}
int wheel_remove(uint32_t item) {
    const int i = tick_thread() ? wheel_of(item) : -1;
    if (i < 0) return 0;
    if (!g_wheel[i].ours) return wheel_drop(item), 1;
    g_wheel[i].leaving = true;
    if (!wheel_take(item)) return 0;
    return wheel_drop(item), 1;
}
int wheel_has(uint32_t item) { return item && tick_thread() && has_weapon(player(), item); }
void wheel_keep(uint32_t item) {
    const WorldRef me = player();
    const bool here = has_weapon(me, item);
    Wheel& w = g_wheel[wheel_of(item)];
    if (w.leaving) {
        if (wheel_take(item)) wheel_drop(item);
        return;
    }
    if (!wheel_again(w.gone, w.tried, here, host_ms(), kGoneMs, kAgainMs) || !entity_there(me)) return;
    const uint32_t held = in_hand(me);
    if (!wheel_give(item)) return;
    if (const int i = wheel_of(item); i >= 0) g_wheel[i].ours = true;
    if (held && held != item) ask(kTakeInHand, me.a, me.b, held, 1, 0, 0, 1, 0);  // a give puts it in the hand: back to what was there
}
void wheel_script() {
    static uint32_t hand;
    for (;; host_wait(kEveryMs)) {
        thread_enter(thread_game());
        uint32_t items[kMostWheel];
        const int n = g_wheel_count;
        for (int i = 0; i < n; i++) items[i] = g_wheel[i].item;
        for (int i = 0; i < n; i++)
            if (wheel_of(items[i]) >= 0) wheel_keep(items[i]);
        const uint32_t was = hand;
        hand = g_wheel_count ? in_hand(player()) : 0;
        if (!was || hand == was || wheel_of(hand) < 0 || host_ms() - g_wheel_gave < kChosenMs) continue;
        char json[24];
        snprintf(json, sizeof json, "{\"key\":%u}", hand), ::eventEmit("wheel_item_chosen", json);
    }
}
void every_frame() {
    static bool started;
    if (g_wheel_count && !started) started = host_start_script(&wheel_script);
}

int64_t money_get(int which) {
    static constexpr Account kOf[] = {Account::Cash, Account::Stash, Account::BuckMe, Account::Savings};
    int64_t amount = 0;
    if (which < 0 || which > 3 || !tick_thread()) return -1;
    return money_balance(kOf[which], &amount) == MoneyResult::Ok ? amount : -1;
}
int money_add(int which, int64_t amount) {
    enum { kWallet, kStash, kChecking, kSavings };
    constexpr int64_t kMost = 999999999, kMostDeposit = 16777216;
    if (!tick_thread() || amount == 0 || amount < -kMost || amount > kMost) return 0;
    if (which < kWallet || which >= kSavings || (which != kWallet && amount < 0)) return logf("moneyAdd: only the wallet gives money out, and nothing pays into the savings"), 0;
    if (which == kChecking && amount > kMostDeposit) return 0;
    const Account to = which == kWallet ? Account::Cash : which == kStash ? Account::Stash : Account::BuckMe;
    if (amount < 0) return money_take(to, -amount) == MoneyResult::Ok;
    int64_t fits = 0, given = 0;
    if (money_room(to, amount, &fits) != MoneyResult::Ok || fits < amount) return 0;
    return money_give(to, amount, &given) == MoneyResult::Ok && given == amount;
}

int story_cash() {
    constexpr int64_t kCheat = 250000;
    int64_t given = 0;
    return tick_thread() && money_give(Account::Cash, kCheat, &given) == MoneyResult::Ok;
}

constexpr uint64_t kStats = 0x5643484F4F4B; // the owner of these changes: ViceHook as a whole, as on the PC
int stat_of(const char* name) {
    for (int id = 1; name && id <= kWeaponFields; id++)
        for (const char* one : {"accuracy_spread", "recoil_accuracy_max", "recoil_error_time", "recoil_recovery_rate"})
            if (!strcmp(name, one) && !strcmp(name, weapon_field(id).name)) return id;
    return 0;
}
int stat_get(uint32_t weapon, const char* stat, float* value) {
    const int id = value ? stat_of(stat) : 0;
    uint32_t bits;
    return id && weapon_get(weapon, id, &bits) == Tuned::Ok ? memcpy(value, &bits, sizeof bits), number(*value) : 0;
}
int stat_set(uint32_t weapon, const char* stat, float value) {
    const int id = value >= 0.f && value <= 100.f ? stat_of(stat) : 0;
    uint32_t bits;
    return memcpy(&bits, &value, sizeof bits), id && weapon_set(kStats, weapon, id, bits) == Tuned::Ok;
}
int stat_clear(uint32_t weapon, const char* stat) {
    const int id = stat_of(stat);
    return (!stat || id) && weapon_let_go(kStats, weapon, id) > 0;
}

int wardrobe(WorldRef, uint32_t*, int) { return -1; }
uint32_t award_grant(uint32_t) { return 0; }
int no_one(uint32_t) { return 0; }
int no_two(uint32_t, uint32_t) { return 0; }
int no_three(uint32_t, uint32_t, uint32_t) { return 0; }
int shop_items(uint32_t, uint32_t*, int) { return -1; }

struct Ammo { uint32_t weapon; int32_t size, rounds, total; };
int ammo(WorldRef ped, Ammo* out, int cap) {
    Gun guns[kMostGuns];
    if (cap < 0 || (cap && !out) || !tick_thread() || !entity_there(ped)) return -1;
    const int n = guns_on(world_entity(ped), guns);
    for (int i = 0; i < n && i < cap; i++) out[i] = {guns[i].weapon, guns[i].size, guns[i].rounds, guns[i].total};
    return n;
}
int ammo_set(WorldRef ped, uint32_t weapon, int rounds, int total) {
    constexpr int kMost = 100000;
    Gun guns[kMostGuns];
    if (!weapon || rounds < 0 || total < rounds || total > kMost || !tick_thread() || !entity_there(ped)) return 0;
    for (int i = 0, n = guns_on(world_entity(ped), guns); i < n; i++) {
        const Gun& g = guns[i];
        if (g.weapon != weapon) continue;
        if (rounds > g.size && rounds > g.rounds) return 0;
        const uint32_t ammo = static_cast<uint32_t>(ask(kAmmoOf, ped.a, ped.b, weapon)[0]);
        if (ammo && total != g.total) ask(kSetAmmo, ped.a, ped.b, ammo, total, kGone);  // what the person carries follows, as far as the game lets them carry it
        return gun_write(g, rounds, total);
    }
    return 0;
}

const Row kRows[] = {
    VP_ROW_AS("giveWeapon", give_weapon), VP_ROW_AS("giveItem", give_item), VP_ROW_AS("itemCount", item_count), VP_ROW_AS("moneyGet", money_get),
    VP_ROW_AS("moneyAdd", money_add), VP_ROW_AS("addStoryCash", story_cash), VP_ROW_AS("wheelItemAdd", wheel_add), VP_ROW_AS("wheelItemRemove", wheel_remove), VP_ROW_AS("wheelItemHas", wheel_has),
    VP_ROW_AS("weaponStatGet", stat_get), VP_ROW_AS("weaponStatSet", stat_set), VP_ROW_AS("weaponStatClear", stat_clear),
    VP_ROW_AS("wardrobeItems", wardrobe), VP_ROW_AS("itemAwardGrant", award_grant), VP_ROW_AS("shopItemAdd", no_three), VP_ROW_AS("shopItemRemove", no_three),
    VP_ROW_AS("shopItems", shop_items), VP_ROW_AS("itemInfoAdd", no_two), VP_ROW_AS("itemInfoRemove", no_one), VP_ROW_AS("itemInfoHas", no_one),
    VP_ROW_AS("awardAdd", no_three), VP_ROW_AS("awardRemove", no_one), VP_ROW_AS("awardHas", no_one), VP_ROW_AS("itemPriceAdd", no_two),
    VP_ROW_AS("itemPriceRemove", no_one), VP_ROW_AS("itemPriceHas", no_one), VP_ROW_AS("pedAmmo", ammo), VP_ROW_AS("pedAmmoSet", ammo_set),
};
bool can(const char* name) {
    for (const char* yes : {"giveWeapon", "giveItem", "itemCount", "moneyGet", "moneyAdd", "addStoryCash", "wheelItemAdd", "wheelItemRemove", "wheelItemHas", "weaponStatGet", "weaponStatSet", "weaponStatClear", "pedAmmo", "pedAmmoSet"})
        if (!strcmp(name, yes)) return true;
    return false;
}
}

const Family kItemsFamily = {table_of(kRows), &can, &every_frame};

}
}
