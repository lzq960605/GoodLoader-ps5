// good_deep.asi: closes the game ON PURPOSE by calling itself without end, to test that the crash guard names a mod whose stack is used up. 20 s after its start, in its script; under a file name with
// "start" in it (good_deep_start.asi) at once and on the game's own thread. Only for a test console.
#include <stdint.h>
int _fltused = 0;
#define IMP __declspec(dllimport)
IMP void scriptRegister(void*, void (*)(void)); IMP void scriptWait(uint32_t); IMP int modLog(const char*);
IMP uint32_t GetModuleFileNameA(void*, char*, uint32_t);
__declspec(noinline) static int deeper(int n) { volatile char some[100]; some[n % 100] = 1; return n < 0 ? 0 : deeper(n + 1) + some[0]; }
static void script(void) { modLog("this mod calls itself without end in 20 seconds, on purpose"); scriptWait(20000); modLog("now"); deeper(0); for (;;) scriptWait(0); }
__declspec(dllexport) int DllMain(void* module, uint32_t reason, void* unused) {
    char name[260];
    (void)unused;
    if (reason != 1) return 1;
    const uint32_t n = GetModuleFileNameA(module, name, sizeof name);
    for (uint32_t i = 0; i + 5 <= n; i++) if (name[i] == 's' && name[i + 1] == 't' && name[i + 2] == 'a' && name[i + 3] == 'r' && name[i + 4] == 't') modLog("this mod calls itself without end now, on purpose"), deeper(0);
    scriptRegister(module, script);
    return 1;
}
