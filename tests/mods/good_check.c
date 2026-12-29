// good_check.asi: calls ViceHook's functions one after the other and writes down what came of each. For a test console.
// What is right is what ViceHook's documentation says (ref/vicehook/sdk/inc/main.h, docs/wiki), looked at the way its own test plug-in does it. good_check.ini beside it chooses the steps; good_check.log:
//   STEP <n> <name>: start        no second line = this step closed the game. The next start leaves it out by itself (crashed= in the .ini)
//   STEP <n> <name>: PASS | FAIL <what came, what was expected> | REFUSED <the answer> | SKIP <why>
//   RESULT <p> pass, <f> fail, <r> refused, <s> skipped, crashed before: <the steps left out for that>
// Every step puts back what it changes and looks whether it is back. Pictures stand in the lower right corner for 4 s; good_check\step_<n>.png is a screenshot of each.
// Build: ./build.sh. On the Mac, without a game: tests/run.sh good_check
#include <stdarg.h>
#include <stddef.h>
#include "main.h"

int _fltused = 0;
const void* const kTypeInfo[3] __asm__("??_7type_info@@6B@") = {0}; // what good_check_cxx.cpp needs of Microsoft's library
extern int good_check_throw(void);

#define WIN __declspec(dllimport)
#define NO_FILE ((HANDLE)(intptr_t)-1)
enum { kNew = 1, kAlways, kExisting, kNormal = 0x80, kTimeout = 258 };
#define READS 0x80000000u
#define WRITES 0x40000000u
typedef struct { DWORD attributes, times[6], size_high, size_low, reserved[2]; char name[260], shorter[14]; } Found;
WIN HANDLE CreateFileA(const char*, DWORD, DWORD, void*, DWORD, DWORD, HANDLE); WIN BOOL ReadFile(HANDLE, void*, DWORD, DWORD*, void*); WIN BOOL WriteFile(HANDLE, const void*, DWORD, DWORD*, void*);
WIN BOOL SetFilePointerEx(HANDLE, int64_t, int64_t*, DWORD); WIN BOOL GetFileSizeEx(HANDLE, int64_t*); WIN BOOL CloseHandle(HANDLE); WIN BOOL DeleteFileA(const char*); WIN DWORD GetFileAttributesA(const char*);
WIN BOOL CreateDirectoryA(const char*, void*); WIN BOOL RemoveDirectoryA(const char*); WIN HANDLE FindFirstFileA(const char*, Found*); WIN BOOL FindNextFileA(HANDLE, Found*); WIN BOOL FindClose(HANDLE);
WIN BOOL WritePrivateProfileStringA(const char*, const char*, const char*, const char*); WIN DWORD GetPrivateProfileStringA(const char*, const char*, const char*, char*, DWORD, const char*); WIN UINT GetPrivateProfileIntA(const char*, const char*, int, const char*);
WIN HANDLE CreateThread(void*, size_t, DWORD (*)(void*), void*, DWORD, DWORD*); WIN DWORD WaitForSingleObject(HANDLE, DWORD); WIN BOOL GetExitCodeThread(HANDLE, DWORD*); WIN void Sleep(DWORD);
WIN HANDLE CreateEventA(void*, BOOL, BOOL, const char*); WIN BOOL SetEvent(HANDLE); WIN HANDLE CreateMutexA(void*, BOOL, const char*); WIN BOOL ReleaseMutex(HANDLE);
WIN BOOL CreateProcessA(const char*, char*, void*, void*, BOOL, DWORD, void*, const char*, void*, void*); WIN DWORD GetLastError(void); WIN uint64_t GetTickCount64(void); WIN DWORD GetModuleFileNameA(HMODULE, char*, DWORD);
WIN HANDLE GetProcessHeap(void); WIN void* HeapAlloc(HANDLE, DWORD, size_t); WIN BOOL HeapFree(HANDLE, DWORD, void*);
WIN int WSAStartup(WORD, void*); WIN uint64_t socket(int, int, int); WIN int WSAGetLastError(void); WIN int WSACleanup(void);
WIN int GdiplusStartup(uint64_t*, const void*, void*); WIN void GdiplusShutdown(uint64_t); WIN int GdipLoadImageFromFile(const wchar_t*, void**); WIN int GdipGetImageWidth(void*, UINT*); WIN int GdipGetImageHeight(void*, UINT*);
WIN int GdipCreateBitmapFromScan0(int, int, int, int, void*, void**); WIN int GdipGetImageGraphicsContext(void*, void**); WIN int GdipDeleteGraphics(void*); WIN int GdipDisposeImage(void*);
WIN int GdipDrawImageRectRect(void*, void*, float, float, float, float, float, float, float, float, int, void*, void*, void*);

void* memset(void* d, int c, size_t n) { volatile unsigned char* p = d; while (n--) *p++ = (unsigned char)c; return d; }
void* memcpy(void* d, const void* s, size_t n) { volatile unsigned char* p = d; const unsigned char* q = s; while (n--) *p++ = *q++; return d; }

// ---- texts

static int length(const char* s) { int n = 0; while (s[n]) n++; return n; }
static int same(const char* a, const char* b) { while (*a && *a == *b) a++, b++; return *a == *b; }
static int alike(const void* a, const void* b, size_t n) { const unsigned char *p = a, *q = b; while (n && *p == *q) p++, q++, n--; return !n; }
static const char* find(const char* in, const char* what) {
    for (; *in; in++) { int i = 0; while (what[i] && in[i] == what[i]) i++; if (!what[i]) return in; }
    return 0;
}
static int digit(char c) { return c >= '0' && c <= '9'; }
static int number(const char** s) { int v = 0; while (digit(**s) && v < 100000) v = v * 10 + *(*s)++ - '0'; return v; }
static uint32_t joaat(const char* s) {
    uint32_t h = 0;
    for (; *s; s++) h += (unsigned char)(*s >= 'A' && *s <= 'Z' ? *s + 32 : *s), h += h << 10, h ^= h >> 6;
    return h += h << 3, h ^= h >> 11, h + (h << 15);
}
static char* put_number(char* p, const char* end, uint64_t v, unsigned base, int width, char fill) {
    char b[32]; int n = 0;
    do b[n++] = "0123456789abcdef"[v % base]; while ((v /= base) && n < 31);
    for (; width > n && p < end; width--) *p++ = fill;
    while (n && p < end) *p++ = b[--n];
    return p;
}
// What printf does, as far as it is used here: %s %c %d %u %x, ll, a width, zeros in front, %.2f
__attribute__((format(printf, 3, 0))) static void print_to(char* out, int room, const char* f, va_list a) {
    char *p = out, *const end = out + room - 1;
    for (; *f && p < end; f++) {
        if (*f != '%') { *p++ = *f; continue; }
        int width = 0, decimals = 0, wide = 0;
        const char fill = *++f == '0' ? '0' : ' ';
        for (; digit(*f); f++) width = width * 10 + *f - '0';
        if (*f == '.') for (f++; digit(*f); f++) decimals = decimals * 10 + *f - '0';
        for (; *f == 'l'; f++) wide++;
        if (*f == 's') { for (const char* s = va_arg(a, const char*); s && *s && p < end;) *p++ = *s++; }
        else if (*f == 'c') *p++ = (char)va_arg(a, int);
        else if (*f == 'd') { const int64_t v = wide > 1 ? va_arg(a, int64_t) : va_arg(a, int); if (v < 0) *p++ = '-'; p = put_number(p, end, v < 0 ? 0 - (uint64_t)v : (uint64_t)v, 10, width, fill); }
        else if (*f == 'u' || *f == 'x') p = put_number(p, end, wide > 1 ? va_arg(a, uint64_t) : va_arg(a, uint32_t), *f == 'x' ? 16 : 10, width, fill);
        else if (*f == 'f') {
            double d = va_arg(a, double), k = 1;
            if (d < 0) *p++ = '-', d = -d;
            if (!(d < 1e15)) { for (const char* s = d == d ? "inf" : "nan"; *s && p < end;) *p++ = *s++; continue; }
            for (int i = 0; i < decimals; i++) k *= 10;
            const uint64_t v = (uint64_t)(d * k + 0.5);
            p = put_number(p, end, v / (uint64_t)k, 10, 0, ' ');
            if (decimals && p < end) *p++ = '.', p = put_number(p, end, v % (uint64_t)k, 10, decimals, '0');
        } else *p++ = *f;
    }
    *p = 0;
}
__attribute__((format(printf, 3, 4))) static char* print(char* out, int room, const char* f, ...) { va_list a; va_start(a, f), print_to(out, room, f, a), va_end(a); return out; }
__attribute__((format(printf, 1, 2))) static void say(const char* f, ...) { static char line[900]; va_list a; va_start(a, f), print_to(line, sizeof line, f, a), va_end(a), modLog(line), line[0] = 0; }

// ---- the run

enum { PASS, FAIL, REFUSED, SKIP, KINDS };
static const char* const kKinds[KINDS] = {"PASS", "FAIL", "REFUSED", "SKIP"};
enum { kWindows = 1, kChanges = 2, kNamed = 4 }; // of a step: no function of ViceHook's; touches money, items, weapons, body or a car; runs only when its number stands alone in steps=
typedef struct { const char* name; int (*run)(void); int is; } Step; // name: the functions it is about
static char g_stem[280], g_home[290], g_line[160], g_came[700], g_steps[300], g_crashed[200];
static int g_step, g_from, g_patience, g_left, g_changes, g_keep, g_screens = 1; // g_screens: screenshots of the picture steps; not when taking one has closed the game
static void (*g_draw)(void); // what the running step shows

__attribute__((format(printf, 2, 3))) static int end_with(int kind, const char* f, ...) { va_list a; va_start(a, f), print_to(g_came, sizeof g_came, f, a), va_end(a); return kind; }
#define PASSED(...) return end_with(PASS, __VA_ARGS__)
#define FAILED(...) return end_with(FAIL, __VA_ARGS__)
#define REFUSES(...) return end_with(REFUSED, __VA_ARGS__)
#define SKIPS(...) return end_with(SKIP, __VA_ARGS__)
#define NEED(ok, ...) do { if (!(ok)) return end_with(FAIL, __VA_ARGS__); } while (0)

static int frame(void) { // the ms it took; a game that stands still (the pause menu) uses up nobody's patience
    static uint64_t last;
    if (g_line[0]) drawText(g_line, 0.5f, 0.972f, 0.018f, 0xffffffd0, 1);
    if (g_draw) g_draw();
    scriptWait(0);
    const uint64_t now = GetTickCount64(), took = now - last;
    return last = now, took < 100 ? (int)took : 100;
}
static void rest(int ms) { while (ms > 0) ms -= frame(); }
#define UNTIL(ready) for (; !(ready) && g_left > 0; g_left -= frame())
#define UNTIL_BACK(ready) for (int left = g_patience; !(ready) && left > 0; left -= frame()) // for what a step puts back: however long the rest took

static void* take(size_t n) { return HeapAlloc(GetProcessHeap(), 8, n); }
static void give(void* p) { if (p) HeapFree(GetProcessHeap(), 0, p); }
static uint64_t* native(uint64_t id, const uint64_t* cells, size_t n) { nativeInit(id); for (size_t i = 0; i < n; i++) nativePush64(cells[i]); return nativeCall(); }
#define NATIVE(id, ...) native(id, (const uint64_t[]){__VA_ARGS__}, sizeof((const uint64_t[]){__VA_ARGS__}) / 8)
#define P(x) ((uint64_t)(uintptr_t)(x))
static Ped me(void) { const uint64_t* const r = native(0x6471F11FF69D8A77ull, 0, 0); return (Ped){r[0], r[1]}; } // PLAYER_PED_ID
static int no_one(Entity e) { return !e.a && !e.b; }
static Vector3 where(Entity e) { Vector3 v; memcpy(&v, NATIVE(0x6C660BB25792A0F9ull, e.a, e.b, 0), sizeof v); return v; } // GET_ENTITY_COORDS
static Vehicle own_car(void) { const Ped p = me(); const uint64_t* const r = NATIVE(0xE5D157829F6B52FEull, p.a, p.b, 0); return (Vehicle){r[0], r[1]}; } // GET_VEHICLE_PED_IS_USING
static int on_foot(void) { return no_one(own_car()); }
static int cars(Vehicle* out, int cap) { // the one the player sits in, then the nearest ones; none of them is ours, so none is ever deleted
    const Vehicle own = own_car();
    const Vector3 at = where(me());
    Entity near[8];
    int n = 0, all = worldGetNear(VH_WORLD_VEHICLES, &at, 60, near, 8);
    if (!no_one(own)) out[n++] = own;
    for (int i = 0; i < all && i < 8 && n < cap; i++) if (near[i].a != own.a || near[i].b != own.b) out[n++] = near[i];
    return n;
}
static int asked(int (*ready)(void), const char* please) { // whoever holds the pad has a minute for what a step needs
    char line[sizeof g_line];
    print(line, sizeof line, "%s", g_line), print(g_line, sizeof g_line, "good_check %d: please %s", g_step, please);
    for (int left = 60000; !ready() && left > 0;) left -= frame();
    return print(g_line, sizeof g_line, "%s", line), ready();
}
#define ON_FOOT if (!asked(on_foot, "get out of the car")) SKIPS("the player sits in a car")
#define WITH_CAR Vehicle car; if (!cars(&car, 1)) SKIPS("no car within 60 m")

// ---- files

static const char* file(const char* name) { static char path[2][300]; static int turn; return turn ^= 1, print(path[turn], 300, "%s%s", g_home, name); } // one of ours; good until the call after the next
static int save(const char* path, DWORD how, const void* data, int n) { // how much was written, -1: it does not open
    DWORD done = 0;
    const HANDLE f = CreateFileA(path, WRITES, 0, 0, how, kNormal, 0);
    if (f == NO_FILE) return -1;
    if (n) WriteFile(f, data, (DWORD)n, &done, 0);
    return CloseHandle(f), (int)done;
}
static int load(const char* path, void* out, int room) { // how much was read, -1: it does not open
    DWORD done = 0;
    const HANDLE f = CreateFileA(path, READS, 1, 0, kExisting, kNormal, 0);
    if (f == NO_FILE) return -1;
    ReadFile(f, out, (DWORD)room, &done, 0);
    return CloseHandle(f), (int)done;
}
static int64_t size_of(const char* path) { int64_t n = -1; const HANDLE f = CreateFileA(path, READS, 1, 0, kExisting, kNormal, 0); if (f != NO_FILE) GetFileSizeEx(f, &n), CloseHandle(f); return n; }
static uint8_t g_text[8192], g_back[8192];
static void pattern(int n, int seed) { for (int i = 0; i < n; i++) g_text[i] = (uint8_t)(i * 7 + i / 256 + seed); }
static int holds(const char* path, int n) { return load(path, g_back, sizeof g_back) == n && alike(g_back, g_text, (size_t)n); }

static int file_created(void) {
    const char* const f = file("file.bin");
    DeleteFileA(f), pattern(5000, 1);
    const int wrote = save(f, kNew, g_text, 5000), whole = holds(f, 5000), again = save(f, kNew, g_text, 1);
    const DWORD error = GetLastError();
    NEED(wrote == 5000 && whole, "%d of 5000 bytes written, read back %s", wrote, whole ? "right" : "wrong");
    NEED(again == -1 && error == 80, "CREATE_NEW over it: %d, error %lu came; refused with error 80 expected", again, error);
    PASSED("5000 bytes written and read back");
}
static int file_emptied(void) { // what a mod does with its file of the last session
    const char* const f = file("file.bin");
    pattern(5000, 2), save(f, kAlways, g_text, 5000);
    const HANDLE h = CreateFileA(f, WRITES, 0, 0, kAlways, kNormal, 0);
    const DWORD error = GetLastError();
    int64_t size = -1;
    if (h != NO_FILE) GetFileSizeEx(h, &size), CloseHandle(h);
    NEED(h != NO_FILE && error == 183 && !size, "error %lu and %lld bytes came, error 183 and 0 bytes expected", error, size);
    pattern(40, 3);
    NEED(save(f, kExisting, g_text, 40) == 40 && holds(f, 40), "what was written into the emptied file is not in it");
    PASSED("0 bytes left, and it takes a new text");
}
static int file_overwritten(void) {
    const char* const f = file("file.bin");
    DWORD done = 0;
    pattern(5000, 4), save(f, kAlways, g_text, 5000), pattern(300, 5);
    NEED(save(f, kAlways, g_text, 300) == 300 && holds(f, 300), "a shorter text over a longer one came back wrong");
    const HANDLE h = CreateFileA(f, WRITES, 0, 0, kExisting, kNormal, 0);
    SetFilePointerEx(h, 100, 0, 0), memset(g_text + 100, 0x55, 50), WriteFile(h, g_text + 100, 50, &done, 0), CloseHandle(h);
    NEED(done == 50 && holds(f, 300), "50 bytes in the middle: %lu written, the file is wrong now", done);
    pattern(7000, 6);
    NEED(save(f, kAlways, g_text, 7000) == 7000 && holds(f, 7000), "a longer text over a shorter one came back wrong");
    PASSED("shorter, in the middle, longer");
}
static int file_deleted(void) {
    const char* const f = file("file.bin");
    save(f, kAlways, "x", 1);
    const BOOL first = DeleteFileA(f);
    const DWORD left = GetFileAttributesA(f);
    const BOOL second = DeleteFileA(f);
    const DWORD error = GetLastError();
    NEED(first && left == 0xffffffffu && !second && error == 2, "deleted %d, attributes then %lx, again %d with error %lu came; 1, ffffffff, 0, 2 expected", first, left, second, error);
    PASSED("gone, a second time gives error 2");
}
static int folder_listed(void) {
    static const char* const kNames[3] = {"list\\one.txt", "list\\two.txt", "list\\three.dat"};
    Found f;
    int texts = 0, bytes = 0;
    CreateDirectoryA(file("list"), 0);
    for (int i = 0; i < 3; i++) save(file(kNames[i]), kAlways, "abcdef", i + 1);
    const HANDLE h = FindFirstFileA(file("list\\*.txt"), &f);
    if (h != NO_FILE) do texts++, bytes += (int)f.size_low; while (FindNextFileA(h, &f));
    const DWORD error = GetLastError();
    const BOOL closed = FindClose(h);
    for (int i = 0; i < 3; i++) DeleteFileA(file(kNames[i]));
    const BOOL gone = RemoveDirectoryA(file("list"));
    NEED(texts == 2 && bytes == 3 && error == 18 && closed, "%d files with %d bytes, error %lu came; 2 with 3 bytes and error 18 expected", texts, bytes, error);
    NEED(gone && GetFileAttributesA(file("list")) == 0xffffffffu, "the empty folder stays, it should be gone");
    PASSED("2 of 3 files by *.txt, then the folder is taken away");
}
static int ini_kept(void) {
    const char* const f = file("test.ini");
    char t[40] = "";
    DeleteFileA(f);
    const BOOL a = WritePrivateProfileStringA("one", "word", "hello there", f), b = WritePrivateProfileStringA("two", "count", "42", f), c = WritePrivateProfileStringA("one", "word", "changed", f);
    const DWORD n = GetPrivateProfileStringA("ONE", "WORD", "none", t, sizeof t, f);
    const UINT count = GetPrivateProfileIntA("two", "count", 7, f), absent = GetPrivateProfileIntA("two", "nothing", 7, f);
    NEED(a && b && c && n == 7 && same(t, "changed") && count == 42 && absent == 7, "written %d %d %d, read \"%s\", %u, %u; \"changed\", 42 and 7 expected", a, b, c, t, count, absent);
    WritePrivateProfileStringA("one", "word", 0, f);
    NEED(GetPrivateProfileStringA("one", "word", "gone", t, sizeof t, f) == 4 && same(t, "gone"), "a line taken out still reads \"%s\"", t);
    DeleteFileA(f);
    PASSED("two sections, one line changed, one taken out");
}

static volatile int g_ran;
static DWORD g_tried, g_got;
static DWORD ends(void* with) { Sleep(30), g_ran = (int)(intptr_t)with; return 77; }
static DWORD sets(void* event) { Sleep(50), SetEvent(event); return 0; }
static DWORD takes(void* mutex) { g_tried = WaitForSingleObject(mutex, 20), g_got = WaitForSingleObject(mutex, 5000); if (!g_got) ReleaseMutex(mutex); return 0; }
static int thread_ends(void) {
    DWORD code = 0;
    g_ran = 0;
    const HANDLE t = CreateThread(0, 0, ends, (void*)5, 0, 0);
    NEED(t, "no thread, error %lu", GetLastError());
    const DWORD waited = WaitForSingleObject(t, 5000);
    GetExitCodeThread(t, &code), CloseHandle(t);
    NEED(!waited && code == 77 && g_ran == 5, "wait %lu, exit code %lu, its value %d came; 0, 77, 5 expected", waited, code, g_ran);
    PASSED("it ran and ended with 77");
}
static int event_set(void) {
    const HANDLE e = CreateEventA(0, 0, 0, 0);
    const DWORD before = WaitForSingleObject(e, 0);
    const HANDLE t = CreateThread(0, 0, sets, e, 0, 0);
    const DWORD set = WaitForSingleObject(e, 5000), after = WaitForSingleObject(e, 0);
    WaitForSingleObject(t, 5000), CloseHandle(t), CloseHandle(e);
    NEED(e && before == kTimeout && !set && after == kTimeout, "waits: %lu, %lu, %lu came; 258, 0, 258 expected", before, set, after);
    PASSED("set by a thread, and it goes back by itself");
}
static int mutex_held(void) {
    const HANDLE m = CreateMutexA(0, 1, 0);
    g_tried = g_got = 99;
    const HANDLE t = CreateThread(0, 0, takes, m, 0, 0);
    Sleep(100);
    const BOOL let_go = ReleaseMutex(m);
    WaitForSingleObject(t, 5000);
    const BOOL again = ReleaseMutex(m);
    CloseHandle(t), CloseHandle(m);
    NEED(m && g_tried == kTimeout && let_go && !g_got && !again, "a thread waits: %lu, then %lu; let go %d, again %d came; 258, 0, 1, 0 expected", g_tried, g_got, let_go, again);
    PASSED("a thread waits for it and gets it");
}
static int process_refused(void) {
    uint64_t start[13] = {104}, made[3] = {1, 1, 1};
    char line[] = "notepad.exe";
    const BOOL ok = CreateProcessA(0, line, 0, 0, 0, 0, 0, 0, start, made);
    const DWORD error = GetLastError();
    NEED(!ok && error == 5, "%d, error %lu came; 0 and error 5 expected", ok, error);
    PASSED("access denied, as Windows says it");
}
static int socket_refused(void) {
    static uint64_t data[64];
    const int start = WSAStartup(0x202, data);
    const uint64_t s = socket(2, 1, 6);
    const int error = WSAGetLastError();
    WSACleanup();
    NEED(!start && s == ~0ull && error == 10013, "WSAStartup %d, socket %llx, error %d came; 0, ffffffffffffffff, 10013 expected", start, s, error);
    PASSED("the library starts, a socket is denied");
}
static int outside_refused(void) {
    static const char* const kPaths[3] = {"C:\\Windows\\good_check.txt", "D:\\good_check.txt", "..\\..\\..\\good_check.txt"};
    for (int i = 0; i < 3; i++) {
        const int wrote = save(kPaths[i], kAlways, "x", 1);
        const DWORD error = GetLastError();
        NEED(wrote == -1 && (error == 3 || error == 5), "%s: %d, error %lu came; refused with error 3 or 5 expected", kPaths[i], wrote, error);
    }
    PASSED("three places, no file");
}
static int exception_caught(void) {
    const int came = good_check_throw();
    NEED(came == 4103, "%d came, 4103 expected (41 caught, 3 objects cleaned up on the way)", came);
    PASSED("caught by its type, three objects cleaned up on the way");
}

// ---- ViceHook's own things

static int pad_kind(void) {
    int kind;
    UNTIL((kind = getPadKind()) != 0) {}
    NEED(kind == VH_PAD_PLAYSTATION, "%d came, 2 (PlayStation) expected", kind);
    PASSED("PlayStation");
}
static int mouse_state(void) {
    VhMouse m = {.size = sizeof m, .x = 9, .y = 9, .inside = 9};
    if (!getMouseState(&m)) { NEED(!m.x && !m.y && !m.inside, "FALSE with x %.2f, y %.2f, inside %d; zeros expected", (double)m.x, (double)m.y, m.inside); REFUSES("FALSE: the game's window is not in front"); }
    NEED(m.x >= 0 && m.x <= 1 && m.y >= 0 && m.y <= 1, "x %.2f, y %.2f came, 0 to 1 expected", (double)m.x, (double)m.y);
    PASSED("x %.2f, y %.2f, inside %d, buttons %u, wheel %d", (double)m.x, (double)m.y, m.inside, m.buttons, m.wheel);
}
static int hook_keys(void) {
    enum { kF23 = 0x86, kMouse = 1, kPadA = 0xC3 };
    const int console = getHookKey(VH_KEY_CONSOLE), reload = getHookKey(VH_KEY_RELOAD), none = getHookKey(VH_KEY_COUNT);
    const BOOL set = setHookKey(VH_KEY_RELOAD, kF23);
    const int now = getHookKey(VH_KEY_RELOAD);
    const BOOL taken = setHookKey(VH_KEY_CONSOLE, kF23), mouse = setHookKey(VH_KEY_RELOAD, kMouse), pad = setHookKey(VH_KEY_RELOAD, kPadA), back = setHookKey(VH_KEY_RELOAD, reload);
    if (taken) setHookKey(VH_KEY_CONSOLE, console);
    NEED(console >= 0 && reload >= 0 && none == -1, "the keys are %d, %d, a third one %d; the third -1 expected", console, reload, none);
    NEED(set && now == kF23, "set %d, then the key is %d; 1 and 134 expected", set, now);
    NEED(!taken && !mouse && !pad, "the other one's key %d, a mouse button %d, a pad button %d taken; none expected", taken, mouse, pad);
    NEED(back && getHookKey(VH_KEY_RELOAD) == reload, "put back %d, the key is %d, %d expected", back, getHookKey(VH_KEY_RELOAD), reload);
    PASSED("console %d, reload %d; F23 set and put back", console, reload);
}
static int plugin_time(void) {
    char name[100], own[100];
    int mine = -1, last = 0;
    for (int i = 0; g_stem[i]; i++) if (g_stem[i] == '\\') last = i + 1;
    print(own, sizeof own, "%s.asi", g_stem + last);
    for (int i = 0; i < getPluginCount(); i++) if (getPluginInfo(i, name, sizeof name, 0) > 0 && joaat(name) == joaat(own)) mine = i;
    NEED(mine >= 0, "%s is not among the %d plug-ins", own, getPluginCount());
    rest(2500);
    float most = -1;
    const float ms = getPluginTime(mine, &most), none = getPluginTime(9999, 0);
    NEED(ms > 0 && ms < 100 && most > 0 && none == -1, "%.4f ms, most %.4f, one that is not there %.1f came; two small numbers and -1 expected", (double)ms, (double)most, (double)none);
    PASSED("%.4f ms a frame, at most %.4f", (double)ms, (double)most);
}
static int perf_log(void) {
    setPerfLog(TRUE), rest(10300), setPerfLog(FALSE);
    PASSED("on for 10 s; it answers nothing, the loader's log has \"perf: on\", a line with times and \"perf: off\"");
}
static int support_bundle(void) {
    char path[300] = "";
    uint8_t head[4] = {0};
    const BOOL ok = supportBundle(path, sizeof path);
    if (!ok) REFUSES("FALSE, path \"%s\"", path);
    const int64_t size = size_of(path);
    load(path, head, 4);
    NEED(size > 500 && alike(head, "PK\3\4", 4), "%s: %lld bytes, begins %02x %02x %02x %02x; a zip file expected", path, size, head[0], head[1], head[2], head[3]);
    PASSED("%s, %lld bytes", path, size);
}
static int updates(void) { // the answer is the player's alone: updatesAnswer is not called
    static VhUpdate list[8];
    int requests = -1;
    const int answer = updatesState(), status = updatesStatus(&requests);
    NEED(answer >= -1 && answer <= 1 && status >= 0 && status <= 2, "state %d, status %d came", answer, status);
    if (answer != 1) {
        const BOOL asked = updatesCheck();
        updatesStatus(&requests);
        NEED(!asked && !requests, "without a yes updatesCheck says %d and %d requests went out; 0 and 0 expected", asked, requests);
        PASSED("the player has not said yes (%d): nothing is asked for", answer);
    }
    const BOOL asked = updatesCheck();
    UNTIL(updatesStatus(&requests) == 2) {}
    const int n = updatesList(list, 8);
    NEED(updatesStatus(0) == 2, "no answer, status %d", updatesStatus(0));
    NEED(n >= 1 && same(list[0].name, "ViceHook"), "%d entries, the first \"%s\"; ViceHook expected", n, list[0].name);
    PASSED("check %d, %d requests, %d entries, ViceHook %s, answered %d", asked, requests, n, list[0].current, list[0].answered);
}

// ---- texts and rows of the game's menus

static int label_new(void) {
    static char longest[513];
    static const char kText[] = "good_check \xC5\x82\xC3\xB3\xC5\xBC";
    char t[600] = "";
    const uint32_t label = joaat("good_check_label");
    const BOOL set = textLabelSet(label, kText);
    if (!set) REFUSES("textLabelSet FALSE");
    const int n = textLabelGet(label, t, sizeof t), right = same(t, kText);
    memset(longest, 'a', 512);
    const BOOL too_long = textLabelSet(label, longest);
    longest[511] = 0;
    const BOOL fits = textLabelSet(label, longest);
    const int longer = textLabelGet(label, t, sizeof t);
    textLabelClear(label);
    const int after = textLabelGet(label, t, sizeof t);
    NEED(right && n == (int)sizeof kText - 1, "%d bytes came back, %d expected", n, (int)sizeof kText - 1);
    NEED(!too_long && fits && longer == 511, "512 bytes taken %d, 511 bytes taken %d and %d came back; 0, 1, 511 expected", too_long, fits, longer);
    NEED(!after, "after textLabelClear %d bytes are still there", after);
    PASSED("set, read, changed, cleared");
}
static int label_theirs(void) {
    char was[300] = "", now[300] = "", back[300] = "";
    const uint32_t some[3] = {joaat("CT_CONTACTS"), 0x01B42DD9, 0x63701876}; // the documentation's own example, and two weapons: the game loads its texts in parts
    int i = 0;
    while (i < 3 && textLabelGet(some[i], was, sizeof was) <= 0) i++;
    NEED(i < 3, "the game has no text for CT_CONTACTS and two of its weapons, one expected");
    const uint32_t label = some[i];
    const BOOL set = textLabelSet(label, "good_check");
    textLabelGet(label, now, sizeof now), textLabelClear(label), textLabelGet(label, back, sizeof back);
    if (!set) REFUSES("textLabelSet FALSE for a label of the game");
    NEED(same(now, "good_check") && same(back, was), "\"%s\" was set and \"%s\" came back, the game's own is \"%s\"", now, back, was);
    PASSED("\"%s\" changed and given back", was);
}
static volatile int g_picked;
static void picked(int id, void* what) { say("the row \"good_check\" was picked (%s, id %d)", (const char*)what, id), g_picked++; }
static char* letters(int n) { static char s[200]; memset(s, 'a', (size_t)n), s[n] = 0; return s; }
static int pause_rows(void) {
    VhPauseRowInfo in = {0};
    const int id = pauseRowAdd("good_check", "This page belongs to the check mod.", picked, "pause menu");
    if (!id) REFUSES("pauseRowAdd 0");
    UNTIL(pauseRowInfo(id, &in) && in.ready) {}
    const BOOL info = pauseRowInfo(id, &in), pass = pauseRowPass(id, TRUE), no_pass = pauseRowPass(id, FALSE), strange = pauseRowPass(id + 1000, TRUE) || pauseRowPass(0, TRUE);
    const int empty = pauseRowAdd("", 0, 0, 0), too_long = pauseRowAdd(letters(128), 0, 0, 0), control = pauseRowAdd("a\nb", 0, 0, 0);
    const BOOL gone = pauseRowRemove(id), again = pauseRowRemove(id), left = pauseRowInfo(id, &in);
    const int kept = g_keep ? pauseRowAdd("good_check", "This page belongs to the check mod.", picked, "pause menu") : 0;
    NEED(info && !in.opened && !in.pageOpen, "info %d, picked %d times, page open %d; 1, 0, 0 expected", info, in.opened, in.pageOpen);
    NEED(in.ready, "the menu is not ready for rows (ready 0), 1 expected");
    NEED(pass && no_pass && !strange, "pauseRowPass on %d, off %d, a row that is not there %d; 1, 1, 0 expected", pass, no_pass, strange);
    NEED(!empty && !too_long && !control, "an empty label %d, one of 128 bytes %d, one with a line break %d taken; none expected", empty, too_long, control);
    NEED(gone && !again && !left, "removed %d, again %d, still known %d; 1, 0, 0 expected", gone, again, left);
    PASSED("row %d in and out%s", id, kept ? "; one \"good_check\" stays in the pause menu" : "");
}
static int settings_rows(void) {
    const int tab = settingsSectionAdd("good_check");
    if (!tab) REFUSES("settingsSectionAdd 0");
    const int row = settingsRowAdd(tab, "good_check", picked, "settings"), empty = settingsSectionAdd(""), too_long = settingsSectionAdd(letters(64));
    const int no_label = settingsRowAdd(tab, "", picked, 0), no_tab = settingsRowAdd(tab + 1000, "x", picked, 0);
    const BOOL out = settingsRowRemove(row), again = settingsRowRemove(row);
    const int second = settingsRowAdd(tab, "good_check", picked, "settings");
    const BOOL gone = settingsSectionRemove(tab), twice = settingsSectionRemove(tab), orphan = settingsRowRemove(second);
    int kept = g_keep ? settingsSectionAdd("good_check") : 0;
    if (kept) kept = settingsRowAdd(kept, "good_check", picked, "settings");
    NEED(row > 0 && second > 0, "settingsRowAdd %d, %d; two ids expected", row, second);
    NEED(!empty && !too_long && !no_label && !no_tab, "empty label %d, 64 bytes %d, a row without a label %d, one on no tab %d taken; none expected", empty, too_long, no_label, no_tab);
    NEED(out && !again && gone && !twice && !orphan, "row removed %d, again %d; tab removed %d, again %d, its row left %d; 1, 0, 1, 0, 0 expected", out, again, gone, twice, orphan);
    PASSED("tab %d with rows in and out%s", tab, kept ? "; one \"good_check\" stays in the settings" : "");
}

// ---- pictures

#define X0 0.80f
#define Y0 0.60f
#define WIDE 0.17f
#define HIGH 0.30f
#define IN_X (X0 + 0.08f * WIDE)
#define IN_Y (Y0 + 0.08f * HIGH)
#define IN_W (0.84f * WIDE)
#define IN_H (0.84f * HIGH)
enum { kSide = 64, kEdge = kSide * 8 / 100 + 1 };
typedef struct { uint32_t mean, ground; int unlike, rough; } Look; // of a part of a screenshot: mean colour, the colour of its edge, per mille of it that is unlike the edge, how much neighbours differ (tenths of a level)
static uint32_t g_seen[kSide * kSide];
static int level(uint32_t p, int s) { return (int)(p >> s & 255); }
static int apart(uint32_t a, uint32_t b) { int d = 0; for (int s = 0; s < 24; s += 8) { const int k = level(a, s) - level(b, s); d += k < 0 ? -k : k; } return d; }
static int look_at(const char* path, float x, float y, float w, float h, Look* out) {
    wchar_t name[300];
    UINT wide = 0, high = 0;
    uint64_t token = 0;
    void *image = 0, *small = 0, *to = 0;
    const struct { UINT version; void* debug; BOOL no_thread, no_codecs; } start = {1, 0, 0, 0};
    int i = -1;
    do i++, name[i] = (unsigned char)path[i]; while (path[i]);
    memset(g_seen, 0, sizeof g_seen);
    const int ok = !GdiplusStartup(&token, &start, 0) && !GdipLoadImageFromFile(name, &image) && !GdipGetImageWidth(image, &wide) && !GdipGetImageHeight(image, &high) &&
                   !GdipCreateBitmapFromScan0(kSide, kSide, kSide * 4, 0x26200A, g_seen, &small) && !GdipGetImageGraphicsContext(small, &to) &&
                   !GdipDrawImageRectRect(to, image, 0, 0, kSide, kSide, x * (float)wide, y * (float)high, w * (float)wide, h * (float)high, 2, 0, 0, 0);
    if (to) GdipDeleteGraphics(to);
    if (small) GdipDisposeImage(small);
    if (image) GdipDisposeImage(image);
    if (token) GdiplusShutdown(token);
    int64_t sum[3] = {0}, rough = 0;
    int unlike = 0, n = 0;
    out->ground = g_seen[2 * kSide + 2] & 0xffffff;
    for (int v = kEdge; v < kSide - kEdge; v++)
        for (int u = kEdge; u < kSide - kEdge; u++, n++) {
            const uint32_t p = g_seen[v * kSide + u];
            for (int c = 0; c < 3; c++) sum[c] += level(p, 8 * c);
            unlike += apart(p, out->ground) > 36, rough += apart(p, g_seen[v * kSide + u + 1]);
        }
    out->mean = (uint32_t)(sum[2] / n << 16 | sum[1] / n << 8 | sum[0] / n), out->unlike = unlike * 1000 / n, out->rough = (int)(rough * 10 / 3 / n);
    return ok;
}
static const char* picture_file(void) { char name[40]; return file(print(name, sizeof name, "step_%d.png", g_step)); }
// Shows something for 4 s and takes a screenshot of it meanwhile. 0: there is none
static int show(void (*draw)(void)) {
    const char* const path = picture_file();
    g_draw = draw, rest(2000); // letters and pictures are painted when they are asked for
    const int id = g_screens ? captureScreen(path, TRUE) : 0;
    int state = id ? 0 : -1;
    for (int shown = 0; shown < 2000 || (!state && shown < 2000 + g_patience);) {
        shown += frame();
        if (!state) state = captureScreenState(id);
    }
    return g_draw = 0, state == 1;
}
static int showed(void (*draw)(void), const char* what, int w, int h) { // the end of a step that shows a picture in the corner; W: 0 where there is no size to tell
    Look l;
    char size[40] = "";
    if (w) print(size, sizeof size, ", %d x %d", w, h);
    if (!show(draw) || !look_at(picture_file(), X0, Y0, WIDE, HIGH, &l)) PASSED("%s%s; no screenshot, so nobody looked whether it is empty", what, size);
    NEED(l.unlike >= 10, "%s%s: the corner of step_%d.png is empty (#%06x), a picture expected", what, size, g_step, l.mean);
    PASSED("%s%s, average colour #%06x, %d %% of the corner is picture, step_%d.png", what, size, l.mean, l.unlike / 10, g_step);
}
static void corner(void) { drawRect(X0, Y0, WIDE, HIGH, 0x283038ff); }
static int g_tex;
static void draw_tex(void) { corner(), drawImage(g_tex, IN_X, IN_Y, IN_W, 0, 1); }

static void draw_box(void) { drawRect(X0, Y0, WIDE, HIGH, 0xd040c0ff); }
static int captured(BOOL overlay) {
    Look l;
    const char* const path = picture_file();
    g_draw = draw_box, rest(300);
    const int id = captureScreen(path, overlay), no_folder = captureScreen("C:\\no_such_folder\\x.png", FALSE), no_png = captureScreen(file("x.txt"), FALSE);
    int state = 0;
    if (id) UNTIL((state = captureScreenState(id)) != 0) {}
    g_draw = 0;
    if (!id) REFUSES("captureScreen 0");
    NEED(state, "no answer");
    NEED(state == 1, "the state is %d, 1 expected", state);
    const int64_t size = size_of(path);
    NEED(size > 100000, "the file has %lld bytes, more than 100000 expected", size);
    NEED(!no_folder && !no_png && captureScreenState(id + 1000) == -1, "a folder that is not there %d, a name that is no .png %d, a strange id %d; 0, 0, -1 expected", no_folder, no_png, captureScreenState(id + 1000));
    if (!look_at(path, X0, Y0, WIDE, HIGH, &l)) PASSED("%lld bytes; the PNG could not be opened with GDI+", size);
    const int box = l.unlike < 10 && apart(l.mean, 0xd040c0) < 150;
    NEED(box == !!overlay, "the box a mod draws is %sin the picture (#%06x), the opposite expected", box ? "" : "not ", l.mean);
    PASSED("step_%d.png, %lld bytes, the drawing of mods is %sin it", g_step, size, overlay ? "" : "not ");
}
static int capture_game(void) { return captured(FALSE); }
static int capture_all(void) { return captured(TRUE); }

static uint32_t disc(int x, int y, int side) { // 0xAARRGGBB: a green square on a magenta disc, clear outside
    const int dx = 2 * x + 1 - side, dy = 2 * y + 1 - side, r = dx * dx + dy * dy;
    return r > side * side ? 0 : dx * dx < side * side / 9 && dy * dy < side * side / 9 ? 0xff20e040 : 0xffe020c0;
}
static int from_pixels(void) {
    static uint32_t px[96 * 96];
    int w = 0, h = 0, frames = 0, ms = -1;
    for (int i = 0; i < 64 * 64; i++) px[i] = 0xff808080;
    const int id = createTextureFromPixels(px, 64, 64), none = createTextureFromPixels(0, 64, 64), flat = createTextureFromPixels(px, 0, 64), huge = createTextureFromPixels(px, 8193, 1);
    if (id < 0) REFUSES("createTextureFromPixels %d", id);
    const BOOL first = getImageInfo(id, &w, &h, &frames, &ms);
    NEED(first && w == 64 && h == 64 && frames == 1 && !ms, "info %d: %d x %d, %d frames, %d ms; 64 x 64, 1, 0 expected", first, w, h, frames, ms);
    NEED(none == -1 && flat == -1 && huge == -1, "no pixels %d, a width of 0 %d, one of 8193 %d; -1 each expected", none, flat, huge);
    for (int i = 0; i < 96 * 96; i++) px[i] = disc(i % 96, i / 96, 96);
    const BOOL changed = setTexturePixels(id, px, 96, 96);
    getImageInfo(id, &w, &h, 0, 0);
    NEED(changed && w == 96 && h == 96, "new pixels taken %d, %d x %d now; 1 and 96 x 96 expected", changed, w, h);
    return g_tex = id, showed(draw_tex, "a green square on a magenta disc", w, h);
}
static uint8_t* big_end(uint8_t* p, uint32_t v) { for (int s = 24; s >= 0; s -= 8) *p++ = (uint8_t)(v >> s); return p; }
static uint8_t* chunk(uint8_t* p, const char* type, const uint8_t* data, uint32_t n) {
    uint32_t c = ~0u;
    uint8_t* const from = p = big_end(p, n);
    memcpy(p, type, 4), memcpy(p + 4, data, n), p += 4 + n;
    for (const uint8_t* b = from; b < p; b++) { c ^= *b; for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xEDB88320u & (0 - (c & 1))); }
    return big_end(p, ~c);
}
static int write_png(const char* path, int side) { // our disc as a PNG that is not packed
    const uint32_t row = 1 + (uint32_t)side * 4, raw = row * (uint32_t)side, packed = 2 + raw + (raw + 65534) / 65535 * 5 + 4;
    uint8_t head[13] = {0}, *const all = take(raw + 2 * (size_t)packed + 100);
    if (!all) return 0;
    uint8_t *z = all + raw, *const out = z + packed, *p = z;
    uint32_t a = 1, b = 0;
    for (uint32_t i = 0; i < raw; i++) {
        const int x = (int)(i % row) - 1;
        const uint32_t c = x < 0 ? 0 : disc(x / 4, (int)(i / row), side);
        all[i] = (uint8_t)(x < 0 ? 0 : x % 4 == 3 ? c >> 24 : c >> (16 - 8 * (x % 4))); // red, green, blue, opacity
        a = (a + all[i]) % 65521, b = (b + a) % 65521;
    }
    *p++ = 0x78, *p++ = 1;
    for (uint32_t at = 0; at < raw;) {
        const uint32_t n = raw - at < 65535 ? raw - at : 65535;
        *p++ = at + n == raw, *p++ = (uint8_t)n, *p++ = (uint8_t)(n >> 8), *p++ = (uint8_t)~n, *p++ = (uint8_t)(~n >> 8);
        memcpy(p, all + at, n), p += n, at += n;
    }
    p = big_end(p, b << 16 | a);
    big_end(big_end(head, (uint32_t)side), (uint32_t)side), head[8] = 8, head[9] = 6;
    memcpy(out, "\x89PNG\r\n\x1a\n", 8);
    uint8_t* const end = chunk(chunk(chunk(out + 8, "IHDR", head, 13), "IDAT", z, (uint32_t)(p - z)), "IEND", head, 0);
    const int ok = save(path, kAlways, out, (int)(end - out)) == end - out;
    return give(all), ok;
}
static int from_file(void) {
    int w = 0, h = 0;
    const char* const path = file("disc.png");
    NEED(write_png(path, 120), "%s could not be written", path);
    const int id = createTexture(path), again = createTexture(path), none = createTexture(file("no_such_picture.png"));
    if (id < 0) REFUSES("createTexture %d", id);
    const BOOL info = getImageInfo(id, &w, &h, 0, 0);
    NEED(again == id && none == -1, "the same path gives %d and %d, one that is not there %d; the same and -1 expected", id, again, none);
    NEED(info && w == 120 && h == 120, "info %d: %d x %d; 120 x 120 expected", info, w, h);
    return g_tex = id, showed(draw_tex, "our PNG", w, h);
}
static int game_picture(const char* name) { int id; UNTIL((id = createTexture(name)) != -2) {} return id; }
static int from_store(void) {
    int w = 0, h = 0;
    const int id = game_picture("game-picture:APP_ICON_CAMERA"), by_key = game_picture("game-picture:#c25d6a6b7ca1e49f"), none = game_picture("game-picture:good_check_no_such_picture"), card = game_picture("game-preview:i/c25d6a6b7ca1e49f");
    NEED(id != -2, "no answer");
    if (id < 0) REFUSES("%d for game-picture:APP_ICON_CAMERA", id);
    NEED(by_key >= 0 && card >= 0 && none == -1, "by its key %d, as a card %d, a name that is not there %d; two pictures and -1 expected", by_key, card, none);
    getImageInfo(id, &w, &h, 0, 0);
    return g_tex = id, showed(draw_tex, "the phone's camera icon", w, h);
}

static char* catalogue(const char* kind, int* n) { // the whole list, to be given back; 0: *n is 0 (no answer), below (refused) or the size of a list that did not come
    UNTIL((*n = catalogGet(kind, 0, 0)) != 0) {}
    char* const s = *n > 0 ? take((size_t)*n + 1) : 0;
    if (s && catalogGet(kind, s, *n + 1) == *n && !s[*n]) return s;
    return give(s), (char*)0;
}
static int listed(const char* kind, int least) {
    char why[300] = "", tight[2] = "x", name[80] = "";
    int n, entries = 0, named = 0;
    char* const s = catalogue(kind, &n);
    if (n < 0) { catalogGetError(why, sizeof why); REFUSES("-1: %s", why); }
    NEED(n, "no answer");
    NEED(s, "%d bytes were promised, the text did not come", n);
    const int whole = s[0] == '[' && s[n - 1] == ']', still = catalogGet(kind, tight, 2) == n && tight[0] == 'x', unknown = catalogGet("house", 0, 0);
    for (const char* p = s; (p = find(p, "{\"kind\":\"")); p++) entries++;
    for (const char* p = s; (p = find(p, "\"name\":\"")); p += 8)
        if (p[8] != '"' && !named++) for (int i = 0; i < 79 && p[8 + i] != '"'; i++) name[i] = p[8 + i], name[i + 1] = 0;
    give(s);
    NEED(whole && still && unknown == -1, "[ and ] around it %d, nothing written into too little room %d, an unknown kind %d; 1, 1, -1 expected", whole, still, unknown);
    NEED(entries >= least, "%d entries came, at least %d expected", entries, least);
    PASSED("%d entries, %d with a name (\"%s\"), %d KB", entries, named, name, n / 1024);
}
static int list_vehicles(void) { return listed("vehicle", 300); }
static int list_peds(void) { return listed("ped", 1000); }
static int list_weapons(void) { return listed("weapon", 100); }
static int list_clothes(void) { return listed("clothing", 500); }
static int thumb(const char* kind) { // the first key of the catalogue the game has a picture for
    char why[300] = "", key[20] = "", what[60];
    int n, id = -1, tried = 0, w = 0, h = 0;
    char* const s = catalogue(kind, &n);
    if (!s) SKIPS("no catalogue to take a key from (%d)", n);
    for (const char* p = s; id == -1 && (p = find(p, "\"key\":\"")); tried++) {
        int i = 0;
        for (p += 7; i < 16 && p[i] && p[i] != '"'; i++) key[i] = p[i];
        key[i] = 0;
        UNTIL((id = thumbGet(kind, key, 256)) != -2) {}
        if (tried % 20 == 19) frame();
    }
    thumbGetError(why, sizeof why), give(s);
    NEED(id != -2, "no answer for the key %s", key);
    if (id < 0) REFUSES("-1 for all %d keys, the last reason: %s", tried, why);
    getImageInfo(id, &w, &h, 0, 0);
    NEED(thumbGet(kind, "XYZ", 256) == -1 && thumbGetError(why, sizeof why) > 0, "a key that is none is not refused with a reason");
    print(what, sizeof what, "key %s (number %d of the catalogue)", key, tried);
    return g_tex = id, showed(draw_tex, what, w, h);
}
static int thumb_vehicle(void) { return thumb("vehicle"); }
static int thumb_ped(void) { return thumb("ped"); }
static int thumb_weapon(void) { return thumb("weapon"); }
static int thumb_clothes(void) { // the PC has no pictures of clothes either (0.36: vehicle, weapon and ped)
    char why[300] = "";
    const int id = thumbGet("clothing", "01b42dd9", 256);
    thumbGetError(why, sizeof why);
    NEED(id == -1 && find(why, "no pictures of that kind"), "%d, \"%s\"; -1 and the reason the PC gives expected", id, why);
    PASSED("refused as on the PC: %s", why);
}

static float g_em, g_spread;
static VhAtlasPlace g_icon;
static int (*g_glyph)(uint32_t, VhAtlasPlace*);
static int glyph_32(uint32_t c, VhAtlasPlace* p) { return gameAtlasGlyph("pricedown", c, p); }
static int glyph_180(uint32_t c, VhAtlasPlace* p) { return gameAtlasAtGlyph("pricedown", 180, "pricedown", c, p); }
static int glyph_field(uint32_t c, VhAtlasPlace* p) { return gameAtlasSdfGlyph("pricedown", "pricedown", c, p); }
static void word(const char* s, float px, float y) { // Y: of the line the letters stand on
    const float k = px / g_em;
    for (float pen = IN_X * 1920; *s; s++) {
        VhAtlasPlace p;
        if (!g_glyph((unsigned char)*s, &p)) continue;
        const float x = (pen - p.originX * k) / 1920, top = y - p.originY * k / 1080, w = (float)p.w * k / 1920, h = (float)p.h * k / 1080;
        if (g_spread > 0) drawImagePartSdf(g_tex, (float)p.x, (float)p.y, (float)p.w, (float)p.h, x, top, w, h, 0xffd27aff, g_spread);
        else drawImagePart(g_tex, (float)p.x, (float)p.y, (float)p.w, (float)p.h, x, top, w, h, 1);
        pen += p.advance * k;
    }
}
static void draw_word(void) {
    corner(), word("Vice", 110, IN_Y + 0.13f), word("good_check", 44, IN_Y + 0.2f);
    if (g_icon.w) drawImagePart(g_tex, (float)g_icon.x, (float)g_icon.y, (float)g_icon.w, (float)g_icon.h, IN_X + IN_W - 0.03f, IN_Y, 0.03f, 0, 1);
}
static int show_word(int (*glyph)(uint32_t, VhAtlasPlace*), int tex, float em, float spread, const char* what, int w, int h) {
    g_glyph = glyph, g_tex = tex, g_em = em, g_spread = spread;
    return showed(draw_word, what, w, h);
}
static int atlas(void) {
    char name[60], first[60] = "", why[200] = "", what[200];
    int state, tex = -1, w = 0, h = 0, fonts = 0, icons = 0;
    float em = 0, up = 0, down = 0;
    VhAtlasPlace a = {0}, none = {0};
    UNTIL((state = gameAtlas(&tex, &w, &h, &em)) != 0) {}
    NEED(state, "no answer");
    if (state < 0) { gameAtlasError(why, sizeof why); REFUSES("%d: %s", state, why); }
    while (fonts < 200 && gameAtlasFont(fonts, name, sizeof name, &up, &down)) if (!fonts++) print(first, sizeof first, "%s", name);
    while (icons < 500 && gameAtlasIconName(icons, name, sizeof name)) icons++;
    const BOOL glyph = gameAtlasGlyph("PriceDown", 'A', &a), strange = gameAtlasGlyph("no_such_font", 'A', &none), icon = gameAtlasIcon("Main_Button_23", &g_icon);
    NEED(tex >= 0 && w > 0 && h > 0 && em > 0, "texture %d, %d x %d, em %.1f", tex, w, h, (double)em);
    NEED(fonts >= 10 && icons >= 30, "%d fonts and %d icons came, at least 10 and 30 expected", fonts, icons);
    NEED(glyph && a.w > 0 && a.h > 0 && a.advance > 0 && icon && g_icon.w > 0 && !strange, "pricedown A %d (%d x %d), Main_Button_23 %d (%d x %d), a font that is not there %d", glyph, a.w, a.h, icon, g_icon.w, g_icon.h, strange);
    print(what, sizeof what, "%d fonts (%s ...), %d icons, em %.0f", fonts, first, icons, (double)em);
    const int kind = show_word(glyph_32, tex, em, 0, what, w, h);
    return g_icon.w = 0, kind;
}
static int atlas_at(void) {
    char why[200] = "";
    int state, tex = -1, w = 0, h = 0, all;
    VhAtlasPlace a = {0}, icon = {0};
    UNTIL((state = gameAtlasAt("pricedown", 180, &tex, &w, &h)) != 0) {}
    NEED(state, "no answer");
    if (state < 0) { gameAtlasAtError("pricedown", 180, why, sizeof why); REFUSES("%d: %s", state, why); }
    UNTIL((all = gameAtlasAt("", 48, 0, 0, 0)) != 0) {}
    const BOOL glyph = glyph_180('A', &a), there = gameAtlasAtIcon(48, "Main_Button_23", &icon);
    const int small = gameAtlasAt("pricedown", 4, 0, 0, 0), told = gameAtlasAtError("pricedown", 4, why, sizeof why);
    NEED(tex >= 0 && w > 500 && h > 200 && glyph && a.h > 60, "texture %d, %d x %d, A %d (%d x %d); large letters expected", tex, w, h, glyph, a.w, a.h);
    NEED(all == 1 && there && icon.w > 0, "all fonts at 48 pixels: %d, its icon %d (%d x %d)", all, there, icon.w, icon.h);
    NEED(small == -1 && told == -1, "a size of 4: %d and %d came, -1 twice expected", small, told);
    return show_word(glyph_180, tex, 180, 0, "pricedown at 180 pixels", w, h);
}
static int atlas_field(void) {
    char why[200] = "", what[80];
    int state, tex = -1, w = 0, h = 0;
    float em = 0, spread = 0;
    VhAtlasPlace a = {0};
    UNTIL((state = gameAtlasSdf("pricedown", &tex, &w, &h, &em, &spread)) != 0) {}
    NEED(state, "no answer");
    if (state < 0) { gameAtlasSdfError("pricedown", why, sizeof why); REFUSES("%d: %s", state, why); }
    const BOOL glyph = glyph_field('A', &a);
    NEED(tex >= 0 && spread > 0 && em > 0 && glyph && a.w > 0, "texture %d, em %.1f, reach %.1f, A %d (%d x %d)", tex, (double)em, (double)spread, glyph, a.w, a.h);
    print(what, sizeof what, "pricedown as a distance field, em %.0f, reach %.0f", (double)em, (double)spread);
    const int kind = show_word(glyph_field, tex, em, spread, what, w, h);
    return g_spread = 0, kind;
}
static int g_style, g_font;
static void draw_game_text(void) { corner(), drawGameText("pricedown", "good check", IN_X, IN_Y + 0.02f, IN_W, IN_H - 0.02f, g_style); }
static int game_text(void) {
    const VhTextStyle look = {.size = sizeof look, .textSize = 0.07f, .rgba = 0xffffffff, .rgbaBottom = 0xffb347ff, .outline = 0.002f, .outlineRgba = 0x000000ff, .align = 1, .fit = VH_TEXT_WRAP};
    g_style = textStyleCreate(&look);
    const int again = textStyleCreate(&look), none = textStyleCreate(0);
    NEED(g_style >= 0 && again == g_style && none == -1, "styles %d, %d, none %d; the same twice and -1 expected", g_style, again, none);
    int state; // drawGameText draws nothing until this one is ready
    UNTIL((state = gameAtlasSdf("pricedown", 0, 0, 0, 0, 0)) != 0) draw_game_text();
    if (state != 1) REFUSES("the font pricedown is not ready: %d", state);
    return showed(draw_game_text, "two words in pricedown, white to orange", 0, 0);
}
static void draw_font(void) { corner(), drawTextFont("Georgia 1234", IN_X, IN_Y + 0.02f, 0.04f, 0xffffffff, 0, g_font), drawTextFont("AaBbGgQq", IN_X, IN_Y + 0.1f, 0.07f, 0x7ad2ffff, 0, g_font); }
static int font_made(void) {
    char what[100];
    g_font = createFont("Georgia", 700, TRUE);
    const int again = createFont("Georgia", 700, TRUE), other = createFont("Georgia", 400, FALSE), none = createFont("No Such Family 123", 0, FALSE), file_none = createFont(file("no_such.ttf"), 0, FALSE);
    if (g_font < 0) REFUSES("createFont %d", g_font);
    const float w = getTextWidthFont("AaBb", 0.05f, g_font), h = getTextHeight("AaBb", 0.05f, g_font);
    NEED(g_font >= 64 && again == g_font && other >= 64 && other != g_font, "fonts %d, %d, another weight %d; the same twice, 64 and up expected", g_font, again, other);
    NEED(none == -1 && file_none == -1, "a family nobody has %d, a file that is not there %d; -1 twice expected", none, file_none);
    NEED(w > 0.01f && w < 0.3f && h > 0.05f && h < 0.1f, "AaBb at 0.05 is %.4f wide and %.4f high", (double)w, (double)h);
    print(what, sizeof what, "font %d, AaBb at 0.05 is %.4f wide, %.4f high", g_font, (double)w, (double)h);
    return showed(draw_font, what, 0, 0);
}
static void draw_blur(void) { drawBlur(X0, Y0, WIDE, HIGH, 0.02f, 0); }
static int blurred(void) {
    Look in, beside;
    const float w = kSide / 1920.f, h = kSide / 1080.f; // pixel for pixel
    if (!show(draw_blur) || !look_at(picture_file(), X0 + WIDE / 2, Y0 + HIGH / 2, w, h, &in) || !look_at(picture_file(), X0 - 2 * w, Y0 + HIGH / 2, w, h, &beside)) PASSED("called for 4 s; no screenshot, look at the corner yourself");
    NEED(beside.rough < 30 || in.rough * 2 < beside.rough, "neighbours differ by %d.%d in the panel and %d.%d beside it, much less expected", in.rough / 10, in.rough % 10, beside.rough / 10, beside.rough % 10);
    PASSED("average colour #%06x, neighbours differ by %d.%d in the panel, %d.%d beside it%s, step_%d.png", in.mean, in.rough / 10, in.rough % 10, beside.rough / 10, beside.rough % 10, beside.rough < 30 ? " (too smooth there to tell)" : "", g_step);
}

// ---- pictures of the game answered with others: textures of its dictionary hud_textures, which is always loaded

#define DICT "hud_textures"
#define WHITE "player_status_cash_bag"
#define OTHER "player_status_danger"
static const uint64_t kCamera = 0xC25D6A6B7CA1E49Full; // APP_ICON_CAMERA, the documentation's own example
static int dictionary_there(const char* name) { int s; UNTIL((s = pictureDictionaryLoad(name)) != 0) {} return s; }
static int dictionaries(void) {
    const int first = pictureDictionaryLoad("controller_test"), then = dictionary_there("controller_test"), always = dictionary_there(DICT), none = pictureDictionaryLoad("good_check_no_such");
    NEED(then, "no answer: controller_test is still loading");
    if (then < 0 && always < 0) REFUSES("-1 for controller_test and " DICT);
    NEED(then == 1 && always == 1 && none == -1, "controller_test %d, " DICT " %d, one that is not there %d; 1, 1, -1 expected", then, always, none);
    PASSED("controller_test: %d at first, then 1", first);
}
static void phone(int open) { // as a press on the pad: ViceHook's own test does it with this native (SET_CONTROL_VALUE_NEXT_FRAME)
    const uint32_t press = joaat(open ? "INPUT_PHONE" : "INPUT_GAME_MENU_CANCEL"), full = 0x3f800000;
    for (int pad = 0; pad < 3 && (!open || !phoneScreenOpen()); pad++) {
        for (int i = 0; i < 3; i++) NATIVE(0x045C4FA1175DA798ull, (uint32_t)pad, press, full), frame();
        if (open) rest(1500);
    }
    rest(open ? 500 : 1500);
}
static const char* on_the_phone(const char* what) { // 4 s for whoever looks, and a screenshot
    print(g_line, sizeof g_line, "good_check %d: the phone's camera icon is %s", g_step, what);
    phoneScreenOpen(), phone(1); // the first question starts the looking
    const int open = phoneScreenOpen(), shot = show(0);
    phone(0);
    return !open ? "the phone did not open, so nobody saw it" : shot ? "the phone with it is in the screenshot of this step" : "the phone was open with it for 4 s";
}
static int ui_picture(void) {
    if (dictionary_there(DICT) != 1) SKIPS(DICT " is not there");
    const BOOL on = uiPictureSwap(kCamera, DICT, WHITE), no_key = uiPictureSwap(0, DICT, WHITE), no_texture = uiPictureSwap(kCamera, DICT, "good_check_none");
    const char* const seen = on ? on_the_phone("another picture") : "";
    uiPictureRestore(kCamera), rest(300);
    if (!on) REFUSES("uiPictureSwap FALSE for the camera icon");
    NEED(!no_key && !no_texture, "a key of 0 %d, a texture that is not there %d taken; none expected", no_key, no_texture);
    PASSED("%s; given back", seen);
}
static int marker_near(float east, uint32_t sprite) { // on the minimap, beside the player's arrow
    Vector3 at = where(me());
    at.x += east;
    const int id = mapMarkerAdd(at, VH_MARKER_SAFEHOUSE);
    if (id && sprite) mapMarkerSprite(id, sprite), mapMarkerColour(id, VH_MARKER_COLOUR_PURPLE);
    return id;
}
static int sprite_added(void) {
    VhMarkerInfo in = {0};
    if (dictionary_there(DICT) != 1) SKIPS(DICT " is not there");
    const uint32_t sprite = mapSpriteAdd(DICT, WHITE), none = mapSpriteAdd(DICT, "good_check_none");
    if (!sprite) REFUSES("mapSpriteAdd 0");
    const int marker = marker_near(8, sprite);
    rest(1500); // a new marker pulses at first, and its sprite comes a frame later
    const BOOL info = mapMarkerInfo(marker, &in);
    const int shot = show(0);
    const BOOL out = mapMarkerRemove(marker);
    NEED(!none, "a texture that is not there gives the sprite %08x, 0 expected", none);
    NEED(marker && info && in.sprite == sprite, "marker %d has the sprite %08x, %08x expected", marker, in.sprite, sprite);
    NEED(out, "the marker stays on the map");
    PASSED("sprite %08x, a money bag in purple beside the player on the minimap%s", sprite, shot ? ", see the screenshot of this step" : "");
}
static int sprite_swapped(void) {
    const uint32_t bank = joaat("blip_location_bank"), none = joaat("good_check_no_such_sprite");
    if (dictionary_there(DICT) != 1) SKIPS(DICT " is not there");
    const BOOL on = mapSpriteSwap(bank, DICT, OTHER), strange = mapSpriteSwap(none, DICT, OTHER);
    const int marker = marker_near(8, bank);
    rest(1500);
    const int shot = show(0);
    mapSpriteRestore(bank), rest(1000);
    const BOOL out = mapMarkerRemove(marker);
    if (strange) mapSpriteRestore(none);
    if (!on) REFUSES("mapSpriteSwap FALSE for blip_location_bank");
    NEED(marker && !strange && out, "marker %d, a sprite the game does not have %d, the marker taken off %d; a number, 0, 1 expected", marker, strange, out);
    PASSED("blip_location_bank drew another picture beside the player for 4 s%s, then its own again", shot ? " (see the screenshot of this step)" : "");
}

// Where a texture lies in the game's file, as the PC has it: a table of pieces, then the textures with their keys (SixNG's notes; ViceHook reads it the same way)
typedef struct { uint64_t piece; uint32_t stored, size, at, bytes, block; int w, h; } StorePlace;
static int read_at(HANDLE f, uint64_t at, void* out, DWORD n) { DWORD got = 0; return SetFilePointerEx(f, (int64_t)at, 0, 0) && ReadFile(f, out, n, &got, 0) && got == n; }
static const char* place_in_store(HANDLE f, uint64_t key, StorePlace* out) { // 0, or why not
    enum { kAtOnce = 8192 };
    uint32_t head[6], index[4], row[4], a[4];
    if (!read_at(f, 0, head, sizeof head) || head[0] != 0x35534452) return "it does not begin with RDS5";
    const uint64_t from = (uint64_t)head[4] << 8;
    if (!read_at(f, from, index, sizeof index) || index[0] != 0x46505445 || index[2] > 1u << 20) return "it has no list of textures";
    uint64_t* const keys = take(kAtOnce * 8);
    uint32_t n = ~0u;
    for (uint32_t i = 0; keys && n == ~0u && i < index[2]; i += kAtOnce) {
        const uint32_t some = index[2] - i < kAtOnce ? index[2] - i : kAtOnce;
        if (!read_at(f, from + 16 + index[2] * 16ull + i * 8ull, keys, some * 8)) break;
        for (uint32_t k = 0; k < some; k++) if (keys[k] == key) n = i + k;
    }
    give(keys);
    if (n == ~0u || !read_at(f, from + 16 + n * 16ull, row, sizeof row)) return "the texture is not in it";
    const uint64_t at = (uint64_t)(row[2] & 0x1fffff) << 12;
    uint32_t low = 0, high = head[1] - 1;
    while (high - low > 1) { // the last piece that begins at or before it
        const uint32_t mid = (low + high) / 2;
        if (!read_at(f, 24 + mid * 8ull, a, 8)) return "its table of pieces cannot be read";
        if (((uint64_t)(a[0] >> 30 | (a[1] & 0xfffff) << 2) << 12) <= at) low = mid; else high = mid;
    }
    if (!read_at(f, 24 + low * 8ull, a, 16)) return "its table of pieces cannot be read";
    const uint64_t begins = (uint64_t)(a[0] >> 30 | (a[1] & 0xfffff) << 2) << 12, ends = (uint64_t)(a[2] >> 30 | (a[3] & 0xfffff) << 2) << 12;
    const uint32_t format = row[1] >> 3 & 0x7f;
    out->w = (int)(row[0] & 0x3fff) + 1, out->h = (int)(row[0] >> 14 & 0x3fff) + 1, out->block = format == 71 || format == 72 || format == 80 ? 8 : 16;
    out->bytes = (uint32_t)((out->w + 3) / 4 * ((out->h + 3) / 4)) * out->block;
    out->piece = (uint64_t)(a[0] & 0x3ffffff) << 8, out->stored = ((a[2] & 0x3ffffff) - (a[0] & 0x3ffffff)) << 8, out->size = (uint32_t)(ends - begins), out->at = (uint32_t)(at - begins);
    if (a[0] >> 24 & 0x3c) return "its piece is packed";
    return out->at + out->bytes > out->size ? "it lies in two pieces" : 0;
}
static HANDLE open_store(void) {
    char path[300];
    int last = 0;
    GetModuleFileNameA(0, path, 260);
    for (int i = 0; path[i]; i++) if (path[i] == '\\') last = i + 1;
    print(path + last, 300 - last, "data\\ttdb\\ui\\ttdb_ui.ttpf");
    return CreateFileA(path, READS, 1, 0, kExisting, kNormal, 0);
}
static int swap_ended(int id, const char* what) { // read by the game, then taken away
    int reads;
    UNTIL((reads = textureSwapReads(id)) != 0) {}
    const char* const seen = reads > 0 ? on_the_phone(what) : "";
    const BOOL out = textureSwapRemove(id);
    const int after = textureSwapReads(id);
    const BOOL again = textureSwapRemove(id);
    rest(500);
    NEED(out && after == -1 && !again, "removed %d, reads then %d, again %d; 1, -1, 0 expected", out, after, again);
    NEED(reads > 0, "no answer: the game read it %d times", reads);
    PASSED("the phone's camera icon was %s, read %d times; %s", what, reads, seen);
}
static int swap_added(void) {
    StorePlace p = {0};
    const HANDLE f = open_store();
    if (f == NO_FILE) SKIPS("the game's ttdb_ui.ttpf cannot be opened, error %lu", GetLastError());
    const char* why = place_in_store(f, kCamera, &p);
    uint8_t* const piece = why ? 0 : take(p.size);
    if (!why && (!piece || !read_at(f, p.piece, piece, p.size))) why = "its piece cannot be read";
    CloseHandle(f);
    if (why) { give(piece); SKIPS("ttdb_ui.ttpf: %s", why); }
    uint8_t *const texture = piece + p.at, *const middle = texture + p.bytes / p.block / 2 * p.block;
    memcpy(g_back, middle, p.block);
    for (uint32_t i = 0; i < p.bytes; i += p.block) memcpy(texture + i, g_back, p.block); // one colour all over, in whatever order the blocks lie
    const int id = textureSwapAdd("ttdb_ui.ttpf", p.piece, p.stored, p.size, piece);
    give(piece);
    if (!id) REFUSES("textureSwapAdd 0 for the %u bytes at %llx (texture %d x %d)", p.size, p.piece, p.w, p.h);
    return swap_ended(id, "one flat colour");
}
static int replaced(void) {
    StorePlace p = {0};
    const HANDLE f = open_store();
    if (f == NO_FILE) SKIPS("the game's ttdb_ui.ttpf cannot be opened, error %lu", GetLastError());
    const char* const why = place_in_store(f, kCamera, &p);
    CloseHandle(f);
    if (why && !p.w) SKIPS("ttdb_ui.ttpf: %s", why);
    const char* const png = file("icon.png");
    NEED(p.w == p.h && write_png(png, p.w), "no PNG of %d x %d", p.w, p.h);
    const int none = textureReplace("data/ttdb/ui/ttdb_ui.ttpf", kCamera, file("no_such.png")), id = textureReplace("data/ttdb/ui/ttdb_ui.ttpf", kCamera, png);
    if (!id) REFUSES("textureReplace 0 for a PNG of %d x %d", p.w, p.h);
    NEED(!none, "a PNG that is not there gives %d, 0 expected", none);
    return swap_ended(id, "a green square on a magenta disc");
}
static int stream_files(void) {
    static VhStreamFile f[16];
    const int n = streamFiles(0, 0, 0), clips = streamFiles(VH_STREAM_CLIP_DICTIONARY, 0, 0);
    if (n < 0) REFUSES("%d: no loader for loose files", n);
    streamFiles(0, f, 16);
    for (int i = 0; i < n && i < 16; i++) NEED(f[i].name[0] && f[i].hash == joaat(f[i].name) && (f[i].flags == 1 || f[i].flags == 2), "file %d: \"%s\", hash %08x, flags %u", i, f[i].name, f[i].hash, f[i].flags);
    PASSED("%d loose files, %d of them clips%s%s", n, clips, n ? ", the first: " : "", n ? f[0].name : "");
}
static int marker_info(void) {
    VhMarkerInfo own = {0}, big = {0}, back = {0};
    const int id = marker_near(8, 0);
    rest(600);
    const BOOL a = mapMarkerInfo(id, &own), sized = mapMarkerScale(id, 3);
    rest(500);
    const BOOL b = mapMarkerInfo(id, &big), undone = mapMarkerScale(id, 1);
    rest(300);
    const BOOL c = mapMarkerInfo(id, &back), strange = mapMarkerScale(123456789, 2), out = mapMarkerRemove(id);
    rest(100);
    const BOOL left = mapMarkerInfo(id, &(VhMarkerInfo){0});
    if (!id) REFUSES("mapMarkerAdd 0");
    if (!a) REFUSES("mapMarkerInfo FALSE");
    // no sprite as long as nobody gave the marker one of its own: so on the PC too (ViceHook's docs/compat: "style 0x85C4987B; sprite 0x00000000 -> 0x8A7166BC")
    NEED(own.style == VH_MARKER_SAFEHOUSE && !own.sprite && own.scale > 0, "style %08x, sprite %08x, size %.2f; the safehouse's, 0 and above 0 expected", own.style, own.sprite, (double)own.scale);
    if (!sized) REFUSES("mapMarkerScale FALSE");
    NEED(b && c && undone && big.scale > 2.95f * own.scale && big.scale < 3.05f * own.scale && back.scale > 0.95f * own.scale && back.scale < 1.05f * own.scale, "size %.2f, three times %.2f, back %.2f", (double)own.scale, (double)big.scale, (double)back.scale);
    NEED(!strange && out && !left, "a marker nobody made %d, taken off %d, still there %d; 0, 1, 0 expected", strange, out, left);
    PASSED("row %08x, size %.2f, %.2f and back", own.category, (double)own.scale, (double)big.scale);
}

// ---- people and things, only looked at

enum { kCash = 0x7C407083, kNoItem = 0x13572468 };
static int money_read(void) {
    const int64_t w = moneyGet(VH_MONEY_WALLET), s = moneyGet(VH_MONEY_STASH), c = moneyGet(VH_MONEY_CHECKING), v = moneyGet(VH_MONEY_SAVINGS), none = moneyGet(4);
    if (w < 0) REFUSES("the wallet %lld", w);
    NEED(s >= 0 && c >= 0 && v >= 0 && none == -1, "stash %lld, checking %lld, savings %lld, an account that is none %lld came; the last -1 expected, the others not", s, c, v, none);
    PASSED("wallet %lld, stash %lld, checking %lld, savings %lld", w, s, c, v);
}
static int items_counted(void) {
    VhAmmo gun;
    const int cash = itemCount(me(), kCash), none = itemCount(me(), kNoItem), armed = pedAmmo(me(), &gun, 1) > 0, guns = armed ? itemCount(me(), gun.weapon) : 0;
    const int64_t wallet = moneyGet(VH_MONEY_WALLET);
    if (cash < 0) REFUSES("%d for the cash", cash);
    NEED(cash == wallet, "%d cash came, the wallet holds %lld", cash, wallet);
    NEED(none <= 0 && (!armed || guns >= 1), "an item that is none %d, the weapon in hand %d; 0 or less and 1 or more expected", none, guns);
    PASSED("cash %d, the weapon in hand %d, an item that is none %d", cash, guns, none);
}
static VhAmmo g_guns[16], g_now[16];
static int guns(VhAmmo* out) { const int n = pedAmmo(me(), out, 16); return n > 16 ? 16 : n; }
static int ammo_read(void) {
    const int n = guns(g_guns);
    if (n < 0) REFUSES("%d", n);
    if (!n) SKIPS("the player has no weapon out on the body");
    for (int i = 0; i < n; i++) NEED(g_guns[i].weapon && g_guns[i].magazineSize >= 0 && g_guns[i].rounds >= 0 && g_guns[i].total >= g_guns[i].rounds && g_guns[i].total <= 100000, "weapon %08x: magazine %d, %d of %d", g_guns[i].weapon, g_guns[i].magazineSize, g_guns[i].rounds, g_guns[i].total);
    const int counted = pedAmmo(me(), 0, 0), nobody = pedAmmo((Ped){0, 0}, g_now, 5), bad = pedAmmo(me(), 0, 5);
    NEED(counted == n && nobody == -1 && bad == -1, "counted %d, nobody %d, no room given %d; %d, -1, -1 expected", counted, nobody, bad, n);
    PASSED("%d weapons, the first %08x: magazine %d, %d of %d rounds", n, g_guns[0].weapon, g_guns[0].magazineSize, g_guns[0].rounds, g_guns[0].total);
}
enum { kRifle = 0x298D4E30 };
static const char* const kStats[4] = {"accuracy_spread", "recoil_accuracy_max", "recoil_error_time", "recoil_recovery_rate"};
static int stats_read(void) {
    float v[4] = {-1, -1, -1, -1}, x = 0;
    for (int i = 0; i < 4; i++) {
        if (!weaponStatGet(kRifle, kStats[i], &v[i])) REFUSES("FALSE for %s of the assault rifle", kStats[i]);
        NEED(v[i] >= 0 && v[i] <= 100, "%s is %.2f, 0 to 100 expected", kStats[i], (double)v[i]);
    }
    NEED(!weaponStatGet(kNoItem, kStats[0], &x) && !weaponStatGet(kRifle, "no_such_stat", &x), "a weapon or a number the game does not have is not refused");
    PASSED("the assault rifle: %.2f, %.2f, %.2f, %.2f", (double)v[0], (double)v[1], (double)v[2], (double)v[3]);
}
static VhBodyControl g_body[1024];
static int body_read(void) {
    const int n = pedBody(me(), g_body, 1024);
    if (n < 0) REFUSES("%d", n);
    NEED(n > 0 && n <= 1024, "%d controls", n);
    for (int i = 0; i < n; i++) NEED(g_body[i].id && g_body[i].value == g_body[i].value, "control %d: %08x is %.2f", i, g_body[i].id, (double)g_body[i].value);
    const int counted = pedBody(me(), 0, 0), nobody = pedBody((Ped){0, 0}, g_body, 5);
    NEED(counted == n && nobody == -1, "counted %d, nobody %d; %d and -1 expected", counted, nobody, n);
    PASSED("%d controls, the first %08x is %.2f", n, g_body[0].id, (double)g_body[0].value);
}
static int people_dressed(void) {
    static Ped who[64];
    const int first = pedsDressed(who, 64);
    int most = 0, frames = 0, n = 0;
    if (first < 0) REFUSES("%d", first);
    for (int left = 5000; left > 0 && n >= 0; frames++) left -= frame(), n = pedsDressed(who, 64), most = n > most ? n : most;
    NEED(n >= 0, "%d after %d frames", n, frames);
    PASSED("%d at first, at most %d in one of %d frames", first, most, frames);
}
static int plate_read(void) {
    Vehicle all[9];
    char t[9] = "";
    const int n = cars(all, 9);
    int with = 0;
    if (!n) SKIPS("no car within 60 m");
    for (int i = 0; i < n && !with; i++) with = vehiclePlateGet(all[i], t, sizeof t);
    if (!with) REFUSES("FALSE for the %d nearest cars", n);
    for (int i = 0; i < 8; i++) NEED(t[i] == ' ' || digit(t[i]) || (t[i] >= 'A' && t[i] <= 'Z'), "\"%s\" came, 8 letters, digits or blanks expected", t);
    print(g_came, sizeof g_came, "\"%s\"", t);
    if (!vehiclePlateGet((Vehicle){0, 0}, t, sizeof t)) return PASS;
    FAILED("no car has a plate as well: \"%s\"", t);
}
static int handling_read(void) {
    float top = 0, mass = 0, gears = 0, first = 0, x;
    WITH_CAR;
    if (!vehicleHandlingGet(car, VH_HANDLING_TOP_SPEED, &top)) REFUSES("FALSE for the top speed");
    const BOOL m = vehicleHandlingGet(car, VH_HANDLING_MASS, &mass), g = vehicleHandlingGet(car, VH_HANDLING_GEAR_COUNT, &gears), r = vehicleHandlingGet(car, VH_HANDLING_GEAR_RATIO(1), &first);
    NEED(top > 1 && top < 1000 && (!m || mass > 1) && (!g || (gears >= 2 && gears <= 16)), "top speed %.2f, mass %.1f, gears %.0f", (double)top, (double)mass, (double)gears);
    NEED(!vehicleHandlingGet(car, 0x12345678, &x) && !vehicleHandlingGet((Vehicle){0, 0}, VH_HANDLING_TOP_SPEED, &x), "a number nobody knows or no car is not refused");
    PASSED("top speed %.2f m/s, mass %.1f (%d), gears %.0f (%d), first gear %.2f (%d)", (double)top, (double)mass, m, (double)gears, g, (double)first, r);
}
static int wheels_read(void) {
    VhWheel w[8] = {{0}};
    WITH_CAR;
    const int n = vehicleWheels(car, w, 8);
    if (n < 0) REFUSES("%d", n);
    NEED(n >= 1 && n <= 8, "%d wheels", n);
    for (int i = 0; i < n; i++) NEED(w[i].radius > 0.1f && w[i].radius < 3 && w[i].load >= 0 && w[i].load < 200000 && w[i].driven <= 1, "wheel %d: radius %.2f, load %.0f, driven %u", i, (double)w[i].radius, (double)w[i].load, w[i].driven);
    const int counted = vehicleWheels(car, 0, 0), bad = vehicleWheels(car, 0, 3);
    NEED(counted == n && bad == -1, "counted %d, no room given %d; %d and -1 expected", counted, bad, n);
    PASSED("%d wheels, the first: radius %.2f m, load %.0f N, turning %.2f, drive %.2f", n, (double)w[0].radius, (double)w[0].load, (double)w[0].rotationSpeed, (double)w[0].driveShare);
}
static int paint_found(void) {
    uint32_t part = 0, colour = 0, keep = 0x1234;
    float d = -1;
    const BOOL pink = paintNearest(1, 0xB31B37, &part, &colour, &d), zero = paintNearest(0, 0xffffff, &keep, 0, 0), six = paintNearest(6, 0xffffff, &keep, 0, 0);
    NEED(pink && part == 0xC2526BAE && colour == 0xB31B37 && d < 0.01f, "pink: %d, part %08x, colour %06x, distance %.2f; c2526bae, b31b37, 0 expected", pink, part, colour, (double)d);
    NEED(!zero && !six && keep == 0x1234, "slot 0 %d, slot 6 %d, what they left %x; 0, 0, 1234 expected", zero, six, keep);
    for (int slot = 1; slot <= 5; slot++) NEED(paintNearest(slot, 0x336699, &part, &colour, &d) && part && d >= 0 && d < 60, "slot %d: part %08x, distance %.2f", slot, part, (double)d);
    PASSED("pink is part c2526bae, and every slot has a blue");
}

// ---- the story and the scripts

static int flow_read(VhFlow* out) { int ok; while (!(ok = getFlowState(out)) && g_left > 0) rest(300), g_left -= 300; return ok; } // it searches the scripts' memory: a few times a second
static int flow_state(void) {
    VhFlow f = {0};
    if (!flow_read(&f)) REFUSES("getFlowState FALSE, the log says why");
    NEED(f.activeNodes > 0, "%d nodes at work", f.activeNodes);
    const BOOL as_it_is = setFlowRunning(f.running); // asked for what it does already: nothing is called
    NEED(as_it_is, "setFlowRunning(%d), as it is, says 0; 1 expected", f.running);
    PASSED("running %d, ticking %d, busy %d, %d nodes at work", f.running, f.ticking, f.busy, f.activeNodes);
}
static int flow_nodes(void) {
    static uint32_t ids[2048];
    VhFlow f = {0};
    if (!flow_read(&f)) SKIPS("the story cannot be read");
    const int counted = getFlowActiveNodes(0, 0), n = getFlowActiveNodes(ids, 2048);
    if (n < 0) REFUSES("%d", n);
    NEED(n == counted && n == f.activeNodes, "%d listed, %d counted, getFlowState says %d", n, counted, f.activeNodes);
    for (int i = 0; i < n && i < 2048; i++) NEED(ids[i], "node %d of %d is 0", i, n);
    PASSED("%d nodes, the first %08x", n, n ? ids[0] : 0);
}
static int flow_line(void) {
    static char status[500], other[300];
    const int ok = flowRun("", status, sizeof status), no = flowRun("good_check_word", other, sizeof other);
    if (!ok) REFUSES("0: %s", status);
    NEED(status[0], "1, but no text");
    NEED(!no && find(other, "good_check_word"), "a command that is none: %d, \"%s\"; 0 and its name expected", no, other);
    PASSED("%s", status);
}
static uint32_t g_ids[256], g_names[256];
static int scripts_listed(void) {
    const uint32_t own = (uint32_t)native(0x9410969FAAADA3CBull, 0, 0)[0], name = (uint32_t)native(0xA3D9B69F43D36D80ull, 0, 0)[0]; // GET_ID_OF_THIS_THREAD, GET_HASH_OF_THIS_SCRIPT_NAME
    const int n = scriptList(g_ids, g_names, 256);
    int mine = 0;
    if (n < 0) REFUSES("%d", n);
    for (int i = 0; i < n && i < 256; i++) mine |= g_ids[i] == own && g_names[i] == name;
    NEED(n > 0 && mine, "%d scripts, but not the one that runs here (%u, %08x)", n, own, name);
    PASSED("%d scripts, this one %u (%08x) among them", n, own, name);
}
static int statics_read(void) {
    const int n = scriptList(g_ids, g_names, 256);
    int with = 0, first = -1;
    uint64_t v = 0;
    if (n <= 0) SKIPS("no list of scripts (%d)", n);
    for (int i = 0; i < n && i < 256; i++) if (scriptStatics(g_ids[i], 0)) with++, first = first < 0 ? i : first;
    if (!with) REFUSES("null for all %d scripts", n);
    void* const none = scriptStatics(0x7ffffff0, 0);
    const BOOL ok = memRead(scriptStatics(g_ids[first], 0), &v, sizeof v);
    NEED(ok && !none, "read %d, a script that does not run %llx; 1 and 0 expected", ok, P(none));
    PASSED("%d of %d scripts, the first value of %08x is %llx", with, n, g_names[first], v);
}
static int native_as(void) {
    const uint64_t kName = 0xA3D9B69F43D36D80ull;
    const uint32_t own = (uint32_t)native(0x9410969FAAADA3CBull, 0, 0)[0];
    const int n = scriptList(g_ids, g_names, 256);
    int other = -1;
    uint64_t r = 0;
    for (int i = 0; i < n && i < 256; i++) if (g_ids[i] != own) other = i;
    if (other < 0) SKIPS("no other script runs");
    const uint32_t before = (uint32_t)native(kName, 0, 0)[0];
    const BOOL ok = scriptNativeAs(g_ids[other], kName, 0, 0, &r, 1), none = scriptNativeAs(0x7ffffff0, kName, 0, 0, 0, 0);
    const uint32_t after = (uint32_t)native(kName, 0, 0)[0];
    if (!ok) REFUSES("FALSE");
    NEED((uint32_t)r == g_names[other] && after == before && !none, "as %08x it is %08x; this one was %08x and is %08x; one that does not run %d", g_names[other], (uint32_t)r, before, after, none);
    PASSED("asked as %08x, and this script is %08x again", g_names[other], after);
}
static int function_called(void) { // return p0 == p1, at 0x4620B6 of the scripts' shared program (01.002.001 and the PC's 1.0.2.1)
    const uint64_t equal[2] = {7, 7}, unequal[2] = {7, 8};
    uint64_t a = 99, b = 99;
    const BOOL strange = scriptFunctionCall(0x12345678, 0, 0, 0, 0, 0), first = scriptFunctionCall(0x08D17348, 0x4620B6, equal, 2, &a, 1), second = first && scriptFunctionCall(0x08D17348, 0x4620B6, unequal, 2, &b, 1);
    if (!first) REFUSES("FALSE, the log says why");
    NEED(second && (a & 255) == 1 && !(b & 255) && !strange, "7 == 7 gives %llu, 7 == 8 gives %llu, a program nobody has %d; 1, 0, 0 expected", a, b, strange);
    PASSED("7 == 7 is 1, 7 == 8 is 0");
}

// ---- the phone, only looked at

static VhPhoneThread g_threads[128];
static uint32_t g_keys[1024];
static int phone_threads(void) {
    const int n = phoneThreads(g_threads, 128);
    if (n < 0) REFUSES("%d", n);
    for (int i = 0; i < n && i < 128; i++) NEED(g_threads[i].thread && g_threads[i].messages >= 0 && g_threads[i].unread >= -1, "thread %d: %08x with %d messages, %d unread", i, g_threads[i].thread, g_threads[i].messages, g_threads[i].unread);
    const int counted = phoneThreads(0, 0);
    NEED(counted == n, "%d listed, %d counted", n, counted);
    PASSED("%d threads%s", n, n ? "" : ": this save has none");
}
static int phone_messages(void) {
    const int n = phoneThreads(g_threads, 128), none = phoneMessages(kNoItem, 0, 0), no_state = phoneMessageState(kNoItem);
    char t[200] = "";
    int all = 0, texts = 0;
    if (n < 0) REFUSES("phoneThreads %d", n);
    NEED(none == -1 && no_state == -1, "a thread nobody has %d, a message nobody has %d; -1 twice expected", none, no_state);
    for (int i = 0; i < n && i < 128; i++) {
        const int k = phoneMessages(g_threads[i].thread, g_keys, 1024);
        NEED(k == g_threads[i].messages && (!k || k > 1024 || g_keys[k - 1] == g_threads[i].newest), "thread %08x: %d messages, %d announced, the last is %08x, %08x announced", g_threads[i].thread, k, g_threads[i].messages, k > 0 && k <= 1024 ? g_keys[k - 1] : 0, g_threads[i].newest);
        NEED(!k || phoneMessageState(g_threads[i].newest) != -1, "the message %08x has no state", g_threads[i].newest);
        all += k, texts += k && textLabelGet(g_threads[i].newest, t, sizeof t) > 0;
    }
    PASSED("%d messages in %d threads, %d of the newest have their text", all, n, texts);
}
static int phone_contacts(void) {
    static VhPhoneContact c[128];
    const int n = phoneContacts(c, 128);
    if (n < 0) REFUSES("%d", n);
    int on_none = 0; // the game keeps a contact that was taken off its last SIM
    for (int i = 0; i < n && i < 128; i++) {
        NEED(c[i].contact && c[i].simCount >= 0 && c[i].simCount <= 8, "contact %d: %08x on %d SIMs", i, c[i].contact, c[i].simCount);
        for (int k = 0; k < 4; k++) NEED(!c[i].sims[k] == (k >= c[i].simCount), "contact %d: %08x on %d SIMs, number %d is %08x", i, c[i].contact, c[i].simCount, k, c[i].sims[k]);
        on_none += !c[i].simCount;
    }
    NEED(!n || on_none < n, "none of the %d contacts is on a SIM", n);
    PASSED("%d contacts, %d of them on no SIM, the first %08x", n, on_none, n ? c[0].contact : 0);
}
static int phone_sims(void) {
    VhPhoneSim s[8] = {{0}};
    char t[200] = "";
    const int n = phoneSims(s, 8), none = phoneSimThreads(kNoItem, 0, 0), threads = phoneThreads(g_threads, 128);
    int with_threads = 0;
    if (n < 0) REFUSES("%d", n);
    NEED(none == -1, "a SIM nobody has %d, -1 expected", none);
    for (int i = 0; i < n && i < 8; i++) {
        const int k = phoneSimThreads(s[i].sim, g_keys, 1024);
        NEED(s[i].sim && (k <= 0 || !s[i].newest || g_keys[0] == s[i].newest), "SIM %08x: %d threads, the first %08x, %08x announced as the newest", s[i].sim, k, g_keys[0], s[i].newest);
        for (int j = 0, last = -1; threads <= 128 && j < k && j < 1024; j++) { // both are in the order of the Messages app
            int at = 0;
            while (at < threads && g_threads[at].thread != g_keys[j]) at++;
            NEED(at < threads && at > last, "SIM %08x: its thread %d, %08x, is number %d of phoneThreads, the one before it %d", s[i].sim, j, g_keys[j], at < threads ? at : -1, last);
            last = at;
        }
        with_threads += k > 0;
        print(t + length(t), (int)sizeof t - length(t), "%s%08x: %s, %d threads", i ? "; " : "", s[i].sim, s[i].lead == joaat("player_jason") ? "Jason" : s[i].lead == joaat("player_lucia") ? "Lucia" : "?", k);
    }
    NEED(with_threads || threads <= 0, "no SIM has a thread, but there are %d: %s", threads, t);
    PASSED("%d SIMs: %s", n, t);
}
static int phone_reminders(void) {
    static VhPhoneReminder r[64];
    const int n = phoneReminders(r, 64);
    if (n < 0) REFUSES("%d", n);
    for (int i = 0; i < n && i < 64; i++) NEED(r[i].title && r[i].kind >= 0 && r[i].kind <= 3, "reminder %d: title %08x, kind %d", i, r[i].title, r[i].kind);
    PASSED("%d%s", n, n ? "" : ": none until the phone has been opened");
}
static int phone_call(void) {
    VhPhoneCall c = {0};
    const int n = phoneCall(&c), again = phoneCall(0);
    if (n < 0) REFUSES("%d", n);
    NEED(n <= 1 && again == n && c.state >= VH_CALL_NONE && c.state <= VH_CALL_ENDED, "%d, then %d, state %d", n, again, c.state);
    PASSED("%s, state %d", n ? "a call" : "no call", c.state);
}
static int phone_badge(void) {
    const uint32_t id = joaat("good_check");
    const BOOL early = phoneAppBadge(id, TRUE), added = phoneAppAdd(id, kCamera), on = phoneAppBadge(id, TRUE), off = phoneAppBadge(id, FALSE), out = phoneAppRemove(id), late = phoneAppBadge(id, TRUE);
    if (!added) REFUSES("phoneAppAdd FALSE");
    NEED(!early && on && off && out && !late, "before the tile %d, on %d, off %d, the tile taken off %d, after that %d; 0, 1, 1, 1, 0 expected", early, on, off, out, late);
    PASSED("only on a tile of our own; the tile is gone again");
}

// ---- the radio

static const wchar_t* wide_folder(const char* name) { static wchar_t w[300]; const char* const s = file(name); int i = -1; do i++, w[i] = (unsigned char)s[i]; while (s[i]); return w; }
static int radio_silent(void) {
    CreateDirectoryA(file("empty"), 0);
    const uint32_t no_id = radioStationAdd("", "good_check", wide_folder("empty")), id = radioStationAdd("good_check_silent", "good_check, no songs", wide_folder("empty"));
    const BOOL out = id ? radioStationRemove(id) : TRUE;
    RemoveDirectoryA(file("empty"));
    NEED(!no_id, "a station without an id gives %08x, 0 expected", no_id);
    NEED(out, "the station %08x does not go away again", id);
    if (id) PASSED("a silent station, as ViceHook makes one on a PC, and taken away again");
    PASSED("refused with 0");
}
static int radio_there(void) { return !on_foot() && radioStationNow(); }
static int radio_played(void) {
    uint32_t now = 0;
    asked(radio_there, "sit in a car and switch its radio on");
    const uint32_t id = radioStationAdd("good_check_radio", "good_check", wide_folder("radio")), twice = radioStationAdd("good_check_radio", "again", wide_folder("radio")), before = radioStationNow();
    if (!id) REFUSES("radioStationAdd 0, the log says why");
    const BOOL icon = radioStationIcon(id, kCamera), tuned = radioStationTune(id);
    if (tuned) UNTIL((now = radioStationNow()) == id) {}
    if (now == id) rest(3500); // the tone lasts 3 s
    const BOOL back = radioStationTune(0);
    if (now == id) UNTIL_BACK(radioStationNow() != id) {}
    const uint32_t after = radioStationNow();
    const BOOL out = radioStationRemove(id), again = radioStationRemove(id), stranger = radioStationIcon(id, kCamera);
    NEED(id == joaat("good_check_radio") && !twice && icon, "station %08x (%08x expected), a second one of that id %08x, a picture %d", id, joaat("good_check_radio"), twice, icon);
    NEED(back && out && !again && !stranger, "tune 0 %d, removed %d, again %d, a picture for it then %d; 1, 1, 0, 0 expected", back, out, again, stranger);
    if (!tuned) REFUSES("in and out again; radioStationTune FALSE%s", on_foot() ? " (nobody sat in a car)" : "");
    NEED(now == id, "no answer: the radio plays %08x, not %08x", now, id);
    NEED(after != id && (!before || after), "the radio had %08x, after tune 0 it has %08x", before, after);
    PASSED("%08x played for 3.5 s, then %08x again", id, after);
}

// ---- an animation scene

enum { kSquat = 0x85707E08, kPedEntry = 0x34D90761, kVar = 0x5648A000 }; // scripted@activities@gym@squat; ped; names of our own
static int scene_here(void) { const Vector3 at = where(me()); const float origin[4] = {at.x, at.y, at.z - 1, 0}; return animSceneMake(kSquat, origin); } // on the floor: a person's place is a metre above it
static int scene_until(int id, int bit) { int s; UNTIL(((s = animSceneState(id, 0)) & bit) || s < 0) {} return s; }
static int scene(void) {
    int ids[16], in = 0;
    double v[4] = {-1, -1, -1, -1}, x = 0;
    const int id = scene_here(), n = animSceneList(ids, 16);
    if (!id) REFUSES("animSceneMake 0, the log says why");
    for (int i = 0; i < n && i < 16; i++) in |= ids[i] == id;
    const int loaded = scene_until(id, 1);
    int set = 1;
    set &= animSceneSet(id, kVar + 1, VH_SCENE_BOOL, 1), set &= animSceneSet(id, kVar + 2, VH_SCENE_INT, 7), set &= animSceneSet(id, kVar + 3, VH_SCENE_FLOAT, 2.5), set &= animSceneSet(id, kVar + 4, VH_SCENE_HASH, 0xA2D62A1Du);
    const BOOL odd = animSceneSet(id, kVar, 9, 1), stranger = animSceneSet(9999, kVar, VH_SCENE_BOOL, 1) || animSceneGet(9999, kVar, VH_SCENE_BOOL, &x) || animSceneRelease(9999);
    frame();
    for (int i = 0; i < 4; i++) animSceneGet(id, kVar + 1 + (uint32_t)i, i + 1, &v[i]);
    const BOOL started = animSceneStart(id);
    const int playing = scene_until(id, 4);
    const BOOL out = animSceneRelease(id), again = animSceneRelease(id);
    const int after = animSceneState(id, 0);
    NEED(in && loaded > 0 && (loaded & 1), "in the list %d, state %d; loaded expected", in, loaded);
    NEED(set && v[0] == 1 && v[1] == 7 && v[2] == 2.5 && v[3] == 0xA2D62A1Du, "set %d, read %.0f, %.0f, %.2f, %.0f; 1, 7, 2.50, 2731944477 expected", set, v[0], v[1], v[2], v[3]);
    NEED(started && playing > 0 && (playing & 4), "started %d, state %d; playing expected", started, playing);
    NEED(!odd && !stranger && out && !again && after == -1, "a kind that is none %d, a scene that is none %d, let go %d, again %d, state then %d; 0, 0, 1, 0, -1 expected", odd, stranger, out, again, after);
    PASSED("loaded, four kinds of values set and read, played, let go");
}
static int scene_entered(void) {
    ON_FOOT;
    const Ped p = me();
    const Vector3 from = where(p);
    const int aside = scene_here(), id = scene_here();
    if (!aside || !id) { animSceneRelease(aside), animSceneRelease(id); REFUSES("animSceneMake 0"); }
    scene_until(aside, 1);
    const BOOL bound = animSceneBind(aside, kPedEntry, p), aside_out = animSceneRelease(aside);
    scene_until(id, 1);
    const BOOL started = animSceneStart(id);
    const int state = scene_until(id, 4);
    const BOOL entered = animSceneEnter(id, p, kPedEntry);
    uint32_t first = 0, now = 0;
    animSceneState(id, &first), print(g_line, sizeof g_line, "good_check %d: the player walks into the squat scene", g_step), show(0);
    UNTIL((animSceneState(id, &now), now != first)) {}
    const BOOL out = animSceneRelease(id);
    NATIVE(0x834CDF67555CB075ull, p.a, p.b, 0, 0), rest(1500); // CLEAR_PED_TASKS_IMMEDIATELY
    const Vector3 at = where(me());
    const float dx = at.x - from.x, dy = at.y - from.y;
    NEED(aside_out && out && animSceneState(id, 0) == -1, "let go %d, %d, state %d", aside_out, out, animSceneState(id, 0));
    NEED(dx * dx + dy * dy < 100, "the player stands %.1f, %.1f away from where this step began", (double)dx, (double)dy);
    NEED(started && state > 0 && (state & 4), "started %d, state %d; playing expected", started, state);
    if (!entered) REFUSES("animSceneEnter FALSE (animSceneBind %d)", bound);
    PASSED("animSceneBind %d; the player went in, the scene's state %08x, then %08x; free again", bound, first, now);
}

// ---- what the player owns

static int has(uint32_t weapon) { const Ped p = me(); return NATIVE(0x770BD74372134FD0ull, p.a, p.b, weapon, 0, 0)[0] & 255; } // HAS_PED_GOT_WEAPON
static uint32_t in_hand(void) { __attribute__((aligned(16))) uint32_t w[4] = {0}; const Ped p = me(); NATIVE(0x465FE2ABC5781BB4ull, p.a, p.b, P(w), 0, 0); return w[0] ? w[0] : 0x5595784F; } // GET_CURRENT_PED_WEAPON; the last one: empty hands
static void take_in_hand(uint32_t weapon) { const Ped p = me(); NATIVE(0xAB6883F352096D4Dull, p.a, p.b, weapon, 1, 0, 0, 1, 0); } // SET_CURRENT_PED_WEAPON
static uint32_t ammo_of(uint32_t weapon) { return (uint32_t)NATIVE(0x70CEED7D1368EFE5ull, weapon)[0]; } // _GET_DEFAULT_AMMO_TYPE_FOR_WEAPON; GET_PED_AMMO_TYPE_FROM_WEAPON knows only what the ped carries
static int rounds_of(uint32_t ammo) { const Ped p = me(); return (int)NATIVE(0xAA86B93EC62DDFCEull, p.a, p.b, ammo)[0]; } // GET_PED_AMMO_BY_TYPE
static int most_of(uint32_t weapon) { __attribute__((aligned(16))) int most[4] = {0}; const Ped p = me(); NATIVE(0x85DF36CC23E9EDD3ull, p.a, p.b, P(most), weapon); return most[0]; } // GET_MAX_AMMO
static void set_rounds(uint32_t ammo, int n) { const Ped p = me(); NATIVE(0xEE189281A02E1E0Full, p.a, p.b, ammo, (uint32_t)n, 0x3B8F078A); } // SET_PED_AMMO_BY_TYPE
static int as_before(int n) { // the weapons on the body and their rounds
    const int now = guns(g_now);
    int right = now == n;
    for (int i = 0; right && i < n; i++) { int there = 0; for (int k = 0; k < n; k++) there |= g_guns[i].weapon == g_now[k].weapon && g_guns[i].total == g_now[k].total; right = there; }
    return right;
}
static const uint32_t kTries[6] = {0x40C2BFB8, 0xB0942FB7, 0xA0F6D6A7, 0x58A6DAA2, 0x241C85A2, 0xF6A49C8C}; // small ones: two revolvers, two pistols, a machine pistol, a short shotgun
static uint32_t one_not_owned(int from) { for (int i = from; i < 6; i++) if (!has(kTries[i]) && itemCount(me(), kTries[i]) <= 0) return kTries[i]; return 0; }

static int weapon_given(void) {
    ON_FOOT;
    const uint32_t held = in_hand();
    uint32_t key = 0, ammo = 0;
    int had = 0, given = 0, tried = 0;
    const int n = guns(g_guns);
    for (int i = 0; i < 6 && !given; i++) {
        if (one_not_owned(i) != kTries[i]) continue;
        key = kTries[i], ammo = ammo_of(key), had = rounds_of(ammo), given = giveWeapon(me(), key), tried++;
    }
    if (!tried) SKIPS("the player has all six weapons this could be tried with");
    if (!given) REFUSES("FALSE for %d weapons, the last %08x", tried, key);
    const int there = has(key), counted = itemCount(me(), key), full = rounds_of(ammo), most = most_of(key), again = giveWeapon(me(), key), nothing = giveWeapon(me(), kNoItem);
    // back: as the game's scripts do it, by the number of the weapon in the hand
    take_in_hand(key);
    UNTIL_BACK(in_hand() == key) {}
    __attribute__((aligned(16))) static uint64_t which[2];
    const Ped p = me();
    if (in_hand() == key && NATIVE(0xC498B5E24B6DE1D7ull, p.a, p.b, P(which))[0] & 255) NATIVE(0x6E7EEB7AAE3C48EAull, p.a, p.b, P(which), 0xE4DF46D5); // _GET_CURRENT_PED_WEAPON_GUID, _REMOVE_WEAPON_FROM_PED_BY_GUID
    UNTIL_BACK(!has(key)) {}
    set_rounds(ammo, had), take_in_hand(held), rest(1000);
    const int left = has(key), rounds = rounds_of(ammo);
    NEED(!left && rounds == had && as_before(n), "%08x was given, but it is not as before: still there %d, rounds %d (%d before), the weapons on the body %s", key, left, rounds, had, as_before(n) ? "right" : "changed");
    NEED(there && again && !nothing && full >= most, "%08x: there %d, count %d, %d of %d rounds, given again %d, a weapon that is none %d; 1, 1, all of them, 1, 0 expected", key, there, counted, full, most, again, nothing);
    PASSED("%08x came (count %d) with %d rounds and is gone again", key, counted, full);
}
static int item_given(void) {
    const uint32_t ammo = ammo_of(0x63701876); // of the Duke 1922
    const int was = itemCount(me(), ammo), rounds = rounds_of(ammo);
    if (!ammo || was < 0) REFUSES("itemCount %d for the ammunition %08x", was, ammo);
    if (was) { set_rounds(ammo, rounds - 1); UNTIL(itemCount(me(), ammo) == was - 1) {} } // room for one, however many there are
    const int from = itemCount(me(), ammo);
    const BOOL given = giveItem(me(), ammo, 1), none = giveItem(me(), kNoItem, 1), zero = giveItem(me(), ammo, 0);
    const int now = itemCount(me(), ammo);
    set_rounds(ammo, rounds);
    UNTIL_BACK(itemCount(me(), ammo) == was) {}
    const int back = itemCount(me(), ammo);
    NEED(back == was, "%d rounds before, %d now", was, back);
    if (!given) { NEED(now == from, "FALSE, but %d became %d", from, now); REFUSES("FALSE for one round of pistol ammunition (%d of %08x)", from, ammo); }
    NEED(now == from + 1 && !none && !zero, "%d became %d, an item that is none %d, a count of 0 %d; one more, 0, 0 expected", from, now, none, zero);
    PASSED("pistol ammunition %d, %d, and %d again", from, now, back);
}
static int wheel_item(void) {
    ON_FOOT;
    const uint32_t held = in_hand(), key = one_not_owned(0);
    const int n = guns(g_guns);
    if (!key) SKIPS("the player has everything this could be tried with");
    const uint32_t ammo = ammo_of(key);
    const int had = rounds_of(ammo);
    const BOOL before = wheelItemHas(key), added = wheelItemAdd(key), there = wheelItemHas(key);
    if (added) rest(1500);
    const BOOL still = wheelItemHas(key), out = added ? wheelItemRemove(key) : TRUE;
    rest(2000);
    const BOOL after = wheelItemHas(key);
    set_rounds(ammo, had), take_in_hand(held), rest(1000);
    NEED(!after && as_before(n), "%08x: still in the wheel %d, the weapons on the body %s", key, after, as_before(n) ? "right" : "changed");
    if (!added) REFUSES("wheelItemAdd FALSE for %08x", key);
    NEED(!before && there && still && out, "%08x: before %d, after wheelItemAdd %d, 1.5 s later %d, taken out %d; 0, 1, 1, 1 expected", key, before, there, still, out);
    PASSED("%08x in the wheel, then out, and it stays out", key);
}
static int money_moved(void) {
    const int64_t was = moneyGet(VH_MONEY_WALLET);
    int64_t more, back;
    if (was < 0) REFUSES("moneyGet %lld", was);
    const BOOL in = moneyAdd(VH_MONEY_WALLET, 100);
    if (!in) REFUSES("moneyAdd FALSE for 100 dollars (the wallet holds %lld)", was);
    UNTIL((more = moneyGet(VH_MONEY_WALLET)) == was + 100) {}
    const BOOL out = moneyAdd(VH_MONEY_WALLET, -100);
    UNTIL_BACK((back = moneyGet(VH_MONEY_WALLET)) == was) {}
    const BOOL savings = moneyAdd(VH_MONEY_SAVINGS, 100), stash = moneyAdd(VH_MONEY_STASH, -100);
    NEED(back == was, "%lld before, %lld now (taken out: %d)", was, back, out);
    NEED(more == was + 100 && out, "%lld became %lld, taken out %d; 100 more and 1 expected", was, more, out);
    NEED(!savings && !stash, "into the savings %d, out of the stash %d; both refused expected", savings, stash);
    PASSED("%lld, %lld, %lld", was, more, back);
}
static int stats_set(void) {
    float was[4], now[4], back[4];
    int set = 0, held = 0, right = 0;
    for (int i = 0; i < 4; i++) if (!weaponStatGet(kRifle, kStats[i], &was[i])) REFUSES("weaponStatGet FALSE for %s", kStats[i]);
    for (int i = 0; i < 4; i++) set += weaponStatSet(kRifle, kStats[i], was[i] + 0.5f);
    rest(500);
    for (int i = 0; i < 4; i++) held += weaponStatGet(kRifle, kStats[i], &now[i]) && now[i] == was[i] + 0.5f;
    const BOOL high = weaponStatSet(kRifle, kStats[0], 101), cleared = weaponStatClear(kRifle, 0), again = weaponStatClear(kRifle, 0);
    for (int i = 0; i < 4; i++) right += weaponStatGet(kRifle, kStats[i], &back[i]) && back[i] == was[i];
    NEED(right == 4, "%d of 4 numbers of the rifle are back", right);
    if (!set) REFUSES("weaponStatSet FALSE for all four");
    NEED(set == 4 && held == 4 && !high && cleared && !again, "set %d, held %d, 101 taken %d, cleared %d, again %d; 4, 4, 0, 1, 0 expected", set, held, high, cleared, again);
    PASSED("the rifle's four numbers up by 0.5 and back");
}
static int body_control(uint32_t id, float* v) { const int n = pedBody(me(), g_body, 1024); for (int i = 0; i < n && i < 1024; i++) if (g_body[i].id == id) return *v = g_body[i].value, 1; return 0; }
static int near(float a, float b, float by) { return a - b < by && b - a < by; }
static int body_set(void) {
    const uint32_t belly = 0xEFC858C0;
    float was, now = 0, back = 0;
    if (!body_control(belly, &was)) REFUSES("the player has no control %08x", belly);
    const BOOL set = pedBodySet(me(), belly, 1), none = pedBodySet(me(), kNoItem, 0), high = pedBodySet(me(), belly, 11);
    if (set) UNTIL(body_control(belly, &now) && near(now, 1, 0.01f)) {}
    if (set) rest(2000);
    const BOOL undone = pedBodySet(me(), belly, was);
    UNTIL_BACK(body_control(belly, &back) && near(back, was, 0.01f)) {}
    NEED(undone && near(back, was, 0.01f), "%.2f before, %.2f now (put back: %d)", (double)was, (double)back, undone);
    if (!set) REFUSES("pedBodySet FALSE");
    NEED(near(now, 1, 0.01f) && !none && !high, "it became %.2f, a control nobody has %d, 11 taken %d; 1.00, 0, 0 expected", (double)now, none, high);
    PASSED("%.2f, 1.00 for 2 s, %.2f", (double)was, (double)back);
}
static int ammo_at(uint32_t weapon, VhAmmo* out) { const int n = guns(g_now); for (int i = 0; i < n; i++) if (g_now[i].weapon == weapon) return *out = g_now[i], 1; return 0; }
static int ammo_set(void) {
    VhAmmo w = {0}, now = {0}, back = {0};
    const int n = guns(g_guns);
    if (n < 0) REFUSES("pedAmmo %d", n);
    for (int i = 0; i < n && !w.total; i++) w = g_guns[i];
    if (!w.total) SKIPS("no weapon with rounds on the body");
    const int rounds = w.total > w.rounds ? w.rounds : w.rounds - 1;
    const BOOL set = pedAmmoSet(me(), w.weapon, rounds, w.total - 1);
    ammo_at(w.weapon, &now);
    const BOOL undone = pedAmmoSet(me(), w.weapon, w.rounds, w.total);
    ammo_at(w.weapon, &back);
    const BOOL less = pedAmmoSet(me(), w.weapon, 5, 4), many = pedAmmoSet(me(), w.weapon, 1, 100001), none = pedAmmoSet(me(), kNoItem, 1, 2);
    rest(300);
    NEED(back.rounds == w.rounds && back.total == w.total && as_before(n), "%d of %d before, %d of %d now (put back: %d)", w.rounds, w.total, back.rounds, back.total, undone);
    if (!set) REFUSES("FALSE for %08x, %d of %d", w.weapon, rounds, w.total - 1);
    NEED(now.rounds == rounds && now.total == w.total - 1 && !less && !many && !none, "%d of %d came, %d of %d expected; wrong numbers taken: %d %d %d", now.rounds, now.total, rounds, w.total - 1, less, many, none);
    PASSED("%08x: %d of %d, %d of %d and back", w.weapon, w.rounds, w.total, now.rounds, now.total);
}

// ---- cars that stand about: changed for a moment and put back

static int plate_set(void) {
    Vehicle all[9];
    char was[9] = "", now[9] = "", back[9] = "";
    const int n = cars(all, 9);
    int at = 0;
    if (!n) SKIPS("no car within 60 m");
    while (at < n && !vehiclePlateGet(all[at], was, sizeof was)) at++;
    if (at == n) REFUSES("vehiclePlateGet FALSE for the %d nearest cars", n);
    const Vehicle car = all[at];
    const BOOL empty = vehiclePlateSet(car, ""), too_long = vehiclePlateSet(car, "ABCDEFGHI"), sign = vehiclePlateSet(car, "AB-12"), set = vehiclePlateSet(car, "gd7  42z");
    vehiclePlateGet(car, now, sizeof now);
    if (set) rest(2000);
    if (set) vehiclePlateSet(car, was);
    vehiclePlateGet(car, back, sizeof back);
    NEED(same(back, was), "\"%s\" before, \"%s\" now", was, back);
    NEED(!empty && !too_long && !sign, "an empty text %d, 9 letters %d, a sign %d taken; none expected", empty, too_long, sign);
    if (!set) REFUSES("FALSE, and the plate stays \"%s\": as documented for a car that is drawn already", now);
    NEED(same(now, "GD7  42Z"), "\"%s\" came, \"GD7  42Z\" expected", now);
    PASSED("\"%s\", \"%s\", \"%s\"", was, now, back);
}
static int handling(uint32_t field, float times, int hold) {
    float was, now = 0, held = 0, back = 0;
    WITH_CAR;
    if (!vehicleHandlingGet(car, field, &was)) REFUSES("vehicleHandlingGet FALSE");
    const float to = was * times;
    const BOOL set = vehicleHandlingSet(car, field, to);
    vehicleHandlingGet(car, field, &now), rest(hold), vehicleHandlingGet(car, field, &held);
    const BOOL unknown = vehicleHandlingSet(car, 0x12345678, 1);
    vehicleHandlingReset(car), rest(200), vehicleHandlingGet(car, field, &back);
    NEED(near(back, was, was / 1000), "%.2f before, %.2f after vehicleHandlingReset", (double)was, (double)back);
    if (!set) REFUSES("vehicleHandlingSet FALSE for %.2f", (double)to);
    NEED(near(now, to, to / 1000) && near(held, to, to / 1000) && !unknown, "%.2f came, %.2f after a moment, %.2f expected; a number nobody knows taken %d", (double)now, (double)held, (double)to, unknown);
    PASSED("%.2f, %.2f held for %d ms, %.2f", (double)was, (double)held, hold, (double)back);
}
static int handling_speed(void) { return handling(VH_HANDLING_TOP_SPEED, 1.1f, 1000); }
static int handling_mass(void) { return handling(VH_HANDLING_MASS, 1.2f, 3000); }
static int pedal(void) {
    WITH_CAR;
    const BOOL which = vehiclePedal(car, 7, 0.5f, 50), much = vehiclePedal(car, VH_PEDAL_GAS, 1.5f, 50), no_time = vehiclePedal(car, VH_PEDAL_GAS, 0.5f, 0), long_time = vehiclePedal(car, VH_PEDAL_GAS, 0.5f, 201), none = vehiclePedal((Vehicle){0, 0}, VH_PEDAL_GAS, 0.5f, 50);
    const BOOL brake = vehiclePedal(car, VH_PEDAL_BRAKE, 1, 100);
    rest(400);
    NEED(!which && !much && !no_time && !long_time && !none, "wrong ones taken: pedal 7 %d, value 1.5 %d, 0 ms %d, 201 ms %d, no car %d; none expected", which, much, no_time, long_time, none);
    if (!brake) REFUSES("FALSE for the brake, 100 ms");
    PASSED("the brake for 100 ms");
}
static int siren(void) {
    WITH_CAR;
    const BOOL on = vehicleSirenTraffic(car, TRUE);
    rest(1000);
    const BOOL off = vehicleSirenTraffic(car, FALSE), none = vehicleSirenTraffic((Vehicle){0, 0}, TRUE);
    if (!on) REFUSES("FALSE");
    NEED(off && !none, "off %d, no car %d; 1 and 0 expected", off, none);
    PASSED("on for a second, off again");
}
static uint32_t g_parts[2][512];
static int parts(Vehicle car, uint32_t* out) { const int n = getVehicleParts(car, out, 512); return n > 512 ? 512 : n; }
static int with(const uint32_t* list, int n, uint32_t part) { for (int i = 0; i < n; i++) if (list[i] == part) return 1; return 0; }
// The PICKth, round and round, of the parts in LIST that OTHER does not have; 0 when it has them all
static uint32_t lacking(const uint32_t* list, int n, const uint32_t* other, int m, int pick) {
    int count = 0;
    for (int i = 0; i < n; i++) count += !with(other, m, list[i]);
    if (count) pick %= count;
    for (int i = 0; i < n; i++) if (!with(other, m, list[i]) && !pick--) return list[i];
    return 0;
}
static int painted(void) {
    uint32_t part = 0, colour = 0, gone = 0, more = 0;
    float d = 0;
    WITH_CAR;
    const int n = parts(car, g_parts[0]);
    if (n < 0) REFUSES("getVehicleParts %d", n);
    // a paint is a preset: the car's list gets the parts it stands for, never the paint itself (ViceHook's docs/research/vehicle-parts.md). Red when green changes nothing: the car is that green already
    int m = n, came = 0;
    BOOL set = TRUE;
    for (int i = 0; i < 2 && set && !came; i++) {
        set = vehiclePaintNearest(car, 1, i ? 0xE01010 : 0x00B020, &part, &colour, &d), rest(2000), m = parts(car, g_parts[1]);
        for (int k = 0; k < m; k++) came += !with(g_parts[0], n, g_parts[1][k]);
    }
    int k = m, went = 0;
    for (int i = 0; i < n; i++) went += !with(g_parts[1], m, g_parts[0][i]);
    // a paint is several parts (colour, shine, kind): all it took the place of go on again, one after the other, then what is left of it goes off
    for (int i = 0; i < 30; i++) {
        gone = lacking(g_parts[0], n, g_parts[1], k, i), more = lacking(g_parts[1], k, g_parts[0], n, i);
        if (gone) addVehiclePart(car, gone); else if (more) removeVehiclePart(car, more); else break;
        rest(150), k = parts(car, g_parts[1]);
    }
    NEED(!gone && !more, "%d parts before, %d now, not the same ones: %08x is missing, %08x too many (new paint %08x took the place of %d)", n, k, gone, more, part, went);
    if (!set) REFUSES("FALSE");
    NEED(came, "the car's %d parts stayed the same with the paint %08x", n, part);
    PASSED("paint %08x (#%06x, %.1f from the colour asked for), %d parts, for 2 s, then the %d it took the place of again", part, colour, (double)d, came, went);
}

static const Step kSteps[] = {
    {"file created", file_created, kWindows}, {"file emptied", file_emptied, kWindows}, {"file overwritten", file_overwritten, kWindows}, {"file deleted", file_deleted, kWindows},
    {"folder listed", folder_listed, kWindows}, {"ini read and written", ini_kept, kWindows}, {"thread that ends", thread_ends, kWindows}, {"event", event_set, kWindows}, {"mutex", mutex_held, kWindows},
    {"CreateProcess refused", process_refused, kWindows}, {"socket refused", socket_refused, kWindows}, {"path outside refused", outside_refused, kWindows}, {"C++ exception", exception_caught, kWindows},
    {"getPadKind", pad_kind, 0}, {"getMouseState", mouse_state, 0}, {"getHookKey setHookKey", hook_keys, 0}, {"getPluginTime", plugin_time, 0}, {"setPerfLog", perf_log, 0}, {"supportBundle", support_bundle, 0},
    {"updatesState updatesCheck updatesStatus updatesList", updates, 0},
    {"textLabelSet textLabelGet textLabelClear", label_new, 0}, {"textLabelSet textLabelClear", label_theirs, 0},
    {"pauseRowAdd pauseRowInfo pauseRowPass pauseRowRemove", pause_rows, 0}, {"settingsSectionAdd settingsSectionRemove settingsRowAdd settingsRowRemove", settings_rows, 0},
    {"captureScreen captureScreenState", capture_game, 0}, {"captureScreen", capture_all, 0},
    {"createTextureFromPixels setTexturePixels getImageInfo", from_pixels, 0}, {"createTexture", from_file, 0}, {"createTexture", from_store, 0},
    {"catalogGet catalogGetError", list_vehicles, 0}, {"catalogGet", list_peds, 0}, {"catalogGet", list_weapons, 0}, {"catalogGet", list_clothes, 0},
    {"thumbGet thumbGetError", thumb_vehicle, 0}, {"thumbGet", thumb_ped, 0}, {"thumbGet", thumb_weapon, 0}, {"thumbGet", thumb_clothes, 0},
    {"gameAtlas gameAtlasError gameAtlasFont gameAtlasGlyph gameAtlasIcon gameAtlasIconName", atlas, 0}, {"gameAtlasAt gameAtlasAtError gameAtlasAtGlyph gameAtlasAtIcon", atlas_at, 0},
    {"gameAtlasSdf gameAtlasSdfError gameAtlasSdfGlyph drawImagePartSdf", atlas_field, 0}, {"drawGameText", game_text, 0}, {"createFont getTextHeight", font_made, 0}, {"drawBlur", blurred, 0},
    {"pictureDictionaryLoad", dictionaries, 0}, {"uiPictureSwap uiPictureRestore", ui_picture, 0}, {"mapSpriteAdd", sprite_added, 0}, {"mapSpriteSwap mapSpriteRestore", sprite_swapped, 0},
    {"textureSwapAdd textureSwapReads textureSwapRemove", swap_added, 0}, {"textureReplace", replaced, 0}, {"streamFiles", stream_files, 0}, {"mapMarkerInfo mapMarkerScale", marker_info, 0},
    {"moneyGet", money_read, 0}, {"itemCount", items_counted, 0}, {"pedAmmo", ammo_read, 0}, {"weaponStatGet", stats_read, 0}, {"pedBody", body_read, 0}, {"pedsDressed", people_dressed, 0},
    {"vehiclePlateGet", plate_read, 0}, {"vehicleHandlingGet", handling_read, 0}, {"vehicleWheels", wheels_read, 0}, {"paintNearest", paint_found, 0},
    {"getFlowState setFlowRunning", flow_state, 0}, {"getFlowActiveNodes", flow_nodes, 0}, {"flowRun", flow_line, 0}, {"scriptList", scripts_listed, 0}, {"scriptStatics", statics_read, 0}, {"scriptNativeAs", native_as, 0},
    {"phoneThreads", phone_threads, 0}, {"phoneMessages phoneMessageState", phone_messages, 0}, {"phoneContacts", phone_contacts, 0}, {"phoneSims phoneSimThreads", phone_sims, 0},
    {"phoneReminders", phone_reminders, 0}, {"phoneCall", phone_call, 0}, {"phoneAppBadge", phone_badge, 0},
    {"radioStationAdd", radio_silent, 0}, {"radioStationAdd radioStationIcon radioStationTune radioStationNow radioStationRemove", radio_played, 0},
    {"animSceneMake animSceneList animSceneState animSceneSet animSceneGet animSceneStart animSceneRelease", scene, 0}, {"animSceneBind animSceneEnter", scene_entered, kChanges},
    {"giveWeapon", weapon_given, kChanges}, {"giveItem itemCount", item_given, kChanges}, {"wheelItemAdd wheelItemHas wheelItemRemove", wheel_item, kChanges}, {"moneyAdd", money_moved, kChanges},
    {"weaponStatSet weaponStatClear", stats_set, kChanges}, {"pedBodySet", body_set, kChanges}, {"pedAmmoSet", ammo_set, kChanges},
    {"vehiclePlateSet", plate_set, kChanges}, {"vehicleHandlingSet vehicleHandlingReset", handling_speed, kChanges}, {"vehiclePedal", pedal, kChanges}, {"vehicleSirenTraffic", siren, kChanges}, {"vehiclePaintNearest", painted, kChanges},
    {"vehicleHandlingSet", handling_mass, kChanges | kNamed}, {"scriptFunctionCall", function_called, kNamed},
};
enum { kCount = sizeof kSteps / sizeof *kSteps, kScreenStep = 25 };

// ---- which steps run, and what the last start left behind

static int in_list(const char* list, int n, int* named) { // "all", numbers, ranges; named: the number stands there by itself
    int yes = 0;
    for (const char* p = list; *p;) {
        if (p[0] == 'a' && p[1] == 'l' && p[2] == 'l') { yes = 1, p += 3; continue; }
        if (!digit(*p)) { p++; continue; }
        const int from = number(&p);
        int to = from;
        if (*p == '-') p++, to = digit(*p) ? number(&p) : kCount;
        else if (from == n && named) *named = 1;
        yes |= n >= from && n <= to;
    }
    return yes;
}
enum { kStoredMs = 2600 }; // the loader puts what mods write on the disk every 2 s; a game that is gone writes nothing any more
static void mark(int n) { char t[16]; print(t, sizeof t, "%d\n", n), save(file("running.txt"), kAlways, t, length(t)); }
static void look_back(void) {
    char t[16] = "";
    const char* p = t;
    configGetString(0, "crashed", "", g_crashed, sizeof g_crashed);
    const int got = load(file("running.txt"), t, sizeof t - 1), n = got > 0 ? number(&p) : 0;
    if (n >= 1 && n <= kCount) {
        if (!in_list(g_crashed, n, 0)) print(g_crashed + length(g_crashed), (int)sizeof g_crashed - length(g_crashed), "%s%d", g_crashed[0] ? "," : "", n), configSet(0, "crashed", g_crashed);
        say("the last start ended in the middle of step %d %s: it is left out from now on (crashed= in the .ini)", n, kSteps[n - 1].name);
        mark(0), rest(kStoredMs + 700); // the .ini is written half a second after the change
    }
    g_screens = !in_list(g_crashed, kScreenStep, 0) && !in_list(g_crashed, kScreenStep + 1, 0);
}
static int can_run(const Step* s) { // what getHookFeature says about each function in its name
    char one[60];
    for (const char* p = s->name; *p && !(s->is & kWindows); p += *p == ' ') {
        int n = 0;
        while (*p && *p != ' ' && n < 59) one[n++] = *p++;
        one[n] = 0;
        const int f = getHookFeature(one);
        if (f != 1) return end_with(f ? FAIL : REFUSED, "getHookFeature(\"%s\") is %d%s", one, f, f ? ", 1 expected" : ": it says it cannot work here");
    }
    return PASS;
}
static int in_the_world(void) { // the player is there and the picture is the game's own
    const uint32_t busy = VH_STATE_LOADING | VH_STATE_FADED_OUT | VH_STATE_FADING | VH_STATE_SWITCHING | VH_STATE_CUTSCENE | VH_STATE_DEAD | VH_STATE_NOT_READY;
    return !no_one(me()) && !(gameState(0) & busy);
}
static void settle(int ms) { for (int calm = 0; !in_the_world() || calm < ms;) { const int took = frame(); calm = in_the_world() ? calm + took : 0; } }
static void run(void) {
    int count[KINDS] = {0};
    for (int i = 0; i < kCount; i++) {
        const Step* const s = &kSteps[i];
        int named = 0, kind;
        g_step = i + 1, g_came[0] = 0;
        if (g_step < g_from || !in_list(g_steps, g_step, &named) || in_list(g_crashed, g_step, 0)) continue;
        say("STEP %d %s: start", g_step, s->name);
        print(g_line, sizeof g_line, "good_check %d of %d: %s", g_step, kCount, s->name);
        if (s->is & kNamed && !named) kind = end_with(SKIP, "runs only when its number stands in steps= by itself, as in steps=all,%d", g_step);
        else if (s->is & kChanges && !g_changes) kind = end_with(SKIP, "changes=0");
        else if ((kind = can_run(s)) == PASS) settle(0), mark(g_step), rest(kStoredMs), g_left = g_patience, kind = s->run(), g_draw = 0, mark(0);
        say("STEP %d %s: %s%s%s", g_step, s->name, kKinds[kind], g_came[0] ? " " : "", g_came), count[kind]++;
    }
    rest(kStoredMs); // until the file says that no step runs: from RESULT on the game may be closed
    static char left[400];
    for (int i = 1; i <= kCount; i++) if (in_list(g_crashed, i, 0)) print(left + length(left), (int)sizeof left - length(left), "%s %d %s", left[0] ? "," : ", crashed before and left out:", i, kSteps[i - 1].name);
    print(g_line, sizeof g_line, "good_check: %d pass, %d fail, %d refused, %d skipped", count[PASS], count[FAIL], count[REFUSED], count[SKIP]);
    say("RESULT %d pass, %d fail, %d refused, %d skipped%s", count[PASS], count[FAIL], count[REFUSED], count[SKIP], left);
    rest(20000), g_line[0] = 0;
}
static void script(void) {
    CreateDirectoryA(file(""), 0);
    configGetString(0, "steps", "all", g_steps, sizeof g_steps);
    g_from = configGetInt(0, "from", 1), g_patience = configGetInt(0, "wait", 10) * 1000, g_changes = configGetBool(0, "changes", FALSE), g_keep = configGetBool(0, "keep_rows", FALSE);
    say("good_check: %d steps, steps=%s, from=%d, wait=%d, changes=%d, keep_rows=%d", kCount, g_steps, g_from, g_patience / 1000, g_changes, g_keep);
    settle(4000), look_back(), run();
    for (;;) scriptWait(1000);
}

__declspec(dllexport) int DllMain(void* module, DWORD reason, void* unused) {
    (void)unused;
    if (reason == DLL_PROCESS_ATTACH) {
        DWORD n = GetModuleFileNameA(module, g_stem, 260);
        while (n && g_stem[n] != '.') n--;
        g_stem[n] = 0, print(g_home, sizeof g_home, "%s\\", g_stem);
        scriptRegister(module, script);
    } else if (reason == DLL_PROCESS_DETACH) scriptUnregister(module);
    return 1;
}
