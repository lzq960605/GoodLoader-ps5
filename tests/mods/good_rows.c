// good_rows.asi: our own small Windows mod that shows on a console whether the table of the PC game's functions is right. Build: ./build.sh
// It calls thirteen harmless ones at their places in the PC game, as a PC mod does it, and compares each answer with that of the native the PC game has over it; the last one calls a function of this mod. Then the way from a handle to the game's own
// object and back, the pool of people, and what a call costs. It changes nothing in the game. In its log: one line for each, and "all agree" or how many do not; the same on the screen, upper left.
#include <stddef.h>
#include <stdint.h>
int _fltused = 0;
#define IMP __declspec(dllimport)
IMP void scriptRegister(void*, void (*)(void)); IMP void scriptUnregister(void*); IMP void scriptWait(uint32_t);
IMP void nativeInit(uint64_t); IMP void nativePush64(uint64_t); IMP uint64_t* nativeCall(void);
IMP void drawRect(float, float, float, float, uint32_t); IMP void drawText(const char*, float, float, float, uint32_t, int); IMP int modLog(const char*); IMP void* getGameBase(void);
IMP int QueryPerformanceCounter(int64_t*); IMP int QueryPerformanceFrequency(int64_t*);

void* memset(void* d, int c, size_t n) { volatile unsigned char* p = d; while (n--) *p++ = (unsigned char)c; return d; }
void* memcpy(void* d, const void* s, size_t n) { volatile unsigned char* p = d; const unsigned char* q = s; while (n--) *p++ = *q++; return d; }
static char* put(char* p, const char* s) { while (*s) *p++ = *s++; *p = 0; return p; }
static char* num(char* p, int64_t v) { char b[24]; int n = 0; if (v < 0) *p++ = '-', v = -v; do b[n++] = (char)('0' + v % 10); while (v /= 10); while (n) *p++ = b[--n]; *p = 0; return p; }
static char* hex(char* p, uint64_t v) { int s = 60; while (s && !(v >> s & 15)) s -= 4; for (; s >= 0; s -= 4) *p++ = "0123456789abcdef"[v >> s & 15]; *p = 0; return p; }

typedef struct { uint64_t a, b; } Ref;
typedef struct { float x, y, z, w; } Vec;
static uint8_t* g_game;
static int g_right, g_wrong;
static char g_first[120], g_lines[3][160];
#define AT(type, rva) ((type)(g_game + (rva)))
static uint32_t bits(float f) { uint32_t v; memcpy(&v, &f, 4); return v; }

static uint64_t* native(uint64_t id, const uint64_t* args, int n) { nativeInit(id); for (int i = 0; i < n; i++) nativePush64(args[i]); return nativeCall(); }
static void compare(uint32_t rva, const char* what, uint64_t row, uint64_t same) {
    char b[200], *p = put(b, row == same ? "ok    +0x" : "WRONG +0x");
    p = hex(p, rva), p = put(p, " "), p = put(p, what), p = put(p, ": the row says 0x"), p = hex(p, row), p = put(p, ", the native 0x"), hex(p, same), modLog(b);
    if (row == same) { g_right++; return; }
    if (!g_wrong++) p = put(g_first, "first wrong: +0x"), hex(p, rva);
}

static Ref player(void) { const uint64_t* const r = native(0x6471F11FF69D8A77ull, 0, 0); return r ? (Ref){r[0], r[1]} : (Ref){0, 0}; } // PLAYER_PED_ID
static int there(void) { const Ref p = player(); const uint64_t a[2] = {p.a, p.b}; return p.a && (uint8_t)native(0xD1F0E9882BD42914ull, a, 2)[0]; } // DOES_ENTITY_EXIST

static struct { void *given, *field; uint64_t times; } g_called;
static void for_field(void* given, void* field) { g_called.given = given, g_called.field = field, g_called.times++; }

static void rows(void) {
    Ref ped = player();
    uint64_t a[4] = {ped.a, ped.b, 0, 0};
    { const int row = AT(int (*)(const Ref*), 0x5dab190)(&ped); compare(0x5dab190, "health of the player", (uint32_t)row, (uint32_t)native(0x158c3f087dc97878ull, a, 2)[0]); }
    { const float row = AT(float (*)(const Ref*), 0x5e8f300)(&ped); compare(0x5e8f300, "stamina", bits(row), (uint32_t)native(0x76c5574a88a5e358ull, a, 2)[0]); }
    { const uint8_t row = AT(uint8_t (*)(const Ref*), 0x4c20320)(&ped); compare(0x4c20320, "is the player a pickup", row, (uint8_t)native(0x825515c26104924ull, a, 2)[0]); }
    { a[2] = 0xf84b15c2; const int row = AT(int (*)(const Ref*, uint32_t), 0x5e8bec0)(&ped, 0xf84b15c2); compare(0x5e8bec0, "ammunition of a kind", (uint32_t)row, (uint32_t)native(0xaa86b93ec62ddfceull, a, 3)[0]); }
    { // a result by a pointer, a handle by value and a real number
        Vec row = {0, 0, 0, 0}, same; const float far = 2.5f; a[2] = bits(far);
        Vec* const back = AT(Vec* (*)(Vec*, const Ref*, float), 0x21451c0)(&row, &ped, far); memcpy(&same, native(0xef631c3eeea7fb66ull, a, 3), sizeof same);
        compare(0x21451c0, "2.5 m ahead: the pointer", (uint64_t)back, (uint64_t)&row), compare(0x21451c0, "x", bits(row.x), bits(same.x)), compare(0x21451c0, "y", bits(row.y), bits(same.y)), compare(0x21451c0, "z", bits(row.z), bits(same.z));
    }
    { const uint64_t model = native(0x6def2c9a2589560cull, a, 2)[0], other = model + 1; // GET_ENTITY_MODEL
      compare(0x1b95e00, "is the player's model there", AT(uint8_t (*)(uint64_t), 0x1b95e00)(model), (uint8_t)native(0x622a2e49ed7c4747ull, &model, 1)[0]);
      compare(0x1b95e00, "a model there is not", AT(uint8_t (*)(uint64_t), 0x1b95e00)(other), (uint8_t)native(0x622a2e49ed7c4747ull, &other, 1)[0]); }
    { uint64_t row = 0, same = 0; int n = 0; // which scripts run
      for (uint64_t id = 1; id <= 300; id++) { const uint32_t r = AT(uint32_t (*)(uint32_t), 0x5e52510)((uint32_t)id), s = (uint32_t)native(0xca4d7c2f8db34762ull, &id, 1)[0]; row = row * 31 + r, same = same * 31 + s, n += r != 0; }
      char what[60]; num(put(what, "names of the scripts 1 to 300, running: "), n), compare(0x5e52510, what, row, same); }
    static const struct { uint32_t rva; uint64_t id; const char* what; } kAsk[] = {{0x2104af0, 0xfddc69cd2e8ecc64ull, "a hint of the camera"}, {0x14b7a0, 0xce552407408387f8ull, "the cinematic camera"}, {0x208dc00, 0x7a1b32df74b52d9aull, "the idle camera"},
        {0x208db80, 0x430b50dc8065bd9ull, "faded in"}, {0x5dad5b0, 0x5d10dbf313339cull, "fading in"}};
    for (int i = 0; i < 5; i++) compare(kAsk[i].rva, kAsk[i].what, AT(uint8_t (*)(void), kAsk[i].rva)(), (uint8_t)native(kAsk[i].id, 0, 0)[0]);

    { // the game calls a function of ours: it looks which field an object of this kind has, and the object is ours too
        static uint32_t object[32];
        object[0x48 / 4] = 13, object[0x60 / 4] = 1;
        AT(void (*)(void*, void*, void (*)(void*, void*)), 0x4d1a300)(object, &g_called, for_field);
        compare(0x4d1a300, "the game called a function of ours", g_called.times, 1), compare(0x4d1a300, "with what we handed on", (uint64_t)g_called.given, (uint64_t)&g_called), compare(0x4d1a300, "and the field", (uint64_t)g_called.field, (uint64_t)&object[0x60 / 4]);
    }

    // from the handle to the object and back; the object stands in the pool of people
    uint8_t* const object = AT(uint8_t* (*)(const Ref*), 0x7ba630)(&ped);
    Ref again = {0, 0};
    AT(Ref* (*)(uint8_t*, Ref*, int), 0x2a6520)(object, &again, 2);
    compare(0x2a6520, "handle, object, handle", again.a, ped.a), compare(0x2a6520, "its second half", again.b, ped.b);
    const uint64_t* const pool = *AT(uint64_t* const*, 0xabb6918);
    int stands = 0;
    if (pool) for (uint32_t i = 0; i < (uint32_t)(pool[1] >> 32); i++) stands += pool[0] + (uint64_t)i * (uint32_t)pool[1] == (uint64_t)object;
    compare(0xabb6918, "the player stands in the pool of people", (uint64_t)stands, 1), compare(0xab56e38, "the player's place in the PC game", (uint64_t)*AT(uint8_t* const*, 0xab56e38), (uint64_t)object);

    enum { kTurns = 2000 };
    volatile uint32_t sum = 0;
    int64_t second, at[3];
    QueryPerformanceFrequency(&second), QueryPerformanceCounter(at); for (int i = 0; i < kTurns; i++) sum += AT(uint8_t (*)(void), 0x2104af0)();
    QueryPerformanceCounter(at + 1); for (int i = 0; i < kTurns; i++) sum += (uint8_t)native(0xfddc69cd2e8ecc64ull, 0, 0)[0];
    QueryPerformanceCounter(at + 2);
    char* p = put(g_lines[1], "one call takes: by the row ");
    for (int i = 0; i < 2; i++) { // in hundredths of a microsecond
        const int64_t v = (at[i + 1] - at[i]) * 100000000 / second / kTurns;
        p = num(p, v / 100), *p++ = '.', p = num(p, v / 10 % 10), p = num(p, v % 10), p = put(p, i ? " us" : " us, by the native ");
    }
    modLog(g_lines[1]);
}

static void script(void) {
    g_game = getGameBase();
    while (!there()) scriptWait(500); // the game is still loading
    scriptWait(3000), rows();
    char* p = put(g_lines[0], g_wrong ? "good_rows: WRONG " : "good_rows: all agree, "); p = num(p, g_wrong ? g_wrong : g_right), put(p, g_wrong ? " times" : " answers");
    put(g_lines[2], g_first), modLog(g_lines[0]);
    for (;;) {
        drawRect(0.02f, 0.10f, 0.30f, 0.115f, 0x101018d0), drawRect(0.02f, 0.10f, 0.30f, 0.004f, g_wrong ? 0xff5050ff : 0x50e080ff);
        for (int i = 0; i < 3; i++) drawText(g_lines[i], 0.03f, 0.112f + 0.03f * (float)i, 0.022f, 0xffffffff, 0);
        scriptWait(0);
    }
}

__declspec(dllexport) int DllMain(void* module, uint32_t reason, void* unused) {
    (void)unused;
    if (reason == 1) scriptRegister(module, script);
    else if (reason == 0) scriptUnregister(module);
    return 1;
}
