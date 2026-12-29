// The names ViceHook 0.37 added: gravity over made-up numbers of the PS5 game, VISE's menu table over our pages, Coroq's call. From the project folder, with O a folder for the result:
// S=$(xcrun --show-sdk-path); /opt/homebrew/opt/llvm@18/bin/clang++ -arch x86_64 -isysroot $S --sysroot=$S -std=c++17 -O1 -g -fshort-wchar -fdeclspec -Wall -Wno-ignored-attributes -Iport/win32 -Iport/pe -Iport/rt -Itests -Ihost/core -Iref/vise/sdk/include -o $O/gravity tests/gravity.cpp host/core/tuning.cpp port/pe/vicehook_gravity.cpp port/pe/vicehook_menu.cpp port/pe/vicehook_about.cpp && $O/gravity
#include "console.h"

#include <math.h>

#include "guard.h"
#include "tuning.h"
#include "vicehook.h"

using namespace vp;
using namespace vp::pe;

static bool g_tick = true;
static int g_blocked;
extern "C" uint32_t getHookVersion() { return 0x002500; }
namespace vp {
int host_native_count() { return 0; }
namespace pe {
bool tick_thread() { return g_tick; }
int vicehook_can(const char*) { return 1; }
const Module* module_plugin(int) { return nullptr; }
int module_plugins() { return 0; }
uint32_t guard_at(uint64_t) { return 0; }
void logf(const char*, ...) {}
int give_text(const char* s, char* out, int cap) { return snprintf(out, static_cast<size_t>(cap), "%s", s); }
char* keep_text(const char* s) { return strdup(s); }
size_t text_size(const char* s, size_t most) { return s ? strnlen(s, most + 1) : 0; }
static int blocked(int what) { return what == 1 ? g_blocked : 0; }
void* vicehook_row(const char*) { return reinterpret_cast<void*>(&Ms<&blocked>::call); }
}
}
template <class R, class... A> static MsFn<R, A...> of(const Family& f, const char* name) { return reinterpret_cast<MsFn<R, A...>>(find_row(f.table, name)); }
static bool near(float a, float b) { return fabsf(a - b) < 1e-5f; }

static int g_acted, g_switched = -1;
static VP_MS void act(void* user) { g_acted += *static_cast<int*>(user); }
static VP_MS void toggled(void*, int on) { g_switched = on; }

static void gravity() {
    alignas(16) static float strength, down[4], rest[3];
    static int one, two;
    const auto set = of<int, void*, float>(kGravityFamily, "gravitySet");
    const auto reset = of<int, void*>(kGravityFamily, "gravityReset");
    const auto get = of<float>(kGravityFamily, "gravityGet");
    CHECK(!kGravityFamily.can("gravitySet") && !set(&one, 6.f) && get() == 0.f); // a game it is not known in
    TuningGame g = {};
    g.gravity = reinterpret_cast<uint64_t>(&strength), g.gravity_vector = reinterpret_cast<uint64_t>(down), g.gravity_rest = reinterpret_cast<uint64_t>(rest);
    tuning_install(g);
    CHECK(kGravityFamily.can("gravitySet") && !set(&one, 6.f) && !down[2] && get() == 0.f); // not set up yet: nothing is written
    strength = 9.799999f, down[2] = -9.799999f, rest[0] = 0.005f, rest[1] = 0.01f, rest[2] = 0.2f;
    CHECK(near(get(), 9.8f) && !set(nullptr, 6.f) && !set(&one, 1.5f) && !set(&one, 9.9f) && !set(&one, NAN) && !set(&one, -3.f) && near(strength, 9.8f));
    CHECK(set(&one, 6.f) == 1 && get() == 6.f && down[2] == -6.f && !down[0] && near(rest[0], 0.005f * 36 / 96.04f) && near(rest[2], 0.2f * 36 / 96.04f));
    CHECK(set(&two, 1.6f) == 1 && !reset(&one) && get() == 1.6f); // the last one holds it
    g_tick = false, CHECK(!reset(&two) && !set(&two, 3.f) && get() == 1.6f), g_tick = true;
    CHECK(reset(&two) == 1 && get() == 9.8f && down[2] == -9.8f && near(rest[0], 0.005f) && near(rest[1], 0.01f) && near(rest[2], 0.2f) && !reset(&two));
    down[0] = 3.f, CHECK(get() == 0.f && !set(&one, 3.f) && strength == 9.8f); // something else than what the game keeps there
}

static void menu() {
    struct Ext {
        uint32_t size;
        uint16_t major, minor;
        MsFn<int, const char*, const char*, const char*, uint64_t*> page;
        MsFn<int, uint64_t> page_away;
        MsFn<int, const char*, const char*, const char*, MsFn<void, void*>, void*, uint64_t*> action;
        MsFn<int, const char*, const char*, const char*, int, MsFn<void, void*, int>, void*, uint64_t*> toggle;
        MsFn<int, uint64_t> item_away;
        MsFn<int, uint64_t, int> set;
        MsFn<int> is_open;
    };
    const Ext* const x = of<const Ext*>(kMenuFamily, "vise_menu_get_ext_v1")();
    CHECK(x && x->size == sizeof(Ext) && x->major == 1 && x->minor == 1);
    int step = 5, ids[8];
    uint64_t page = 0, again = 0, item = 0, button = 0;
    char title[32];
    CHECK(!x->page("main", "My plug-in", "", &page) && !x->page("main", "Another title", "", &again) && page && page == again && x->page(nullptr, "a", "", nullptr) == 1);
    CHECK(!x->toggle("main", "Lights", "", 1, &toggled, nullptr, &item) && !x->action("main", "Go", "", &act, &step, &button) && x->action("main", "", "", &act, nullptr, nullptr) == 1);
    CHECK(of<int, int*, int>(kMenuFamily, "menuPageList")(ids, 8) == 1 && ids[0] == static_cast<int>(page >> 32) && of<int, int, char*, int>(kMenuFamily, "menuPageInfo")(ids[0], title, 32) == 2 && !strcmp(title, "My plug-in"));
    const auto use = of<int, int, int, int>(kMenuFamily, "menuItemUse");
    CHECK(use(ids[0], 0, 0) == 1 && g_switched == 0 && use(ids[0], 1, 0) == 1 && use(ids[0], 1, 0) == 1 && g_acted == 10);
    CHECK(!x->set(item, 1) && x->set(page, 1) == 1 && x->set(item + 7, 1) == 6 && x->page_away(page) == 3 && x->item_away(button) == 3);
    CHECK(!x->is_open()), g_blocked = 1, CHECK(x->is_open() == 1);
}

static void coroq() {
    struct { uint32_t size, version; uint64_t image, room; const wchar_t* exe; } t = {32, 1, 0x140000000, 0x20000000, L"game.exe"};
    const auto mapped = of<int, const void*>(kAboutFamily, "coroq_on_title_mapped");
    CHECK(!mapped(&t) && mapped(nullptr) == 1), t.version = 2, CHECK(mapped(&t) == 1), t.version = 1, t.size = 24, CHECK(mapped(&t) == 1), t.size = 40, t.image += 0x1000, CHECK(mapped(&t) == 3);
}

int main() {
    gravity(), menu(), coroq();
    printf(failures() ? "%d wrong\n" : "gravity: all good\n", failures());
    return failures() != 0;
}
