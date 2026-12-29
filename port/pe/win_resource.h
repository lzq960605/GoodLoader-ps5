#pragma once
#include <stddef.h>
#include <stdint.h>

namespace vp {
namespace pe {

// The data entry (IMAGE_RESOURCE_DATA_ENTRY) of a resource in a loaded image, or nullptr with *error set. type and name: a number below 0x10000 or a text.
const uint8_t* resource_find(const uint8_t* base, size_t size, const wchar_t* type, const wchar_t* name, uint16_t language, uint32_t* error);

}
}
