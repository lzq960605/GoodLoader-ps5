#include "../../host/core/gamepics.h"
#include "../../host/core/world.h"
#include "../../host/core/world_lists.h"
#include "../../host/ui/ui_natives.h"
#include "../dll/game_names.h"
#include "../dll/loose_files.h"
#include "pictures.h"
#include "store.h"
#include "vicehook.h"

#include <strings.h>

#include <algorithm>
#include <set>

// catalogGet: the game's lists as JSON. ViceHook has them made from the game's files on the PC; here they are read from the running game
// (its item registry and its vehicle parts), the models' names from a table, and every name in the language the game shows. A mod's own cars and people are
// those of its loose files that the game took as new models.
namespace vp {
namespace pe {
namespace {

enum What { kWeapon, kVehicle, kPed, kClothing, kKit, kPart, kPaint, kShopItem, kWhats };
constexpr const char* kNames[kWhats] = {"weapon", "vehicle", "ped", "clothing", "kit", "part", "paint", "shopitem"};
struct List { std::string json; bool wanted, made, failed; } g_lists[kWhats];
bool g_working;
std::string g_error;
constexpr uint32_t kAgainMs = 500, kPatienceMs = 60000;

constexpr uint32_t group_of(What what) { return what == kWeapon ? ui::joaat("weapon") : what == kClothing ? ui::joaat("clothing") : ui::joaat("cosmetic"); }
constexpr uint32_t kPaintSlots[] = {ui::joaat("paint1_premix"), ui::joaat("paint2_premix"), ui::joaat("paint3_premix"), ui::joaat("paint4_premix"), ui::joaat("paint5_premix")};
bool is_paint(uint32_t slot) {
    for (const uint32_t s : kPaintSlots)
        if (s == slot) return true;
    return false;
}

void text(std::string* out, const char* s) {
    for (; *s; s++) {
        const unsigned char c = static_cast<unsigned char>(*s);
        char code[8];
        if (c < 0x20) snprintf(code, sizeof code, "\\u%04x", c), *out += code;
        else if (c == '"' || c == '\\') *out += '\\', *out += *s;
        else *out += *s;
    }
}
struct Entry { What what; const char *key, *id; uint32_t label; bool always; const char* slot; };  // always: the label is told also when the game has no text for it
void write(std::string* out, const Entry& e, bool of_a_mod) {
    const char* const name = of_a_mod ? e.id : e.label ? game_label(e.label) : nullptr;
    char label[12] = "";
    if (e.label && (e.always || (name && *name))) snprintf(label, sizeof label, "%08x", e.label);
    *out += out->size() > 1 ? ",{\"kind\":\"" : "{\"kind\":\"";
    *out += kNames[e.what], *out += "\",\"key\":\"", *out += e.key, *out += "\",\"id\":\"", *out += e.id, *out += "\",\"label\":\"", *out += label, *out += "\",\"name\":\"";
    if (name) text(out, name);
    *out += '"';
    if (e.slot) *out += ",\"slot\":\"", *out += e.slot, *out += '"';
    *out += of_a_mod ? ",\"addon\":true}" : "}";
}
void add(std::string* out, const Entry& e) { write(out, e, false), rest_now_and_then(); }

bool make_items(What what, std::string* out) {
    for (uint32_t i = 0; i < items_registered(); i++) {
        const ItemRow row = item_registered(i);
        char key[12];
        if (row.group != group_of(what) || !row.item) continue;
        snprintf(key, sizeof key, "%08x", row.item);
        add(out, {what, key, "", row.item, true, nullptr});
    }
    return out->size() > 1;
}
bool make_models(What what, std::string* out) {
    for (const char *n = what == kVehicle ? vehicle_names() : ped_names(), *end; *n; n = end + 1) {
        end = strchr(n, '\n');
        const std::string name(n, end);
        char key[20];
        snprintf(key, sizeof key, "%016llx", static_cast<unsigned long long>(name64(name.c_str())));
        add(out, {what, key, name.c_str(), what == kVehicle ? ui::joaat(name.c_str()) : 0, false, nullptr});
    }
    return true;
}
bool make_parts(What what, std::string* out) {
    std::vector<VehiclePart> parts(world_all_parts(nullptr, 0));
    parts.resize(std::min<size_t>(parts.size(), world_all_parts(parts.data(), static_cast<uint32_t>(parts.size()))));
    for (const VehiclePart& p : parts) {
        char key[12], slot[12];
        if (is_paint(p.slot) != (what == kPaint)) continue;
        snprintf(key, sizeof key, "%08x", p.item), snprintf(slot, sizeof slot, "%08x", p.slot);
        add(out, {what, key, "", world_part_label(p), true, slot});
    }
    return out->size() > 1;
}
bool make_shop(std::string* out) {
    int count;
    const uint32_t* const items = shop_items(&count);
    for (int i = 0; i < count; i++) {
        char key[12];
        snprintf(key, sizeof key, "%08x", items[i]);
        add(out, {kShopItem, key, "", items[i], true, nullptr});
    }
    return true;
}
bool make(What what, std::string* out) {
    *out = "[";
    const bool made = what == kVehicle || what == kPed ? make_models(what, out) : what == kPart || what == kPaint ? make_parts(what, out) : what == kShopItem ? make_shop(out) : make_items(what, out);
    return *out += "]", made;
}

void work() {
    const uint32_t since = host_ms();
    for (bool more = true; more;) {
        more = false;
        for (int i = 0; i < kWhats; i++) {
            List& l = g_lists[i];
            if (!l.wanted || l.made) continue;
            std::string json;
            const uint32_t from = host_ms();
            if (make(static_cast<What>(i), &json)) {
                l.json = std::move(json), l.made = true, more = true;
                logf("[pictures] catalogGet %s: %u KB in %u ms", kNames[i], static_cast<unsigned>(l.json.size() >> 10), host_ms() - from);
            } else if (host_ms() - since > kPatienceMs) {
                l.wanted = false, l.failed = true, g_error = std::string("the game has no list of its ") + kNames[i] + "s now";
                logf("[pictures] catalogGet: %s", g_error.c_str());
            } else {
                more = true;
            }
        }
        if (more && !host_wait(kAgainMs)) break;
    }
    g_working = false;
}

bool in_table(const char* names, const std::string& name) {
    for (const char *n = names, *end; *n; n = end + 1) {
        end = strchr(n, '\n');
        if (static_cast<size_t>(end - n) == name.size() && !strncasecmp(n, name.c_str(), name.size())) return true;
    }
    return false;
}
struct ByName { bool operator()(const std::string& a, const std::string& b) const { return strcasecmp(a.c_str(), b.c_str()) < 0; } };
void add_from_mods(What what, std::string* out) {
    const uint64_t is_one = what == kVehicle ? 0xD21824F5CAB09D98ull : 0x292E82253C0F6216ull;  // IS_MODEL_A_VEHICLE, IS_MODEL_A_PED
    std::set<std::string, ByName> names;
    LooseItem item;
    for (int i = 0; loose_item(i, &item); i++) {
        const char* const slash = strrchr(item.path, '/');
        const std::string name(slash ? slash + 1 : item.path, strcspn(slash ? slash + 1 : item.path, "."));
        if (item.added && ask(is_one, name64(name.c_str()))[0] & 0xff && !in_table(what == kVehicle ? vehicle_names() : ped_names(), name)) names.insert(name);
    }
    for (const std::string& name : names) {
        char key[20];
        snprintf(key, sizeof key, "%016llx", static_cast<unsigned long long>(name64(name.c_str())));
        write(out, {what, key, name.c_str(), 0, false, nullptr}, true);
    }
}
int give(const std::string& json, char* out, int cap) {
    const int size = static_cast<int>(json.size());
    if (out && cap > size) memcpy(out, json.c_str(), static_cast<size_t>(size) + 1);
    return size;
}

int catalog_get(const char* kind, char* out, int cap) {
    constexpr char kOfMods[] = "addon-";
    const bool alone = kind && (!strcmp(kind, "addon-vehicle") || !strcmp(kind, "addon-ped"));
    int what = 0;
    if (alone) kind += sizeof kOfMods - 1;
    while (kind && what < kWhats && strcmp(kind, kNames[what])) what++;
    if (!kind || what == kWhats) return -1;
    List& l = g_lists[what];
    if (alone || l.made) {
        if (what != kVehicle && what != kPed) return give(l.json, out, cap);
        std::string json = alone ? "[" : l.json.substr(0, l.json.size() - 1);
        return add_from_mods(static_cast<What>(what), &json), give(json + "]", out, cap);
    }
    if (l.failed) return l.failed = false, -1;  // asked again after that, it is tried again
    l.wanted = true;
    if (!g_working) g_error.clear(), g_working = host_start_script(&work);
    return 0;
}
int catalog_error(char* out, int cap) { return g_error.empty() ? 0 : give_text(g_error.c_str(), out, cap); }

const Row kRows[] = {VP_ROW_AS("catalogGet", catalog_get), VP_ROW_AS("catalogGetError", catalog_error)};
}

const Family kCatalogFamily = {table_of(kRows), nullptr, nullptr};

}
}
