// good_crash.asi: closes the game ON PURPOSE 20 s after its start, to test the crash guard (log of the crash, mod switched off at the next start). Only for a test console.
#include <stdint.h>
int _fltused = 0;
#define IMP __declspec(dllimport)
IMP void scriptRegister(void*, void (*)(void)); IMP void scriptWait(uint32_t); IMP int modLog(const char*);
static volatile int* volatile g_nowhere = (volatile int*)0x10;
__declspec(noinline) static void fall(void) { *g_nowhere = 1; }
static void script(void) { modLog("this mod crashes in 20 seconds, on purpose"); scriptWait(20000); modLog("now"); fall(); for (;;) scriptWait(0); }
__declspec(dllexport) int DllMain(void* module, uint32_t reason, void* unused) { (void)unused; if (reason == 1) scriptRegister(module, script); return 1; }
