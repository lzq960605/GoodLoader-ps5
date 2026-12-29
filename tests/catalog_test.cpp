// catalogGet (port/pe/vicehook_catalog) against a made-up game: the text of an entry to the letter, how the length is asked for, a list that is not there yet, mods' own cars.
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>

#include <string>
#include <vector>

#include "../host/core/gamepics.h"
#include "../host/core/world.h"
#include "../host/core/world_lists.h"
#include "../host/ui/ui_natives.h"
#include "../port/dll/loose_files.h"
#include "../port/pe/pictures.h"
#include "../port/pe/vicehook.h"

static void (*g_script)();
static uint32_t g_ms, g_items;
static bool g_mods;

namespace vp {
uint32_t host_ms() { return g_ms; }
bool host_start_script(void (*main)(), bool) { return g_script = main, true; }
bool host_wait(uint32_t ms) { return g_ms += ms, true; }
uint32_t items_registered() { return g_items; }
ItemRow item_registered(uint32_t i) { return {i ? 0x1000 + i : 0x01b42dd9, i % 2 ? ui::joaat("clothing") : ui::joaat("weapon")}; }
uint32_t world_all_parts(VehiclePart* out, uint32_t room) {
    for (uint32_t i = 0; i < 4 && i < room; i++) out[i] = {}, out[i].item = 0x20 + i, out[i].slot = i ? 0x77 : ui::joaat("paint2_premix");
    return 4;
}
uint32_t world_part_label(const VehiclePart& p) { return p.item; }
const char* game_label(uint32_t label) { return label == 0x01b42dd9 ? "Compact \"K\"\\\t\xc3\xb3" : nullptr; }
bool loose_item(int n, LooseItem* out) {
    static const LooseItem all[] = {{"/m/ZetaCar.zft", 1, 1, false, true}, {"/m/zetacar.ztd", 1, 1, false, true}, {"/m/alphacar.zft", 1, 1, false, true},
                                    {"/m/banshee.zft", 1, 1, false, true}, {"/m/road.zdr", 1, 1, false, true}, {"/m/betacar.zft", 1, 1, false, false}};
    return g_mods && n < 6 ? *out = all[n], true : false;
}
namespace pe {
uint64_t name64(const char* s);
void rest_now_and_then() { g_ms++; }
void logf(const char*, ...) {}
int give_text(const char* s, char* out, int cap) { return out && cap > 0 ? snprintf(out, static_cast<size_t>(cap), "%s", s) : static_cast<int>(strlen(s)); }
uint64_t* native_run(uint64_t, const uint64_t* cells, int) {
    static uint64_t answer[4];
    return answer[0] = cells[0] != name64("road"), answer;
}
}
}
using namespace vp::pe;

static int (__attribute__((ms_abi)) *get)(const char*, char*, int);
static int (__attribute__((ms_abi)) *why)(char*, int);
static std::string list(const char* kind) {
    int n = get(kind, nullptr, 0);
    if (!n) g_script(), n = get(kind, nullptr, 0);
    assert(n > 0);
    std::vector<char> text(static_cast<size_t>(n) + 1, 'x');
    assert(get(kind, text.data(), n) == n && text[0] == 'x' && get(kind, text.data(), n + 1) == n && !text[static_cast<size_t>(n)]);
    return text.data();
}
static int entries(const std::string& json) {
    int n = 0;
    for (size_t at = 0; (at = json.find("{\"kind\":", at)) != std::string::npos; at++) n++;
    return n;
}

int main() {
    get = reinterpret_cast<decltype(get)>(reinterpret_cast<uint64_t>(kCatalogFamily.table.rows[0].fn)), why = reinterpret_cast<decltype(why)>(reinterpret_cast<uint64_t>(kCatalogFamily.table.rows[1].fn));
    char text[200];
    assert(get(nullptr, nullptr, 0) == -1 && get("house", nullptr, 0) == -1 && !why(text, 200) && list("addon-ped") == "[]");
    assert(get("weapon", nullptr, 0) == 0);
    g_script();  // no game to read for a minute
    assert(get("weapon", nullptr, 0) == -1 && why(text, 200) > 0 && get("weapon", nullptr, 0) == 0);
    g_items = 2, g_script();
    assert(list("weapon") == "[{\"kind\":\"weapon\",\"key\":\"01b42dd9\",\"id\":\"\",\"label\":\"01b42dd9\",\"name\":\"Compact \\\"K\\\"\\\\\\u0009\xc3\xb3\"}]" && !why(text, 200));
    assert(list("paint").find("\"key\":\"00000020\",\"id\":\"\",\"label\":\"00000020\",\"name\":\"\",\"slot\":\"") != std::string::npos && entries(list("paint")) == 1 && entries(list("part")) == 3);
    assert(entries(list("vehicle")) == 327 && entries(list("ped")) == 2492 && entries(list("shopitem")) == 1396);
    g_mods = true;
    const std::string cars = list("addon-vehicle");
    assert(entries(cars) == 2 && cars.find("\"id\":\"alphacar\"") < cars.find("\"id\":\"ZetaCar\"") && entries(list("vehicle")) == 329);
    assert(cars.find("\"name\":\"alphacar\",\"addon\":true}") != std::string::npos);
    puts("catalog: ok");
}
