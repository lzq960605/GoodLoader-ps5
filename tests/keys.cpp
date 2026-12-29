// What a mod hears of the pad: the keys made out of its buttons must not look like a keyboard. The real key code with a made-up pad. From the project folder, with O a folder for the result:
// S=$(xcrun --show-sdk-path); /opt/homebrew/opt/llvm@18/bin/clang++ -arch x86_64 -isysroot $S --sysroot=$S -std=c++17 -O1 -g -Wall -Ihost/ui -Ihost/core -Iport/rt -Ipayload/blob -o $O/keys tests/keys.cpp host/ui/keyask.cpp host/ui/pckeys.cpp host/ui/pad.cpp host/ui/padgate.cpp host/ui/padwords.cpp host/ui/pcwords.cpp host/ui/touchmouse.cpp host/ui/typing.cpp && $O/keys
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <initializer_list>

#include "../payload/blob/keys.cpp"
#include "ui_natives.h"

static int g_bad;
#define CHECK(...) ((__VA_ARGS__) ? void() : void((g_bad++, printf("%d: %s\n", __LINE__, #__VA_ARGS__))))
static uint32_t g_ms = 1000, g_thumbs;       // the clock, and what the thumbs hold down
static uint32_t g_game;                    // what of it the game gets
static uint8_t g_there = 1;
extern "C" void logLine(const char*) {}
namespace vp {
uint32_t tick_ms() { return g_ms; }
bool tick_after_stall() { return false; }
void spaced_frame() {}
void controls_frame(uint32_t) {}
namespace ui {
bool notify(const char*) { return true; }
bool nat_usable(Nat) { return false; }
CallStatus nat_call(Nat, const uint64_t*, size_t, uint64_t*) { return CallStatus::Ok; }
}
}
using namespace vp;

// A menu that decides as menus do: the last key says whether its hints are for the pad.
static bool g_pad_hints, g_text_field;
static int g_presses[256];
static void menu_key(uint32_t vk, uint16_t, uint8_t, int, int, int, int is_up) {
    if (is_up) return;
    g_presses[vk]++, g_pad_hints = vk >= 0xC3 && vk <= 0xDA;
    char text[8];
    if (g_text_field && !g_pad_hints) typing_text(vk, text, sizeof text);
}
static uint32_t swap(uint32_t v) { return (v & 0xff) << 8 | (v >> 8 & 0xff); }
static int read_pad(int, void* to) {
    uint8_t* const raw = static_cast<uint8_t*>(to);
    const uint32_t sce = swap(g_thumbs & ~kPadPanel) | (g_thumbs & kPadPanel ? 1u << 20 : 0);
    return memset(raw, 0, 0x78), memcpy(raw, &sce, 4), raw[0x4c] = 1, 0;
}
static bool g_open; // the menu: while it is open it keeps the pad from the game
static bool g_keyboard;
static void frame(uint32_t held) {
    uint8_t raw[0x78];
    uint32_t sce;
    g_thumbs = held, g_ms += 16;
    padgate_read(1, raw), memcpy(&sce, raw, 4), g_game = swap(sce & 0xffff) | (sce >> 20 & 1 ? kPadPanel : 0);
    if (g_open) keys_note_blocked(), keys_note_keyboard(), padgate_hide(kPadArrows | kPadCross | kPadCircle);
    for (const uint32_t vk : {0x26u, 0x28u, 0x0Du, 0x08u, 0x73u}) keys_state(vk); // it also asks for its keys
    keys_frame();
}
static void press(uint32_t buttons) { for (int i = 0; i < 4; i++) frame(buttons); for (int i = 0; i < 12; i++) frame(0); }

int main() {
    static const uint16_t kTyped[] = {'O', 'k', 0};
    padgate_install(&read_pad), pad_set_state({&g_game, &g_there}), keys_set_handler(&menu_key);
    typing_set({[] { return g_keyboard = true; }, [] { return Typed::Done; }, []() -> const uint16_t* { return kTyped; }});
    for (int i = 0; i < 20; i++) frame(0);
    for (int i = 0; i < 3; i++) frame(kPadPanel);
    for (int i = 0; i < 3; i++) frame(kPadPanel | kPadLeft); // Touch+Left is F4: the menu opens
    CHECK(g_presses[0x73] == 1 && g_pad_hints), g_open = true;
    CHECK(keys_turned(0x73) == 0x8001 && keys_turned(0x90) == 1); // F4 is held and has turned its switch over; Num Lock is on
    for (int i = 0; i < 12; i++) frame(0);
    CHECK(g_pad_hints && keys_turned(0x73) == 1 && !keys_state(0x73) && keys_turned(0x73) == 1);
    press(kPadDown), CHECK(g_presses[0xCC] == 1 && g_pad_hints);
    press(kPadCross), CHECK(g_presses[0xC3] == 1 && g_pad_hints && !g_keyboard); // three frames later it is asked whether it has a text field
    press(kPadUp), press(kPadCross), CHECK(g_presses[0xCB] == 1 && g_presses[0xC3] == 2 && g_pad_hints);
    CHECK(g_presses[0x0D] == 0 && g_presses[0x26] == 0 && g_presses[0x28] == 0);
    // with a text field the keyboard of the console comes up, and what is typed arrives
    g_text_field = true, press(kPadCross);
    for (int i = 0; i < 20; i++) frame(0);
    CHECK(g_keyboard && g_presses[0xC3] == 3 && g_pad_hints && g_presses[0xE7] >= 2);
    const auto only_read = [](uint32_t held, int times) {
        uint8_t raw[0x78];
        uint32_t sce;
        for (g_thumbs = held; times--;) padgate_read(1, raw), memcpy(&sce, raw, 4), g_game = swap(sce & 0xffff);
        return g_game & held;
    };
    padgate_hide(~0u), CHECK(!only_read(kPadCross, 1)), only_read(0, 9), CHECK(only_read(kPadCross, 1) == kPadCross && only_read(kPadUp, 1) == kPadUp);
    printf(g_bad ? "%d wrong\n" : "keys: all good\n", g_bad);
    return g_bad != 0;
}
