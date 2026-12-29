// The Windows layer without a console: paths, files, the A-forms, refusals, GDI text. From the project folder, with O a folder for the results:
// S=$(xcrun --show-sdk-path); P=port/pe; /opt/homebrew/opt/llvm@18/bin/clang++ -arch x86_64 -isysroot $S --sysroot=$S -std=c++17 -O1 -g -fshort-wchar -fdeclspec -Wall -Wno-ignored-attributes -Iport/win32 -Iport/pe -Iport/rt -Itests -o $O/windows tests/windows.cpp $P/win_ansi.cpp $P/win_more.cpp $P/sdl_pad.cpp $P/win_refused.cpp $P/win_path.cpp $P/win_file.cpp $P/win_ini.cpp $P/win_locale.cpp $P/win_text.cpp $P/win_shell.cpp $P/win_kernel.cpp $P/win_absent.cpp $P/win_sync.cpp $P/win_fiber.cpp host/core/fiber_x64.S $P/win_missing.cpp $P/win_small.cpp $P/win_format.cpp $P/win_async.cpp $P/win_facts.cpp $P/win_resource.cpp $P/win_env.cpp $P/win_message.cpp $P/win_console.cpp $P/win_crt.cpp $P/win_crt_text.cpp $P/win_crt_math.cpp $P/win_crt_complex.cpp $P/win_stdio.cpp $P/win_stream.cpp $P/win_misc.cpp $P/win_map.cpp $P/win_window.cpp $P/win_cursor.cpp $P/win_input.cpp $P/win_gdi.cpp $P/win_gdi_text.cpp $P/win_gdiplus.cpp $P/win_gdiplus_text.cpp port/web/font.cpp port/web/raster.cpp port/web/base.cpp port/web/picture.cpp port/win32/win32.cpp port/rt/vfs.cpp port/rt/vfs_disk.cpp port/rt/folders.cpp port/rt/gamestore.cpp && $O/windows $O/text.bmp
#include "console.h"

#include "folders.h"
#include "vfs.h"
#include "win_missing.h"
#include "win_resource.h"
#include "win_sets.h"
#include "win_files.h"

// the heap of the C runtime (win_crt.cpp) is not linked here
#include <malloc/malloc.h>
namespace vp { namespace pe {
} }

#define HOME "C:\\" APP_NAME

#define FONT(name, file) ".globl _vp_letters_" #name "\n.p2align 4\n_vp_letters_" #name ":\n.incbin \"ref/selawik/" file "\"\n"
__asm__(".section __TEXT,__const\n" FONT(400, "selawk.ttf") FONT(600, "selawksb.ttf") FONT(700, "selawkb.ttf") ".text\n");

static struct { uint16_t buttons; uint8_t l2, r2; int16_t lx, ly, rx, ry; } g_pad;
extern "C" int getPadState(void* out) { return memcpy(out, &g_pad, sizeof g_pad), 1; }
using namespace vp;
using namespace vp::pe;

namespace vp {
namespace pe {
namespace {
VP_MS uint32_t module_file(void*, wchar_t* out, uint32_t cap) {
    static const wchar_t kName[] = L"" HOME "\\mods\\t\u00e9st.asi";
    uint32_t n = 0;
    for (; kName[n] && n + 1 < cap; n++) out[n] = kName[n];
    return out[n] = 0, n;
}
VP_MS void* no_module(const wchar_t*) { return nullptr; }
const Row kHere[] = {{"GetModuleFileNameW", reinterpret_cast<void*>(&module_file)}, {"GetModuleHandleW", reinterpret_cast<void*>(&no_module)}};
const Table kHereTable = table_of(kHere);
template <class F> void* each(F fn) {
    for (const Table* const t : {&kHereTable, fiber_table(), missing_table(), small_table(), format_table(), async_table(), facts_table(), resource_table(), sync_table(), env_table(), message_table(), console_table(), file_table(), kernel_table(), text_table(), window_table(), input_table(), gdi_table(), path_table(), shell_table(), locale_table(), ini_table(), map_table(), gdi_text_table(), refused_table(), ansi_table(), more_table(), absent_table()})
        if (void* const f = fn(*t)) return f;
    return nullptr;
}
}
void* find_windows(const char* name) {
    char wide[64];
    if (void* const f = each([&](const Table& t) { return find_row(t, name); })) return f;
    return ansi_same(name, wide) ? each([&](const Table& t) { return find_row(t, wide); }) : nullptr;
}
}
}

template <class R, class... A> MsFn<R, A...> win(const char* name) {
    void* const f = find_windows(name);
    if (!f) printf("not served: %s\n", name), exit(1);
    return reinterpret_cast<MsFn<R, A...>>(f);
}
#define LAST win<uint32_t>("GetLastError")()

static std::string local(const wchar_t* path) {
    char out[kVfsName];
    return local_path(path, out, sizeof out) ? out : "(refused)";
}
static void paths() {
    const struct { const wchar_t* given; const char* want; } kCases[] = {
        {L"" HOME "\\mods\\a.ini", "mods\\a.ini"}, {L"c:/goodloader/mods//a.ini", "mods\\a.ini"}, {L"mods\\.\\x\\..\\a.ini", "mods\\a.ini"}, {L"\\\\?\\" HOME "\\mods\\a.ini", "mods\\a.ini"}, {L"" HOME, ""},
        {L"" HOME "\\..\\secret", "(refused)"}, {L"..\\secret", "(refused)"}, {L"mods\\..\\..\\secret", "(refused)"}, {L"" HOME "\\mods\\..\\..\\..\\data\\x", "(refused)"}, {L"mods/../../x", "(refused)"},
        {L"C:\\Windows\\x", "(refused)"}, {L"D:\\" APP_NAME "\\x", "(refused)"}, {L"\\\\server\\share\\x", "(refused)"}, {L"\\data\\x", "(refused)"}, {L"/data/example/x", "(refused)"}, {L"" HOME "X\\a", "(refused)"},
        {L"a.ini:stream", "(refused)"}, {L"\\\\?\\D:\\x", "(refused)"}, {L"\\\\.\\C:", "(refused)"}, {L"C:..\\x", "(refused)"},
    };
    for (const auto& c : kCases)
        if (local(c.given) != c.want) failures()++, printf("path: got %s, wanted %s\n", local(c.given).c_str(), c.want);
    CHECK(local((std::wstring(120, L'a')).c_str()) == "(refused)");
}

static void files() {
    constexpr uint32_t kWrite = 0x40000000, kRead = 0x80000000u, kAlways = 2, kExisting = 3;
    const auto create = win<void*, const char*, uint32_t, uint32_t, void*, uint32_t, uint32_t, void*>("CreateFileA");
    const auto write = win<int, void*, const void*, uint32_t, uint32_t*, void*>("WriteFile");
    const auto read = win<int, void*, void*, uint32_t, uint32_t*, void*>("ReadFile");
    const auto close = win<int, void*>("CloseHandle");
    uint32_t n = 0;
    char back[16] = {};
    void* h = create(HOME "\\mods\\J\xc3\xb3zef.txt", kWrite, 0, nullptr, kAlways, 0, nullptr);
    CHECK(h != reinterpret_cast<void*>(kBadHandle) && write(h, "hello", 5, &n, nullptr) && n == 5 && close(h));
    CHECK(vfs_find("mods/j\xc3\xb3zef.txt") && vfs_find("mods/j\xc3\xb3zef.txt")->size == 5);
    h = create("mods/J\xc3\xb3zef.txt", kRead, 0, nullptr, kExisting, 0, nullptr);
    CHECK(read(h, back, 5, &n, nullptr) && !memcmp(back, "hello", 5) && close(h));
    CHECK(create("C:\\Windows\\win.ini", kWrite, 0, nullptr, kAlways, 0, nullptr) == reinterpret_cast<void*>(kBadHandle) && LAST == kErrPathNotFound);

    struct Found { uint32_t head[11]; char name[260], shorter[14]; } f;
    void* const search = win<void*, const char*, Found*>("FindFirstFileA")("mods\\*.txt", &f);
    CHECK(search != reinterpret_cast<void*>(kBadHandle) && !strcmp(f.name, "j\xc3\xb3zef.txt") && f.head[8] == 5);
    CHECK(!win<int, void*, Found*>("FindNextFileA")(search, &f) && LAST == kErrNoMoreFiles && win<int, void*>("FindClose")(search));
    CHECK(win<int, const char*, const char*>("MoveFileA")("mods\\j\xc3\xb3zef.txt", "mods\\b.txt") && !vfs_find("mods/j\xc3\xb3zef.txt") && vfs_find("mods/b.txt"));
    CHECK(win<int, const char*, const char*, int>("CopyFileA")("mods\\b.txt", "mods\\c.txt", 1) && !win<int, const char*, const char*, int>("CopyFileA")("mods\\b.txt", "mods\\c.txt", 1) && LAST == kErrExists);
    CHECK(win<int, const char*>("DeleteFileA")("mods\\b.txt") && !win<int, const char*>("DeleteFileA")("mods\\b.txt"));
    CHECK(win<uint32_t, const char*>("GetFileAttributesA")("mods\\c.txt") == kAttrFile && win<uint32_t, const char*>("GetFileAttributesA")("mods\\nope") == kNoAttributes);
    CHECK(win<int, const char*, void*>("CreateDirectoryA")("mods\\new", nullptr) && win<uint32_t, const char*>("GetFileAttributesA")("mods\\new") == kAttrDir);

    // No program may be left behind for the next start, in any way.
    CHECK(create("mods\\evil.asi", kWrite, 0, nullptr, kAlways, 0, nullptr) == reinterpret_cast<void*>(kBadHandle) && LAST == kErrAccess && was_said("refused: writing a program: mods/evil.asi"));
    CHECK(!win<int, const char*, const char*>("MoveFileA")("mods\\c.txt", "plugins\\Evil.DLL") && vfs_find("mods/c.txt") && !vfs_find("plugins/evil.dll"));
    CHECK(!win<int, const char*, const char*, int>("CopyFileA")("mods\\c.txt", "mods\\e.dll", 0) && !vfs_find("mods/e.dll"));
}

static void ansi() {
    char out[300];
    const auto module = win<uint32_t, void*, char*, uint32_t>("GetModuleFileNameA");
    CHECK(module(nullptr, out, sizeof out) == strlen(out) && !strcmp(out, HOME "\\mods\\t\xc3\xa9st.asi") && LAST == kErrNone);
    constexpr uint32_t kCut = sizeof(HOME "\\mods\\t") + 1;
    CHECK(module(nullptr, out, kCut) == kCut && !strcmp(out, HOME "\\mods\\t") && LAST == kErrTooSmall);  // cut before the letter of two bytes
    CHECK(win<int, const char*, const char*, const char*, const char*>("WritePrivateProfileStringA")("One", "key", "v\xc3\xa4lue", "mods\\t.ini"));
    CHECK(win<int, const char*, const char*, const char*, const char*>("WritePrivateProfileStringA")("One", "other", "2", "mods\\t.ini"));
    const auto profile = win<uint32_t, const char*, const char*, const char*, char*, uint32_t, const char*>("GetPrivateProfileStringA");
    CHECK(profile("one", "KEY", "no", out, sizeof out, HOME "\\mods\\t.ini") == 6 && !strcmp(out, "v\xc3\xa4lue"));
    CHECK(profile("one", "gone", "no", out, sizeof out, "mods\\t.ini") == 2 && !strcmp(out, "no"));
    CHECK(profile("One", nullptr, "", out, sizeof out, "mods\\t.ini") == 10 && !memcmp(out, "key\0other\0", 11));
    CHECK(profile("One", nullptr, "", out, 6, "mods\\t.ini") == 4 && !memcmp(out, "key\0\0", 5));
    CHECK(win<uint32_t, const char*, const char*, int, const char*>("GetPrivateProfileIntA")("One", "other", 9, "mods\\t.ini") == 2);
    char* file = nullptr;
    CHECK(win<uint32_t, const char*, uint32_t, char*, char**>("GetFullPathNameA")("mods\\x.ini", sizeof out, out, &file) == strlen(out) && !strcmp(out, HOME "\\mods\\x.ini") && !strcmp(file, "x.ini"));
    CHECK(win<uint32_t, uint32_t, char*>("GetTempPathA")(sizeof out, out) == strlen(out) && !strcmp(out, HOME "\\temp\\") && win<uint32_t, uint32_t, char*>("GetTempPathA")(5, out) == sizeof(HOME "\\temp\\"));
    CHECK(win<uint32_t, uint32_t, char*>("GetCurrentDirectoryA")(sizeof out, out) == strlen(out) && !strcmp(out, HOME));
    const auto compare = win<int, uint32_t, uint32_t, const char*, int, const char*, int>("CompareStringA");
    CHECK(compare(0, 1, "ABCx", 3, "abc", -1) == 2 && compare(0, 0, "a", -1, "b", -1) == 1 && compare(0, 1, "b", -1, "A", -1) == 3);
    CHECK(win<int, const char*, const char*>("lstrcmpiA")("Mods", "mODS") == 0 && win<int, const char*>("lstrlenA")(nullptr) == 0 && win<int, const char*>("lstrlen")("four") == 4);
    CHECK(!strcmp(win<char*, char*, const char*, int>("lstrcpynA")(out, "abcdef", 4), "abc") && !strcmp(win<char*, char*, const char*>("lstrcatA")(out, "XY"), "abcXY"));
    CHECK(!strcmp(win<char*, char*>("CharLowerA")(out), "abcxy") && win<char*, char*>("CharUpperA")(reinterpret_cast<char*>(uint64_t{'q'})) == reinterpret_cast<char*>(uint64_t{'Q'}));
    CHECK(win<int, uint32_t, uint32_t, const char*, int, char*, int>("LCMapStringA")(0, 0x200, "aBc", -1, out, sizeof out) == 4 && !strcmp(out, "ABC"));
    const uint16_t day[8] = {2026, 12, 1, 28, 17, 5, 9, 0};
    CHECK(win<int, uint32_t, uint32_t, const void*, const char*, char*, int>("GetDateFormatA")(0, 0, day, "yyyy-MM-dd", out, sizeof out) == 11 && !strcmp(out, "2026-12-28"));
    CHECK(win<int, uint32_t, uint32_t, const char*, int, char*, int, const char*, int*>("WideCharToMultiByte") != nullptr);
    const auto widen = win<int, uint32_t, uint32_t, const char*, int, wchar_t*, int>("MultiByteToWideChar");
    wchar_t w[4];
    CHECK(widen(65001, 0, "abcdef", -1, w, 0) == 7 && widen(65001, 0, "abcdef", -1, w, 4) == 0 && LAST == kErrTooSmall);
    // Every A-form finds its W-form.
    const Table& all = *ansi_table();
    for (size_t i = 0; i < all.count; i++) {
        std::string name = all.rows[i].name;
        static const char* const kOwn[] = {"lstrlenA", "lstrcpyA", "lstrcpynA", "lstrcatA", "CharLowerA", "CharUpperA", "CharLowerBuffA", "CharUpperBuffA", "lstrcmpA", "GetSystemWindowsDirectoryA", "GetStringTypeExA", "GetTempPath2A"};
        bool own = name.back() != 'A';
        for (const char* const o : kOwn) own = own || name == o;
        name.back() = 'W';
        if (!own && !find_windows(name.c_str())) failures()++, printf("no W-form: %s\n", name.c_str());
    }
}

static void keys_and_screen() {
    const auto map = win<uint32_t, uint32_t, uint32_t>("MapVirtualKeyA");
    CHECK(map('A', 0) == 0x1E && map(0x1E, 1) == 'A' && map(0x10, 0) == 0x2A && map(0x2A, 1) == 0x10 && map(0x36, 3) == 0xA1 && map(0x25, 4) == 0xE04B && map(0xE04B, 1) == 0x25 && map(0x4B, 1) == 0x64 && map('Q', 2) == 'Q');
    const auto scan = win<int16_t, char>("VkKeyScanA");
    CHECK(scan('a') == 0x41 && scan('A') == 0x141 && scan('!') == 0x131 && scan(':') == 0x1BA && scan(';') == 0xBA && scan('\x7f') == -1);
    char name[32];
    CHECK(win<int, int32_t, char*, int>("GetKeyNameTextA")(0x3F << 16, name, sizeof name) == 2 && !strcmp(name, "F5") && win<int, int32_t, char*, int>("GetKeyNameTextA")(0x4B << 16 | 1 << 24, name, sizeof name) == 4 && !strcmp(name, "Left"));
    struct { uint32_t size; int32_t whole[4], work[4]; uint32_t flags; char name[32]; } m = {};
    m.size = sizeof m;
    void* const monitor = win<void*, void*, uint32_t>("MonitorFromWindow")(nullptr, 0);
    CHECK(sizeof m == 72 && win<int, void*, void*>("GetMonitorInfoA")(monitor, &m) && m.whole[2] == 1920 && m.whole[3] == 1080 && m.flags == 1 && !strcmp(m.name, "\\\\.\\DISPLAY1"));
    const int32_t a[4] = {0, 0, 10, 10}, b[4] = {5, 5, 20, 20}, c[4] = {30, 30, 40, 40};
    int32_t r[4];
    CHECK(win<int, void*, const void*, const void*>("IntersectRect")(r, a, b) && r[0] == 5 && r[3] == 10 && !win<int, void*, const void*, const void*>("IntersectRect")(r, a, c) && !r[2]);
    CHECK(win<int, const void*, POINT>("PtInRect")(a, POINT{9, 9}) && !win<int, const void*, POINT>("PtInRect")(a, POINT{10, 9}));
    void* const game = win<void*, const char*, const char*>("FindWindowA")("SGAWindow", nullptr);
    CHECK(game && win<void*, void*, void*, const char*, const char*>("FindWindowExA")(nullptr, game, "sgaWindow", nullptr) == nullptr && win<int64_t, void*, int>("GetWindowLongPtrA")(game, -16) == 0x90000000ll);
    struct { uint64_t status, teb, process, thread, mask; int32_t priority, base; } t;
    uint32_t got = 0;
    CHECK(!win<uint32_t, void*, uint32_t, void*, uint32_t, uint32_t*>("NtQueryInformationThread")(reinterpret_cast<void*>(~1ull), 0, &t, sizeof t, &got) && got == 48 && t.thread == 0x1000 && t.status == 259);
}

template <class R, class... A> static MsFn<R, A...> sdl(const char* name) { return reinterpret_cast<MsFn<R, A...>>(find_row(*sdl_table(), name)); }
static void pad() { // as vise-luau asks for it
    CHECK(sdl<uint32_t, uint32_t>("SDL_WasInit")(0x2000) == 0x2000 && !sdl<uint32_t, uint32_t>("SDL_WasInit")(0x20));
    int count = 0;
    uint32_t* const ids = sdl<uint32_t*, int*>("SDL_GetGamepads")(&count);
    void* const p = sdl<void*, uint32_t>("SDL_GetGamepadFromID")(ids[0]);
    CHECK(count == 1 && p && !ids[1] && !sdl<void*, uint32_t>("SDL_GetGamepadFromID")(2) && sdl<int, void*>("SDL_GetGamepadType")(p) == 6 && !strcmp(sdl<const char*, void*>("SDL_GetGamepadName")(p), "DualSense Wireless Controller"));
    CHECK(sdl<uint16_t, void*>("SDL_GetGamepadVendor")(p) == 0x054C && sdl<uint16_t, void*>("SDL_GetGamepadProduct")(p) == 0x0CE6), sdl<void, void*>("SDL_free")(ids);
    const auto button = sdl<uint8_t, void*, int>("SDL_GetGamepadButton");
    const auto axis = sdl<int16_t, void*, int>("SDL_GetGamepadAxis");
    g_pad = {0x1000 | 0x20 | 2, 255, 0, -32768, 32767, 100, -100};
    CHECK(button(p, 0) && !button(p, 1) && button(p, 4) && button(p, 20) && button(p, 12) && !button(p, 11) && !button(p, 21) && !button(p, -1) && !button(nullptr, 0));
    CHECK(axis(p, 0) == -32768 && axis(p, 1) == -32768 && axis(p, 2) == 100 && axis(p, 3) == 99 && axis(p, 4) == 32767 && !axis(p, 5) && !axis(p, 6));
    const auto raw = sdl<int16_t, void*, int>("SDL_GetJoystickAxis");
    CHECK(raw(p, 4) == 32767 && raw(p, 5) == -32768 && !raw(p, 6) && sdl<uint8_t, void*, int>("SDL_GetJoystickButton")(p, 11) && !sdl<uint8_t, void*, int>("SDL_GetJoystickButton")(p, 12) && sdl<uint8_t, void*, int>("SDL_GetJoystickHat")(p, 0) == 4);
    g_pad.buttons = 8 | 1, CHECK(sdl<uint8_t, void*, int>("SDL_GetJoystickHat")(p, 0) == 3), g_pad = {};
    const auto why = sdl<const char*>("SDL_GetError");
    sdl<uint8_t>("SDL_ClearError")(), CHECK(!*why() && !sdl<uint32_t, const void*>("SDL_AttachVirtualJoystick")(nullptr) && !strcmp(why(), "That operation is not supported"));
    CHECK(!sdl<uint16_t, uint32_t>("SDL_GetGamepadVendorForID")(9) && !strcmp(why(), "Joystick not found") && !sdl<uint8_t, uint32_t>("SDL_InitSubSystem")(0x20) && sdl<uint8_t, uint32_t>("SDL_InitSubSystem")(0x2000));
    void* object = &object;
    CHECK(!win<uint32_t, void*, uint32_t>("CoInitializeEx")(nullptr, 0) && win<uint32_t, const void*, void*, uint32_t, const void*, void**>("CoCreateInstance")(nullptr, nullptr, 1, nullptr, &object) == 0x80040154u && !object);
}

static void refusals() {
    uint64_t made[3] = {1, 1, 1};
    CHECK(!win<int, const char*, char*, void*, void*, int, uint32_t, void*, const char*, void*, uint64_t*>("CreateProcessA")("cmd.exe", nullptr, nullptr, nullptr, 0, 0, nullptr, nullptr, nullptr, made) && LAST == 5 && !made[0] && !made[2]);
    CHECK(was_said("refused: starting a program: cmd.exe"));
    CHECK(win<uint64_t, void*, const wchar_t*, const wchar_t*, const wchar_t*, const wchar_t*, int>("ShellExecuteW")(nullptr, L"open", L"https://example.org", nullptr, nullptr, 1) <= 32 && was_said("refused: opening https://example.org"));
    CHECK(win<int, const char*>("system")(nullptr) == 0 && win<int, const char*>("system")("dir") == -1 && was_said("refused: starting a program: dir"));
    void* const session = win<void*, const wchar_t*, uint32_t, const wchar_t*, const wchar_t*, uint32_t>("WinHttpOpen")(L"x", 0, nullptr, nullptr, 0);
    void* const host = win<void*, void*, const wchar_t*, uint32_t, uint32_t>("WinHttpConnect")(session, L"api.example.org", 443, 0);
    CHECK(session && host && was_said("refused: network: api.example.org") && !win<int, void*, const wchar_t*, uint32_t, void*, uint32_t, uint32_t, uint64_t>("WinHttpSendRequest")(host, nullptr, 0, nullptr, 0, 0, 0) && LAST == 12029);
    struct { uint16_t version, high; char rest[512]; } data;
    CHECK(!win<int, uint16_t, void*>("WSAStartup")(0x202, &data) && data.version == 0x202 && win<uint64_t, int, int, int>("socket")(2, 1, 6) == ~0ull && win<int>("WSAGetLastError")() == 10013);
    CHECK(!strcmp(name_of_number("WS2_32.dll", 23), "socket") && !name_of_number("WS2_32.dll", 999) && !name_of_number("d3d12.dll", 101) && win<uint32_t, const char*>("inet_addr")("127.0.0.1") == 0x0100007f && win<uint32_t, const char*>("inet_addr")("1.2.3") == ~0u);
    void* key = &key;
    CHECK(win<uint32_t, void*, const char*, uint32_t, char*, uint32_t, uint32_t, void*, void**, uint32_t*>("RegCreateKeyExA")(nullptr, "Software\\X", 0, nullptr, 0, 2, nullptr, &key, nullptr) == 5 && !key && was_said("refused: registry write: Software\\X"));
    CHECK(win<uint32_t, void*, const wchar_t*, uint32_t, uint32_t, void**>("RegOpenKeyExW")(nullptr, L"Software", 0, 0x20019, &key) == 2);
    const size_t before = said().size();
    win<int, const char*>("system")("dir");
    CHECK(said().size() == before);  // said once
}

static void text(const char* picture) {
    const int w = 760, h = 300;
    const struct { uint32_t size; int32_t w, h; uint16_t planes, bits; uint32_t rest[6]; } head = {40, w, -h, 1, 32, {}};
    uint32_t* px = nullptr;
    void* const dc = win<void*, void*>("CreateCompatibleDC")(nullptr);
    void* const bitmap = win<void*, void*, const void*, uint32_t, void**, void*, uint32_t>("CreateDIBSection")(dc, &head, 0, reinterpret_cast<void**>(&px), nullptr, 0);
    const auto select = win<void*, void*, void*>("SelectObject");
    const auto font = win<void*, int, int, int, int, int, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, const wchar_t*>("CreateFontW");
    const auto out = win<int, void*, int, int, const wchar_t*, int>("TextOutW");
    const auto color = win<uint32_t, void*, uint32_t>("SetTextColor");
    const auto measure = win<int, void*, const wchar_t*, int, int32_t*>("GetTextExtentPoint32W");
    CHECK(dc && bitmap && px && select(dc, bitmap));
    for (int i = 0; i < w * h; i++) px[i] = 0xff202830;
    void* const big = font(-40, 0, 0, 0, 700, 0, 0, 0, 1, 0, 0, 5, 0, L"Segoe UI");
    void* const first = select(dc, big);
    CHECK(first && win<int, void*, int>("SetBkMode")(dc, 1) == 2 && color(dc, 0x0000ffff) == 0);  // yellow as COLORREF
    int32_t size[2], one[2];
    CHECK(measure(dc, L"Quicksilver", 11, size) && size[1] == 54 && measure(dc, L"Q", 1, one) && size[0] > 5 * one[0] && size[0] < 300);
    CHECK(out(dc, 10, 8, L"Quicksilver", 11));
    uint32_t brightest = 0, alpha = 0;
    for (int y = 8; y < 62; y++) for (int x = 10; x < 10 + size[0]; x++) if ((px[y * w + x] & 0xffffff) != 0x202830) brightest = px[y * w + x] > brightest ? px[y * w + x] : brightest, alpha |= px[y * w + x] >> 24;
    CHECK(brightest == 0x00ffff00 && !alpha);
    select(dc, font(20, 0, 0, 0, 400, 1, 0, 0, 1, 0, 0, 0, 0, L"Arial")), color(dc, 0xffffff), out(dc, 10, 70, L"italic, za\u017c\u00f3\u0142\u0107 g\u0119\u015bl\u0105 ja\u017a\u0144", 25);
    select(dc, font(-18, 0, 0, 0, 400, 0, 0, 0, 1, 0, 0, 3, 0, L"Consolas")), color(dc, 0x80ff80), out(dc, 10, 100, L"mono, hard edges: 0123456789", 28);
    select(dc, font(-22, 0, 0, 0, 600, 0, 0, 0, 1, 0, 0, 5, 0, L"Segoe UI Semibold")), win<int, void*, int>("SetBkMode")(dc, 2), win<uint32_t, void*, uint32_t>("SetBkColor")(dc, 0x802000), color(dc, 0xffffff);
    out(dc, 10, 135, L"on its own ground", 17);
    win<uint32_t, void*, uint32_t>("SetTextAlign")(dc, 6), out(dc, w / 2, 170, L"centred at the middle", 21), win<uint32_t, void*, uint32_t>("SetTextAlign")(dc, 2), out(dc, w - 10, 170, L"right", 5), win<uint32_t, void*, uint32_t>("SetTextAlign")(dc, 0);
    win<int, void*, int>("SetBkMode")(dc, 1);
    int32_t box[4] = {500, 10, 750, 60};
    const auto draw = win<int, void*, const char*, int, int32_t*, uint32_t>("DrawTextA");
    const int high = draw(dc, "Several words that have to go into three lines or so", -1, box, 0x400 | 0x10);
    CHECK(high % 30 == 0 && high >= 60 && box[2] <= 750 && box[3] == 10 + high);
    box[2] = 750, draw(dc, "Several words that have to go into three lines or so", -1, box, 0x10 | 1);
    CHECK(select(dc, first) != nullptr && win<int, void*>("DeleteObject")(big) && win<int, void*>("DeleteDC")(dc));
    if (picture)
        if (FILE* const f = fopen(picture, "wb")) {
            const uint32_t bytes = static_cast<uint32_t>(w * h * 4), file[3] = {54 + bytes, 0, 54}, info[10] = {40, w, static_cast<uint32_t>(-h), 1 | 32 << 16, 0, bytes, 2835, 2835, 0, 0};
            fwrite("BM", 1, 2, f), fwrite(file, 4, 3, f), fwrite(info, 4, 10, f), fwrite(px, 1, bytes, f), fclose(f);
        }
    win<int, void*>("DeleteObject")(bitmap);
}

static void* g_main_fiber;
static int g_ended;
static VP_MS void slot_ended(void* v) { g_ended += static_cast<int>(reinterpret_cast<intptr_t>(v)); }
static uint32_t g_slot;
static VP_MS void other_fiber(void* data) {
    int* const seen = static_cast<int*>(data);
    const auto set = win<int, uint32_t, void*>("FlsSetValue");
    const auto get = win<void*, uint32_t>("FlsGetValue");
    const auto to = win<void, void*>("SwitchToFiber");
    CHECK(!get(g_slot));
    set(g_slot, reinterpret_cast<void*>(7));
    for (;;) ++*seen, to(g_main_fiber);
}
static void fibers() {
    const auto to_fiber = win<void*, void*>("ConvertThreadToFiber");
    const auto create = win<void*, uint64_t, void*, void*>("CreateFiber");
    const auto to = win<void, void*>("SwitchToFiber");
    const auto set = win<int, uint32_t, void*>("FlsSetValue");
    const auto get = win<void*, uint32_t>("FlsGetValue");
    g_slot = win<uint32_t, void*>("FlsAlloc")(reinterpret_cast<void*>(&slot_ended));
    int seen = 0;
    g_main_fiber = to_fiber(nullptr);
    CHECK(g_main_fiber && !to_fiber(nullptr) && LAST == 1280);
    set(g_slot, reinterpret_cast<void*>(5));
    void* const f = create(0, reinterpret_cast<void*>(&other_fiber), &seen);
    to(f), to(f);
    CHECK(seen == 2 && get(g_slot) == reinterpret_cast<void*>(5));
    win<void, void*>("DeleteFiber")(f);
    CHECK(g_ended == 7);
    CHECK(win<int, uint32_t>("FlsFree")(g_slot) && g_ended == 12 && win<int>("ConvertFiberToThread")());
}

// A made-up image with one string table (id 0x11 = "Hi") under type 6, name 2, language 0x409.
static void resources() {
    static uint8_t image[0x400];
    const auto put = [](size_t at, uint32_t v, int n = 4) { memcpy(image + at, &v, n); };
    put(0, 0x5a4d, 2), put(0x3c, 0x40), put(0x40 + 24 + 108, 16), put(0x40 + 24 + 128, 0x200), put(0x40 + 24 + 132, 0x100);
    const uint32_t ids[] = {6, 2, 0x409}, to[] = {0x80000000u | 24, 0x80000000u | 48, 72};
    for (int i = 0; i < 3; i++) put(0x200 + 24 * i + 14, 1, 2), put(0x200 + 24 * i + 16, ids[i]), put(0x200 + 24 * i + 20, to[i]);
    put(0x200 + 72, 0x300), put(0x200 + 76, 40);
    put(0x300 + 2, 2, 2), put(0x300 + 4, 'H', 2), put(0x300 + 6, 'i', 2);
    uint32_t error = 0;
    const auto id = [](uint64_t v) { return reinterpret_cast<const wchar_t*>(v); };
    CHECK(resource_find(image, sizeof image, id(6), id(2), 0, &error) == image + 0x200 + 72);
    CHECK(resource_find(image, sizeof image, L"#6", L"#2", 0x409, &error) == image + 0x200 + 72);
    CHECK(!resource_find(image, sizeof image, id(6), id(3), 0, &error) && error == 1814);
    CHECK(!resource_find(image, sizeof image, id(5), id(2), 0, &error) && error == 1813);
    CHECK(!resource_find(image, sizeof image, id(6), id(2), 0x415, &error) && error == 1815);
    CHECK(!resource_find(image, 0x80, id(6), id(2), 0, &error) && error == 1812);
    const auto at = win<int, uint32_t, const wchar_t*, int, const wchar_t*, int, int>("FindStringOrdinal");
    CHECK(at(0x400000, L"abcABC", -1, L"abc", -1, 1) == 0 && at(0x800000, L"abcABC", -1, L"abc", -1, 1) == 3 && at(0x200000, L"abc", -1, L"x", -1, 0) == -1);
}

// the Mac's own wide-string functions expect 4-byte letters, ours have 2
static bool text_is(const wchar_t* a, const wchar_t* b) {
    while (*a && *a == *b) a++, b++;
    return *a == *b;
}
static void facts() {
    struct { uint32_t size, major, minor, build, platform; wchar_t csd[128]; uint16_t sp, spm, suite; uint8_t product, r; } v{};
    v.size = sizeof v;
    CHECK(win<int, void*>("GetVersionExW")(&v) && v.major == 10 && v.build == 22631);
    const auto set = win<uint64_t, uint64_t, uint32_t, uint8_t>("VerSetConditionMask");
    const auto verify = win<int, void*, uint32_t, uint64_t>("VerifyVersionInfoW");
    const uint64_t mask = set(set(set(0, 2, 3), 1, 3), 0x20, 3);
    v.major = 6, v.minor = 3, v.sp = 0;
    CHECK(verify(&v, 0x23, mask));
    v.major = 10, v.minor = 1;
    CHECK(!verify(&v, 0x23, mask) && LAST == 1150);
    // one processor, whoever is asked
    uint32_t n = 0;
    const auto ex = win<int, uint32_t, uint8_t*, uint32_t*>("GetLogicalProcessorInformationEx");
    CHECK(!ex(0xffff, nullptr, &n) && LAST == 122 && n == 48 + 4 * 56 + 2 * 48 + 80);
    std::vector<uint8_t> room(n);
    CHECK(ex(0xffff, room.data(), &n));
    for (const char* const name : {"GetSystemInfo", "GetNativeSystemInfo"}) {
        struct { uint32_t arch, page; uint64_t low, high, mask; uint32_t count, type, granularity; uint16_t level, revision; } info{};
        win<void, void*>(name)(&info);
        CHECK(info.count == 1 && info.mask == 1);
    }
    uint64_t lines[16 * 4], process = 0, system = 0;
    uint32_t size = sizeof lines;
    CHECK(win<int, void*, uint32_t*>("GetLogicalProcessorInformation")(lines, &size) && size == 7 * 32);
    for (uint32_t i = 0; i < size / 32; i++) CHECK(lines[4 * i] == 1);
    CHECK(win<uint32_t, uint16_t>("GetActiveProcessorCount")(0xffff) == 1 && win<uint32_t, uint16_t>("GetMaximumProcessorCount")(0) == 1);
    CHECK(win<uint16_t>("GetActiveProcessorGroupCount")() == 1 && win<uint32_t>("GetCurrentProcessorNumber")() == 0);
    CHECK(win<int, void*, uint64_t*, uint64_t*>("GetProcessAffinityMask")(nullptr, &process, &system) && process == 1 && system == 1);
    char text[8] = "";
    CHECK(win<uint32_t, const char*, char*, uint32_t>("GetEnvironmentVariableA")("Number_Of_Processors", text, 8) == 1 && !strcmp(text, "1"));
    wchar_t wide[8];
    CHECK(win<uint32_t, const wchar_t*, wchar_t*, uint32_t>("GetEnvironmentVariableW")(L"NUMBER_OF_PROCESSORS", wide, 8) == 1 && text_is(wide, L"1"));
}

static void async() {
    constexpr uint32_t kWrite = 0x40000000, kRead = 0x80000000u, kAlways = 2;
    const auto create = win<void*, const char*, uint32_t, uint32_t, void*, uint32_t, uint32_t, void*>("CreateFileA");
    struct { uint64_t status, bytes, offset; void* event; } o{};
    void* const file = create("mods\\async.bin", kWrite | kRead, 0, nullptr, kAlways, 0, nullptr);
    o.event = win<void*, void*, int, int, const wchar_t*>("CreateEventW")(nullptr, 1, 0, nullptr);
    void* const port = win<void*, void*, void*, uint64_t, uint32_t>("CreateIoCompletionPort")(file, nullptr, 42, 0);
    CHECK(port && win<int, void*, const void*, uint32_t, uint32_t*, void*>("WriteFile")(file, "abc", 3, nullptr, &o));
    CHECK(win<uint32_t, void*, uint32_t>("WaitForSingleObject")(o.event, 0) == 0);
    uint32_t bytes = 0;
    uint64_t key = 0;
    void* got = nullptr;
    const auto queued = win<int, void*, uint32_t*, uint64_t*, void**, uint32_t>("GetQueuedCompletionStatus");
    CHECK(queued(port, &bytes, &key, &got, 0) && bytes == 3 && key == 42 && got == &o);
    CHECK(!queued(port, &bytes, &key, &got, 0) && !got && LAST == 258);
    CHECK(win<int, void*, void*, uint32_t*, int>("GetOverlappedResult")(file, &o, &bytes, 1) && bytes == 3);
    CHECK(!win<int, void*, void*>("CancelIoEx")(file, nullptr) && LAST == 1168);
    void* a = nullptr;
    CHECK(!win<int, void**, void**, void*, uint32_t>("CreatePipe")(&a, &a, nullptr, 0) && was_said("refused: a pipe"));
    win<int, void*>("CloseHandle")(port), win<int, void*>("CloseHandle")(file);
}

static void format() {
    const auto n = win<int, const wchar_t*, uint32_t, const wchar_t*, const void*, wchar_t*, int>("GetNumberFormatEx");
    wchar_t out[64];
    const auto is = [&](const wchar_t* in, const wchar_t* want) { return n(nullptr, 0, in, nullptr, out, 64) && text_is(out, want); };
    CHECK(is(L"1234567.891", L"1,234,567.89") && is(L"-999.996", L"-1,000.00") && is(L"-0.001", L"0.00") && is(L"007", L"7.00"));
    CHECK(!n(nullptr, 0, L"1e5", nullptr, out, 64) && LAST == 87);
    CHECK(win<int, uint32_t, uint32_t, const wchar_t*, const void*, wchar_t*, int>("GetCurrencyFormatW")(0, 0, L"-5", nullptr, out, 64) && text_is(out, L"($5.00)"));
}

static void small() {
    const auto muldiv = win<int, int, int, int>("MulDiv");
    CHECK(muldiv(7, 1, 2) == 4 && muldiv(-7, 1, 2) == -4 && muldiv(1, 1, 0) == -1 && muldiv(0x7fffffff, 2, 1) == -1);
    const auto add = win<uint16_t, const char*>("GlobalAddAtomA");
    const uint16_t atom = add("Name");
    CHECK(atom >= 0xc000 && add("NAME") == atom);
    const auto drop = win<uint16_t, uint16_t>("GlobalDeleteAtom");
    CHECK(!drop(atom) && win<uint16_t, const char*>("GlobalFindAtomA")("name") == atom && !drop(atom));
    CHECK(!win<uint16_t, const char*>("GlobalFindAtomA")("name"));
    wchar_t section[64];
    const auto write = win<int, const wchar_t*, const wchar_t*, const wchar_t*, const wchar_t*>("WritePrivateProfileStringW");
    write(L"s", L"a", L"1", L"mods\\s.ini"), write(L"s", L"b", L"2", L"mods\\s.ini");
    const auto all = win<uint32_t, const wchar_t*, wchar_t*, uint32_t, const wchar_t*>("GetPrivateProfileSectionW");
    CHECK(all(L"s", section, 64, L"mods\\s.ini") == 8 && text_is(section, L"a=1") && text_is(section + 4, L"b=2") && !section[8]);
    CHECK(all(L"s", section, 6, L"mods\\s.ini") == 4 && !section[4] && !section[5]);
}

static void sets_and_keys() {
    CHECK(!strcmp(home_of_set("api-ms-win-core-string-l1-1-0"), "kernelbase") && !strcmp(home_of_set("API-MS-Win-Crt-String-l1-1-0.dll"), "ucrtbase"));
    CHECK(!strcmp(home_of_set("ext-ms-win-ntuser-windowstation-l1-1-0"), "user32") && !strcmp(home_of_set("api-ms-win-core-winrt-l1-1-0"), "combase"));
    CHECK(!strcmp(home_of_set("api-ms-win-security-systemfunctions-l1-1-0"), "advapi32") && !strcmp(home_of_set("mods\\own.dll"), "mods\\own.dll") && !strcmp(home_of_set("api-ms-"), "api-ms-"));
    const auto turned = win<int16_t, int>("GetKeyState"), pressed = win<int16_t, int>("GetAsyncKeyState");
    uint8_t keys[256];
    CHECK(turned(0x90) == 1 && !pressed(0x90) && win<int, uint8_t*>("GetKeyboardState")(keys) && keys[0x90] == 1 && !keys[0x14]);
}

static void missing() {
    const auto is = [](const char* dll, const char* name, uint64_t value, uint32_t error) {
        const Failure f = missing_fails(dll, name);
        if (f.value != value || f.error != error) failures()++, printf("%s!%s answers %llx, %u\n", dll, name, static_cast<unsigned long long>(f.value), f.error);
    };
    is("d3d11.dll", "Something", 0x80004001u, 0), is("SHELL32.dll", "SHCreateItemFromParsingName", 0x80004001u, 0), is("ntdll.dll", "NtNothing", 0xc0000002u, 0);
    is("KERNEL32.dll", "NoSuchCall", 0, 120), is("KERNEL32.dll", "CreateFileTransactedW", ~0ull, 120), is("ADVAPI32.dll", "RegRenameKey", 120, 0);
    is("DNSAPI.dll", "DnsQuery_A", 120, 0), is("WS2_32.dll", "WSAIoctlMore", 0xffffffffu, 10045), is("api-ms-win-crt-string-l1-1-0.dll", "strncpy_odd_s", 40, 0);
    void* out[3] = {&out, &out, &out};
    uint32_t level = 7;
    CHECK(win<uint32_t, void*, uint32_t, void*, uint32_t, const void*, uint32_t, uint32_t, void**, uint32_t*, void**>("D3D11CreateDevice")(nullptr, 1, nullptr, 0, nullptr, 0, 7, &out[0], &level, &out[1]) == 0x80004001u);
    CHECK(!out[0] && !out[1] && !level);
    CHECK(win<uint32_t, const void*, void**>("CreateDXGIFactory1")(nullptr, &out[2]) == 0x80004001u && !out[2]);
    wchar_t folder[260];
    CHECK(!win<uint32_t, void*, int, void*, uint32_t, wchar_t*>("SHGetFolderPathW")(nullptr, 0x801c, nullptr, 0, folder) && text_is(folder, L"" HOME "\\user\\appdata\\local"));
    const auto wait = win<uint32_t, uint32_t, void* const*, int, uint32_t>("WaitForMultipleObjects");
    void* const two[] = {win<void*, void*, int, int, const wchar_t*>("CreateEventW")(nullptr, 1, 1, nullptr), reinterpret_cast<void*>(0x999990)};
    CHECK(wait(2, two, 1, ~0u) == ~0u && LAST == 6);
}

int main(int argc, char** argv) {
    paths(), files(), ansi(), keys_and_screen(), pad(), refusals(), fibers(), resources(), facts(), async(), format(), small(), sets_and_keys(), missing(), text(argc > 1 ? argv[1] : nullptr);
    printf(failures() ? "%d wrong\n" : "windows: all good\n", failures());
    return failures() != 0;
}
