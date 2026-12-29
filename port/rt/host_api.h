#pragma once
#include <stddef.h>
#include <stdint.h>

namespace vp {
uint32_t host_ms();
bool host_readable(uint64_t p, uint64_t n);
bool host_writable(uint64_t p, uint64_t n);
struct HostRegion { uint64_t begin, end; bool exists, readable, writable; };
HostRegion host_region(uint64_t at);
void host_memory_frame();                           // once a frame: keeps what these three say true
void host_memory_touch(int (*touch)(void* to, const void* from, uint64_t n)); // faults are caught from now on: this copies, and says 0 when one comes
// Seen at once: a new block of our heap, one that went back to it, and a place where a mod has just had a fault
void host_memory_given(uint64_t at, uint64_t n);
void host_memory_gone(uint64_t at, uint64_t n);
bool host_memory_fault(uint64_t at, bool writing); // true: a read, and a moment ago these three still called the place readable
uint32_t host_pad();
bool host_asset_size(const char* path, uint32_t* w, uint32_t* h);
bool host_has_asset(const char* path);
void host_hide_pad(uint32_t buttons);
bool host_sound();
void host_sound_frame();
int host_native_count();
void host_log(const char* line);
void host_set_menu(bool (*is_open)());
bool host_menu_open();
bool host_key_held(uint32_t vk);
int host_key(uint32_t vk);
int host_key_turned(uint32_t vk);  // as GetKeyState: the lowest bit is the key's switch
int host_key_text(uint32_t vk, char* out, int cap);
void host_key_claim(uint32_t vk);
struct HostMouse { float dx, dy; int wheel; bool left, right, touched, pad, off, shift; };
void host_set_mouse(bool (*wanted)(), void (*moved)(const HostMouse&));
void host_set_game_mouse(bool (*wanted)(), void (*moved)(const HostMouse&));
bool host_mod_has_input();
void host_set_window(bool (*in_front)());
const char* host_button_names(const char* s, char* out, size_t room, bool symbols);
bool host_mod_has_pad();
void host_rect(float x, float y, float w, float h, uint32_t rgba);
void host_text(const char* s, float x, float y, float size, uint32_t rgba, int align);
float host_text_width(const char* s, float size);
void host_screen(float* w, float* h);
bool host_image(const char* path, float x, float y, float w, float h, uint32_t rgba);
int host_image_make(int id, const uint32_t* px, int w, int h);
bool host_start_script(void (*main)(), bool runs_paused = false);
void host_allow_pause();
void host_runs_paused();
bool host_in_pause();
bool host_borrow_turn(uint32_t (*real_ms)(), uint32_t ms, void (*work)(void*), void* user);
void host_set_early(void (*each_frame)());
void host_early();
bool host_wait_turn();
bool host_wait(uint32_t ms);
int host_fetch(const char* name, void* dst, uint32_t room);
int host_fetched(int slot);
bool host_page_show(const uint8_t* blocks, uint8_t* kept);
void host_page_hide();
void host_page_changed(int bx, int by, int bw, int bh);
bool host_page_idle();
uint64_t host_app_icon(const uint32_t* px, void (*breathe)());
bool host_app_icons_ready();
int host_surface_open();
void host_surface_close(int id);
void host_surface_raise(int id);
void host_surface_place(int id, float x, float y, float w, float h, float opacity);
bool host_surface_put(int id, const uint32_t* px, int w, int h, int stride, void (*breathe)());
bool host_surface_pending(int id);
}
