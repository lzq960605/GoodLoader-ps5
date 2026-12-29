#pragma once
#include <stdint.h>

namespace vp {

// The story is a graph of nodes that a script of the game runs. TICKING is false while the game holds that runner, so for as long as a mission is in progress.
struct StoryFlow { bool running, ticking, busy; int nodes; };
bool storyflow_state(StoryFlow* out);
int storyflow_nodes(bool finished, uint32_t* out, int cap);  // how many, -1 when they can't be read
bool storyflow_run(bool run);
const char* storyflow_why();  // why the last of these gave nothing, "" when it did

}
