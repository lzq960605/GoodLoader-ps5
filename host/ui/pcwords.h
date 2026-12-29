#pragma once
#include <stddef.h>

namespace vp {

struct PcWord { const char* text; size_t gone; };
PcWord pcword_at(const char* s, size_t at, bool symbols);

}
