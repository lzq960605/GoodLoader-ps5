#pragma once
#include <stdint.h>

#include "abi.h"

namespace vp {
namespace pe {

struct Bits { uint32_t* px; int w, h, stride; };

bool dc_bits(void* dc, Bits* out);
// Every GDI object starts with its mark.
enum : uint32_t { kGdiDc = 0x56504443, kGdiBitmap = 0x5650424d, kGdiFont = 0x56504654 };
struct GdiFont { uint32_t mark; float size; uint16_t weight; bool italic, mono, narrow, hard; };
struct DcText { GdiFont* font; uint32_t color, back, align; bool opaque; };
DcText* dc_text(void* dc);
GdiFont* gdi_font(void* object);
GdiFont* gdi_stock_font();
void input_note();
bool window_shift();
int window_mouse_button(int vk);
void input_hide_from_game();
bool input_waiting();
bool input_answered(uint32_t* ms);
bool window_has_focus();
bool window_in_charge();

const Table* window_table();
const Table* input_table();
const Table* gdi_table();
const Table* gdi_text_table();
const Table* gdiplus_table();
const Table* gdiplus_text_table();

}
}
