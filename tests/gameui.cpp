// VISE's game UI table, called as a script's bridge calls it, over the real pages, boxes, rows and settings. From the project folder, with O a folder for the results (O/gameui_*.bmp are pictures to look at):
// S=$(xcrun --show-sdk-path); /opt/homebrew/opt/llvm@18/bin/clang++ -arch x86_64 -isysroot $S --sysroot=$S -std=c++17 -O1 -g -fshort-wchar -fdeclspec -Wall -Wno-ignored-attributes -Iport/win32 -Iport/pe -Iport/rt -Itests -Ihost/core -Iref/vise/sdk/include -o $O/gameui tests/gameui.cpp port/pe/vise_gameui.cpp port/pe/vicehook_hud.cpp port/pe/vicehook_rows.cpp port/pe/settings_page.cpp port/pe/pauselayout.cpp port/web/picture.cpp port/web/font.cpp port/web/raster.cpp port/web/base.cpp port/win32/win32.cpp port/rt/vfs.cpp port/rt/vfs_disk.cpp port/rt/folders.cpp port/rt/gamestore.cpp && $O/gameui $O
#include "console.h"
#include "paint.h"

#include <unistd.h>

#include <map>

#include "labels.h"
#include "hud_look.h"
#include "pause_rows.h"
#include "settings_page.h"
#include "vicehook.h"
#include "vise_core.h"
#include "../ref/vise/core/include/vise/game_ui.hpp"

using namespace vp;
using namespace vp::pe;

static std::map<uint32_t, std::string> g_labels;
static std::map<uint32_t, uint64_t> g_tiles, g_stations;
static uint32_t g_pressed; // the control that is pressed in this frame
static int g_images, g_icons, g_drawn = -1;
static bool g_phone;
using Heard = MsFn<void, const char*, const char*, void*>;
static Heard g_heard;
extern "C" int getPadState(void*) { return 0; }
namespace vp {
void host_allow_pause() {}
bool host_start_script(void (*)(), bool) { return true; }
bool label_set(uint32_t label, const char* text, bool) { return strlen(text) < 512 && (g_labels[label] = text, true); }
void label_clear(uint32_t label) { g_labels.erase(label); }
void labels_frame() {}
bool phone_app_label(uint32_t id, uint32_t label) { return g_tiles.count(id) && g_labels.count(label); }
bool places_mission(uint8_t* out) { return *out = 1, true; }
const char* game_label(uint32_t label) { return g_labels.count(label) ? g_labels[label].c_str() : label == 42 ? "the game's" : nullptr; }
int host_image_make(int id, const uint32_t*, int, int) { return id >= 0 ? id : 1000 + g_images++; }
uint64_t host_app_icon(const uint32_t* px, void (*)()) { return px[64 * 128 + 64] ? 0x500 + static_cast<uint64_t>(g_icons++) : 0; }
bool in_tick() { return true; }
namespace pe {
VP_MS static void draw_image(int id, float x, float y, float w, float h, float) { g_drawn = id, host_rect(x, y, w, h, 0x40C060FF); }
VP_MS static int create_texture(const char* path) { return strstr(path, "icon.png") ? 7 : -1; }
VP_MS static int tile_add(uint32_t id, uint64_t icon) { return g_tiles[id] = icon, 1; }
VP_MS static int tile_remove(uint32_t id) { return g_tiles.erase(id) != 0; }
VP_MS static int tile_badge(uint32_t, int) { return 1; }
VP_MS static int phone_out() { return g_phone; }
VP_MS static int subscribe(void*, const char*, void* fn, void*) { return g_heard = reinterpret_cast<Heard>(fn), 1; }
VP_MS static uint32_t station_make(const char* id, const char*, const wchar_t*) { return g_stations[static_cast<uint32_t>(strlen(id)) + 100] = 0, static_cast<uint32_t>(strlen(id)) + 100; }
VP_MS static int station_gone(uint32_t s) { return g_stations.erase(s) != 0; }
VP_MS static int station_icon(uint32_t s, uint64_t icon) { return g_stations.count(s) && (g_stations[s] = icon, true); }
void* vicehook_row(const char* name) {
    static const std::map<std::string, void*> kFakes = {{"drawImage", reinterpret_cast<void*>(&draw_image)}, {"createTexture", reinterpret_cast<void*>(&create_texture)}, {"phoneAppAdd", reinterpret_cast<void*>(&tile_add)}, {"phoneAppRemove", reinterpret_cast<void*>(&tile_remove)},
        {"phoneAppBadge", reinterpret_cast<void*>(&tile_badge)}, {"phoneScreenOpen", reinterpret_cast<void*>(&phone_out)}, {"eventSubscribe", reinterpret_cast<void*>(&subscribe)}, {"radioStationAdd", reinterpret_cast<void*>(&station_make)}, {"radioStationRemove", reinterpret_cast<void*>(&station_gone)}, {"radioStationIcon", reinterpret_cast<void*>(&station_icon)}};
    const auto fake = kFakes.find(name);
    void* const f = fake != kFakes.end() ? fake->second : find_row(kHudFamily.table, name);
    if (!f) printf("nobody serves %s\n", name), exit(1);
    return f;
}
uint32_t guard_at(uint64_t) { return 0; }
bool thread_enter(Thread*) { return true; }
bool pc_menu_on() { return true; }
}
bool menuhooks_known() { return true; }
namespace pe {
bool tick_thread() { return true; }
uint64_t* native_run(uint64_t, const uint64_t* cells, int n) { static uint64_t r[4]; return r[0] = n > 1 && cells[1] == g_pressed, r; } // IS_CONTROL_JUST_PRESSED
int give_text(const char* s, char* out, int cap) { return out ? snprintf(out, static_cast<size_t>(cap), "%s", s) : static_cast<int>(strlen(s)); }
char* keep_text(const char* s) { return strdup(s); }
size_t text_size(const char* s, size_t most) { size_t n = 0; while (s && n <= most && s[n]) n++; return n; }
bool local_path(const wchar_t* w, char* out, size_t cap) { return WideCharToMultiByte(CP_UTF8, 0, w, -1, out, static_cast<int>(cap), nullptr, nullptr) > 0; }
void logf(const char* format, ...) { char line[300]; va_list a; va_start(a, format), vsnprintf(line, sizeof line, format, a), va_end(a), said().push_back(line); }
}
}

static const vise_gameui_api_v1& t = *vise_gameui_table();
static void turn(uint32_t pad = 0, uint32_t control = 0) { paint_new(0x4a6a8a), g_test_pad = pad, g_pressed = control, g_test_hidden = 0, g_test_ms += 16, kHudFamily.frame(), kRowsFamily.frame(); }
static void tap(uint32_t pad) { turn(pad), turn(); }
static uint32_t joaat(const char* s) { uint32_t h = 0; for (; *s; s++) h += static_cast<uint8_t>(*s >= 'A' && *s <= 'Z' ? *s + 32 : *s), h += h << 10, h ^= h >> 6; return h += h << 3, h ^= h >> 11, h + (h << 15); }
#define OK(...) CHECK((__VA_ARGS__) == VISE_OK)
#define IS(what, ...) CHECK((__VA_ARGS__) == VISE_ERR_##what)

int main(int argc, char** argv) {
    const std::string to = argc > 1 ? argv[1] : ".";
    void* const c = t.ctx;
    const char* text = nullptr;
    g_test_ms = 1000;
    CHECK(t.size == sizeof t && t.version == VISE_GAMEUI_API_VERSION && t.available && c);
    for (const void* const* p = reinterpret_cast<const void* const*>(&t.status); p < reinterpret_cast<const void* const*>(&t + 1); p++) CHECK(*p);
    OK(t.status(c, &text)), CHECK(strstr(text, "phone_app_events=ready"));
    uint8_t few[64] = {};
    CHECK(vise_give_table(few, sizeof few, &t, sizeof t) && few[0] == sizeof few && !few[1] && !memcmp(few + 4, reinterpret_cast<const uint8_t*>(&t) + 4, sizeof few - 4) && !vise_give_table(few, 3, &t, sizeof t) && !vise_give_table(nullptr, 99, &t, sizeof t));
    CHECK(t.picture_key(c, "APP_ICON_CAMERA") == 0xC25D6A6B7CA1E49Full && t.picture_key(c, "app_icon_camera") == 0xC25D6A6B7CA1E49Full && !t.picture_key(c, ""));

    // a picture file of a script: 200x100, green
    CHECK(!chdir(to.c_str()));
    if (FILE* const f = fopen("scripts\\art\\icon.bmp", "wb")) {
        const uint32_t w = 200, h = 100, bytes = w * h * 4, file[3] = {54 + bytes, 0, 54}, info[10] = {40, w, h, 1 | 32 << 16, 0, bytes, 0, 0, 0, 0}, px = 0xFF20E040;
        fwrite("BM", 1, 2, f), fwrite(file, 4, 3, f), fwrite(info, 4, 10, f);
        for (uint32_t i = 0; i < w * h; i++) fwrite(&px, 4, 1, f);
        fclose(f);
    }
    uint64_t key = 0, other = 0, icon = 0;
    OK(t.picture_load(c, "art\\icon.bmp", nullptr, &key)), CHECK(key == t.picture_key(c, "icon")), OK(t.picture_load(c, "art\\icon.bmp", nullptr, &other)), CHECK(other == key);
    IS(INVALID_ARG, t.picture_load(c, "..\\icon.bmp", "x", &other)), IS(INVALID_ARG, t.picture_load(c, "gone.png", "x", &other)), IS(INVALID_ARG, t.picture_load(c, "art\\icon.txt", "x", &other)), IS(INVALID_ARG, t.picture_load(c, "c:\\icon.bmp", "x", &other));
    char source[64];
    OK(t.picture_source(c, key, source, sizeof source)), CHECK(!strcmp(source, "scripts\\art\\icon.bmp")), IS(INVALID_ARG, t.picture_source(c, key, source, 5));
    const std::vector<uint8_t> pixels(64 * 64 * 4, 200);
    uint64_t made = 0;
    OK(t.picture_rgba(c, "made", 64, 64, pixels.data(), pixels.size(), &made)), IS(INVALID_ARG, t.picture_rgba(c, "made", 64, 64, pixels.data(), pixels.size() - 1, &made)), OK(t.picture_rgba(c, "made", 64, 64, pixels.data(), pixels.size(), &made)), CHECK(g_images == 1);

    // notices
    uint32_t id = 0, box = 0;
    OK(t.notice_show(c, VISE_GAMEUI_NOTICE_TIP, "", "VISE game UI bridge is up", 0, 5, nullptr, 0, &id)), OK(t.notice_show(c, VISE_GAMEUI_NOTICE_CARD, "Card", "with a picture", made, 0, nullptr, 0, &box)), turn();
    CHECK(id && box && id != box && wrote("VISE game UI bridge is up") && wrote("Card") && wrote("with a picture") && g_drawn == 1000);
    int32_t answer = 9;
    OK(t.hud_poll(c, id, &answer)), CHECK(!answer), OK(t.notice_cancel(c, id)), IS(NOT_FOUND, t.notice_cancel(c, id)), IS(NOT_FOUND, t.hud_poll(c, id, &answer));
    IS(INVALID_ARG, t.notice_show(c, 9, "", "x", 0, 0, nullptr, 0, &id)), IS(INVALID_ARG, t.notice_show(c, 0, "", "", 0, 0, nullptr, 0, &id)), IS(INVALID_ARG, t.notice_show(c, 0, "", "a\nb", 0, 0, nullptr, 0, &id)), IS(INVALID_ARG, t.notice_show(c, 0, "", "x", 0, 61, nullptr, 0, &id)), IS(NOT_SUPPORTED, t.hud_show(c, 5, "", "x", 0, 0, nullptr, 0, &id)), IS(INVALID_ARG, t.hud_show(c, 2, "", "x", 0, 0, nullptr, 0, &id));
    // a question with three answers; the second one is pressed
    const char* const answers[] = {"Yes", "No", "Later", "Never", "Five"};
    OK(t.notice_show(c, VISE_GAMEUI_NOTICE_CHOICE, "Go?", "Pick one", 0, 0, answers, 3, &id)), turn(), CHECK(wrote("Go?") && wrote("Yes") && wrote("No") && wrote("Later")), OK(t.hud_poll(c, id, &answer)), CHECK(!answer);
    turn(0, joaat("INPUT_CONTEXT_B")), OK(t.hud_poll(c, id, &answer)), CHECK(answer == 2), turn(), CHECK(!wrote("Yes") && !wrote("Go?")), IS(NOT_FOUND, t.hud_poll(c, id, &answer));
    IS(INVALID_ARG, t.notice_show(c, VISE_GAMEUI_NOTICE_CHOICE, "Go?", "", 0, 0, answers, 5, &id));
    OK(t.group_show(c, "Door", answers, 2, &id)), turn(), CHECK(wrote("Door Yes") && wrote("Door No")), OK(t.group_close(c, id)), turn(), CHECK(!wrote("Door Yes")), IS(NOT_FOUND, t.group_poll(c, id, &answer));
    // its time runs out
    OK(t.notice_show(c, VISE_GAMEUI_NOTICE_CHOICE, "", "Quick", 0, 1, answers, 1, &id)), g_test_ms += 2000, turn(), OK(t.hud_poll(c, id, &answer)), IS(NOT_FOUND, t.hud_poll(c, id, &answer)), turn(), CHECK(!wrote("Yes"));
    int32_t shown = 0;
    OK(t.prompt_show(c, "VISE PROMPT", &id)), turn(), CHECK(wrote("VISE PROMPT")), OK(t.prompt_shown(c, id, &shown)), CHECK(shown), turn(0, joaat("INPUT_CONTEXT_A")), OK(t.prompt_pressed(c, id, &shown)), CHECK(shown), OK(t.prompt_hide(c, id)), IS(NOT_FOUND, t.prompt_hide(c, id)), IS(NOT_SUPPORTED, t.prompt_show_for(c, "x", 12345, &id));

    // pages: five buttons, and none
    uint64_t page = 0, bare = 0;
    OK(t.page_show(c, "Heading", "The body", answers, 5, 0, 6, &page)), turn(), turn(), CHECK(wrote("Heading") && wrote("Five") && g_test_hidden == ~0u);
    picture("gameui_page.bmp");
    tap(kPadDown), tap(kPadCross), OK(t.page_poll(c, page, &answer)), CHECK(answer == 2), OK(t.page_update(c, page, "New", "x")), turn(), CHECK(wrote("New") && wrote("Yes")), OK(t.page_update_buttons(c, page, "", "y", answers + 3, 1)), turn(), CHECK(wrote("Never") && !wrote("Yes")), OK(t.page_close(c, page)), IS(NOT_FOUND, t.page_poll(c, page, &answer));
    OK(t.page_show(c, "Wait", "", nullptr, 0, 0, 0, &bare)), turn(), CHECK(wrote("Back")), tap(kPadCross), OK(t.page_poll(c, bare, &answer)), CHECK(!answer), OK(t.page_close(c, bare)), IS(INVALID_ARG, t.page_show(c, "x", "", answers, 6, 0, 0, &page)), IS(INVALID_ARG, t.page_show(c, "x", "", nullptr, 0, 0, 7, &page));

    // rows and settings
    uint32_t row = 0, section = 0, flip = 0, pages = 0, tab = 0, part = 0, r[5];
    OK(t.pause_row_add(c, "My mod", &row)), CHECK(pause_rows_event(0x01C46AD2, 0xB841988C, joaat("GL_Row_1"))), turn(), turn(), CHECK(wrote("My mod")), OK(t.pause_row_remove(c, row)), IS(NOT_FOUND, t.pause_row_remove(c, row)), turn(), CHECK(!wrote("My mod"));
    OK(t.settings_section_add(c, "Mine", &section)), OK(t.settings_row_add_ex(c, section, "Flip", 0, 1, &flip)), IS(NOT_SUPPORTED, t.settings_row_add_ex(c, section, "Flip", 1, 1, &flip)), IS(NOT_FOUND, t.settings_row_add(c, 999, "Flip", &row));
    OK(t.settings_page_create(c, "Weather", &pages)), OK(t.settings_page_tab_add(c, pages, "Storm", &tab)), OK(t.settings_page_section_add(c, tab, "Sky", &part)), IS(NOT_FOUND, t.settings_page_tab_add(c, 999, "x", &row));
    vise_gameui_settings_row_desc_v1 d = {};
    d.size = sizeof d, d.label = "Row", d.help = "What it is for", d.int_max = 10, d.int_value = 5, d.int_default = 3, d.float_max = 2, d.float_value = 1, d.options = answers, d.option_count = 3;
    for (uint32_t kind = 0; kind < 5; kind++) d.kind = kind, OK(t.settings_page_row_add(c, part, &d, &r[kind]));
    d.kind = 5, IS(INVALID_ARG, t.settings_page_row_add(c, part, &d, &row)), d.kind = VISE_SETTINGS_ROW_LIST, d.option_count = 0, IS(INVALID_ARG, t.settings_page_row_add(c, part, &d, &row));
    int32_t v = 0, changed = 0;
    float f = 0;
    OK(t.settings_page_open(c, pages)), turn(), turn(), OK(t.settings_page_is_open(c, pages, &shown)), CHECK(shown && wrote("Weather") && wrote("What it is for") && !wrote("Mine")), OK(t.settings_page_get_focused_row(c, pages, &row)), CHECK(row == r[0]);
    tap(kPadCross), OK(t.settings_page_row_poll(c, r[0], &v, &f, &changed)), CHECK(!v && changed), OK(t.settings_page_row_poll(c, r[0], &v, &f, &changed)), CHECK(!changed);
    tap(kPadDown), tap(kPadRight), OK(t.settings_page_row_poll(c, r[1], &v, &f, &changed)), CHECK(v == 6 && changed), OK(t.settings_page_row_set_int(c, r[1], 99)), OK(t.settings_page_row_poll(c, r[1], &v, &f, &changed)), CHECK(v == 10 && !changed), OK(t.settings_page_row_set_range(c, r[1], 0, 4, 2, 0, 0, 0)), OK(t.settings_page_row_poll(c, r[1], &v, &f, &changed)), CHECK(v == 4);
    tap(kPadDown), tap(kPadLeft), OK(t.settings_page_row_poll(c, r[2], &v, &f, &changed)), CHECK(fabsf(f - 0.9f) < 0.001f && changed), tap(kPadDown), OK(t.settings_page_row_poll(c, r[3], &v, &f, &changed)), CHECK(v == 2 && wrote("<  Later  >")), tap(kPadDown), tap(kPadCross), OK(t.settings_page_row_poll(c, r[4], &v, &f, &changed)), CHECK(changed);
    OK(t.settings_page_destroy(c, pages)), IS(NOT_FOUND, t.settings_page_row_poll(c, r[1], &v, &f, &changed)), turn(), OK(t.settings_row_poll(c, flip, &v, &changed)), CHECK(v == 1 && !changed), OK(t.settings_section_remove(c, section)), IS(NOT_FOUND, t.settings_row_poll(c, flip, &v, &changed));

    // the phone: the id counts at once, the tile with the next opening, and a launch is told once
    IS(UNAVAILABLE, t.phone_app_add(c, "vice_arcade", "Arcade", key, &id)), CHECK(id == joaat("vice_arcade") && g_tiles[id] == 0x500 && g_icons == 1), IS(INVALID_ARG, t.phone_app_add(c, "x", "X", 0, &row));
    char json[80];
    uint32_t opened = 1;
    OK(t.phone_app_poll(c, id, &opened)), CHECK(!opened), snprintf(json, sizeof json, "{\"focused\":%u,\"item\":3,\"home\":true}", id), g_heard("phone_select", json, nullptr), g_heard("phone_select", "{\"focused\":5,\"item\":3,\"home\":true}", nullptr);
    OK(t.phone_app_poll(c, 0, &opened)), CHECK(opened == id), OK(t.phone_app_poll(c, id, &opened)), CHECK(!opened), g_phone = true, OK(t.phone_app_add(c, "vice_arcade", "Arcade 2", 0xC25D6A6B7CA1E49Full, &id)), CHECK(g_tiles[id] == 0xC25D6A6B7CA1E49Full), OK(t.phone_app_dot(c, id, 1)), OK(t.phone_app_remove(c, id)), IS(NOT_FOUND, t.phone_app_remove(c, id));
    float q[4];
    IS(UNAVAILABLE, t.phone_screen_rect(c, q, q + 1, q + 2, q + 3)), OK(t.phone_set_screen_rect(c, 1, 2, 3, 4)), OK(t.phone_screen_rect(c, q, q + 1, q + 2, q + 3)), CHECK(q[3] == 4);
    OK(t.radio_station_add(c, "VISE RADIO", key, &id)), CHECK(g_stations[id] == 0x500), OK(t.radio_station_remove(c, id)), IS(NOT_FOUND, t.radio_tile_set(c, id, key)), OK(t.picture_release(c, key)), IS(NOT_FOUND, t.picture_release(c, key));

    // texts: shared, counted, and never over one of the game's unless it is asked for
    uint32_t a = 0, b = 0;
    OK(t.text_key(c, "Same", &a)), OK(t.text_key(c, "Same", &b)), CHECK(a == b && g_labels[a] == "Same"), OK(t.text_key_release(c, a)), CHECK(g_labels.count(a)), OK(t.text_key_release(c, a)), CHECK(!g_labels.count(a)), IS(NOT_FOUND, t.text_key_release(c, a));
    IS(INVALID_ARG, t.text_set(c, 42, "x")), OK(t.text_override(c, 42, "Police")), OK(t.text_set(c, 42, "Police 2")), CHECK(g_labels[42] == "Police 2"), OK(t.text_clear(c, 42)), IS(NOT_FOUND, t.text_clear(c, 42)), OK(t.text_set(c, 43, "new")), OK(t.text_set(c, 43, "newer")), CHECK(g_labels[43] == "newer");
    uint64_t generation = 5;
    uint32_t size = 0;
    IS(UNAVAILABLE, t.save_data_get(c, "x", &generation, nullptr, 0, &size, &v)), IS(UNAVAILABLE, t.save_data_set(c, "x", 0, "y", 1)), CHECK(was_said("refused: data of a script in the story's saves"));
    IS(NOT_SUPPORTED, t.map_style_add(c, nullptr, nullptr)), IS(NOT_SUPPORTED, t.pause_close(c)), IS(NOT_SUPPORTED, t.phone_wallpaper_set(c, 1)), IS(NOT_SUPPORTED, t.raster_frame(c, "x", 1, 1, nullptr, 0, nullptr, 0, &icon, &v));
    printf(failures() ? "%d wrong\n" : "gameui: all good\n", failures());
    return failures() != 0;
}
