#include <stdlib.h>

#include <initializer_list>

#include "folders.h"
#include "host_api.h"
#include "win_files.h"

namespace vp {
namespace pe {
namespace {

struct Find : Object { FolderItem* items; int count, next; }; // in the order of the names, as a disk of Windows gives them
void close_find(Object* o) { free(static_cast<Find*>(o)->items); }

void lower(char* s) {
    for (; *s; s++) *s = static_cast<char>(vp_disk_letter(*s));
}

uint32_t GetFileAttributesW(const wchar_t* name) {
    char path[kVfsName];
    if (!to_local(name, path)) return kNoAttributes;
    const uint32_t a = attributes_of(path);
    return set_error(a == kNoAttributes ? kErrFileNotFound : kErrNone), a;
}
void put_times(uint64_t time, uint32_t (&out)[6]) {
    for (int i = 0; i < 6; i++) out[i] = static_cast<uint32_t>(time >> i % 2 * 32);
}
struct FileData { uint32_t attributes; uint32_t times[6]; uint32_t size_high, size_low; };
static_assert(sizeof(FileData) == 36, "WIN32_FILE_ATTRIBUTE_DATA");
int GetFileAttributesExW(const wchar_t* name, int, FileData* out) {
    const uint32_t a = GetFileAttributesW(name);
    if (a == kNoAttributes) return 0;
    char path[kVfsName];
    VfsStat s{};
    if (to_local(name, path)) vfs_stat(path, &s);
    *out = {a, {}, static_cast<uint32_t>(s.size >> 32), static_cast<uint32_t>(s.size)};
    put_times(shown_time(s.time), out->times);
    return 1;
}
int CreateDirectoryW(const wchar_t* name, void*) {
    char path[kVfsName];
    if (!to_local(name, path)) return 0;
    if (attributes_of(path) != kNoAttributes) return answer(false, kErrAlreadyExists);
    return answer(folder_add(path), kErrAccess);
}
int DeleteFileW(const wchar_t* name) {
    char path[kVfsName];
    if (!to_local(name, path)) return 0;
    const uint32_t a = attributes_of(path);
    return a != kNoAttributes && a & kAttrDir ? answer(false, kErrAccess) : answer(vfs_remove(path), kErrFileNotFound);
}
int MoveFileExW(const wchar_t* from, const wchar_t* to, uint32_t) {
    char a[kVfsName], b[kVfsName];
    return to_local(from, a) && to_local(to, b) && answer(vfs_rename(a, b), kErrFileNotFound);
}

int MoveFileW(const wchar_t* from, const wchar_t* to) { return MoveFileExW(from, to, 0); }
int CopyFileW(const wchar_t* from, const wchar_t* to, int only_new) {
    char a[kVfsName], b[kVfsName];
    VfsStat s;
    if (!to_local(from, a) || !to_local(to, b)) return 0;
    if (!vfs_stat(a, &s)) return answer(false, kErrFileNotFound);
    if (only_new && vfs_stat(b, &s)) return answer(false, kErrExists);
    size_t size = 0;
    char* const data = vfs_load(a, &size);
    const bool ok = data && vfs_write(b, data, size);
    free(data);
    return answer(ok, kErrAccess);
}

int CopyFileExW(const wchar_t* from, const wchar_t* to, void*, void*, const int* cancel, uint32_t flags) { // it takes no time, so nobody is told how far it is
    constexpr uint32_t kAborted = 1235, kOnlyNew = 1;
    return cancel && *cancel ? answer(false, kAborted) : CopyFileW(from, to, flags & kOnlyNew);
}
struct CopyHow { uint32_t size, flags; };
uint32_t CopyFile2(const wchar_t* from, const wchar_t* to, const CopyHow* how) { return CopyFileW(from, to, how && how->flags & 1) ? 0 : 0x80070000 | thread_now()->last_error; }
int CreateDirectoryExW(const wchar_t*, const wchar_t* name, void* rights) { return CreateDirectoryW(name, rights); }
uint32_t GetTempFileNameW(const wchar_t* folder, const wchar_t* prefix, uint32_t number, wchar_t* out) {
    static uint32_t last;
    size_t n = 0;
    while (folder[n] && n < kPathMax - 14) out[n] = folder[n], n++;
    if (n && out[n - 1] != L'\\') out[n++] = L'\\';
    for (int i = 0; i < 3 && prefix && prefix[i]; i++) out[n++] = prefix[i];
    for (uint32_t tries = 0; tries < 0xffff; tries++) {
        const uint32_t v = number ? number & 0xffff : (last = (last ? last + 1 : clock_ms() | 1) & 0xffff);
        char end[16], path[kVfsName];
        const int k = snprintf(end, sizeof end, "%x.tmp", v);
        for (int i = 0; i <= k; i++) out[n + static_cast<size_t>(i)] = static_cast<wchar_t>(end[i]);
        if (number) return v;
        if (!to_local(out, path)) return 0;
        if (v && attributes_of(path) == kNoAttributes) return vfs_write(path, "", 0) ? v : (set_error(kErrAccess), 0);
    }
    return set_error(kErrExists), 0;
}

struct FindData {
    uint32_t attributes, times[6], size_high, size_low, reserved[2];
    wchar_t name[kPathMax], short_name[14];
};
static_assert(sizeof(FindData) == 592, "WIN32_FIND_DATAW");
int FindNextFileW(void* h, FindData* out) {
    Find* const f = handle_as<Find>(h, Kind::Find);
    if (!f || f->next == f->count) return answer(false, f ? kErrNoMoreFiles : kErrBadHandle);
    const FolderItem& item = f->items[f->next++];
    memset(out, 0, sizeof *out);
    out->attributes = item.folder ? kAttrDir : kAttrFile;
    out->size_high = static_cast<uint32_t>(item.size >> 32), out->size_low = static_cast<uint32_t>(item.size);
    put_times(shown_time(item.time), out->times);
    MultiByteToWideChar(CP_UTF8, 0, item.name, -1, out->name, kPathMax);
    return 1;
}
int FindClose(void* h) { return answer(handle_drop(h), kErrBadHandle); }
bool add_item(Find* f, const FolderItem& item) {
    if (f->count % 32 == 0) {
        FolderItem* const more = static_cast<FolderItem*>(malloc(static_cast<size_t>(f->count + 32) * sizeof *more));
        if (!more) return false;
        if (f->count) memcpy(static_cast<void*>(more), f->items, static_cast<size_t>(f->count) * sizeof *more);
        free(f->items), f->items = more;
    }
    return f->items[f->count++] = item, true;
}
void* FindFirstFileExW(const wchar_t* pattern, int, FindData* out, int only, void*, uint32_t) {
    constexpr int kOnlyFolders = 1;
    void* const bad = reinterpret_cast<void*>(kBadHandle);
    char path[kVfsName], what[kVfsName];
    if (!to_local(pattern, path)) return bad;
    char* const slash = strrchr(path, '/');
    strcpy(what, slash ? slash + 1 : path);
    if (slash) *slash = '\0';
    else path[0] = '\0';
    if (!strcmp(what, "*.*")) strcpy(what, "*"); // also names without a point
    if (!folder_exists(path)) return set_error(kErrPathNotFound), bad;
    Find* const f = make_object<Find>(Kind::Find);
    if (!f) return set_error(kErrAccess), bad;
    f->close = &close_find;
    FolderItem item{};
    item.folder = true;
    for (const char* const dots : {".", ".."}) if (name_matches(what, dots)) strcpy(item.name, dots), add_item(f, item);
    const int first = f->count;
    for (int at = 0; folder_item(path, &at, &item);) if (name_matches(what, item.name) && (item.folder || only != kOnlyFolders) && !add_item(f, item)) break;
    if (f->count > first) qsort(f->items + first, static_cast<size_t>(f->count - first), sizeof item, [](const void* a, const void* b) { return strcasecmp(static_cast<const FolderItem*>(a)->name, static_cast<const FolderItem*>(b)->name); });
    void* const h = handle_of(f);
    if (FindNextFileW(h, out)) return h;
    handle_drop(h);
    return set_error(kErrFileNotFound), bad;
}
void* FindFirstFileW(const wchar_t* pattern, FindData* out) { return FindFirstFileExW(pattern, 0, out, 0, nullptr, 0); }

uint32_t put_wide(const char* text, wchar_t* out, uint32_t cap) {
    const uint32_t n = static_cast<uint32_t>(strlen(text));
    if (n + 1 > cap) return n + 1;
    for (uint32_t i = 0; i <= n; i++) out[i] = static_cast<wchar_t>(static_cast<uint8_t>(text[i]));
    return n;
}
uint32_t GetCurrentDirectoryW(uint32_t cap, wchar_t* out) {
    char dir[sizeof kGameDir];
    memcpy(dir, kGameDir, sizeof dir);
    dir[sizeof dir - 2] = '\0';
    return put_wide(dir, out, cap);
}
int SetCurrentDirectoryW(const wchar_t* name) { // shortcut: one folder for all, the loader's own; a mod that wants another one keeps its paths whole
    char path[kVfsName];
    return to_local(name, path) && answer(!*path, kErrPathNotFound);
}
uint32_t GetFullPathNameW(const wchar_t* name, uint32_t cap, wchar_t* out, wchar_t** file) {
    char path[kPathMax], full[kPathMax + sizeof kGameDir];
    if (!local_path(name, path, sizeof path)) return set_error(kErrPathNotFound), 0;
    memcpy(full, kGameDir, sizeof kGameDir);
    strcat(full, path);
    const uint32_t n = put_wide(full, out, cap);
    if (file && n < cap) {
        *file = out;
        for (wchar_t* p = out; *p; p++)
            if (*p == L'\\') *file = p + 1;
    }
    return n;
}
uint32_t GetSystemDirectoryW(wchar_t* out, uint32_t cap) { return put_wide("C:\\Windows\\System32", out, cap); }
uint32_t GetWindowsDirectoryW(wchar_t* out, uint32_t cap) { return put_wide("C:\\Windows", out, cap); }

const Row kRows[] = {
    VP_ROW(GetFileAttributesW), VP_ROW(GetFileAttributesExW), VP_ROW(CreateDirectoryW), VP_ROW(DeleteFileW), VP_ROW(MoveFileExW),
    VP_ROW(MoveFileW), VP_ROW(CopyFileW), VP_ROW(CopyFileExW), VP_ROW(CopyFile2), VP_ROW(CreateDirectoryExW), VP_ROW(GetTempFileNameW), VP_ROW(FindFirstFileExW), VP_ROW(FindFirstFileW), VP_ROW(FindNextFileW), VP_ROW(FindClose),
    VP_ROW(GetCurrentDirectoryW), VP_ROW(SetCurrentDirectoryW), VP_ROW(GetFullPathNameW), VP_ROW(GetSystemDirectoryW), VP_ROW(GetWindowsDirectoryW), VP_ROW_AS("GetSystemWindowsDirectoryW", GetWindowsDirectoryW),
};
const Table kTable = table_of(kRows);

bool tidy(char* path) {
    char* out = path;
    for (char* p = path; *p;) {
        char* end = strchr(p, '\\');
        const size_t n = end ? static_cast<size_t>(end - p) : strlen(p);
        if (n == 2 && p[0] == '.' && p[1] == '.') {
            if (out == path) return false;
            for (--out; out > path && out[-1] != '\\';) --out;
        } else if (n && !(n == 1 && p[0] == '.')) {
            memmove(out, p, n);
            out += n;
            *out++ = '\\';
        }
        if (!end) break;
        p = end + 1;
    }
    *out = '\0';
    if (out > path) out[-1] = '\0';
    return true;
}

}

bool local_path(const wchar_t* w, char* out, size_t cap) {
    char full[2 * kPathMax];
    if (!w || WideCharToMultiByte(CP_UTF8, 0, w, -1, full, sizeof full, nullptr, nullptr) <= 0) return false;
    for (char* p = full; *p; p++)
        if (*p == '/') *p = '\\';
    char* p = full;
    if (!strncmp(p, "\\\\?\\", 4) || !strncmp(p, "\\??\\", 4) || !strncmp(p, "\\\\.\\", 4)) p += 4;
    constexpr size_t kRoot = sizeof kGameDir - 1;
    if (!strncasecmp(p, kGameDir, kRoot)) p += kRoot;
    else if (!strncasecmp(p, kGameDir, kRoot - 1) && !p[kRoot - 1]) p += kRoot - 1;
    else if (strchr(p, ':') || p[0] == '\\') return false;
    if (!tidy(p) || strlen(p) >= cap) return false;
    strcpy(out, p);
    return true;
}

uint32_t attributes_of(const char* path) {
    VfsStat s;
    if (vfs_stat(path, &s) || host_has_asset(path)) return kAttrFile;
    return folder_exists(path) ? kAttrDir : kNoAttributes;
}

bool to_local(const wchar_t* w, char out[kVfsName]) {
    if (!local_path(w, out, kVfsName)) return set_error(kErrPathNotFound), false;
    lower(out);
    return true;
}

const Table* path_table() { return &kTable; }

}
}
