// good_test.asi: our own small Windows mod for the first runs of GoodLoader on a console. Build: ./build.sh
// It proves, one by one: DllMain, script fibers, waiting, natives, drawing, the controller, the mod's own log, files, C code of a second script.
// It changes nothing in the game. On the screen: a dark box, upper left, six lines. In its log: one line every 5 s and one per step.
#include <stddef.h>
#include <stdint.h>
int _fltused = 0;
#define IMP __declspec(dllimport)
typedef struct { uint16_t buttons; uint8_t l2, r2; int16_t lx, ly, rx, ry; } VhPad;
IMP void scriptRegister(void*, void (*)(void)); IMP void scriptRegisterAdditionalThread(void*, void (*)(void)); IMP void scriptUnregister(void*); IMP void scriptWait(uint32_t);
IMP void nativeInit(uint64_t); IMP void nativePush64(uint64_t); IMP uint64_t* nativeCall(void);
IMP void drawRect(float, float, float, float, uint32_t); IMP void drawText(const char*, float, float, float, uint32_t, int); IMP void showNotification(const char*);
IMP int getPadState(VhPad*); IMP uint32_t getHookVersion(void); IMP int modLog(const char*);
IMP void* CreateFileA(const char*, uint32_t, uint32_t, void*, uint32_t, uint32_t, void*); IMP int WriteFile(void*, const void*, uint32_t, uint32_t*, void*);
IMP int ReadFile(void*, void*, uint32_t, uint32_t*, void*); IMP int CloseHandle(void*); IMP uint64_t GetTickCount64(void); IMP uint32_t GetModuleFileNameA(void*, char*, uint32_t); IMP uint32_t GetLastError(void);

void* memset(void* d, int c, size_t n) { volatile unsigned char* p = d; while (n--) *p++ = (unsigned char)c; return d; }
void* memcpy(void* d, const void* s, size_t n) { volatile unsigned char* p = d; const unsigned char* q = s; while (n--) *p++ = *q++; return d; }
static char* put(char* p, const char* s) { while (*s) *p++ = *s++; *p = 0; return p; }
static char* num(char* p, int64_t v) { char b[24]; int n = 0; if (v < 0) *p++ = '-', v = -v; do b[n++] = (char)('0' + v % 10); while (v /= 10); while (n) *p++ = b[--n]; *p = 0; return p; }
static char* hex(char* p, uint64_t v) { int s = 60; while (s && !(v >> s & 15)) s -= 4; for (; s >= 0; s -= 4) *p++ = "0123456789abcdef"[v >> s & 15]; *p = 0; return p; }

static void* g_me;
static char g_dir[260], g_note[96];
static volatile int g_second;

static void files(void) { // writes a file beside the mod, reads it again
    char path[280], b[96]; uint32_t n = 0; char* p = put(path, g_dir); put(p, "good_test.txt");
    void* f = CreateFileA(path, 0x40000000, 0, 0, 2, 0x80, 0);
    if (f == (void*)-1) { p = put(b, "file: cannot write, error "); num(p, GetLastError()); modLog(b); put(g_note, b); return; }
    static const char kText[] = "written by good_test.asi";
    WriteFile(f, kText, sizeof kText - 1, &n, 0); CloseHandle(f);
    char back[64] = {0}; uint32_t m = 0; f = CreateFileA(path, 0x80000000, 1, 0, 3, 0x80, 0);
    if (f != (void*)-1) ReadFile(f, back, sizeof back - 1, &m, 0), CloseHandle(f);
    int same = m == n && n == sizeof kText - 1; for (uint32_t i = 0; same && i < m; i++) same = back[i] == kText[i];
    put(g_note, same ? "file: written and read back" : "file: read back WRONG"); modLog(g_note); p = 0;
}

static void second(void) { for (;;) { g_second++; scriptWait(100); } }

static void script(void) {
    char b[200], *p; uint64_t t0 = GetTickCount64(), next = 0; uint32_t frames = 0;
    modLog("script started"); showNotification("good_test: the mod runs"); files();
    for (;;) {
        frames++;
        nativeInit(0x6471F11FF69D8A77ull); // PLAYER_PED_ID: an Entity in two cells
        uint64_t* r = nativeCall(); uint64_t ped[2] = {r ? r[0] : 0, r ? r[1] : 0};
        VhPad pad; memset(&pad, 0, sizeof pad); const int have = getPadState(&pad); const uint64_t now = GetTickCount64();
        drawRect(0.02f, 0.10f, 0.27f, 0.215f, 0x101018d0); drawRect(0.02f, 0.10f, 0.27f, 0.004f, 0x4aa3ffff);
        drawText("GoodLoader: good_test.asi", 0.03f, 0.112f, 0.028f, 0xffffffff, 0);
        p = put(b, "frames "); p = num(p, frames); p = put(p, ", seconds "); num(p, (int64_t)(now - t0) / 1000); drawText(b, 0.03f, 0.150f, 0.022f, 0xd0d8ffff, 0);
        p = put(b, "player "); hex(p, ped[0]); drawText(b, 0.03f, 0.178f, 0.022f, 0xd0d8ffff, 0);
        p = put(b, have ? "pad " : "no pad "); hex(p, pad.buttons); drawText(b, 0.03f, 0.206f, 0.022f, 0xd0d8ffff, 0);
        p = put(b, "second script "); num(p, g_second); drawText(b, 0.03f, 0.234f, 0.022f, 0xd0d8ffff, 0);
        drawText(g_note, 0.03f, 0.262f, 0.022f, 0xd0d8ffff, 0);
        if (now >= next) { next = now + 5000; p = put(b, "alive: frames "); p = num(p, frames); p = put(p, ", second script "); p = num(p, g_second); p = put(p, ", player "); p = hex(p, ped[0]); p = put(p, ", pad "); hex(p, pad.buttons); modLog(b); b[0] = 0; }
        scriptWait(0);
    }
}

__declspec(dllexport) int DllMain(void* module, uint32_t reason, void* unused) {
    (void)unused;
    if (reason == 1) {
        g_me = module; uint32_t n = GetModuleFileNameA(module, g_dir, sizeof g_dir); while (n && g_dir[n - 1] != '\\' && g_dir[n - 1] != '/') n--; g_dir[n] = 0;
        scriptRegister(module, script); scriptRegisterAdditionalThread(module, second);
    } else if (reason == 0) scriptUnregister(module);
    return 1;
}
