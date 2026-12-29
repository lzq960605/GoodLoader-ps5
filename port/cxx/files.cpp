// The file functions behind <experimental/filesystem>; std::filesystem of today brings its own part and calls kernel32.
#include "std.h"

extern "C" {
FROM unsigned long GetLastError();
FROM void* FindFirstFileW(const wchar_t*, void*);
FROM int FindNextFileW(void*, void*);
FROM int FindClose(void*);
FROM int GetFileAttributesExW(const wchar_t*, int, void*);
FROM int SetFileAttributesW(const wchar_t*, unsigned long);
FROM unsigned long GetCurrentDirectoryW(unsigned long, wchar_t*);
FROM int SetCurrentDirectoryW(const wchar_t*);
FROM unsigned long GetTempPathW(unsigned long, wchar_t*);
FROM int CreateDirectoryW(const wchar_t*, void*);
FROM int RemoveDirectoryW(const wchar_t*);
FROM int DeleteFileW(const wchar_t*);
FROM int CopyFileW(const wchar_t*, const wchar_t*, int);
FROM int MoveFileExW(const wchar_t*, const wchar_t*, unsigned long);
FROM int CreateHardLinkW(const wchar_t*, const wchar_t*, void*);
FROM unsigned char CreateSymbolicLinkW(const wchar_t*, const wchar_t*, unsigned long);
FROM int GetDiskFreeSpaceExW(const wchar_t*, uint64_t* available, uint64_t* capacity, uint64_t* free);
FROM void* CreateFileW(const wchar_t*, unsigned long, unsigned long, void*, unsigned long, unsigned long, void*);
FROM int CloseHandle(void*);
FROM int SetFilePointerEx(void*, long long, long long*, unsigned long);
FROM int SetEndOfFile(void*);
FROM int SetFileTime(void*, const uint64_t*, const uint64_t*, const uint64_t*);
FROM int GetFileInformationByHandle(void*, void*);
FROM unsigned long GetFullPathNameW(const wchar_t*, unsigned long, wchar_t*, wchar_t**);
}

namespace {
constexpr size_t kPath = 260;
constexpr int kNotFound = -1, kNone = 0, kRegular = 1, kDirectory = 2, kLink = 3;
constexpr unsigned long kReadOnly = 1, kFolder = 0x10, kReparse = 0x400, kWrites = 0x40000000, kReadsAttributes = 0x80, kExisting = 3, kFoldersToo = 0x02000000;
constexpr int64_t kFrom1601 = 116444736000000000;
void* const kBad = reinterpret_cast<void*>(~uintptr_t{0});
struct Facts { uint32_t attributes, made[2], read[2], written[2], size_high, size_low; };
struct Found { Facts f; uint32_t more[2]; wchar_t name[kPath], shorter[14]; };
struct ById { uint32_t attributes, times[6], volume, size_high, size_low, links, index[2]; };
int answer(int ok) { return ok ? 0 : static_cast<int>(GetLastError()); }
int type_of(uint32_t attributes) { return attributes & kReparse ? kLink : attributes & kFolder ? kDirectory : kRegular; }
bool is_dots(const wchar_t* s) { return s[0] == '.' && (!s[1] || (s[1] == '.' && !s[2])); }
int stat(const wchar_t* name, int* rights) {
    Facts f;
    if (!GetFileAttributesExW(name, 0, &f)) {
        const unsigned long e = GetLastError();
        return e == 2 || e == 3 || e == 53 || e == 123 || e == 161 || e == 267 || e == 87 ? kNotFound : kNone;
    }
    if (rights) *rights = f.attributes & kReadOnly ? 0555 : 0777;
    return type_of(f.attributes);
}
bool by_id(const wchar_t* name, ById* out) {
    void* const h = CreateFileW(name, kReadsAttributes, 7, nullptr, kExisting, kFoldersToo, nullptr);
    if (h == kBad) return false;
    const bool ok = GetFileInformationByHandle(h, out);
    return CloseHandle(h), ok;
}
bool next_name(wchar_t* out, const Found& first, void* h, int& type, bool have) {
    Found f = first;
    for (bool there = have || FindNextFileW(h, &f); there; there = FindNextFileW(h, &f))
        if (!is_dots(f.name)) return memcpy(out, f.name, sizeof f.name), type = type_of(f.f.attributes), true;
    return out[0] = 0, type = kNone, false;
}
}

extern "C" {
API void* _Open_dir(wchar_t* out, const wchar_t* folder, int& error, int& type) {
    wchar_t pattern[kPath + 2];
    const size_t n = wcslen(folder);
    Found f;
    error = 0, out[0] = 0;
    if (!n || n >= kPath) return error = 3, nullptr;
    memcpy(pattern, folder, n * sizeof *folder), memcpy(pattern + n, L"\\*", 6);
    void* const h = FindFirstFileW(pattern, &f);
    if (h == kBad) return error = static_cast<int>(GetLastError()), error = error == 2 ? 0 : error, nullptr;
    if (!next_name(out, f, h, type, true)) return FindClose(h), nullptr;
    return h;
}
API wchar_t* _Read_dir(wchar_t* out, void* h, int& type) { return next_name(out, Found(), h, type, false), out; }
API void _Close_dir(void* h) { FindClose(h); }
API bool _Current_get(wchar_t* out) { return GetCurrentDirectoryW(kPath, out) != 0; }
API bool _Current_set(const wchar_t* name) { return SetCurrentDirectoryW(name); }
API wchar_t* _Temp_get(wchar_t* out) { return GetTempPathW(kPath, out) ? out : nullptr; }
API int _Make_dir(const wchar_t* name, const wchar_t*) { return CreateDirectoryW(name, nullptr) ? 1 : GetLastError() == 183 ? 0 : -1; }
API bool _Remove_dir(const wchar_t* name) { return RemoveDirectoryW(name); }
API int _Stat(const wchar_t* name, int* rights) { return stat(name, rights); }
API int _Lstat(const wchar_t* name, int* rights) { return stat(name, rights); }
API uint64_t _File_size(const wchar_t* name) { Facts f; return GetFileAttributesExW(name, 0, &f) ? static_cast<uint64_t>(f.size_high) << 32 | f.size_low : ~uint64_t{0}; }
API uint64_t _Hard_links(const wchar_t* name) { ById f; return by_id(name, &f) ? f.links : ~uint64_t{0}; }
API int _Equivalent(const wchar_t* a, const wchar_t* b) {
    ById x, y;
    const bool one = by_id(a, &x), two = by_id(b, &y);
    if (!one || !two) return one || two ? 0 : -1;
    wchar_t full[2][kPath];
    return GetFullPathNameW(a, kPath, full[0], nullptr) && GetFullPathNameW(b, kPath, full[1], nullptr) && !wcscmp(full[0], full[1]);
}
API int64_t _Last_write_time(const wchar_t* name) { Facts f; return GetFileAttributesExW(name, 0, &f) ? static_cast<int64_t>(static_cast<uint64_t>(f.written[1]) << 32 | f.written[0]) - kFrom1601 : -1; }
API int _Set_last_write_time(const wchar_t* name, int64_t when) {
    const uint64_t t = static_cast<uint64_t>(when + kFrom1601);
    void* const h = CreateFileW(name, 0x100, 7, nullptr, kExisting, kFoldersToo, nullptr);
    if (h == kBad) return 0;
    const int ok = SetFileTime(h, nullptr, nullptr, &t);
    return CloseHandle(h), ok;
}
struct Space { uint64_t capacity, free, available; };
API Space _Statvfs(const wchar_t* name) { Space s; return GetDiskFreeSpaceExW(name, &s.available, &s.capacity, &s.free) ? s : Space{~0ull, ~0ull, ~0ull}; }
API int _Link(const wchar_t* there, const wchar_t* fresh) { return answer(CreateHardLinkW(fresh, there, nullptr)); }
API int _Symlink(const wchar_t* there, const wchar_t* fresh) { return answer(CreateSymbolicLinkW(fresh, there, 0)); }
API int _Symlink_get(wchar_t* out, const wchar_t*) { return out[0] = 0, 0; }
API int _Rename(const wchar_t* from, const wchar_t* to) { return answer(MoveFileExW(from, to, 3)); }
API int _Unlink(const wchar_t* name) { return answer(DeleteFileW(name)); }
API int _Copy_file(const wchar_t* from, const wchar_t* to, bool only_new) { return answer(CopyFileW(from, to, only_new)); }
API int _Resize(const wchar_t* name, uint64_t size) {
    void* const h = CreateFileW(name, kWrites, 7, nullptr, kExisting, 0, nullptr);
    if (h == kBad) return static_cast<int>(GetLastError());
    const int e = answer(SetFilePointerEx(h, static_cast<long long>(size), nullptr, 0) && SetEndOfFile(h));
    return CloseHandle(h), e;
}
API int _Chmod(const wchar_t* name, int rights) {
    Facts f;
    if (!GetFileAttributesExW(name, 0, &f)) return -1;
    return SetFileAttributesW(name, rights & 0222 ? f.attributes & ~kReadOnly : f.attributes | kReadOnly) ? 0 : -1;
}
constexpr unsigned kUtf8 = 65001;
API int _To_byte(const wchar_t* s, char* out) { return WideCharToMultiByte(kUtf8, 0, s, -1, out, kPath, nullptr, nullptr); }
API int _To_wide(const char* s, wchar_t* out) { return MultiByteToWideChar(kUtf8, 0, s, -1, out, kPath); }
}
