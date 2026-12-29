#include "keys.h"

#include "controls.h"
#include "host_api.h"
#include "keyask.h"
#include "notify.h"
#include "pad.h"
#include "padgate.h"
#include "pckeys.h"
#include "spaced.h"
#include "tick.h"
#include "touchmouse.h"
#include "typing.h"

extern "C" {
void logLine(const char* text);
int snprintf(char* out, unsigned long n, const char* format, ...);
}

namespace vp {
namespace {
struct Key { uint32_t bit, vk; };
constexpr Key kKeys[] = {
    {0x40, 0xC3}, {0x20, 0xC4}, {0x80, 0xC5}, {0x10, 0xC6},
    {0x8, 0xC7}, {0x4, 0xC8}, {0x1, 0xC9}, {0x2, 0xCA},
    {0x1000, 0xCB}, {0x4000, 0xCC}, {0x8000, 0xCD}, {0x2000, 0xCE},
    {0x800, 0xCF}, {0x100, 0xD0}, {0x200, 0xD1}, {0x400, 0xD2}};
constexpr uint32_t kBlockedMs = 500;

KeyHandler g_handler;
bool (*g_muted)();
uint32_t g_told;
uint32_t g_before;
uint32_t g_blocked_at;
bool g_typed;
uint32_t g_typed_at;
bool g_blocked;
bool g_panel_long, g_panel_was;

// A key made of pad buttons. Mods take the last key for the device in use and would show hints for a keyboard, so a code of the pad that stands for no button of ours follows each one.
void made_key(uint32_t vk, bool up) {
    constexpr uint32_t kStillPad = 0xDA; // VK_GAMEPAD_RIGHT_THUMBSTICK_LEFT; ViceHook hands no sticks to its key handlers
    g_handler(vk, 1, 0, 0, 0, up, up);
    if (!up) g_handler(kStillPad, 1, 0, 0, 0, 0, 0), g_handler(kStillPad, 1, 0, 0, 0, 1, 1);
}

bool g_polled;
uint16_t g_down;
uint16_t g_pressed[2];
uint16_t g_turned; // over with every press
void tell_pc_key(int i, bool up) {
    const uint16_t bit = static_cast<uint16_t>(1u << i);
    g_down = static_cast<uint16_t>(up ? g_down & ~bit : g_down | bit);
    if (!up) g_pressed[0] |= bit, g_pressed[1] |= bit, g_turned ^= bit;
    if (g_handler) made_key(pckey(i).vk, up);
    if (g_handler && keyask_extra(i)) made_key(keyask_extra(i), up);
}
void new_keys() {
    keyask_listened(g_handler != nullptr);
    const uint16_t fresh = keyask_frame();
    for (int i = 0; i < kPcKeyCount; i++) {
        if (!(fresh >> i & 1)) continue;
        const uint32_t vk = keyask_extra(i);
        char name[24], line[80];
        keyask_name(vk, name, sizeof name);
        snprintf(line, sizeof line, "keys: a mod uses %s: %s", name, pckey(i).shown);
        logLine(line);
        if (keyask_moves(vk)) continue;
        snprintf(line, sizeof line, "%s = %s", name, pckey(i).shown);
        ui::notify(line);
    }
}
constexpr uint32_t kMouseButtons = kPadL2 | kPadR2;
void pc_keys(bool muted, bool mouse) {
    if (!g_handler && !g_polled) return;
    const uint32_t raw = mouse ? pad_raw() & ~kMouseButtons : pad_raw();
    const uint32_t now = (raw & ~kPadPanel) | (padgate_hidden() & kPadPanel);
    uint16_t down = 0, up = 0;
    if (muted || tick_after_stall()) {
        up = pckeys_forget(now);
    } else {
        const PcKeysFrame f = pckeys_frame(now, tick_ms());
        down = f.down, up = f.up;
        padgate_hide(f.hide);
        pad_take(f.take);
        if (f.panel && !mouse && (now & kPadPanel) && keys_mod_has_keyboard()) g_panel_long = true;
        else if (f.panel && !mouse) pad_give(kPadPanel), padgate_press(kPadPanel);
    }
    for (int i = 0; i < kPcKeyCount; i++) {
        if (up >> i & 1) tell_pc_key(i, true);
        if (down >> i & 1) tell_pc_key(i, false);
    }
}

const volatile uint8_t* g_touch;
// Whose mouse the touchpad is: that of a mod's own window, or that over the game while a mod's menu is open. A window goes first.
struct MouseOf { bool (*wanted)(); void (*moved)(const HostMouse&); };
MouseOf g_mice[2];
bool g_aimed;
uint32_t g_aimed_at;
uint32_t g_held;
void mouse_frame(const MouseOf* to) {
    static const MouseOf* before;
    if (before && before != to) {
        if (touchmouse_awake()) before->moved({0, 0, 0, false, false, false, false, true, false});
        touchmouse_forget();
    }
    before = to;
    if (!to) return;
    const uint32_t held = pad_raw() | padgate_hidden(), fresh = held & ~g_held & ~(kPadPanel | (touchmouse_awake() ? kMouseButtons : 0));
    const Touch t = touch_read(g_touch);
    g_held = held;
    if (!touchmouse_wake(t, (held & kPadPanel) != 0)) return;
    padgate_hide(kPadPanel | kMouseButtons);
    pad_take(kPadPanel | kMouseButtons);
    const Mouse m = touchmouse_frame(t, (held & kPadPanel) != 0, fresh != 0, tick_ms());
    const bool leaves = fresh && !m.touched;
    const uint32_t mine = leaves ? 0 : held;
    to->moved({m.dx, m.dy, m.wheel, m.left, m.right || (mine & kPadR2), m.touched, fresh != 0, false, (mine & kPadL2) != 0});
    if (leaves) touchmouse_forget();
}

bool g_writing;
void write_frame(uint32_t fresh, bool menu) {
    const bool panel = g_panel_long && !g_panel_was;
    g_panel_was = g_panel_long, g_panel_long = false;
    if (menu) return;
    g_writing = typing_frame({fresh, keys_mod_has_input(), panel}, [](uint32_t vk, bool up) { if (g_handler) made_key(vk, up); });
    if (!g_writing) return;
    padgate_hide(~0u);
    pad_take(~0u);
}
}

void keys_set_mouse(bool (*wanted)(), void (*moved)(const HostMouse&)) { g_mice[0] = {wanted, moved}; }
void keys_set_game_mouse(bool (*wanted)(), void (*moved)(const HostMouse&)) { g_mice[1] = {wanted, moved}; }
void keys_note_mouse() { g_aimed = true, g_aimed_at = tick_ms(); }
bool keys_mod_has_mouse() { return g_aimed && tick_ms() - g_aimed_at < kBlockedMs; }
void keys_set_touch(const volatile uint8_t* touch) { g_touch = touch; }
void keys_set_handler(KeyHandler h) { g_handler = h; }
void keys_set_muted(bool (*muted)()) { g_muted = muted; }
void keys_note_blocked() { g_blocked = true, g_blocked_at = tick_ms(); }
void keys_note_keyboard() { g_typed = true, g_typed_at = tick_ms(); }
bool keys_mod_has_keyboard() { return g_typed && tick_ms() - g_typed_at < kBlockedMs; }
bool keys_mod_has_input() { return keys_mod_has_pad() || keys_mod_has_keyboard(); }
bool keys_mod_has_pad() { return g_blocked && tick_ms() - g_blocked_at < kBlockedMs; }

void keys_claim(uint32_t vk) { g_polled = true, keyask_claimed(vk); }
bool keys_held(uint32_t vk) {
    if (typing_down(vk)) return true;
    keyask_asked(vk);
    const int i = pckey_index(vk);
    if (i < 0) return false;
    g_polled = true;
    return g_down >> i & 1;
}
int keys_state(uint32_t vk) {
    if (typing_down(vk)) return 0x8001;
    keyask_asked(vk);
    const int i = pckey_index(vk);
    if (i < 0) return 0;
    g_polled = true;
    uint16_t& pressed = g_pressed[pckey(i).vk == vk ? 0 : 1];
    const int state = (g_down >> i & 1 ? 0x8000 : 0) | (pressed >> i & 1);
    pressed = static_cast<uint16_t>(pressed & ~(1u << i));
    return state;
}
// Windows' GetKeyState: held, and the lowest bit is the switch that turns over with every press. Num Lock has no button here and is on, as beside a number pad.
int keys_turned(uint32_t vk) {
    constexpr uint32_t kNumLock = 0x90;
    const int i = pckey_index(vk);
    return (keys_held(vk) ? 0x8000 : 0) | (vk == kNumLock || (i >= 0 && g_turned >> i & 1));
}

void keys_frame() {
    spaced_frame();
    new_keys();
    const bool muted = (g_muted && g_muted()) || g_writing;
    const MouseOf* mouse = nullptr;
    for (const MouseOf& m : g_mice)
        if (!mouse && !muted && m.wanted && m.wanted()) mouse = &m;
    pc_keys(muted, mouse && touchmouse_awake());
    mouse_frame(mouse);
    const uint32_t now = pad_physical(), fresh = now & ~g_before;
    g_before = now;
    controls_frame(muted ? 0 : now);
    write_frame(fresh, muted && !g_writing);
    if (!g_handler) return;
    for (const Key& k : kKeys) {
        if ((fresh & k.bit) && !muted) {
            g_told |= k.bit;
            g_handler(k.vk, 1, 0, 0, 0, 0, 0);
        } else if ((g_told & k.bit) && !(now & k.bit)) {
            g_told &= ~k.bit;
            g_handler(k.vk, 1, 0, 0, 0, 1, 1);
        }
    }
}
}
