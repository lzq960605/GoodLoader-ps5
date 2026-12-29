// Rows of mods in the pause menu and the settings page, from the call of a mod to what the player sees. From the project folder, with O a folder for the results (O/rows_*.bmp are pictures to look at):
// S=$(xcrun --show-sdk-path); /opt/homebrew/opt/llvm@18/bin/clang++ -arch x86_64 -isysroot $S --sysroot=$S -std=c++17 -O1 -g -fshort-wchar -fdeclspec -Wall -Wno-ignored-attributes -Iport/win32 -Iport/pe -Iport/rt -Itests -Ihost/core -o $O/rows tests/rows.cpp port/pe/vicehook_rows.cpp port/pe/settings_page.cpp port/pe/pauselayout.cpp port/web/font.cpp port/web/raster.cpp port/web/base.cpp && $O/rows $O $PAUSE_RBF
#include "console.h"
#include "paint.h"

#include <map>

#include "labels.h"
#include "hud_look.h"
#include "pause_rows.h"
#include "pauselayout.h"
#include "settings_page.h"
#include "vicehook.h"

using namespace vp;
using namespace vp::pe;

static std::map<uint32_t, std::string> g_labels;
static std::map<int, std::pair<std::string, std::string>> g_pages;
static int g_next_page = 1;
namespace vp {
void host_allow_pause() {}
bool host_start_script(void (*)(), bool) { return true; }
bool label_set(uint32_t label, const char* text, bool) { return strlen(text) < 512 && (g_labels[label] = text, true); }
void label_clear(uint32_t label) { g_labels.erase(label); }
void labels_frame() {}
namespace pe {
int hud_page(const char* heading, const char* body, const char*) { return g_pages[g_next_page] = {heading, body}, g_next_page++; }
bool hud_page_up(int id) { return g_pages.count(id) != 0; }
bool hud_page_close(int id) { return g_pages.erase(id) != 0; }
uint32_t guard_at(uint64_t) { return 0; }
bool thread_enter(Thread*) { return true; }
bool pc_menu_on() { return true; }
}
bool menuhooks_known() { return true; }
namespace pe {
size_t text_size(const char* s, size_t most) { size_t n = 0; while (s && n <= most && s[n]) n++; return n; }
void logf(const char* format, ...) { char line[300]; va_list a; va_start(a, format), vsnprintf(line, sizeof line, format, a), va_end(a), said().push_back(line); }
}
}
template <class R, class... A> static MsFn<R, A...> api(const char* name) { return reinterpret_cast<MsFn<R, A...>>(find_row(kRowsFamily.table, name)); }

static int g_ran, g_last;
VP_MS static void ran(int id, void* ctx) { g_ran += static_cast<int>(reinterpret_cast<uint64_t>(ctx)), g_last = id; }
VP_MS static void removes_itself(int id, void*) { api<int, int>("pauseRowRemove")(id); }
VP_MS static void closes(int, void* ctx) { g_ran++, set_remove(static_cast<int>(reinterpret_cast<uint64_t>(ctx))); }
static void turn(uint32_t pad = 0) { paint_new(0x4a6a8a), g_test_pad = pad, g_test_hidden = 0, g_test_ms += 16, kRowsFamily.paused(); }
static void tap(uint32_t pad) { turn(pad), turn(); }
static bool pick(const char* name) { return pause_rows_event(kPauseChannel, kItemSelected, label_hash(name)); }

int main(int argc, char** argv) {
    g_test_ms = 1000;
    const auto add = api<int, const char*, const char*, MsFn<void, int, void*>, void*>("pauseRowAdd");
    const auto remove = api<int, int>("pauseRowRemove");
    const auto info = api<int, int, int*>("pauseRowInfo");
    void* const one = reinterpret_cast<void*>(uint64_t{1});
    int i[5];
    uint32_t size = 0;
    CHECK(!pause_rows_wanted() && !pause_rows_layout("RBF0....", 8, &size) && !add(nullptr, "x", ran, one) && !add("", "x", ran, one) && !add("a\nb", "x", ran, one) && !add(std::string(128, 'a').c_str(), "x", ran, one));
    const int a = add("Garage", "Text of the page", ran, one), b = add("Second", nullptr, ran, reinterpret_cast<void*>(uint64_t{10}));
    CHECK(a > 0 && b > a && pause_rows_wanted() && g_labels[label_hash("GL_ROW_TEXT_1")] == "Garage" && info(a, i) && i[0] && !i[1] && !i[3] && !info(99, i));
    if (argc > 2)
        if (FILE* const f = fopen(argv[2], "rb")) { // the game reads the layout of its pause menu
            std::vector<uint8_t> file(1 << 20);
            file.resize(fread(file.data(), 1, file.size(), f)), fclose(f);
            uint8_t* const with = pause_rows_layout(file.data(), static_cast<uint32_t>(file.size()), &size);
            CHECK(with && size > file.size() && info(a, i) && i[1] && was_said("2 rows of mods go into its layout")), free(with);
        }
    // Picked in the menu: nothing happens on the game's thread; in the next turn the function runs and the page is there
    CHECK(!pick("PREFAB_List_Item_Map") && !pick("GL_Row_3") && !pause_rows_event(1, kItemSelected, label_hash("GL_Row_1")) && pick("GL_Row_1") && !g_ran);
    turn(), CHECK(g_ran == 1 && g_last == a && g_pages.size() == 1 && g_pages.begin()->second.first == "Garage" && g_pages.begin()->second.second == "Text of the page" && info(a, i) && i[2] && i[3] == 1 && i[4]);
    turn(), CHECK(g_ran == 1), g_pages.clear();
    // With pass the game does the rest, so no page
    CHECK(api<int, int, int>("pauseRowPass")(b, 1) && pick("GL_Row_2")), turn(), CHECK(g_ran == 11 && g_pages.empty());
    const int c = add("Gone", "x", removes_itself, nullptr);
    CHECK(pick("GL_Row_3")), turn(), CHECK(g_pages.empty() && !info(c, i) && !pick("GL_Row_3"));
    CHECK(add("3", "", ran, one) && add("4", "", ran, one) && !add("5", "", ran, one) && was_said("no room for \"5\""));
    CHECK(remove(a) && !remove(a) && !g_labels.count(label_hash("GL_ROW_TEXT_1")) && !pick("GL_Row_1"));

    // Settings: a tab with rows; the row that opens them is there by itself
    const auto section = api<int, const char*>("settingsSectionAdd");
    const auto row = api<int, int, const char*, MsFn<void, int, void*>, void*>("settingsRowAdd");
    const int cars = section("Cars"), looks = section("Looks");
    CHECK(cars && looks && !section("") && !row(999, "x", ran, one) && !row(0, "x", ran, one) && (turn(), !pick("GL_Row_5")));
    const int lamps = row(cars, "Change the lamps", ran, reinterpret_cast<void*>(uint64_t{100})), paint = row(looks, "New paint", ran, reinterpret_cast<void*>(uint64_t{1000}));
    CHECK(lamps && paint), turn(), CHECK(g_labels[label_hash("GL_ROW_TEXT_5")] == "Mod settings" && set_shown() == -1 && pick("GL_Row_5"));
    // the rows of VISE go beside them: every kind, a page of their own
    SetRow on = {}; on.kind = SetKind::Switch, on.value = 1, on.standard = 0;
    SetRow number = {}; number.kind = SetKind::Number, number.value = 50, number.min = 0, number.max = 60, number.step = 8, number.standard = 30;
    SetRow real = {}; real.kind = SetKind::Real, real.real = 0.5f, real.real_max = 1, real.real_step = 0.2f, real.real_standard = 0.25f;
    SetRow list = {}; list.kind = SetKind::List, list.value = 9, list.max = 2, list.options = strdup("Low\nMedium\nVery high");
    const int page = set_page("Weather"), tab = set_tab(page, "Storms"), sky = set_section(tab, "Sky"), ground = set_section(tab, "Ground");
    const int r[] = {set_row(sky, "Lightning", "Flashes and thunder. A longer text that says what this row is for, and what happens when it is off.", on), set_row(sky, "Clouds", nullptr, number), set_row(ground, "Wet roads", nullptr, real), set_row(ground, "Quality", nullptr, list)};
    turn(), turn(), CHECK(set_shown() == 0 && wrote("Mod settings") && wrote("Cars") && wrote("Change the lamps") && set_focus() == lamps && g_test_hidden == ~0u);
    if (argc > 1) picture(std::string(argv[1]) + "/rows_common.bmp");
    tap(kPadCross), CHECK(g_ran == 111 && g_last == lamps);
    tap(kPadR1), CHECK(wrote("Looks") && set_focus() == paint), tap(kPadR1), CHECK(wrote("Weather") && wrote("Storms") && wrote("Ground") && set_focus() == r[0] && wrote("<  On  >"));
    tap(kPadCross), CHECK(!set_row_at(r[0])->value && set_changed(r[0]) && !set_changed(r[0])), tap(kPadDown), tap(kPadRight), CHECK(set_row_at(r[1])->value == 58), tap(kPadRight), CHECK(set_row_at(r[1])->value == 60 && set_changed(r[1])), tap(kPadRight), CHECK(!set_changed(r[1]));
    tap(kPadSquare), CHECK(set_row_at(r[1])->value == 30), tap(kPadDown), tap(kPadLeft), CHECK(wrote("<  0.30  >")), tap(kPadDown), CHECK(wrote("<  Very high  >")), tap(kPadCross), CHECK(wrote("<  Low  >")), tap(kPadLeft), CHECK(wrote("<  Very high  >"));
    if (argc > 1) picture(std::string(argv[1]) + "/rows_page.bmp");
    tap(kPadDown), CHECK(set_focus() == r[0]), tap(kPadUp), CHECK(set_focus() == r[3]);
    tap(kPadCircle), CHECK(set_shown() == -1 && !wrote("Mod settings") && !g_test_hidden);
    // a page by itself shows only its own tabs; what goes away while it is open does no harm
    CHECK(set_open(page) && (turn(), turn(), tap(kPadR1), wrote("Storms"))), CHECK(set_remove(page) && !set_row_at(r[3]) && !set_open(page)), turn(), CHECK(set_shown() == -1);
    const int last = row(cars, "Takes its tab away", closes, reinterpret_cast<void*>(static_cast<uint64_t>(cars)));
    CHECK(last && set_open(cars)), turn(), turn(), tap(kPadDown), CHECK(set_focus() == last), g_ran = 0, tap(kPadCross), CHECK(g_ran == 1 && !set_row_at(lamps) && set_focus() != last), turn();
    // many rows: the pad goes through all of them and stays in sight
    const int longer = section("Long");
    std::vector<int> many;
    for (int k = 0; k < 40; k++) many.push_back(row(longer, ("Row " + std::to_string(k)).c_str(), ran, one));
    CHECK(set_open(longer)), turn(), turn();
    for (int k = 0; k < 40; k++) CHECK(set_focus() == many[static_cast<size_t>(k)] && wrote(("Row " + std::to_string(k)).c_str())), tap(kPadDown);
    CHECK(set_focus() == many[0] && wrote("Row 0")), tap(kPadCircle);
    CHECK(api<int, int>("settingsRowRemove")(many[5]) && !api<int, int>("settingsRowRemove")(many[5]) && !api<int, int>("settingsRowRemove")(longer) && api<int, int>("settingsSectionRemove")(longer) && !api<int, int>("settingsSectionRemove")(longer) && api<int, int>("settingsSectionRemove")(looks));
    turn(), CHECK(!set_any() && !pick("GL_Row_5") && !g_labels.count(label_hash("GL_ROW_TEXT_5")));
    CHECK(api<int, uint32_t, const char*>("textLabelSet")(77, "seventy-seven") && g_labels[77] == "seventy-seven"), api<void, uint32_t>("textLabelClear")(77), CHECK(!g_labels.count(77));
    printf(failures() ? "%d wrong\n" : "rows: all good\n", failures());
    return failures() != 0;
}
