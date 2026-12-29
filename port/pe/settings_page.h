#pragma once
#include <stddef.h>
#include <stdint.h>

namespace vp {
namespace pe {

// Settings that mods add: pages of tabs, sections and rows, shown on a page of our own that a row of ours in the pause menu opens.
// The game's own Settings screen makes its tabs and rows in code, and this loader changes no code.
enum class SetKind : uint8_t { Switch, Number, Real, List, Action }; // as VISE_SETTINGS_ROW_*
struct SetRow {
    SetKind kind;
    int value, min, max, step, standard;
    float real, real_min, real_max, real_step, real_standard;
    char* options;                      // List: one per line; kept here
    void (*picked)(int row, void* who); // Action
    void* who;                          // freed with the row
};
constexpr size_t kSetText = 256;

int set_page(const char* title);          // the id of what was made, 0: no room, or nothing to put it in
int set_tab(int page, const char* label); // page 0: the common one
int set_section(int tab, const char* label);
int set_row(int section, const char* label, const char* help, const SetRow& row);
bool set_remove(int id);                  // with everything in it
SetRow* set_row_at(int id);
void set_put(SetRow* row, int value, float real); // within its limits
bool set_help(int row, const char* help);
bool set_changed(int row);                // by the player, since the last question
bool set_open(int id);                    // a page or a tab, 0: all there is
void set_close();
int set_shown();                          // the page that is open: its id, 0 for all or the common one, -1 none
int set_tab_shown();
int set_focus();                          // the row the pad is on, 0 none
bool set_any();
void set_frame();

}
}
