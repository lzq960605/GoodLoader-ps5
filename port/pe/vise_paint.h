#pragma once
#include "vise_core.h"

namespace vp {
namespace pe {

// What vise_draw.cpp paints with, in pixels of the screen.
struct Rgbaf { float r, g, b, a; };
struct Area { float x0, y0, x1, y1; };
void paint_box(const Area& a, float rounding, const Rgbaf& c);
void paint_text(float x, float y, const char* s, size_t n, float px, const Rgbaf& c);
float paint_width(const char* s, size_t n, float px);
void paint_clip(const Area* a); // null: the last one goes again

// The windows and widgets of the scripts (vise_widgets.cpp). Once in every frame, before the scripts draw: true while their menus are shown.
bool vise_widgets_frame(bool scripts, float screen_w, float screen_h);
VISE_CALL int widget_window(void*, const char* title, float x, float y, float w, float h, uint32_t flags);
VISE_CALL void widget_window_end(void*);
VISE_CALL void widget_text(void*, const char* text);
VISE_CALL int widget_button(void*, const char* label);
VISE_CALL int widget_checkbox(void*, const char* label, int* on);
VISE_CALL int widget_slider_float(void*, const char* label, float* v, float min, float max);
VISE_CALL int widget_slider_int(void*, const char* label, int* v, int min, int max);
VISE_CALL void widget_separator(void*);
VISE_CALL void widget_same_line(void*);
VISE_CALL void widget_colour(void*, uint32_t target, float r, float g, float b, float a);
VISE_CALL void widget_colour_pop(void*, int count);

}
}
