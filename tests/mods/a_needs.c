// What a mod nobody has seen may do at its start: import from its own and from other DLLs, call what is not there, hold a thread back, and poll without Sleep.
// Run by tests/good_check.sh; every line starts with "needs:".
typedef unsigned long long u64;
typedef unsigned int u32;
#define IMPORT __declspec(dllimport)
IMPORT int lib_value(void); IMPORT int lib_by_number(void);                     // zz_lib.dll
IMPORT int SDL_GetVersion(void);                                                // SDL3.dll
IMPORT int vise_core_get_status(void*);                                         // vise_core.dll
IMPORT u32 D3D11CreateDevice(void*, u32, void*, u32, const void*, u32, u32, void**, u32*, void**);
IMPORT u32 SomethingNewFromDxgi(void);
IMPORT int RegRenameKey(void*, const void*, const void*);
IMPORT int NoSuchCall(void); IMPORT u32 GetLastError(void); IMPORT void* GetModuleHandleA(const char*); IMPORT void* LoadLibraryA(const char*);
IMPORT void* GetProcAddress(void*, const char*); IMPORT void* CreateThread(void*, u64, u32 (*)(void*), void*, u32, u32*); IMPORT u32 ResumeThread(void*);
IMPORT void Sleep(u32); IMPORT u32 GetTickCount(void); IMPORT void OutputDebugStringA(const char*);

static volatile int g_runs, g_other;
static void say(int ok, const char* yes, const char* no) { OutputDebugStringA(ok ? yes : no); }
static u32 polls(void* arg) {
    g_runs = 1;
    while (!g_other) GetTickCount(); // never sleeps: without a turn taken from it, the other thread and the game stand still
    OutputDebugStringA("needs: the loop saw the other thread");
    return 0;
}
static u32 other(void* arg) {
    Sleep(50);
    g_other = 1;
    return 0;
}
int __stdcall DllMain(void* a, unsigned reason, void* b) {
    if (reason != 1) return 1;
    say(lib_value() == 42 && lib_by_number() == 7, "needs: own library PASS", "needs: own library FAIL");
    say(SDL_GetVersion() != 0, "needs: SDL PASS", "needs: SDL FAIL");
    static unsigned status[8] = {32};
    say(vise_core_get_status(status) == 1 && GetModuleHandleA("vise_core.dll") != 0, "needs: VISE is there PASS", "needs: VISE is there FAIL");
    void *device = &device, *context = &context;
    u32 level = 1;
    say(D3D11CreateDevice(0, 1, 0, 0, 0, 0, 7, &device, &level, &context) == 0x80004001u && !device && !context, "needs: device PASS", "needs: device FAIL");
    say(SomethingNewFromDxgi() == 0x80004001u && RegRenameKey(0, 0, 0) == 120 && !NoSuchCall() && GetLastError() == 120, "needs: missing PASS", "needs: missing FAIL");
    void* const late = LoadLibraryA("zz_late");
    int (*const value)(void) = late ? (int (*)(void))GetProcAddress(late, "late_value") : 0;
    say(value && value() == 9, "needs: later library PASS", "needs: later library FAIL");
    void* const held = CreateThread(0, 0, polls, 0, 4, 0);
    CreateThread(0, 0, other, 0, 0, 0);
    say(held && !g_runs && ResumeThread(held) == 1 && ResumeThread(held) == 0, "needs: held thread PASS", "needs: held thread FAIL");
    return 1;
}
