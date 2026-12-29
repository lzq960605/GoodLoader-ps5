#include <stdlib.h>

#include "folders.h"
#include "win_crt.h"
#include "win_files.h"

namespace vp {
namespace pe {
namespace {

constexpr uint32_t kZeroed = 0x40;
struct Block { uint64_t size, spare; };
void* GlobalAlloc(uint32_t flags, uint64_t n) {
    constexpr uint32_t kErrNoMemory = 8;
    Block* const b = n < ~0ull - sizeof(Block) ? static_cast<Block*>(malloc(n + sizeof(Block))) : nullptr;
    if (!b) return set_error(kErrNoMemory), nullptr;
    b->size = n, b->spare = reinterpret_cast<uint64_t>(b);
    if (flags & kZeroed) memset(b + 1, 0, n);
    return b + 1;
}
void* GlobalFree(void* p) {
    if (p) free(static_cast<Block*>(p) - 1);
    return nullptr;
}
void* GlobalLock(void* p) { return set_error(p ? kErrNone : kErrBadHandle), p; }
int GlobalUnlock(void*) { return set_error(kErrNone), 0; }
uint64_t GlobalSize(void* p) { return p ? (static_cast<Block*>(p) - 1)->size : 0; }
// Handle and pointer are the same here, so a fixed block cannot move into a new handle unless the caller lets it (GMEM_MOVEABLE or GMEM_MODIFY).
void* GlobalReAlloc(void* p, uint64_t n, uint32_t flags) {
    constexpr uint32_t kModify = 0x80;
    if (!p) return set_error(kErrBadHandle), nullptr;
    if (flags & kModify) return p;
    void* const fresh = GlobalAlloc(flags, n);
    if (!fresh) return nullptr;
    const uint64_t had = GlobalSize(p);
    memcpy(fresh, p, had < n ? had : n);
    GlobalFree(p);
    return fresh;
}
uint32_t GlobalFlags(void* p) { return p ? 0 : (set_error(kErrBadHandle), 0x8000); }
void* GlobalHandle(const void* p) { return p ? const_cast<void*>(p) : (set_error(kErrBadHandle), nullptr); }

void* CoTaskMemAlloc(uint64_t n) { return crt_alloc(n); }
void* CoTaskMemRealloc(void* old, uint64_t n) { return crt_again(old, n); }
void CoTaskMemFree(void* p) { crt_free(p); }

struct SystemTime { uint16_t year, month, week_day, day, hour, minute, second, ms; };
SystemTime split_time(uint64_t time) {
    constexpr uint64_t kMs = 10000, kDay = 86400000;
    const uint64_t ms = time / kMs, days = ms / kDay;
    const uint32_t left = static_cast<uint32_t>(ms % kDay);
    const uint64_t since = days + 584694, era = since / 146097;
    const uint32_t of_era = static_cast<uint32_t>(since % 146097), year = (of_era - of_era / 1460 + of_era / 36524 - of_era / 146096) / 365;
    const uint32_t of_year = of_era - (365 * year + year / 4 - year / 100), month = (5 * of_year + 2) / 153;
    const uint32_t real = month < 10 ? month + 3 : month - 9;
    return {static_cast<uint16_t>(year + era * 400 + (real <= 2)), static_cast<uint16_t>(real), static_cast<uint16_t>((days + 1) % 7),
            static_cast<uint16_t>(of_year - (153 * month + 2) / 5 + 1), static_cast<uint16_t>(left / 3600000), static_cast<uint16_t>(left / 60000 % 60),
            static_cast<uint16_t>(left / 1000 % 60), static_cast<uint16_t>(left % 1000)};
}
void GetLocalTime(SystemTime* out) { *out = split_time(vfs_now()); }

struct Guid { uint32_t a; uint16_t b, c; uint8_t d[8]; };
constexpr struct { uint32_t id; const char* folder; } kFolders[] = {
    {0xfdd39ad0, "documents"}, {0xf1b32785, "appdata\\local"}, {0x3eb685db, "appdata\\roaming"}, {0x4c5c32ff, "saved games"},
    {0x374de290, "downloads"}, {0x33e28130, "pictures"}, {0xb4bfcc3a, "desktop"}, {0x62ab5d82, "programdata"}, {0x5e6c858f, ""},
};
uint32_t SHGetKnownFolderPath(const Guid* id, uint32_t, void*, wchar_t** out);
// The older way to the same folders, by number.
template <class C> uint32_t SHGetFolderPath(void*, int which, void*, uint32_t, C* out) {
    constexpr uint32_t kBadParameter = 0x80070057u;
    constexpr struct { int number; uint32_t id; } kNumbers[] = {{0x05, 0xfdd39ad0}, {0x1c, 0xf1b32785}, {0x1a, 0x3eb685db}, {0x10, 0xb4bfcc3a}, {0x00, 0xb4bfcc3a}, {0x27, 0x33e28130}, {0x23, 0x62ab5d82}, {0x28, 0x5e6c858f}};
    if (!out) return kBadParameter;
    out[0] = 0;
    for (const auto& n : kNumbers) {
        if (n.number != (which & 0xff)) continue; // the upper bits ask to create it or not to check it
        const Guid id = {n.id, 0, 0, {}};
        wchar_t* found = nullptr;
        if (const uint32_t status = SHGetKnownFolderPath(&id, 0, nullptr, &found)) return status;
        int i = 0;
        for (; found[i] && i < static_cast<int>(kPathMax) - 1; i++) out[i] = static_cast<C>(found[i]);
        out[i] = 0;
        CoTaskMemFree(found);
        return 0;
    }
    return kBadParameter;
}
uint32_t SHGetKnownFolderPath(const Guid* id, uint32_t, void*, wchar_t** out) {
    constexpr uint32_t kNotFound = 0x80070002, kNoMemory = 0x8007000e;
    *out = nullptr;
    for (const auto& f : kFolders) {
        if (id->a != f.id) continue;
        char path[kPathMax] = "user\\", local[kVfsName];
        strcat(path, f.folder);
        if (folder_path(path, local)) folder_add(local);
        char full[kPathMax];
        strcpy(full, kGameDir), strcat(full, path);
        const size_t n = strlen(full) - (*f.folder ? 0 : 1);
        wchar_t* const w = static_cast<wchar_t*>(CoTaskMemAlloc((n + 1) * sizeof(wchar_t)));
        if (!w) return kNoMemory;
        for (size_t i = 0; i < n; i++) w[i] = static_cast<wchar_t>(full[i]);
        w[n] = 0;
        return *out = w, 0;
    }
    logf("the mod asks for an unknown user folder: %08x-%04x-%04x", id->a, id->b, id->c);
    return kNotFound;
}

const Row kRows[] = {
    VP_ROW_AS("SHGetFolderPathW", SHGetFolderPath<wchar_t>), VP_ROW_AS("SHGetFolderPathA", SHGetFolderPath<char>),
    VP_ROW(GlobalAlloc), VP_ROW(GlobalFree), VP_ROW(GlobalLock), VP_ROW(GlobalUnlock), VP_ROW(GlobalSize), VP_ROW(GlobalReAlloc), VP_ROW(GlobalFlags), VP_ROW(GlobalHandle),
    VP_ROW_AS("LocalAlloc", GlobalAlloc), VP_ROW_AS("LocalFree", GlobalFree), VP_ROW_AS("LocalLock", GlobalLock), VP_ROW_AS("LocalUnlock", GlobalUnlock), VP_ROW_AS("LocalSize", GlobalSize), VP_ROW_AS("LocalReAlloc", GlobalReAlloc),
    VP_ROW_AS("LocalFlags", GlobalFlags), VP_ROW_AS("LocalHandle", GlobalHandle),
    VP_ROW(CoTaskMemAlloc), VP_ROW(CoTaskMemRealloc), VP_ROW(CoTaskMemFree), VP_ROW(GetLocalTime), VP_ROW(SHGetKnownFolderPath),
};
const Table kTable = table_of(kRows);

}

const Table* shell_table() { return &kTable; }

}
}
