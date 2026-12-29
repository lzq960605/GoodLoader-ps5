#include "gamefile.h"

#include <string.h>

namespace vp {
namespace {

constexpr uint32_t kOpen = 0x30, kRead = 0x68, kClose = 0x98, kFileSize = 0x108, kUnder = 0x140, kRealName = 0x148;  // of a device's functions, the same on both versions
constexpr int kName = 256;
uint64_t g_get_device;

template <class T> T at(uint64_t p) { T v; memcpy(&v, reinterpret_cast<const void*>(p), sizeof v); return v; }
bool pointer(uint64_t p) { return p >= 0x10000 && !(p >> 47) && p % 8 == 0; }
template <class R, class... A> R call(uint64_t object, uint32_t slot, A... a) {
    return reinterpret_cast<R (*)(uint64_t, A...)>(at<uint64_t>(at<uint64_t>(object) + slot))(object, a...);
}
uint64_t device_of(const char* path) {
    const uint64_t device = g_get_device && path && strlen(path) < kName ? reinterpret_cast<uint64_t (*)(const char*, uint32_t)>(g_get_device)(path, 1) : 0;
    return pointer(device) && pointer(at<uint64_t>(device)) ? device : 0;
}

}

void gamefile_install(uint64_t get_device) { g_get_device = get_device; }

bool gamefile_open(const char* path, GameFile* out) {
    *out = {};
    const uint64_t device = device_of(path);
    if (!device) return false;
    char real[kName] = {};
    const uint64_t under = call<uint64_t>(device, kUnder);
    call<uint64_t>(device, kRealName, &real[0], uint32_t{kName}, path);
    if (!pointer(under) || !pointer(at<uint64_t>(under)) || !real[0]) return false;
    uint64_t start = 0;
    const uint64_t file = call<uint64_t>(under, kOpen, static_cast<const char*>(real), &start);
    if (file == ~0ull) return false;
    return *out = {under, file, start}, true;
}
bool gamefile_archive(const char* path, GameFile* out, uint64_t* size) {
    *out = {}, *size = 0;
    const uint64_t device = device_of(path);
    uint64_t start = 0;
    const uint64_t file = device ? call<uint64_t>(device, kOpen, path, &start) : ~0ull;
    if (file == ~0ull) return false;
    *out = {device, file, start}, *size = call<uint64_t>(device, kFileSize, path);
    return true;
}
int64_t gamefile_read(const GameFile& from, uint64_t skip, void* out, uint32_t n) {
    return from.device ? static_cast<int32_t>(call<int64_t>(from.device, kRead, from.file, from.start + skip, out, n)) : -1;
}
void gamefile_close(GameFile* file) {
    if (file->device) call<uint64_t>(file->device, kClose, file->file);
    *file = {};
}

}
