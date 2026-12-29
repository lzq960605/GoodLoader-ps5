#pragma once
#include <stdint.h>

namespace vp {
namespace pe {

// What a call of a function nobody serves answers, and the last error it leaves (0: none, the value says it all).
struct Failure { uint64_t value; uint32_t error; };
Failure missing_fails(const char* dll, const char* name);

}
}
