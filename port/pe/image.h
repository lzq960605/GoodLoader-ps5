#pragma once
#include <stddef.h>
#include <stdint.h>

namespace vp {
namespace pe {

enum class Status { Ok, NotPe, NotX64, NoRoom, BadSection, BadReloc, BadImport, BadTls };
const char* status_name(Status s);

struct FunctionRow { uint32_t begin, end, unwind; };

struct Image {
    uint8_t* base;
    uint32_t size;
    void* entry;
    const FunctionRow* functions;
    uint32_t function_count;
    const uint8_t* tls_data;
    size_t tls_size, tls_zero;
    uint32_t* tls_index;
    void* const* tls_callbacks;
    uint32_t exports_at, exports_size;

    bool holds(uint64_t address) const { return address - (uint64_t)base < size; }
};

using Resolve = void* (*)(const char* dll, const char* name, uint32_t ordinal);

uint32_t image_room(const uint8_t* file, size_t size);
Status image_load(const uint8_t* file, size_t size, uint8_t* room, size_t room_size, Resolve resolve, Image* out);
Status image_adopt(uint8_t* base, size_t size, Resolve resolve, Image* out);
const FunctionRow* function_at(const Image& m, uint64_t pc); // the function of its .pdata table that holds pc
void* image_export(const Image& image, const char* name, uint32_t ordinal = 0); // by number when there is no name
// Calls each() with the name of every DLL a file imports from; mapped: the file lies as it does in memory.
void file_imports(const uint8_t* file, size_t size, bool mapped, void (*each)(const char* dll, void* user), void* user);
bool function_begins(const Image& m, uint64_t pc);            // does one begin there, in that table or not?
bool file_exports(const uint8_t* file, size_t size, const char* name);

}
}
