// SDL3.dll. A layer that reads PlayStation pads itself has it loaded, and every mod sees it: mods take pads from it, and its presence tells them that a DualSense needs no help.
// So it is here with its joystick and gamepad part: one DualSense, which is what the player holds. A function that is not in the table is missing for a mod as in an SDL built without that part.
#include <stdlib.h>

#include "win.h"
#include "win_crt.h"

extern "C" int getPadState(void* out);

namespace vp {
namespace pe {
namespace {

constexpr uint32_t kSystems = 0x200 | 0x2000 | 0x4000; // SDL_INIT_JOYSTICK, _GAMEPAD, _EVENTS
constexpr int kVersion = 3002000, kPs5 = 6, kGamepad = 1, kWired = 1; // 3.2.0, SDL_GAMEPAD_TYPE_PS5, SDL_JOYSTICK_TYPE_GAMEPAD, SDL_JOYSTICK_CONNECTION_WIRED
constexpr uint32_t kPad = 1; // the id of the one pad
constexpr uint16_t kVendor = 0x054C, kProduct = 0x0CE6;
constexpr char kName[] = "DualSense Wireless Controller", kNoPad[] = "Parameter 'gamepad' is invalid", kNoId[] = "Joystick not found", kCannot[] = "That operation is not supported";
uint8_t g_pad;
const char* g_error = "";

template <class T> T wrong(const char* why, T answer) { return g_error = why, answer; }
bool is_pad(const void* pad) { return pad == &g_pad || wrong(kNoPad, false); }
bool is_id(uint32_t id) { return id == kPad || wrong(kNoId, false); }

int version() { return kVersion; }
const char* error() { return g_error; }
uint8_t clear_error() { return g_error = "", 1; }
uint32_t was_init(uint32_t flags) { return flags ? flags & kSystems : kSystems; }
uint8_t init(uint32_t flags) { return !(flags & ~kSystems) || wrong(kCannot, false); }
void nothing() {}
uint8_t yes() { return 1; }
uint64_t cannot() { return wrong(kCannot, uint64_t{0}); } // false, or no id, or none of them

uint32_t* pads(int* count) {
    uint32_t* const ids = static_cast<uint32_t*>(crt_alloc(2 * sizeof(uint32_t)));
    if (count) *count = ids ? 1 : 0;
    return ids ? ids[0] = kPad, ids[1] = 0, ids : nullptr;
}
void* pad_of(uint32_t id) { return is_id(id) ? &g_pad : nullptr; }
void* pad_of_player(int player) { return player == 0 ? &g_pad : wrong(kNoId, nullptr); }
uint8_t known(uint32_t id) { return id == kPad; }
const char* name_id(uint32_t id) { return is_id(id) ? kName : nullptr; }
int kind_id(uint32_t id) { return is_id(id) ? kPs5 : 0; }
int joystick_kind_id(uint32_t id) { return is_id(id) ? kGamepad : 0; }
int player_id(uint32_t id) { return is_id(id) ? 0 : -1; }
uint16_t vendor_id(uint32_t id) { return is_id(id) ? kVendor : 0; }
uint16_t product_id(uint32_t id) { return is_id(id) ? kProduct : 0; }

uint32_t id_of(const void* pad) { return is_pad(pad) ? kPad : 0; }
void* same(void* pad) { return is_pad(pad) ? pad : nullptr; } // a gamepad's joystick: one handle here for both
const char* name(const void* pad) { return is_pad(pad) ? kName : nullptr; }
int kind(const void* pad) { return is_pad(pad) ? kPs5 : 0; }
int joystick_kind(const void* pad) { return is_pad(pad) ? kGamepad : 0; }
int player(const void* pad) { return is_pad(pad) ? 0 : -1; }
uint16_t vendor(const void* pad) { return is_pad(pad) ? kVendor : 0; }
uint16_t product(const void* pad) { return is_pad(pad) ? kProduct : 0; }
uint8_t connected(const void* pad) { return is_pad(pad); }
int connection(const void* pad) { return is_pad(pad) ? kWired : -1; }

struct State { uint16_t buttons; uint8_t l2, r2; int16_t axis[4]; }; // as XInput has it: up is above 0
State now() {
    State s = {};
    return getPadState(&s), s;
}
// SDL_GamepadButton: south, east, west, north, back, guide, start, the sticks, the shoulders, up, down, left, right, seven that a DualSense lacks or keeps for itself, touchpad.
// The layer has one bit for Create and the press of the touchpad: it counts as both.
constexpr uint16_t kButtons[] = {0x1000, 0x2000, 0x4000, 0x8000, 0x20, 0, 0x10, 0x40, 0x80, 0x100, 0x200, 1, 2, 4, 8, 0, 0, 0, 0, 0, 0x20};
constexpr int kAxes = 6, kRawButtons = 12, kUp = 11; // the joystick has the directions as a hat, and the touchpad's press behind the first eleven buttons
bool on(int i) { return i >= 0 && i < static_cast<int>(sizeof kButtons / sizeof *kButtons) && now().buttons & kButtons[i]; }
uint8_t has_button(const void* pad, int i) { return is_pad(pad) && ((i >= 0 && i < kUp + 4) || i == 20); }
uint8_t button(const void* pad, int i) { return is_pad(pad) && on(i); }
uint8_t raw_button(const void* pad, int i) { return is_pad(pad) && i >= 0 && i < kRawButtons && on(i == kUp ? 20 : i); }
uint8_t raw_hat(const void* pad, int i) { // SDL: up 1, right 2, down 4, left 8
    const uint16_t b = is_pad(pad) && i == 0 ? now().buttons : 0;
    return static_cast<uint8_t>((b & 1) | (b & 8) >> 2 | (b & 2) << 1 | (b & 4) << 1);
}
uint8_t has_axis(const void* pad, int i) { return is_pad(pad) && i >= 0 && i < kAxes; }
int16_t axis(const void* pad, int i) {
    if (!has_axis(pad, i)) return 0;
    const State s = now();
    if (i >= 4) return static_cast<int16_t>((i == 4 ? s.l2 : s.r2) * 32767 / 255);
    return static_cast<int16_t>(i & 1 ? ~s.axis[i] : s.axis[i]); // SDL: down is above 0
}
int16_t raw_axis(const void* pad, int i) { // a trigger at rest is at the lowest end
    const int v = axis(pad, i);
    return static_cast<int16_t>(i >= 4 && has_axis(pad, i) ? v * 2 - 32767 - (v == 0) : v);
}
int axes(const void* pad) { return is_pad(pad) ? kAxes : -1; }
int buttons(const void* pad) { return is_pad(pad) ? kRawButtons : -1; }
int hats(const void* pad) { return is_pad(pad) ? 1 : -1; }

#define VP_BOTH(what, f) VP_ROW_AS("SDL_GetGamepad" what, f), VP_ROW_AS("SDL_GetJoystick" what, f)
const Row kRows[] = {
    VP_ROW_AS("SDL_GetVersion", version), VP_ROW_AS("SDL_GetError", error), VP_ROW_AS("SDL_ClearError", clear_error), VP_ROW_AS("SDL_malloc", crt_alloc), VP_ROW_AS("SDL_realloc", crt_again), VP_ROW_AS("SDL_free", crt_free),
    VP_ROW_AS("SDL_WasInit", was_init), VP_ROW_AS("SDL_Init", init), VP_ROW_AS("SDL_InitSubSystem", init), VP_ROW_AS("SDL_QuitSubSystem", nothing),
    VP_ROW_AS("SDL_LockJoysticks", nothing), VP_ROW_AS("SDL_UnlockJoysticks", nothing), VP_ROW_AS("SDL_UpdateGamepads", nothing), VP_ROW_AS("SDL_UpdateJoysticks", nothing),
    VP_ROW_AS("SDL_HasGamepad", yes), VP_ROW_AS("SDL_HasJoystick", yes), VP_ROW_AS("SDL_GetGamepads", pads), VP_ROW_AS("SDL_GetJoysticks", pads), VP_ROW_AS("SDL_IsGamepad", known),
    VP_BOTH("NameForID", name_id), VP_BOTH("PlayerIndexForID", player_id), VP_BOTH("VendorForID", vendor_id), VP_BOTH("ProductForID", product_id),
    VP_ROW_AS("SDL_GetGamepadTypeForID", kind_id), VP_ROW_AS("SDL_GetRealGamepadTypeForID", kind_id), VP_ROW_AS("SDL_GetJoystickTypeForID", joystick_kind_id),
    VP_ROW_AS("SDL_OpenGamepad", pad_of), VP_ROW_AS("SDL_OpenJoystick", pad_of), VP_ROW_AS("SDL_CloseGamepad", nothing), VP_ROW_AS("SDL_CloseJoystick", nothing), VP_BOTH("FromID", pad_of), VP_BOTH("FromPlayerIndex", pad_of_player),
    VP_ROW_AS("SDL_GetGamepadJoystick", same), VP_BOTH("ID", id_of), VP_BOTH("Name", name), VP_BOTH("PlayerIndex", player), VP_BOTH("Vendor", vendor), VP_BOTH("Product", product), VP_BOTH("ConnectionState", connection),
    VP_ROW_AS("SDL_GetGamepadType", kind), VP_ROW_AS("SDL_GetRealGamepadType", kind), VP_ROW_AS("SDL_GetJoystickType", joystick_kind), VP_ROW_AS("SDL_GamepadConnected", connected), VP_ROW_AS("SDL_JoystickConnected", connected),
    VP_ROW_AS("SDL_GamepadHasButton", has_button), VP_ROW_AS("SDL_GetGamepadButton", button), VP_ROW_AS("SDL_GamepadHasAxis", has_axis), VP_ROW_AS("SDL_GetGamepadAxis", axis),
    VP_ROW_AS("SDL_GetNumJoystickAxes", axes), VP_ROW_AS("SDL_GetNumJoystickButtons", buttons), VP_ROW_AS("SDL_GetNumJoystickHats", hats), VP_ROW_AS("SDL_GetJoystickAxis", raw_axis), VP_ROW_AS("SDL_GetJoystickButton", raw_button), VP_ROW_AS("SDL_GetJoystickHat", raw_hat),
    // what SDL says "not supported" to: no rumble, light or motion for mods, and no virtual pads
    VP_ROW_AS("SDL_RumbleGamepad", cannot), VP_ROW_AS("SDL_RumbleGamepadTriggers", cannot), VP_ROW_AS("SDL_RumbleJoystick", cannot), VP_ROW_AS("SDL_SetGamepadLED", cannot), VP_ROW_AS("SDL_SendGamepadEffect", cannot),
    VP_ROW_AS("SDL_GamepadHasSensor", cannot), VP_ROW_AS("SDL_SetGamepadSensorEnabled", cannot), VP_ROW_AS("SDL_GetNumGamepadTouchpads", cannot),
    VP_ROW_AS("SDL_IsJoystickVirtual", cannot), VP_ROW_AS("SDL_AttachVirtualJoystick", cannot), VP_ROW_AS("SDL_DetachVirtualJoystick", cannot), VP_ROW_AS("SDL_SetJoystickVirtualAxis", cannot), VP_ROW_AS("SDL_SetJoystickVirtualButton", cannot),
};
const Table kTable = table_of(kRows);

}

const Table* sdl_table() { return &kTable; }

}
}
