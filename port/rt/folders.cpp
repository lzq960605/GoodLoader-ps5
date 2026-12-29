#include "folders.h"

#include <string.h>

#include "vfs_disk.h"

namespace vp {
namespace {
constexpr int kFolders = 64;
char g_folders[kFolders][kVfsName]; // that a mod has made, or whose last file it has deleted: the others are known by what lies in them
bool under(const char* path, const char* folder) { // folder itself, or something in it
    const size_t n = strlen(folder);
    return !strncmp(path, folder, n) && (!path[n] || path[n] == '/');
}
}

bool folder_path(const char* path, char out[kVfsName]) {
    size_t n = 0;
    for (; *path; path++) {
        const char c = *path == '\\' ? '/' : *path >= 'A' && *path <= 'Z' ? static_cast<char>(*path + 32) : *path;
        if (c == '/' && (n == 0 || out[n - 1] == '/')) continue;
        if (n + 1 >= kVfsName) return false;
        out[n++] = c;
    }
    if (n && out[n - 1] == '/') n--;
    out[n] = '\0';
    return true;
}

bool folder_next(const char* folder, int* next, char out[kVfsName], const VfsFile** file) {
    const size_t n = strlen(folder);
    const VfsFile* const table = vfs_table();
    auto child_of = [&](const VfsFile& f) -> const char* {
        if (!f.name[0] || f.removed || strncmp(f.name, folder, n) != 0) return nullptr;
        return n == 0 ? f.name : f.name[n] == '/' ? f.name + n + 1 : nullptr;
    };
    for (; *next < kVfsFiles; ++*next) {
        const char* const child = child_of(table[*next]);
        if (!child) continue;
        const char* const slash = strchr(child, '/');
        const size_t len = slash ? static_cast<size_t>(slash - child) : strlen(child);
        bool seen = false;
        for (int i = 0; slash && i < *next && !seen; i++) {
            const char* const other = child_of(table[i]);
            seen = other && !strncmp(other, child, len + 1);
        }
        if (seen) continue;
        memcpy(out, child, len);
        out[len] = '\0';
        *file = slash ? nullptr : &table[*next];
        ++*next;
        return true;
    }
    return false;
}

namespace {
bool same_start(const char* a, const char* b, size_t n) {
    for (size_t i = 0; i < n; i++)
        if (vp_disk_letter(a[i]) != vp_disk_letter(b[i])) return false;
    return true;
}
bool in_table(const char* name, size_t n) {
    for (int i = 0; i < kVfsFiles; i++) {
        const VfsFile& f = vfs_table()[i];
        if (f.name[0] && !f.removed && f.name[n] == '/' && same_start(f.name, name, n)) return true;
    }
    return false;
}
bool disk_item(const char* folder, int* next, FolderItem* out) {
    const size_t n = *folder ? strlen(folder) + 1 : 0;
    int first, end;
    disk_under(folder, &first, &end);
    for (int i = first + *next; i < end; i = first + *next) {
        const char* const name = disk_name(i);
        const char* const slash = strchr(name + n, '/');
        const size_t len = slash ? static_cast<size_t>(slash - name) : strlen(name);
        int after = i + 1, unused;
        if (slash) {
            char below[kVfsName];
            memcpy(below, name, len), below[len] = '\0';
            disk_under(below, &unused, &after);
        }
        *next = after - first;
        if (slash ? in_table(name, len) : (disk_at(i)->flags & VP_DISK_HIDDEN) != 0) continue;
        memcpy(out->name, name + n, len - n), out->name[len - n] = '\0';
        out->folder = slash != nullptr;
        out->size = slash ? 0 : disk_at(i)->size, out->time = slash ? 0 : disk_at(i)->time;
        return true;
    }
    return false;
}
}

static bool holds_files(const char* path) {
    char child[kVfsName];
    const VfsFile* file;
    int at = 0, first, end;
    if (folder_next(path, &at, child, &file)) return true;
    disk_under(path, &first, &end);
    return first < end;
}
// The folders in `folder` that hold no file, neither they nor what is in them.
static bool empty_item(const char* folder, int* row, FolderItem* out) {
    const size_t n = *folder ? strlen(folder) + 1 : 0;
    for (; *row < kFolders; ++*row) {
        const char* const f = g_folders[*row];
        if (!*f || !under(f, folder) || !f[n]) continue;
        const size_t len = n + strcspn(f + n, "/");
        char whole[kVfsName];
        memcpy(whole, f, len), whole[len] = '\0';
        bool seen = holds_files(whole);
        for (int i = 0; i < *row && !seen; i++) seen = *g_folders[i] && under(g_folders[i], whole);
        if (seen) continue;
        strcpy(out->name, whole + n), out->folder = true, out->size = out->time = 0;
        return ++*row, true;
    }
    return false;
}

bool folder_item(const char* folder, int* next, FolderItem* out) {
    constexpr int kEmpty = 1 << 24;
    const VfsFile* file;
    if (*next >= kEmpty) {
        int row = *next - kEmpty;
        const bool found = empty_item(folder, &row, out);
        return *next = kEmpty + row, found;
    }
    if (*next < kVfsFiles && folder_next(folder, next, out->name, &file)) {
        out->folder = !file, out->size = file ? file->size : 0, out->time = file ? file->time : 0;
        return true;
    }
    int row = *next - kVfsFiles;
    const bool found = disk_item(folder, &row, out);
    *next = found ? kVfsFiles + row : kEmpty;
    return found || folder_item(folder, next, out);
}

bool folder_exists(const char* path) {
    if (!*path) return true;
    for (const char* f : g_folders)
        if (*f && under(f, path)) return true;
    return holds_files(path);
}

bool folder_add(const char* path) {
    for (const char* f : g_folders)
        if (!strcmp(f, path)) return true;
    for (char* f : g_folders)
        if (!*f) return strcpy(f, path), true;
    return false;
}

bool folder_remove(const char* path) {
    for (char* f : g_folders)
        if (*f && !strcmp(f, path)) return *f = '\0', true;
    return false;
}

bool name_matches(const char* pattern, const char* name) {
    const char *star = nullptr, *from = nullptr;
    while (*name) {
        if (*pattern == '*') star = ++pattern, from = name;
        else if (*pattern == '?' || (*pattern && vp_disk_letter(*pattern) == vp_disk_letter(*name))) pattern++, name++;
        else if (star) pattern = star, name = ++from;
        else return false;
    }
    while (*pattern == '*') pattern++;
    return !*pattern;
}

}
