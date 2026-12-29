// What the C and C++ runtimes stand on in kernel32: named objects, semaphores, timers, once, lists, the thread pool, the environment, messages, the console, heaps, time zones, files.
// S=$(xcrun --show-sdk-path); P=port/pe; /opt/homebrew/opt/llvm@18/bin/clang++ -arch x86_64 -isysroot $S --sysroot=$S -std=c++17 -O1 -g -fshort-wchar -fdeclspec -Wall -Wextra -Wno-ignored-attributes -Iport/win32 -Iport/pe -Iport/rt -Ihost/core -Itests -o $O/kernel tests/kernel.cpp $P/win_sync.cpp $P/win_fiber.cpp $P/win_async.cpp $P/win_facts.cpp $P/win_small.cpp $P/win_format.cpp host/core/fiber_x64.S $P/win_pool.cpp $P/win_env.cpp $P/win_message.cpp $P/win_console.cpp $P/win_kernel.cpp $P/win_shell.cpp $P/win_locale.cpp $P/win_text.cpp $P/win_path.cpp $P/win_file.cpp $P/win_ansi.cpp $P/win_more.cpp $P/win_absent.cpp $P/win_misc.cpp $P/win_crt.cpp $P/win_crt_text.cpp $P/win_crt_math.cpp $P/win_crt_complex.cpp $P/win_stdio.cpp $P/win_stream.cpp port/win32/win32.cpp port/rt/vfs.cpp port/rt/vfs_disk.cpp port/rt/folders.cpp port/rt/gamestore.cpp && $O/kernel
#include "console.h"

#include "folders.h"
#include "vfs.h"
#include "win_crt.h"

#define HOME "C:\\" APP_NAME

extern "C" int getPadState(void*) { return 0; }
using namespace vp;
using namespace vp::pe;

namespace vp {
namespace pe {
void refused(const char*, const void*) {}
void* find_windows(const char* name) {
    for (const Table* const t : {fiber_table(), small_table(), format_table(), async_table(), facts_table(), sync_table(), pool_table(), env_table(), message_table(), console_table(), kernel_table(), shell_table(), locale_table(), text_table(), path_table(), file_table(), ansi_table(), more_table(), absent_table(), misc_table(), crt_table(), crt_text_table(), stdio_table(), stream_table()})
        if (void* const f = find_row(*t, name)) return f;
    return nullptr;
}
}
}
template <class R, class... A> MsFn<R, A...> win(const char* name) {
    void* const f = find_windows(name);
    if (!f) printf("not served: %s\n", name), exit(1);
    return reinterpret_cast<MsFn<R, A...>>(f);
}
#define LAST win<uint32_t>("GetLastError")()
using H = void*;
static uint32_t wait(H h) { return win<uint32_t, H, uint32_t>("WaitForSingleObject")(h, 0); }
static bool close(H h) { return win<int, H>("CloseHandle")(h); }
static bool same(const wchar_t* a, const char* b) { while (*a && *a == *b) a++, b++; return *a == *b; }

static void objects() {
    const auto event = win<H, H, int, int, const wchar_t*>("CreateEventW");
    const H a = event(nullptr, 1, 0, L"Local\\vp"), b = win<H, H, int, int, const char*>("CreateEventA")(nullptr, 0, 0, "vp");
    CHECK(a && b && a != b && LAST == 183 && wait(b) == 258 && win<int, H>("SetEvent")(a) && !wait(b) && !wait(b) && close(a) && !wait(b));
    CHECK(!win<H, H, int, const wchar_t*>("CreateMutexW")(nullptr, 1, L"vp") && LAST == 6 && win<H, uint32_t, int, const wchar_t*>("OpenEventW")(0, 0, L"vp") && !win<H, uint32_t, int, const wchar_t*>("OpenEventW")(0, 0, L"VP") && LAST == 2);
    const H m = win<H, H, int, const char*>("CreateMutexA")(nullptr, 1, "one of its kind");
    CHECK(m && !LAST && win<H, H, int, const char*>("CreateMutexA")(nullptr, 1, "one of its kind") && LAST == 183 && win<int, H>("ReleaseMutex")(m) && !win<int, H>("ReleaseMutex")(m) && LAST == 288);
    int32_t before = 0;
    const H s = win<H, H, int32_t, int32_t, const wchar_t*>("CreateSemaphoreW")(nullptr, 1, 3, nullptr);
    const auto release = win<int, H, int32_t, int32_t*>("ReleaseSemaphore");
    CHECK(s && !wait(s) && wait(s) == 258 && release(s, 2, &before) && !before && !release(s, 2, &before) && LAST == 298 && !wait(s) && !wait(s) && wait(s) == 258);
    g_test_ms = 5000;
    const H t = win<H, H, int, const wchar_t*>("CreateWaitableTimerW")(nullptr, 0, nullptr);
    int64_t due = -1000000; // a tenth of a second
    CHECK(wait(t) == 258 && win<int, H, const int64_t*, int32_t, H, H, int>("SetWaitableTimer")(t, &due, 50, nullptr, nullptr, 0) && wait(t) == 258);
    g_test_ms = 5100;
    CHECK(!wait(t) && wait(t) == 258 && (g_test_ms = 5160, !wait(t)) && win<int, H>("CancelWaitableTimer")(t) && (g_test_ms = 9000, wait(t) == 258));
    g_test_ms = 0;

    uint64_t once = 0;
    void* got = nullptr;
    int pending = 0, runs = 0;
    static int s_value;
    const auto begin = win<int, uint64_t*, uint32_t, int*, void**>("InitOnceBeginInitialize");
    CHECK(!begin(&once, 1, &pending, &got) && begin(&once, 0, &pending, &got) && pending && win<int, uint64_t*, uint32_t, void*>("InitOnceComplete")(&once, 0, &s_value) && begin(&once, 0, &pending, &got) && !pending && got == &s_value);
    const MsFn<int, uint64_t*, void*, void**> fn = [](uint64_t*, void* p, void** out) VP_MS { return ++*static_cast<int*>(p), *out = &s_value, 1; };
    const auto execute = win<int, uint64_t*, MsFn<int, uint64_t*, void*, void**>, void*, void**>("InitOnceExecuteOnce");
    for (int i = 0; i < 3; i++) once = i ? once : 0, got = nullptr, CHECK(execute(&once, fn, &runs, &got) && got == &s_value && runs == 1);

    struct alignas(16) E { E* next; } e[3];
    alignas(16) uint64_t list[2];
    win<void, uint64_t*>("InitializeSListHead")(list);
    const auto push = win<E*, uint64_t*, E*>("InterlockedPushEntrySList");
    CHECK(!push(list, &e[0]) && push(list, &e[1]) == &e[0] && push(list, &e[2]) == &e[1] && win<uint16_t, uint64_t*>("QueryDepthSList")(list) == 3 && win<E*, uint64_t*>("InterlockedPopEntrySList")(list) == &e[2]);
    CHECK(win<E*, uint64_t*>("InterlockedFlushSList")(list) == &e[1] && !win<E*, uint64_t*>("InterlockedPopEntrySList")(list));

    static int ended;
    const MsFn<void, void*> end = [](void* p) VP_MS { ended += *static_cast<int*>(p); };
    static uint32_t slot;
    static int seven = 7;
    slot = win<uint32_t, MsFn<void, void*>>("FlsAlloc")(end);
    g_threads_run = true;
    const MsFn<uint32_t, void*> thread = [](void*) VP_MS -> uint32_t { return win<int, uint32_t, void*>("FlsSetValue")(slot, &seven) ? 41 : 0; };
    uint32_t code = 0;
    const H th = win<H, H, uint64_t, MsFn<uint32_t, void*>, void*, uint32_t, uint32_t*>("CreateThread")(nullptr, 0, thread, nullptr, 0, nullptr);
    CHECK(th && !wait(th) && win<int, H, uint32_t*>("GetExitCodeThread")(th, &code) && code == 41 && ended == 7 && !win<void*, uint32_t>("FlsGetValue")(slot));
    CHECK(win<int, H, int>("SetThreadPriority")(th, 2) && win<int, H>("GetThreadPriority")(th) == 2 && win<uint32_t, H>("GetThreadId")(th) != win<uint32_t>("GetCurrentThreadId")());
}

static int g_sum;
struct Env { uint64_t version = 3; void *pool = nullptr, *group = nullptr, *cancel = nullptr, *more[4] = {}; };
static void pool() { // in this test a thread runs at once, to its end
    const MsFn<void, void*, void*, void*, uint64_t> add = [](void*, void* p, void*, uint64_t r) VP_MS { g_sum += static_cast<int>(reinterpret_cast<uint64_t>(p)) + static_cast<int>(r); };
    void* const three = reinterpret_cast<void*>(3ull);
    const H w = win<H, void*, void*, Env*>("CreateThreadpoolWork")(reinterpret_cast<void*>(add), three, nullptr);
    for (int i = 0; i < 4; i++) win<void, H>("SubmitThreadpoolWork")(w);
    win<void, H, int>("WaitForThreadpoolWorkCallbacks")(w, 0), win<void, H>("CloseThreadpoolWork")(w);
    CHECK(g_sum == 12 && win<int, void*, void*, Env*>("TrySubmitThreadpoolCallback")(reinterpret_cast<void*>(add), three, nullptr) && g_sum == 15);
    const MsFn<uint32_t, void*> routine = [](void* p) VP_MS -> uint32_t { return g_sum += 10 * static_cast<int>(reinterpret_cast<uint64_t>(p)), 0; };
    CHECK(win<int, void*, void*, uint32_t>("QueueUserWorkItem")(reinterpret_cast<void*>(routine), three, 0) && g_sum == 45);
    // a callback that sets an event when it is over; a wait that is met, one that is not
    static H event = win<H, H, int, int, const wchar_t*>("CreateEventW")(nullptr, 1, 0, nullptr);
    const MsFn<void, void*, void*> sets = [](void* in, void*) VP_MS { win<void, void*, H>("SetEventWhenCallbackReturns")(in, event), g_sum += wait(event) == 258; };
    CHECK(win<int, void*, void*, Env*>("TrySubmitThreadpoolCallback")(reinterpret_cast<void*>(sets), nullptr, nullptr) && g_sum == 46 && !wait(event));
    const H wt = win<H, void*, void*, Env*>("CreateThreadpoolWait")(reinterpret_cast<void*>(add), three, nullptr);
    win<void, H, H, const int64_t*>("SetThreadpoolWait")(wt, event, nullptr);
    CHECK(g_sum == 49);
    win<int, H>("ResetEvent")(event);
    const int64_t past = -1;
    g_test_ms = 100;
    win<void, H, H, const int64_t*>("SetThreadpoolWait")(wt, event, &past);
    CHECK(g_sum == 49), g_test_ms = 200; // a millisecond later, when somebody looks again
    win<void, H>("SubmitThreadpoolWork")(win<H, void*, void*, Env*>("CreateThreadpoolWork")(reinterpret_cast<void*>(add), nullptr, nullptr));
    CHECK(g_sum == 49 + 3 + 258);
    win<void, H>("CloseThreadpoolWait")(wt);
    // a timer of a queue, twice, then gone
    const MsFn<void, void*, uint8_t> fired = [](void* p, uint8_t late) VP_MS { *static_cast<int*>(p) += late ? 1 : 100; };
    int count = 0;
    H timer = nullptr;
    CHECK(win<int, H*, H, void*, void*, uint32_t, uint32_t, uint32_t>("CreateTimerQueueTimer")(&timer, nullptr, reinterpret_cast<void*>(fired), &count, 0, 50, 0) && count == 1);
    g_test_ms = 260, win<int, void*, void*, uint32_t>("QueueUserWorkItem")(reinterpret_cast<void*>(routine), nullptr, 0);
    CHECK(count == 2 && win<int, H, H, H>("DeleteTimerQueueTimer")(nullptr, timer, reinterpret_cast<H>(~0ull)));
    g_test_ms = 400, win<int, void*, void*, uint32_t>("QueueUserWorkItem")(reinterpret_cast<void*>(routine), nullptr, 0);
    CHECK(count == 2), g_test_ms = 0;
    // a group closes what is left of it
    Env env;
    env.group = win<H>("CreateThreadpoolCleanupGroup")();
    for (int i = 0; i < 3; i++) win<H, void*, void*, Env*>("CreateThreadpoolWork")(reinterpret_cast<void*>(add), three, &env);
    win<void, H, int, void*>("CloseThreadpoolCleanupGroupMembers")(env.group, 1, nullptr);
    CHECK(!*static_cast<void**>(env.group)), win<void, H>("CloseThreadpoolCleanupGroup")(env.group);
    g_threads_run = false;
}

static void environment() {
    wchar_t w[100];
    char a[100];
    const auto get = win<uint32_t, const wchar_t*, wchar_t*, uint32_t>("GetEnvironmentVariableW");
    CHECK(get(L"appdata", w, 100) == strlen(HOME "\\user\\appdata\\roaming") && same(w, HOME "\\user\\appdata\\roaming") && folder_exists("user/appdata/roaming") && get(L"appdata", w, 5) == strlen(HOME "\\user\\appdata\\roaming") + 1);
    CHECK(!get(L"nothing", w, 100) && LAST == 203 && win<int, const wchar_t*, const wchar_t*>("SetEnvironmentVariableW")(L"VP_x", L"\u017c\u00f3w") && !strcmp(win<char*, const char*>("getenv")("vp_X"), "\xc5\xbc\xc3\xb3w"));
    CHECK(!win<int, const char*>("_putenv")("VP_y=1=2") && !strcmp(win<char*, const char*>("getenv")("VP_y"), "1=2") && !win<int, const char*>("_putenv")("VP_y=") && !win<char*, const char*>("getenv")("VP_y") && win<int, const char*>("_putenv")("nonsense") == -1);
    char* copy = nullptr;
    uint64_t n = 0;
    CHECK(!win<int, char**, uint64_t*, const char*>("_dupenv_s")(&copy, &n, "TEMP") && copy && !strcmp(copy, HOME "\\temp") && n == sizeof HOME "\\temp" && !win<int, char**, uint64_t*, const char*>("_dupenv_s")(&copy, &n, "none") && !copy && !n);
    CHECK(!win<int, uint64_t*, char*, uint64_t, const char*>("getenv_s")(&n, a, 100, "SystemRoot") && !strcmp(a, "C:\\Windows") && n == 11 && win<int, uint64_t*, char*, uint64_t, const char*>("getenv_s")(&n, a, 4, "SystemRoot") == 34);
    CHECK(win<uint32_t, const char*, char*, uint32_t>("ExpandEnvironmentStringsA")("%windir%\\x 50% %none% %OS%", a, 100) == 35 && !strcmp(a, "C:\\Windows\\x 50% %none% Windows_NT"));
    wchar_t* const all = win<wchar_t*>("GetEnvironmentStringsW")();
    int count = 0;
    for (const wchar_t* p = all; *p; count++) while (*p++) {}
    char** list = *win<char***>("__p__environ")();
    for (; *list; list++) count--;
    CHECK(!count && win<int, wchar_t*>("FreeEnvironmentStringsW")(all) && win<wchar_t*, const wchar_t*>("_wgetenv")(L"VP_x")[2] == 'w');
    vfs_write("user/found.txt", "x", 1);
    CHECK(!win<int, const char*, const char*, char*, uint64_t>("_searchenv_s")("found.txt", "USERPROFILE", a, 100) && !strcmp(a, HOME "\\user\\found.txt") && win<int, const char*, const char*, char*, uint64_t>("_searchenv_s")("lost.txt", "USERPROFILE", a, 100) == 2);
}

static void messages() {
    char a[200], *made = nullptr;
    wchar_t w[200];
    const auto format = win<uint32_t, uint32_t, const void*, uint32_t, uint32_t, void*, uint32_t, const void*>("FormatMessageA");
    CHECK(format(0x1200, nullptr, 2, 0, a, 200, nullptr) == 44 && !strcmp(a, "The system cannot find the file specified.\r\n") && format(0x12ff, nullptr, 0x80070005, 0, a, 200, nullptr) == 18 && !strcmp(a, "Access is denied. "));
    CHECK(!format(0x1200, nullptr, 77777, 0, a, 200, nullptr) && LAST == 317 && !format(0x1200, nullptr, 2, 0, a, 10, nullptr) && LAST == 122);
    CHECK(format(0x1300, nullptr, 87, 0, &made, 0, nullptr) && !strcmp(made, "The parameter is incorrect.\r\n") && !win<void*, void*>("LocalFree")(made));
    const uint64_t list[] = {reinterpret_cast<uint64_t>("mod"), 42, 7};
    CHECK(format(0x2400, "%1 is %2!d!, %3!05u! 100%%%n%2!x!%0 no more", 0, 0, a, 200, list) && !strcmp(a, "mod is 42, 00007 100%\r\n2a"));
    const uint64_t wide[] = {reinterpret_cast<uint64_t>(L"w\u017c")};
    CHECK(win<uint32_t, uint32_t, const void*, uint32_t, uint32_t, void*, uint32_t, const void*>("FormatMessageW")(0x2400, L"[%1]", 0, 0, w, 200, wide) == 4 && w[2] == 0x17c);
}

static void consoles() {
    uint32_t n = 0;
    const auto handle = win<H, uint32_t>("GetStdHandle");
    CHECK(!handle(~0u - 10) && !win<int, H, uint32_t*>("GetConsoleMode")(nullptr, &n) && win<int>("AllocConsole")() && !win<int>("AllocConsole")() && LAST == 5);
    const H out = handle(static_cast<uint32_t>(-11));
    CHECK(out && win<uint32_t, H>("GetFileType")(out) == 2 && win<int, H, uint32_t*>("GetConsoleMode")(out, &n) && n == 3 && win<int, H, uint32_t>("SetConsoleMode")(out, 7) && win<int, H, uint32_t*>("GetConsoleMode")(out, &n) && n == 7);
    CHECK(win<int, H, const void*, uint32_t, uint32_t*, H>("WriteFile")(out, "by file\r\n", 9, &n, nullptr) && n == 9 && was_said("says: by file") && win<int, H, const wchar_t*, uint32_t, uint32_t*, H>("WriteConsoleW")(out, L"wide \u017c\n", 7, &n, nullptr) && n == 7 && was_said("says: wide \xc5\xbc"));
    const H named = win<H, const wchar_t*, uint32_t, uint32_t, H, uint32_t, uint32_t, H>("CreateFileW")(L"CONOUT$", 0x40000000, 3, nullptr, 3, 0, nullptr);
    CHECK(win<int, H, const char*, uint32_t, uint32_t*, H>("WriteConsoleA")(named, "named\n", 6, &n, nullptr) && was_said("says: named") && close(named));
    wchar_t title[20];
    CHECK(win<int, const char*>("SetConsoleTitleA")("My mod") && win<uint32_t, wchar_t*, uint32_t>("GetConsoleTitleW")(title, 20) == 6 && same(title, "My mod") && win<int>("FreeConsole")() && !win<int>("FreeConsole")());
    const H null = win<H, const char*, uint32_t, uint32_t, H, uint32_t, uint32_t, H>("CreateFileA")("nul", 0xc0000000, 3, nullptr, 3, 0, nullptr);
    char c;
    CHECK(win<int, H, const void*, uint32_t, uint32_t*, H>("WriteFile")(null, "gone", 4, &n, nullptr) && n == 4 && win<int, H, void*, uint32_t, uint32_t*, H>("ReadFile")(null, &c, 1, &n, nullptr) && !n && !vfs_find("nul") && close(null));
}

static void heaps_and_times() {
    const H h = win<H, uint32_t, uint64_t, uint64_t>("HeapCreate")(0, 0, 0), own = win<H>("GetProcessHeap")();
    const auto alloc = win<void*, H, uint32_t, uint64_t>("HeapAlloc");
    const auto again = win<void*, H, uint32_t, void*, uint64_t>("HeapReAlloc");
    char* p[5];
    for (char*& q : p) q = static_cast<char*>(alloc(h, 8, 100)), CHECK(q && !q[99]);
    p[1][0] = 5, p[1] = static_cast<char*>(again(h, 8, p[1], 5000));
    CHECK(p[1][0] == 5 && !p[1][4999] && win<uint64_t, H, uint32_t, void*>("HeapSize")(h, 0, p[1]) == 5000 && !again(h, 0x10, p[1], 6000) && win<int, H, uint32_t, void*>("HeapFree")(h, 0, p[2]) && win<int, H>("HeapDestroy")(h) && !win<int, H>("HeapDestroy")(own));
    win<void, void*>("free")(alloc(own, 0, 10));
    void* l = win<void*, uint32_t, uint64_t>("LocalAlloc")(0x40, 10);
    CHECK(win<uint64_t, void*>("LocalSize")(l) == 10 && (l = win<void*, void*, uint64_t, uint32_t>("LocalReAlloc")(l, 50, 0x42)) && win<uint64_t, void*>("LocalSize")(l) == 50 && !win<void*, void*>("LocalFree")(l));

    struct Sys { uint16_t year, month, week_day, day, hour, minute, second, ms; } t = {}, u = {};
    const uint64_t moment = 134000000001230000ull;
    uint64_t back = 0;
    CHECK(win<int, const uint64_t*, Sys*>("FileTimeToSystemTime")(&moment, &t) && t.year == 2025 && t.month == 8 && t.day == 18 && t.week_day == 1 && t.hour == 14 && t.minute == 13 && t.second == 20 && t.ms == 123 && win<int, const Sys*, uint64_t*>("SystemTimeToFileTime")(&t, &back) && back == moment);
    // the zone of Warsaw: one hour, two from the last Sunday of March at 2:00 to the last one of October at 3:00
    struct Zone { int32_t bias; wchar_t name[32]; Sys standard; int32_t standard_bias; wchar_t summer_name[32]; Sys summer; int32_t summer_bias; } zone = {-60, L"", {0, 10, 0, 5, 3, 0, 0, 0}, 0, L"", {0, 3, 0, 5, 2, 0, 0, 0}, -60};
    const struct { Sys utc; int hour; } kCases[] = {{{2025, 1, 0, 15, 12, 0, 0, 0}, 13}, {{2025, 7, 0, 15, 12, 0, 0, 0}, 14}, {{2025, 3, 0, 30, 0, 59, 0, 0}, 1}, {{2025, 3, 0, 30, 1, 0, 0, 0}, 3}, {{2025, 10, 0, 26, 0, 59, 0, 0}, 2}, {{2025, 10, 0, 26, 1, 0, 0, 0}, 2}, {{2025, 10, 0, 26, 2, 0, 0, 0}, 3}};
    for (const auto& c : kCases) CHECK(win<int, const Zone*, const Sys*, Sys*>("SystemTimeToTzSpecificLocalTime")(&zone, &c.utc, &t) && t.hour == c.hour);
    const Sys summer = {2025, 7, 0, 15, 14, 0, 0, 0}, winter = {2025, 12, 0, 1, 0, 30, 0, 0};
    CHECK(win<int, const Zone*, const Sys*, Sys*>("TzSpecificLocalTimeToSystemTime")(&zone, &summer, &u) && u.hour == 12 && win<int, const Zone*, const Sys*, Sys*>("TzSpecificLocalTimeToSystemTime")(&zone, &winter, &u) && u.hour == 23 && u.day == 30 && u.month == 11);
    uint16_t date, clock;
    CHECK(win<int, const uint64_t*, uint16_t*, uint16_t*>("FileTimeToDosDateTime")(&moment, &date, &clock) && win<int, uint16_t, uint16_t, uint64_t*>("DosDateTimeToFileTime")(date, clock, &back) && back / 20000000 == moment / 20000000);
    CHECK(win<int, uint32_t>("IsProcessorFeaturePresent")(10) && !win<int, uint32_t>("IsProcessorFeaturePresent")(23) && !win<int, uint32_t>("IsProcessorFeaturePresent")(200));
}

static void files() {
    vfs_write("mods/a.txt", "0123456789", 10);
    const H f = win<H, const char*, uint32_t, uint32_t, H, uint32_t, uint32_t, H>("CreateFileA")("mods\\a.txt", 0xc0000000, 3, nullptr, 3, 0, nullptr);
    char text[8] = {};
    uint32_t n, high = 7;
    int32_t up = 0;
    CHECK(win<uint32_t, H, int32_t, int32_t*, uint32_t>("SetFilePointer")(f, -3, nullptr, 2) == 7 && win<int, H, void*, uint32_t, uint32_t*, H>("ReadFile")(f, text, 8, &n, nullptr) && n == 3 && !strcmp(text, "789") && win<uint32_t, H, uint32_t*>("GetFileSize")(f, &high) == 10 && !high);
    CHECK(win<uint32_t, H, int32_t, int32_t*, uint32_t>("SetFilePointer")(f, -30, &(up = -1), 1) == ~0u && LAST == 87);
    const uint64_t old = 130000000000000000ull;
    uint64_t now = 0;
    CHECK(win<int, H, const uint64_t*, const uint64_t*, const uint64_t*>("SetFileTime")(f, nullptr, nullptr, &old) && win<int, H, uint64_t*, uint64_t*, uint64_t*>("GetFileTime")(f, nullptr, nullptr, &now) && now == old && close(f));
    char name[260], again[260];
    const auto temp = win<uint32_t, const char*, const char*, uint32_t, char*>("GetTempFileNameA");
    CHECK(temp(HOME "\\temp", "vpx", 0, name) && temp(HOME "\\temp\\", "vpx", 0, again) && strcmp(name, again) && !strncmp(name, HOME "\\temp\\vpx", sizeof HOME "\\temp\\vpx" - 1) && win<uint32_t, const char*>("GetFileAttributesA")(name) == 0x80);
    const H t = win<H, const char*, uint32_t, uint32_t, H, uint32_t, uint32_t, H>("CreateFileA")(name, 0x40000000, 0, nullptr, 2, 0x04000000, nullptr);
    CHECK(close(t) && win<uint32_t, const char*>("GetFileAttributesA")(name) == ~0u);
    uint64_t left = 0;
    CHECK(win<int, const char*, uint64_t*, uint64_t*, uint64_t*>("GetDiskFreeSpaceExA")("C:\\", &left, nullptr, nullptr) && left > 1 << 30 && win<uint32_t, const wchar_t*, const wchar_t*, void*>("CopyFile2")(L"mods\\none", L"mods\\b", nullptr) == 0x80070002);
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    objects(), pool(), environment(), messages(), consoles(), heaps_and_times(), files();
    printf(failures() ? "%d wrong\n" : "kernel: all good\n", failures());
    return failures() != 0;
}
