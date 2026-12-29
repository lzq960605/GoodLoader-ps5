#include "loader.h"

#include <stdlib.h>

#include "cxx.h"
#include "except.h"
#include "folders.h"
#include "guard.h"
#include "pc_code.h"
#include "pc_rows.h"
#include "pc_script.h"
#include "pcimage.h"
#include "vfs.h"
#include "vfs_disk.h"
#include "vise_core.h"
#include "win.h"

extern "C" {
__attribute__((visibility("hidden"))) extern VpHead g_head;
__attribute__((visibility("hidden"))) extern const uint8_t* const vp_pc_rows_at[2]; // the table and its end, port/dll/build.sh
__attribute__((visibility("hidden"))) extern const uint8_t _end[];
}

namespace vp {
namespace pe {
namespace {

constexpr int kDlls = 16;
constexpr uint32_t kProcessAttach = 1, kPage = 0x1000;
#ifndef VP_DLL_ROOM
#define VP_DLL_ROOM 0x180000
#endif
alignas(kPage) uint8_t g_own_room[VP_DLL_ROOM];
uint8_t* g_room = g_own_room;
size_t g_room_size = sizeof g_own_room, g_room_used;
Image g_images[kDlls];
char g_paths[kDlls][kVfsName + 8];
const char* const kWindows[] = {"kernel32.dll", "kernelbase.dll", "ntdll.dll", "user32.dll", "winmm.dll", "ucrtbase.dll", "xinput1_4.dll", "bcrypt.dll",
                                 "advapi32.dll", "shell32.dll", "gdi32.dll", "ole32.dll", "xaudio2_9.dll", "xaudio2_8.dll", "msvcrt.dll", "vcruntime140.dll", "vcruntime140_1.dll"};
constexpr int kWindowsCount = sizeof kWindows / sizeof kWindows[0];
uint8_t g_bases[1 + kWindowsCount];
int g_count;

bool ends_with(const char* s, const char* end) {
    const size_t n = strlen(s), m = strlen(end);
    return n >= m && !strcasecmp(s + n - m, end);
}
bool is_dll_of(const char* path, const char* folder) {
    const size_t len = strlen(folder);
    return !strncasecmp(path, folder, len) && !strchr(path + len, '/') && (ends_with(path, ".dll") || ends_with(path, ".asi"));
}

struct Candidate { const char* name; const VfsFile* file; const VpDiskFile* placed; };

Status put(const Candidate& c, Image* image) {
    if (c.placed) return image_adopt(reinterpret_cast<uint8_t*>(c.placed->placed), c.placed->placed_size, &resolve_import, image);
    const Status s = image_load(reinterpret_cast<const uint8_t*>(c.file->data), c.file->size, g_room + g_room_used, g_room_size - g_room_used, &resolve_import, image);
    if (s == Status::Ok) g_room_used += (image->size + kPage - 1) & ~(kPage - 1);
    return s;
}

bool load(const Candidate& c) {
    const uint32_t mod = guard_add(c.name);
    const Inside in(mod, VP_DOES_START);
    if (!mod || g_count == kDlls) return logf("no room for %s", c.name), guard_failed(mod, "%d DLLs are in, no more fit", g_count), false;
    Image& image = g_images[g_count];
    char* const path = g_paths[g_count];
    strcpy(path, c.name);
    for (char* p = path; *p; p++) *p = *p == '/' ? '\\' : static_cast<char>(vp_disk_letter(*p));
    const char* const name = strrchr(path, '\\') + 1;
    if (c.placed && !c.placed->placed) return guard_failed(mod, "the loader found no memory for it"), false;
    const Status s = put(c, &image);
    if (s != Status::Ok) return guard_failed(mod, "%s", status_name(s)), false;
    if (!threads_add_image(&image) || !module_add({name, path, image.base, image.size, &image, nullptr, false}))
        return guard_failed(mod, "no room for more modules"), false;
    guard_image(mod, image);
    g_count++;
    if (!thread_enter(thread_game())) return guard_failed(mod, "gs: cannot be set"), false;
    for (void* const* call = image.tls_callbacks; call && *call; call++)
        reinterpret_cast<MsFn<void, void*, uint32_t, void*>>(*call)(image.base, kProcessAttach, nullptr);
    const int ok = !image.entry || reinterpret_cast<MsFn<int, void*, uint32_t, void*>>(image.entry)(image.base, kProcessAttach, nullptr);
    logf("%s: %u KB, DllMain %s", name, image.size >> 10, ok ? "ok" : "says no");
    ok ? guard_loaded(mod) : guard_failed(mod, "its DllMain says no");
    return ok != 0;
}

Candidate next_dll(const char* folder, const char* last) {
    Candidate next{};
    const auto look = [&](const Candidate& c) {
        if (!is_dll_of(c.name, folder) || (last && vp_disk_compare(c.name, last) <= 0)) return;
        if (!next.name || vp_disk_compare(c.name, next.name) < 0) next = c;
    };
    for (int i = 0; i < kVfsFiles; i++)
        if (const VfsFile& f = vfs_table()[i]; !f.removed) look({f.name, &f, nullptr});
    for (int i = 0; i < disk_count(); i++)
        if (disk_at(i)->flags & VP_DISK_DLL) look({disk_name(i), nullptr, disk_at(i)});
    return next;
}


// A VISE plug-in lying among the other mods is known by its file: it exports vise_plugin_init. Its host has to be there before its imports are looked up.
constexpr char kViseEntry[] = "vise_plugin_init";
bool g_vise;
void vise_here() {
    static uint8_t base;
    if (!g_vise) g_vise = module_add({"vise_core.dll", "vise_core.dll", &base, 1, nullptr, vise_core_table(), false});
}
bool names_vise(const Candidate& c) {
    const char* const data = c.placed ? reinterpret_cast<const char*>(c.placed->placed) : reinterpret_cast<const char*>(c.file->data);
    const size_t size = c.placed ? c.placed->placed_size : c.file->size;
    for (size_t i = 0; data && i + sizeof kViseEntry <= size; i++)
        if (data[i] == 'v' && !memcmp(data + i, kViseEntry, sizeof kViseEntry)) return true;
    return false;
}


// A DLL is loaded after those of mods/ it imports from, whatever the order of their names; each of them once.
char g_tried[2 * kDlls][kVfsName];
int g_tried_count, g_started;
const char* leaf_of(const char* name) {
    for (const char* p = name; *p; p++)
        if (*p == '\\' || *p == '/') name = p + 1;
    return name;
}
bool same_dll(const char* file, const char* wanted) { // "bar" asks for bar.dll, as Windows has it
    const char *a = leaf_of(file), *b = leaf_of(wanted);
    if (!strchr(b, '.')) return !strncasecmp(a, b, strlen(b)) && !strcasecmp(a + strlen(b), ".dll");
    return !strcasecmp(a, b);
}
Candidate find_dll(const char* wanted) {
    Candidate c = next_dll("mods/", nullptr);
    while (c.name && !same_dll(c.name, wanted)) c = next_dll("mods/", c.name);
    return c;
}
bool tried(const char* name) {
    for (int i = 0; i < g_tried_count; i++)
        if (!strcasecmp(g_tried[i], name)) return true;
    return false;
}
bool load_with_needs(const Candidate& c) {
    if (tried(c.name) || g_tried_count == 2 * kDlls) return false;
    snprintf(g_tried[g_tried_count++], kVfsName, "%s", c.name);
    const uint8_t* const data = c.placed ? reinterpret_cast<const uint8_t*>(c.placed->placed) : reinterpret_cast<const uint8_t*>(c.file->data);
    const size_t size = c.placed ? c.placed->placed_size : c.file->size;
    if (data)
        file_imports(data, size, c.placed != nullptr, [](const char* dll, void*) {
            if (same_dll("vise_core.dll", dll)) vise_here();
            else if (const Candidate need = find_dll(dll); need.name) load_with_needs(need);
        }, nullptr);
    if (names_vise(c)) vise_here();
    const int at = g_count; // the needed ones are in by now
    if (!load(c)) return false;
    g_started++;
    if (image_export(g_images[at], kViseEntry)) vise_add(&g_images[at], strrchr(g_paths[at], '\\') + 1);
    return true;
}

}

bool load_named(const char* name) {
    if (!name || !*name) return false;
    const Candidate c = find_dll(name);
    if (!c.name) return false;
    Thread* const was = thread_now(); // load() runs the DllMain on the game's thread
    const bool ok = load_with_needs(c);
    thread_enter(was);
    return ok;
}

// What is ours lies between the start and the end of the in-game part (the mods come behind it).
bool pc_row_foreign(uint64_t p) { return pc_holds(p) || p - reinterpret_cast<uint64_t>(&g_head) < static_cast<uint64_t>(_end - reinterpret_cast<const uint8_t*>(&g_head)); }

bool pc_row_class(uint64_t p) {
    constexpr uint64_t kPcConstants = 0x5F41000; // behind the code
    return pc_holds(p) && p - pc_base() >= kPcConstants;
}

// The console's own functions for those of the PC game, without the rows somebody took out on this console.
static void install_rows() {
    size_t size = 0;
    char* const off = vfs_load(VP_ROWS_OFF, &size);
    const bool there = pc_rows_install(vp_pc_rows_at[0], static_cast<size_t>(vp_pc_rows_at[1] - vp_pc_rows_at[0]), g_head.game_from, off, off ? size : 0);
    free(off);
    const PcRowStats s = pc_row_stats();
    logf(there ? "table of the PC game's functions: %u rows, %u of them switched off in rows_off.txt" : "table of the PC game's functions: not valid, not used", s.rows, s.off);
}

int load_mods(uint8_t* room, size_t size) {
    if (room) g_room = room, g_room_size = size;
    disk_set_pause([] { return thread_yield(0); });
    install_rows();
    const bool placed = pc_code_install();
    logf("functions of the PC game: %s", placed ? "in place" : "no room, mods that call them will switch that part off");
    pc_show_header();
    static_assert(kTlsGame == kTlsSlots - 1, "the game's slot comes behind those of the modules");
    if (placed && thread_game()) thread_game()->tls[kTlsGame] = pc_script_install(pc_base());
    module_add({"game.exe", "game.exe", reinterpret_cast<uint8_t*>(pc_base()), pc_size(), nullptr, nullptr, false});
    module_add({"ViceHook.dll", "ViceHook.dll", &g_bases[0], 1, nullptr, vicehook_table(), false});
    static uint8_t sdl;
    module_add({"SDL3.dll", "SDL3.dll", &sdl, 1, nullptr, sdl_table(), false});
    for (int i = 0; i < kWindowsCount; i++)
        module_add({kWindows[i], kWindows[i], &g_bases[1 + i], 1, nullptr, nullptr, true});
    cxx_announce();
    files_open_game();
    // before any of them runs: what each brings of the PC game's functions
    for (int i = 0; i < kVfsFiles; i++)
        if (const VfsFile& f = vfs_table()[i]; !f.removed && f.data && (ends_with(f.name, ".asi") || ends_with(f.name, ".dll"))) pc_code_confirm(reinterpret_cast<const uint8_t*>(f.data), f.size);
    for (Candidate c = next_dll("mods/", nullptr); c.name; c = next_dll("mods/", c.name))
        if (c.placed) pc_code_confirm(reinterpret_cast<const uint8_t*>(c.placed->placed), c.placed->placed_size);
    logf("the mods bring the first bytes of %d functions of the PC game that ours stand in for", pc_code_confirmed());
    for (Candidate c = next_dll("mods/", nullptr); c.name; c = next_dll("mods/", c.name)) load_with_needs(c);
    return g_started;
}

static void load_plugin(const Candidate& c) {
    const int at = g_count;
    if (load(c)) vise_add(&g_images[at], strrchr(g_paths[at], '\\') + 1);
}
static void load_package(const char* folder) {
    char name[kVfsName];
    if (snprintf(name, sizeof name, "%svise.mod.json", folder) >= static_cast<int>(sizeof name)) return;
    size_t size = 0;
    char* const text = vfs_load(name, &size);
    if (!text) return;
    const auto find = [](const char* from, const char* end, char c) { return from ? static_cast<const char*>(memchr(from, c, static_cast<size_t>(end - from))) : nullptr; };
    constexpr char kKey[] = "\"plugins\"";
    const char *const end = text + size, *p = nullptr;
    for (const char* s = text; s + sizeof kKey <= end && !p; s++)
        if (!memcmp(s, kKey, sizeof kKey - 1)) p = s + sizeof kKey - 1;
    const char *from = find(p, end, '['), *const close = find(from, end, ']');
    while (close && (from = find(from, close, '"'))) {
        const char* const to = find(++from, close, '"');
        if (!to || snprintf(name, sizeof name, "%s%.*s", folder, static_cast<int>(to - from), from) >= static_cast<int>(sizeof name)) break;
        const char* const leaf = strrchr(name, '/') + 1;
        char where[kVfsName] = "";
        memcpy(where, name, static_cast<size_t>(leaf - name)), where[leaf - name] = '\0';
        Candidate c = next_dll(where, nullptr);
        while (c.name && strcasecmp(c.name, name)) c = next_dll(where, c.name);
        if (c.name) load_plugin(c);
        else logf("%s is missing from the package", name);
        from = to + 1;
    }
    free(text);
}
void load_vise() {
    for (Candidate c = next_dll("plugins/", nullptr); c.name; c = next_dll("plugins/", c.name)) vise_here(), load_plugin(c);
    int at = 0;
    for (FolderItem item; folder_item("packages", &at, &item);) {
        char folder[kVfsName];
        if (!item.folder || item.name[0] == '.' || snprintf(folder, sizeof folder, "packages/%s/", item.name) >= static_cast<int>(sizeof folder)) continue;
        vise_here(), load_package(folder);
    }
    if (!g_vise) return; // nothing that brings VISE, and nothing that asks for it
    folder_add("scripts");
    vise_start();
}

void load_page_plugins() {
    constexpr char kFolder[] = "plugins/";
    constexpr size_t kLen = sizeof kFolder - 1;
    constexpr int kMost = 4;
    static uint8_t bases[1 + kMost];
    static char paths[kMost][kVfsName + 8];
    module_add({"vise_core.dll", "vise_core.dll", &bases[0], 1, nullptr, nullptr, false});
    int n = 0;
    for (int i = 0; i < kVfsFiles && n < kMost; i++) {
        const VfsFile& f = vfs_table()[i];
        if (f.removed || strncmp(f.name, kFolder, kLen) || strchr(f.name + kLen, '/') || !(ends_with(f.name, ".asi") || ends_with(f.name, ".dll"))) continue;
        strcpy(paths[n], f.name);
        paths[n][kLen - 1] = '\\';
        module_add({paths[n] + kLen, paths[n], &bases[1 + n], 1, nullptr, nullptr, false, reinterpret_cast<const uint8_t*>(f.data), f.size});
        n++;
    }
    logf("the phone's pages are shown by the in-game part; VISE plug-ins served: %d", n);
}

}
}
