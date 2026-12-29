#pragma once
#include "vfs.h"
#include "vfs_disk.h"
#include "win.h"

namespace vp {
namespace pe {

constexpr uint32_t kAttrDir = 0x10, kAttrFile = 0x80, kNoAttributes = ~0u;
constexpr uint64_t kSomeTime = 134100000000000000ull;
inline uint64_t shown_time(uint64_t t) { return t ? t : kSomeTime; }

bool to_local(const wchar_t* w, char out[kVfsName]);
bool file_path(void* h, char out[kVfsName]);
struct Overlapped { uint64_t status, bytes, offset; void* event; }; // OVERLAPPED
// A file handle tied to a completion port (win_async.cpp); nullptr when h is no file.
struct Tied { void* port; uint64_t key; };
Tied* file_tie(void* h);
void io_completed(void* h, Overlapped* o, uint32_t status, uint32_t bytes);
uint32_t attributes_of(const char* path);

}
}
