// Our check mod (tests/mods/good_check.c) in our real Windows and ViceHook layer: the real loader, threads, files, settings, letters and pictures, above a made-up game. From the project folder, with O a folder for the results:
// tests/good_check.sh $O
// It shows that every step says PASS where the game does what it should and leaves everything as it was, that a game which refuses everything neither hangs nor breaks it, and that a step
// in which the game closed is left out at the next start. With AIRBOAT_STORE and AIRBOAT_MOVIES (tests/run.sh) also the steps about the game's own pictures and letters have something to show.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <dlfcn.h>
#include <libgen.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <pthread.h>
#include <signal.h>
#include <sys/ucontext.h>
#include <unistd.h>
#include <fcntl.h>

#include <map>
#include <set>
#include <string>
#include <vector>

#include "cars.h"
#include "drawn.h"
#include "faces.h"
#include "gamefile.h"
#include "gamepics.h"
#include "guns.h"
#include "inventory.h"
#include "labels.h"
#include "loader.h"
#include "thread.h"
#include "win.h"
#include "look.h"
#include "made_images.h"
#include "menuhooks.h"
#include "overlay.h"
#include "phone.h"
#include "phonebook.h"
#include "backdrop.h"
#include "screen.h"
#include "pixels.h"
#include "png_write.h"
#include "radio.h"
#include "scenes.h"
#include "scripts.h"
#include "spawn.h"
#include "store.h"
#include "storyflow.h"
#include "swaps.h"
#include "texobj.h"
#include "tick.h"
#include "tuning.h"
#include "ui.h"
#include "pc_code.h"
#include "pcimage.h"
#include "signals.h"
#include "stacks.h"
#include "vfs.h"
#include "vfs_disk.h"
#include "vicehook.h"
#include "who.h"
#include "world_lists.h"
#include "../port/web/picture.h"

using namespace vp;
using pe::name64;

VpGuard vp_guard;
char vp_log_text[VP_LOG_SIZE];
extern "C" { extern VpHead g_head; char __text_end; uint8_t g_test_blips[64]; const uint8_t* vp_pc_rows_at[2]; }
__asm__(".data\n.p2align 4\n.globl _g_head\n_g_head: .space 4096\n.globl __end\n__end: .space 16\n.text\n"); // what is ours ends there

static uint32_t g_ms = 1000;
static bool g_off; // the game refuses everything
static int g_dies; // the step in which the game closes, for good
static void dies(int step) { if (g_dies == step) _exit(0); }
static std::vector<std::string> g_log;
static int g_bad;
#define CHECK(...) ((__VA_ARGS__) ? void() : void((g_bad++, printf("%s:%d: %s\n", __FILE__, __LINE__, #__VA_ARGS__))))
constexpr uint32_t hash(const char* s) { return ui::joaat(s); }

// ---- the made-up game

constexpr WorldRef kPlayer = {0x11, 0x22}, kCar = {0x33, 0x44};
constexpr uint32_t kCash = 0x7C407083, kEmptyHands = 0x5595784F, kPistol = 0x63701876, kRifle = 0x298D4E30, kBullets = 0xA0000001, kCarNumber = 5;
constexpr uint32_t kWeapons[] = {kPistol, kRifle, 0x40C2BFB8, 0xB0942FB7, 0xA0F6D6A7, 0x58A6DAA2, 0x241C85A2, 0xF6A49C8C, 0x29E48687};
static struct {
    std::map<uint32_t, int> has{{kPistol, 1}, {kBullets, 40}};
    std::map<uint32_t, int> magazine{{kPistol, 9}};
    int64_t money[4] = {900, 500, 30, 7};
    uint32_t hand = kEmptyHands, radio = 0xCAFE, as_script = 0;
    std::map<uint32_t, float> body{{0xEFC858C0, 0.25f}, {0x1111, 0.5f}};
    std::map<uint32_t, std::string> labels;
    std::vector<uint32_t> parts{0x99, 0xC2526BAE, 0xC2526BAF}; // the last two: the colour and the shine of its paint
    std::set<uint32_t> tiles, stations;
    std::map<uint64_t, std::pair<ui::SwapMake, void*>> swapped;
    std::set<uint32_t> sprites;
    int markers = 0, scenes = 0, phone = 0;
    bool sits = false;
    char plate[8] = {'A', 'B', '1', '2', ' ', 'X', 'Y', 'Z'};
    float drive[62], mass[32], rifle[32];
} W;
static float* g_drive = W.drive;
static std::string world() { // all of it that a step might leave changed
    std::string s;
    const auto put = [&](const char* f, auto... v) { char t[200]; snprintf(t, sizeof t, f, v...), s += t; };
    for (const auto& [k, v] : W.has) if (v) put("%08x=%d ", k, v);
    for (const auto& [k, v] : W.magazine) if (W.has[k]) put("mag %08x=%d ", k, v);
    for (const int64_t m : W.money) put("$%lld ", static_cast<long long>(m));
    put("hand %08x radio %08x as %u ", W.hand, W.radio, W.as_script);
    for (const auto& [k, v] : W.body) put("body %08x=%.3f ", k, static_cast<double>(v));
    for (const auto& [k, v] : W.labels) put("label %08x=%s ", k, v.c_str());
    for (const uint32_t p : W.parts) put("part %08x ", p);
    put("phone %d sits %d ", W.phone, W.sits);
    put("tiles %zu stations %zu swapped %zu markers %d scenes %d plate %.8s ", W.tiles.size(), W.stations.size(), W.swapped.size(), W.markers, W.scenes, W.plate);
    for (const float f : W.drive) put("%g ", static_cast<double>(f));
    for (const float f : W.rifle) put("%g ", static_cast<double>(f));
    put("drive its own %d mass %g", g_drive == W.drive, static_cast<double>(W.mass[0x4C / 4]));
    return s;
}
static bool is_weapon(uint32_t w) { for (const uint32_t k : kWeapons) if (k == w) return true; return false; }
static uint32_t rounds_for(uint32_t weapon) { return weapon == kPistol ? kBullets : weapon == 0x29E48687 || !is_weapon(weapon) ? 0 : 0xA0000002; }
static uint64_t bits(float a, float b = 0) { uint64_t r; const float f[2] = {a, b}; return memcpy(&r, f, 8), r; }

struct Marker { uint8_t record[0x150]; };
static Marker g_markers[8];
static struct { uint64_t first; uint32_t size, count; } g_pool = {reinterpret_cast<uint64_t>(g_markers), 0x150, 8};
static struct { uint64_t unused; uint32_t name; } g_sprite[8];
struct Scene { uint64_t about; int looks; bool started; std::map<uint64_t, uint64_t> values; };
static std::vector<Scene*> g_scenes;

// Functions of this game that stand in for some of the PC's (the run "rows"), each at 16 bytes as in the real one, and the person they ask about: the game's own object.
struct Person { uint8_t head[0x30], type, gap[0x6B]; uint32_t entity; uint8_t rest[0x760]; };
static_assert(offsetof(Person, entity) == 0x9C && sizeof(Person) == 0x800, "as mods read it");
static Person g_people[3];
struct alignas(16) Four { float f[4]; };
using Vec = float __attribute__((vector_size(16)));
#define ROW __attribute__((aligned(16), noinline)) static
ROW int32_t row_health(WorldRef who) { return who.a == kPlayer.a && who.b == kPlayer.b ? 187 : -1; }
ROW float row_stamina(WorldRef who) { return who.a == kPlayer.a && who.b == kPlayer.b ? 0.75f : -1; }
ROW bool row_pickup(WorldRef who) { return who.a != kPlayer.a; }
ROW int32_t row_ammo(WorldRef who, uint32_t kind) { return who.b == kPlayer.b ? W.has[kind] : -1; }
ROW Vec row_ahead(WorldRef who, float far) { return who.b == kPlayer.b ? Vec{100 + far, 200, 10, 0} : Vec{}; }
ROW bool row_model(uint64_t name) { return name == 0x1234567890abcdefull; }
ROW uint32_t row_script(uint32_t id) { return id % 7 == 3 ? 0x1000 + id : 0; }
ROW void row_field(uint8_t* object, void* given, void (*fn)(void*, void*)) { if (*reinterpret_cast<uint32_t*>(object + 0x48) == 13 && *reinterpret_cast<uint64_t*>(object + 0x60)) fn(given, object + 0x60); }
ROW bool row_yes() { return true; }
ROW bool row_no() { return false; }

static struct { uint64_t id, cells[16], ret[16]; int n; } g_native;
extern "C" void nativeInit(uint64_t id) { g_native.id = id, g_native.n = 0; }
extern "C" void nativePush64(uint64_t cell) { if (g_native.n < 16) g_native.cells[g_native.n++] = cell; }
extern "C" bool nativeExists(uint64_t) { return true; }
extern "C" uint64_t* nativeCall() {
    uint64_t *const r = static_cast<uint64_t*>(memset(g_native.ret, 0, sizeof g_native.ret)), *const c = g_native.cells;
    const uint32_t what = static_cast<uint32_t>(c[2]);
    const auto to = [&](int i) { return reinterpret_cast<uint32_t*>(c[i]); };
    static int looks;
    switch (g_native.id) {
    case 0x6471F11FF69D8A77: r[0] = kPlayer.a, r[1] = kPlayer.b; return r;                     // PLAYER_PED_ID
    case 0xD1F0E9882BD42914: r[0] = c[0] == kPlayer.a || c[0] == kCar.a; return r;             // DOES_ENTITY_EXIST
    // what the shells over those functions do
    case 0x158c3f087dc97878: r[0] = static_cast<uint64_t>(int64_t{row_health({c[0], c[1]})}); return r;
    case 0x76c5574a88a5e358: r[0] = bits(row_stamina({c[0], c[1]})); return r;
    case 0x825515c26104924: r[0] = row_pickup({c[0], c[1]}); return r;
    case 0xef631c3eeea7fb66: { float far; memcpy(&far, &what, 4); const Vec v = row_ahead({c[0], c[1]}, far); memcpy(r, &v, 16); return r; }
    case 0x6def2c9a2589560c: r[0] = 0x1234567890abcdef; return r;                              // GET_ENTITY_MODEL
    case 0x622a2e49ed7c4747: r[0] = row_model(c[0]); return r;
    case 0xca4d7c2f8db34762: r[0] = row_script(static_cast<uint32_t>(c[0])); return r;
    case 0xfddc69cd2e8ecc64: case 0x430b50dc8065bd9: r[0] = 1; return r;
    case 0x6C660BB25792A0F9: r[0] = bits(c[0] == kCar.a ? 104 : 100, 200), r[1] = bits(10); return r; // GET_ENTITY_COORDS
    case 0xE5D157829F6B52FE: if (W.sits) r[0] = kCar.a, r[1] = kCar.b; return r;               // GET_VEHICLE_PED_IS_USING
    case 0x9410969FAAADA3CB: r[0] = 10; return r;                                              // GET_ID_OF_THIS_THREAD
    case 0xA3D9B69F43D36D80: r[0] = W.as_script ? 0xBBBB : 0xAAAA; return r;                   // GET_HASH_OF_THIS_SCRIPT_NAME
    }
    if (g_off) return r;
    switch (g_native.id) {
    case 0x5C09919CEC2DCB5D: r[0] = 7; break;                                                  // GET_INVENTORY_ID_FROM_PED
    case 0x0368842118780FA2: r[0] = static_cast<uint64_t>(c[1] == kCash ? W.money[0] : W.has[static_cast<uint32_t>(c[1])]); break; // how many of an item
    case 0x770BD74372134FD0: r[0] = is_weapon(what) && W.has[what]; break;                     // HAS_PED_GOT_WEAPON
    case 0xA30CCB4C6C838EE9: r[0] = is_weapon(static_cast<uint32_t>(c[0])); break;             // IS_WEAPON_VALID
    case 0x77CCC02E92A2AE4E: r[0] = c[0] == kBullets || c[0] == 0xA0000002; break;              // a known item
    case 0xCD94608B80152C74: r[0] = W.has[what] ? rounds_for(what) : 0; break;                 // GET_PED_AMMO_TYPE_FROM_WEAPON: only of what the ped carries
    case 0x70CEED7D1368EFE5: r[0] = rounds_for(static_cast<uint32_t>(c[0])); break;            // _GET_DEFAULT_AMMO_TYPE_FOR_WEAPON
    case 0x85DF36CC23E9EDD3: *to(2) = 100, r[0] = 1; break;                                    // GET_MAX_AMMO
    case 0xAA86B93EC62DDFCE: r[0] = static_cast<uint64_t>(W.has[what]); break;                 // GET_PED_AMMO_BY_TYPE
    case 0xEE189281A02E1E0F: W.has[what] = static_cast<int>(c[3]); break;                      // SET_PED_AMMO_BY_TYPE
    case 0x465FE2ABC5781BB4: *to(2) = W.hand, r[0] = 1; break;                                 // GET_CURRENT_PED_WEAPON
    case 0xAB6883F352096D4D: if (what == kEmptyHands || W.has[what]) W.hand = what; break;     // SET_CURRENT_PED_WEAPON
    case 0xC498B5E24B6DE1D7: to(2)[0] = W.hand, to(2)[1] = 7, r[0] = 1; break;                 // _GET_CURRENT_PED_WEAPON_GUID
    case 0x6E7EEB7AAE3C48EA: W.has[*to(2)] = 0; if (W.hand == *to(2)) W.hand = kEmptyHands; break; // _REMOVE_WEAPON_FROM_PED_BY_GUID
    case 0x045C4FA1175DA798: W.phone = c[1] == hash("input_phone") ? 1 : c[1] == hash("input_game_menu_cancel") ? 0 : W.phone; break; // SET_CONTROL_VALUE_NEXT_FRAME
    case 0x0329D4DB2FC4C2D5: r[0] = W.radio; break;                                            // the station now
    case 0x53342055DCF38688: r[0] = 1; break;                                                  // the radio is on
    case 0x883D2D2F45FE9C4D: r[0] = c[0] == name64("hud_textures") || c[0] == name64("controller_test"); break; // a dictionary there is
    case 0xEAF6001B418DA6E2: r[0] = c[0] == name64("hud_textures") || ++looks > 5; break;  // and it is loaded
    case 0x09692FFDAAB262AC:                                                                   // a marker
        for (uint32_t i = 0; i < 8 && !r[0]; i++) {
            uint8_t* const m = g_markers[i].record;
            if (*reinterpret_cast<int*>(m + 0x140)) continue;
            memset(m, 0, sizeof g_markers[i]), W.markers++;
            r[0] = i << 8 | 1;
            *reinterpret_cast<int*>(m + 0x140) = static_cast<int>(r[0]), *reinterpret_cast<uint32_t*>(m + 0x88) = static_cast<uint32_t>(c[0]), *reinterpret_cast<uint32_t*>(m + 0x110) = 0xCA7;
            *reinterpret_cast<uint64_t*>(m + 0xE8) = bits(0.8f, 0.8f);  // no sprite of its own yet
        }
        break;
    case 0xF812ADA38B08B2CD:                                                                   // SET_BLIP_SPRITE
        g_sprite[c[0] >> 8].name = static_cast<uint32_t>(c[1]);
        *reinterpret_cast<uint64_t*>(g_markers[c[0] >> 8].record + 0x128) = reinterpret_cast<uint64_t>(&g_sprite[c[0] >> 8]);
        break;
    case 0x40E921D099D2C9B5: r[0] = 1; break;                                                  // its colour
    case 0xB8555AB50D3C3625: *reinterpret_cast<int*>(g_markers[*to(0) >> 8].record + 0x140) = 0, *to(0) = 0, W.markers--; break; // REMOVE_BLIP
    case 0x6E60C14FB1196778: g_scenes.push_back(new Scene{77}), W.scenes++, r[0] = reinterpret_cast<uint64_t>(g_scenes.back()); break; // a scene
    case 0xF9BD99BB3DCD64FD: r[0] = 1; break;                                                  // the player walks into it
    }
    return r;
}

// What was drawn in this frame. Flat boxes, blurred ones, and all else as a pattern: whether something is there is all the steps ask.
enum { kFlat, kPattern, kBlurred };
struct Paint { int kind; float x, y, w, h; uint32_t rgba; };
static std::vector<Paint> g_paint, g_shown;
static void paint(int kind, float x, float y, float w, float h, uint32_t rgba) { g_paint.push_back({kind, x, y, w, h, rgba}); }
static bool size_of(int id, uint16_t* w, uint16_t* h) { ui::Made m; return ui::drawn_is(id) ? ui::drawn_size(id, w, h) : ui::made_find(id, &m) && (*w = m.w, *h = m.h, true); }
static void paint_picture(int id, float x, float y, float w, float h) {
    uint16_t pw, ph;
    if (size_of(id, &pw, &ph)) paint(kPattern, x, y, w, h > 0 ? h : w * 16 / 9 * ph / pw, 0x40c060ff);
}
static std::vector<uint8_t> screen(bool overlay) {
    std::vector<uint8_t> px(1920 * 1080 * 3);
    for (size_t i = 0, r = 1; i < px.size(); i++) r = r * 1103515245 + 12345, px[i] = i / 5760 < 400 ? 90 : static_cast<uint8_t>(r >> 16);
    for (const Paint& p : g_shown) {
        const int x0 = static_cast<int>(p.x * 1920), y0 = static_cast<int>(p.y * 1080), x1 = std::min(1920, static_cast<int>((p.x + p.w) * 1920)), y1 = std::min(1080, static_cast<int>((p.y + p.h) * 1080));
        for (int y = std::max(0, y0); overlay && y < y1; y++)
            for (int x = std::max(0, x0); x < x1; x++)
                for (int c = 0; c < 3; c++) px[static_cast<size_t>(y * 1920 + x) * 3 + static_cast<size_t>(c)] = p.kind == kBlurred ? 100 : p.kind == kPattern && (x / 4 + y / 4) % 2 ? 20 : static_cast<uint8_t>(p.rgba >> (24 - 8 * c));
    }
    return px;
}
struct Shot { std::string path; bool overlay; int state; };
static std::vector<Shot> g_shots;
namespace vp::pe {
static int shot(const char* path, int overlay) {
    std::string p = path, home = "C:\\GoodLoader\\mods\\good_check\\";
    if (g_off || p.size() < 5 || p.substr(p.size() - 4) != ".png" || p.compare(0, home.size(), home)) return 0;
    return g_shots.push_back({"mods/good_check/" + p.substr(home.size()), overlay != 0, 0}), static_cast<int>(g_shots.size());
}
static int shot_state(int id) { return id < 1 || id > static_cast<int>(g_shots.size()) ? -1 : g_shots[static_cast<size_t>(id) - 1].state; }
static const Row kShotRows[] = {VP_ROW_AS("captureScreen", shot), VP_ROW_AS("captureScreenState", shot_state)};
const Family kFrameFamily = {table_of(kShotRows), nullptr, nullptr};
}

extern "C" {
void drawRect(float x, float y, float w, float h, uint32_t rgba) { paint(kFlat, x, y, w, h, rgba); }
void drawText(const char* s, float x, float y, float size, uint32_t rgba, int) { // somebody holds the pad and does what the line asks for
    if (strstr(s, "please sit in a car")) W.sits = true;
    if (strstr(s, "please get out")) W.sits = false;
    paint(kPattern, x, y, size * static_cast<float>(strlen(s)) / 4, size, rgba);
}
void drawImage(int id, float x, float y, float w, float h, float) { paint_picture(id, x, y, w, h); }
int createTexture(const char* path) {
    static std::map<std::string, int> known;
    int w, h;
    if (known.count(path)) return known[path];
    size_t n = 0;
    char* const data = vfs_load(path, &n);
    uint32_t* const px = data ? web::picture_decode(std::string(data, n), &w, &h, nullptr) : nullptr;
    return free(data), px ? known[path] = host_image_make(-1, px, w, h) : -1;
}
int phoneAppAdd(uint32_t id, uint64_t) { return !g_off && (W.tiles.insert(id), true); }
int phoneAppRemove(uint32_t id) { return W.tiles.erase(id) != 0; }
int phoneScreenOpen() { return W.phone; }
}

static int g_store = -1;
static std::string g_crate; // the console keeps the store in a container: a table of raw pieces of 64 KB before it
static void put_in_crate(uint64_t size) {
    constexpr uint64_t kPage = 0x1000, kPiece = 16;
    uint32_t head[4];
    pread(g_store, head, sizeof head, 0);
    const uint64_t body = (sizeof head + head[2] * 24ull + head[3] + kPage - 1) / kPage * kPage, pages = (size - body) / kPage, pieces = (pages + kPiece - 1) / kPiece + 1, before = (24 + pieces * 8 + kPage - 1) / kPage * kPage;
    std::vector<uint32_t> w(before / 4);
    memcpy(w.data(), "RDS5", 4), w[1] = static_cast<uint32_t>(pieces), w[2] = static_cast<uint32_t>(pages * kPage), w[3] = static_cast<uint32_t>(pages * kPage >> 32), w[4] = static_cast<uint32_t>(before / 0x100);
    for (uint64_t i = 0; i < pieces; i++) {
        const uint64_t page = std::min(i * kPiece, pages);
        w[6 + i * 2] = static_cast<uint32_t>((before + body + page * kPage) / 0x100) | static_cast<uint32_t>(page & 3) << 30, w[7 + i * 2] = static_cast<uint32_t>(page >> 2);
    }
    g_crate.assign(reinterpret_cast<const char*>(w.data()), before);
}
static uint32_t read_crate(uint64_t at, char* out, uint32_t n) {
    const uint32_t first = at < g_crate.size() ? static_cast<uint32_t>(std::min<uint64_t>(n, g_crate.size() - at)) : 0;
    memcpy(out, g_crate.data() + (first ? at : 0), first);
    return first + static_cast<uint32_t>(std::max<int64_t>(0, pread(g_store, out + first, n - first, static_cast<off_t>(at + first - g_crate.size()))));
}
namespace vp {
uint64_t thread_base() { return 1; }
uint32_t host_ms() { return g_ms; }
void host_log(const char* line) { g_log.push_back(line); if (getenv("SHOW")) printf("%7.1f %s\n", g_ms / 1000., line), fflush(stdout); }
bool host_readable(uint64_t p, uint64_t n) {
    uint8_t room[64];
    mach_vm_size_t got;
    return !mach_vm_read_overwrite(mach_task_self(), p, 1, reinterpret_cast<uint64_t>(room), &got) && !mach_vm_read_overwrite(mach_task_self(), p + n - 1, 1, reinterpret_cast<uint64_t>(room), &got);
}
bool host_writable(uint64_t p, uint64_t n) { return host_readable(p, n); }
void host_screen(float* w, float* h) { *w = 1920, *h = 1080; }
bool host_start_script(void (*main)(), bool paused) { return script_start(main, paused); }
bool host_wait(uint32_t ms) { return vpWait(ms); }
bool host_wait_turn() { return vpWaitTurn(); }
const char* host_button_names(const char* s, char*, size_t, bool) { return s; }
int host_image_make(int id, const uint32_t* px, int w, int h) { // as on the console
    if (g_off) return -1;
    const int kept = ui::drawn_is(id) || (id < 0 && (w > ui::kMadeWide || h > ui::kMadeHigh)) ? ui::pixels_put(id, px, w, h, &malloc, &free) : -1;
    return kept >= 0 || ui::drawn_is(id) ? kept : (ui::made_memory(&malloc), ui::made_put(id, px, w, h));
}
bool label_set(uint32_t label, const char* text, bool) { return !g_off && strlen(text) < kLabelText && (W.labels[label] = text, true); }
void label_clear(uint32_t label) { W.labels.erase(label); }
const char* game_label(uint32_t label) { return W.labels.count(label) ? W.labels[label].c_str() : label == hash("ct_contacts") ? "Contacts" : nullptr; }
bool menuhooks_known() { return !g_off; }
bool menuhooks_ask(LayoutFn, EventFn) { return !g_off; }

MoneyResult money_balance(Account from, int64_t* amount) { return dies(52), g_off ? MoneyResult::Off : (*amount = W.money[static_cast<int>(from)], MoneyResult::Ok); }
MoneyResult money_take(Account from, int64_t amount) { return W.money[static_cast<int>(from)] -= amount, MoneyResult::Ok; }
MoneyResult money_room(Account, int64_t amount, int64_t* fits) { return g_off ? MoneyResult::Off : (*fits = amount, MoneyResult::Ok); }
MoneyResult money_give(Account to, int64_t amount, int64_t* given) { return W.money[static_cast<int>(to)] += *given = amount, MoneyResult::Ok; }
ItemResult item_places(uint32_t, int64_t, ItemPlaces* out) { return *out = {}, g_off ? ItemResult::Off : ItemResult::Ok; }
ItemResult item_add(uint32_t item, uint32_t, const ItemPlaces&) { return W.has[item]++, ItemResult::Ok; }
namespace inventory {
bool give_weapon(uint32_t, uint32_t weapon, int32_t rounds, uint32_t) { return W.has[weapon] = 1, W.has[rounds_for(weapon)] += rounds, W.hand = weapon, true; }
bool carried(uint32_t, uint32_t weapon, uint32_t number[4]) { return W.has[weapon] && (number[0] = weapon, number[1] = 7, true); }
}
int guns_on(uint32_t, Gun out[kMostGuns]) {
    int n = 0;
    for (const uint32_t w : kWeapons) if (!g_off && W.has[w] && rounds_for(w) && n < kMostGuns) out[n++] = {w, 12, W.magazine[w], W.has[rounds_for(w)], w};
    return n;
}
bool gun_write(const Gun& was, int32_t rounds, int32_t total) { return W.magazine[was.weapon] = rounds, W.has[rounds_for(was.weapon)] = total, true; }
uint32_t world_entity(const WorldRef& who) { return who.a == kPlayer.a ? 1 : 0; }
uint64_t world_object(const WorldRef& who) { return who.a == kPlayer.a && who.b == kPlayer.b ? reinterpret_cast<uint64_t>(&g_people[1]) : 0; }
bool list_view(Kind kind, ListView* out) {
    static const uint32_t spots[3] = {0, 0x20000, 0};
    return kind == Kind::Ped && (*out = {reinterpret_cast<uint64_t>(g_people), reinterpret_cast<uint64_t>(spots), sizeof(Person), 3, 0x20000}, true);
}
bool list_handle(uint64_t object, uint32_t, WorldRef* out) { return object == reinterpret_cast<uint64_t>(&g_people[1]) && (*out = kPlayer, true); }
uint32_t world_vehicle(const WorldRef& who) { return who.a == kCar.a && !g_off ? kCarNumber : kNobody; }
int look_body(const WorldRef& who, BodyControl* out, int room) {
    int n = 0;
    if (g_off || who.a != kPlayer.a) return kNoBody;
    for (const auto& [id, v] : W.body) { if (n < room) out[n] = {id, v}; n++; }
    return n;
}
bool look_body_set(const WorldRef& who, uint32_t id, float v) { return !g_off && who.a == kPlayer.a && W.body.count(id) && (W.body[id] = v, true); }
bool list_size(Kind, int* used, int* room) { return *used = *room = 1, !g_off; }
int list_all(Kind kind, WorldRef* out, int room) { return kind == Kind::Object ? 0 : (room > 0 ? *out = kind == Kind::Car ? kCar : kPlayer, 1 : 1); }

static uint8_t g_chassis[0x200], g_drive_part[0x60], g_wheel[4][0x1200];
static float g_ratios[7] = {-3, 3.5f, 2, 1.5f, 1.2f, 1, 0.8f}, g_hub[8] = {0, 0, 0.5f, 0, 0, 12};
uint64_t car_object(const WorldRef& who, uint32_t* car) { return who.a != kCar.a || g_off ? 0 : (*car = kCarNumber, reinterpret_cast<uint64_t>(g_chassis)); }
uint64_t car_drive_place(uint32_t) { return reinterpret_cast<uint64_t>(&g_drive); }
uint64_t car_drive(uint32_t) { return reinterpret_cast<uint64_t>(W.drive); }
uint64_t car_chassis(uint32_t, bool) { return reinterpret_cast<uint64_t>(g_chassis); }
uint64_t car_weights(uint64_t) { return reinterpret_cast<uint64_t>(W.mass); }
uint64_t car_weight_hold(uint64_t, float) { return 1; }
bool car_input(uint32_t, uint32_t, float, uint32_t) { return true; }
uint64_t car_part(uint32_t, uint32_t) { return *reinterpret_cast<float**>(g_drive_part + 0x38) = g_ratios, *reinterpret_cast<uint32_t*>(g_drive_part + 0x40) = 7, reinterpret_cast<uint64_t>(g_drive_part); }
int car_wheels(const WorldRef& who, uint64_t out[kMostWheels]) {
    if (who.a != kCar.a || g_off) return g_off ? -1 : 0;
    for (int i = 0; i < 4; i++) {
        uint8_t* const w = g_wheel[i];
        *reinterpret_cast<float*>(w + 0xA7C) = 0.38f, *reinterpret_cast<float*>(w + 0xBBC) = 4000, *reinterpret_cast<float**>(w + 0x1188) = g_hub, w[0x1198] = 0x10, *reinterpret_cast<float*>(w + 0xB08) = 1;
        out[i] = reinterpret_cast<uint64_t>(w);
    }
    return 4;
}
bool car_plate(uint32_t, CarPlate* out) { return *out = {1, 1, 1, 1, 11, 0}, true; }
void car_plate_read(const CarPlate&, char text[kPlateSize]) { memcpy(text, W.plate, kPlateSize); }
void car_plate_write(const CarPlate&, const char text[kPlateSize], uint64_t) { memcpy(W.plate, text, kPlateSize); }
bool world_vehicle_parts(uint32_t entity, VehicleParts* info, VehiclePart* out, uint32_t room) {
    if (entity != kCarNumber) return false;
    *info = {0, static_cast<uint32_t>(W.parts.size())};
    for (uint32_t i = 0; i < info->count && i < room; i++) out[i] = {W.parts[i], i, 0, 0};
    return true;
}
bool world_vehicle_add(uint32_t entity, uint32_t part) { // a paint puts on its colour and its shine and is not in the list itself; these two by themselves change only that
    if (entity != kCarNumber) return false;
    if (part == 0xC2526BAE || part == 0xC2526BAF) W.parts[part - 0xC2526BAE + 1] = part;
    else W.parts[1] = part + 1, W.parts[2] = part + 2;
    return true;
}
uint64_t tuning_weapon(uint32_t weapon) { return !g_off && weapon == kRifle ? reinterpret_cast<uint64_t>(W.rifle) : 0; }
uint64_t tuning_about(uint32_t weapon) { return !g_off && is_weapon(weapon) ? reinterpret_cast<uint64_t>(W.rifle) : 0; }
int tuning_weapons(uint32_t*, int) { return g_off ? 0 : 9; }

int scripts_running(uint32_t* ids, uint32_t* names, int cap) {
    for (uint32_t i = 0; i < 2 && static_cast<int>(i) < cap; i++) ids[i] = 10 + i, names ? names[i] = i ? 0xBBBB : 0xAAAA : 0;
    return g_off ? -1 : 2;
}
uint8_t* scripts_statics(uint32_t id, uint32_t) { static uint64_t values[4] = {123}; return !g_off && id == 11 ? reinterpret_cast<uint8_t*>(values) : nullptr; }
bool scripts_stand_for(uint32_t id) { return !g_off && (!id || id == 11) && (W.as_script = id, true); }
const char* scripts_call(uint32_t program, uint32_t, const uint64_t* args, int, uint64_t* ret, int retc) { return g_off || program != 0x08D17348 ? "no script has that program" : (retc ? *ret = args[0] == args[1] : 0, nullptr); }
bool storyflow_state(StoryFlow* out) { return *out = {true, true, false, 3}, !g_off; }
int storyflow_nodes(bool, uint32_t* out, int cap) { for (int i = 0; i < 3 && i < cap; i++) out[i] = 0x100 + static_cast<uint32_t>(i); return g_off ? -1 : 3; }
bool storyflow_run(bool) { return !g_off; }
const char* storyflow_why() { return g_off ? "the story is not there" : ""; }
int phonebook_threads(PhoneThread* out, int cap) { dies(68); if (cap) *out = {0xC0, 2, 0xB2, 1}; return g_off ? -1 : 1; }
int phonebook_messages(uint32_t thread, uint32_t* out, int cap) { if (thread != 0xC0) return -1; for (int i = 0; i < 2 && i < cap; i++) out[i] = 0xB1 + static_cast<uint32_t>(i); return 2; }
int phonebook_message_state(uint32_t message) { return message == 0xB2 ? 1 : -1; }
int phonebook_contacts(PhoneContact* out, int cap) { if (cap > 1) out[0] = {0xC0, 1, {0x51}}, out[1] = {0xC1, 0, {}}; return g_off ? -1 : 2; }
int phonebook_sims(PhoneSim* out, int cap) { if (cap) *out = {0x51, hash("player_jason"), 0xC0}; return g_off ? -1 : 1; }
int phonebook_sim_threads(uint32_t sim, uint32_t* out, int cap) { if (sim != 0x51) return -1; if (cap) *out = 0xC0; return 1; }
int phonebook_call(PhoneCall* out) { if (out) *out = {}; return g_off ? -1 : 0; }
const char* phonebook_why() { return "the phone is not there"; }
int phone_reminders(PhoneReminder*, int) { return g_off ? -1 : 0; }
bool phone_app_badge(uint32_t id, bool) { return W.tiles.count(id) != 0; }
const char* radio_add(uint32_t name, uint32_t) { return g_off ? "there is no radio" : (W.stations.insert(name), nullptr); }
bool radio_remove(uint32_t name) { return W.stations.erase(name) != 0; }
bool radio_picture(uint32_t, uint64_t) { return true; }
const char* radio_tune(uint32_t name, const void*) { return W.radio = name ? name : 0xCAFE, nullptr; }

bool script_hold(uint64_t object, ScriptHold* out) { return object && (out->table = reinterpret_cast<void*>(object), true); }
uint64_t script_held(const ScriptHold& h) { return reinterpret_cast<uint64_t>(h.table); }
void script_drop(ScriptHold*) { W.scenes--; }
bool scene_do(uint64_t object, SceneDo what, const uint64_t* args, int, uint64_t result[2]) {
    Scene& s = *reinterpret_cast<Scene*>(object);
    const int n = static_cast<int>(what), set = static_cast<int>(SceneDo::SetBool);
    if (what == SceneDo::Start) s.started = true;
    if (what == SceneDo::Loaded) result[0] = ++s.looks > 9;
    if (what == SceneDo::Started || what == SceneDo::Playing) result[0] = s.started;
    if (what == SceneDo::State) result[0] = s.looks > 400 ? 0xCEF7197E : 0x1234;
    if (what == SceneDo::Bind) result[0] = 0;
    if (n >= set && n <= static_cast<int>(SceneDo::GetHash)) (n - set) % 2 ? result[0] = s.values[args[0]] : s.values[args[0]] = args[1];
    return true;
}

uint32_t items_registered() { return g_off ? 0 : 1400; }
ItemRow item_registered(uint32_t n) { return {n < 9 ? kWeapons[n] : n == 1300 ? 0x00054d24 : 0x1000 + n, n < 200 ? 0xE68A4A98u : 0xC2286F01u}; }
bool tile_known(uint64_t) { return !g_off; }
bool gamefile_open(const char*, GameFile* out) { return !g_off && g_store >= 0 && (*out = {1, static_cast<uint64_t>(g_store), 0}, true); }
bool gamefile_archive(const char* path, GameFile* out, uint64_t* size) { // one movie alone stands for the archive it lies in
    const char* const folder = getenv("AIRBOAT_MOVIES");
    const int f = folder && !g_off ? open((folder + std::string(strstr(path, "fontlib") ? "/gfxfontlib_efigs.gfx" : "/input_icons.gfx")).c_str(), O_RDONLY) : -1;
    if (f < 0) return false;
    return *out = {1, static_cast<uint64_t>(f), 0}, *size = static_cast<uint64_t>(lseek(f, 0, SEEK_END)), true;
}
int64_t gamefile_read(const GameFile& from, uint64_t at, void* out, uint32_t n) { return pread(static_cast<int>(from.file), out, n, static_cast<off_t>(at)); }
void gamefile_close(GameFile* file) { close(static_cast<int>(file->file)); }
namespace ui {
void overlay_text(const char* s, float x, float y, float size, uint32_t rgba, int align, int) { drawText(s, x, y, size, rgba, align); }
float overlay_text_width(const char* s, float size, int face) { return face_width(face, s, size * 1440) / 1920; }
float overlay_line_height(float size, int face) { return size * 4 / 3 * face_line(face); }
void overlay_image(int id, float x, float y, float w, float h, float) { id == kBackdropImage ? paint(kBlurred, x, y, w, h, 0) : paint_picture(id, x, y, w, h); }
void overlay_image_part(int id, float, float, float, float, float x, float y, float w, float h, float) { paint_picture(id, x, y, w, h); }
void overlay_image_field(int id, float, float, float, float, float x, float y, float w, float h, uint32_t, float) { paint_picture(id, x, y, w, h); }
bool image_size(int id, uint16_t* w, uint16_t* h) { return size_of(id, w, h); }
ScreenSize screen_size() { return {1920, 1080}; }
static uint64_t lookup(uint64_t dict, uint32_t name) { return dict == name64("hud_textures") && (name == hash("player_status_cash_bag") || name == hash("player_status_danger")) ? 0x77000 : 0; }
TexLookup ui_texture_lookup() { return &lookup; }
bool sprite_add(uint32_t, uint32_t, uint64_t, uint32_t) { return true; }
bool sprite_picture(uint32_t sprite, uint64_t* dict, uint32_t* name) { return *dict = 1, *name = 2, sprite == hash("blip_location_bank"); }
bool picture_swap(uint64_t dict, uint32_t name, uint64_t) { return W.swapped[dict << 32 | name] = {}, true; }
void picture_restore(uint64_t dict, uint32_t name) { W.swapped.erase(dict << 32 | name); }
bool tile_swap(uint64_t key, SwapMake make, void* user) { return W.swapped[key] = {make, user}, true; }
void tile_restore(uint64_t key) { W.swapped.erase(key); }
int tile_answers(uint64_t key) { // the game asks for it at once: a texture of 128 x 128
    static uint8_t theirs[0x100];
    *reinterpret_cast<uint16_t*>(theirs + kTexWidth) = *reinterpret_cast<uint16_t*>(theirs + kTexHeight) = 128;
    const auto it = W.swapped.find(key);
    return it == W.swapped.end() ? -1 : it->second.first && it->second.first(reinterpret_cast<uint64_t>(theirs), it->second.second) ? 1 : 0;
}
uint64_t texture_like(uint64_t, const uint8_t*, int, int) { return 0x88000; }
}
}

// ---- starts of the game

static std::string g_out;
constexpr uint64_t kRoomAt = 0x700000000;
static std::string file(const std::string& path) {
    std::string all;
    if (FILE* const f = fopen(path.c_str(), "rb")) { all.resize(1 << 24), all.resize(fread(all.data(), 1, all.size(), f)), fclose(f); }
    return all;
}
static void put(const std::string& name, const std::string& data) { // a program comes in the loader's package, no mod may write one
    const std::string at = "mods/" + name, first = at.substr(0, at.size() - 1);
    vfs_write(first.c_str(), data.data(), data.size());
    for (int i = 0; i < kVfsFiles; i++) if (first == vfs_table()[i].name) strcpy(vfs_table()[i].name, at.c_str());
}
static std::string get(const std::string& name) {
    size_t n = 0;
    char* const p = vfs_load(("mods/" + name).c_str(), &n);
    const std::string s = p ? std::string(p, n) : "";
    return free(p), s;
}
static std::string line_with(const std::string& what) { for (const std::string& s : g_log) if (s.find(what) != std::string::npos) return s; return ""; }

static void start_with(const char* mod);
static bool g_needs; // the other mods of the tests: a_needs.asi and its libraries
static void start(const std::string& ini) {
    if (g_needs)
        for (const char* const name : {"a_needs.asi", "zz_lib.dll", "zz_late.dll"}) put(name, file(g_out + "/" + name));
    else put("good_check.asi", file(g_out + "/good_check.asi")), put("good_check.ini", ini), put("good_check/radio/good_check.wav", file(g_out + "/good_check/radio/good_check.wav"));
    static struct { VpDiskHead head; VpDiskFile store; char name[32]; } index = {{VP_DISK_MAGIC, VP_DISK_VERSION, 1, 32}, {}, "data/ttdb/ui/ttdb_ui.ttpf"};
    const char* const store = getenv("AIRBOAT_STORE");
    struct stat about;
    if (store && (g_store = open(store, O_RDONLY)) >= 0 && !fstat(g_store, &about)) put_in_crate(static_cast<uint64_t>(about.st_size)), index.store.size = g_crate.size() + static_cast<uint64_t>(about.st_size), index.store.flags = VP_DISK_GAME, CHECK(disk_mount(&index, sizeof index));
    start_with(nullptr);
}
static void start_with(const char* mod) {
    static uint64_t gs;
    if (mod) put(mod, file(g_out + "/" + mod));
    tick_set_clock([] { return g_ms; });
    pe::stacks_install([](const void* at, size_t size, int rights) { return mprotect(const_cast<void*>(at), size, rights); });
    tick_set_stack_source([](size_t n) -> void* { return pe::stack_new(n); });
    pe::threads_install([](int what, void* arg) { return what == 131 ? gs = *static_cast<uint64_t*>(arg), 0 : (*static_cast<uint64_t*>(arg) = gs, 0); });
    constexpr size_t kRoom = 4 << 20;
    void* const room = mmap(reinterpret_cast<void*>(kRoomAt), kRoom, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (g_needs) { // a DLL whose thread block cannot be had is refused and leaves no trace: threads still start afterwards
        pe::thread_game();
        static uint32_t index;
        pe::Image broken{};
        broken.tls_index = &index, broken.tls_zero = size_t{1} << 40;
        CHECK(!pe::threads_add_image(&broken));
        // the stubs for what nobody serves are bytes in the data, which the console runs and the Mac does not without being asked
        const uint64_t stubs = reinterpret_cast<uint64_t>(pe::missing_stub("probe", "probe")) & ~uint64_t{0xfff};
        constexpr size_t kPages = 0x4000; // the Mac gives no data the right to run: the pages are mapped anew where they lie, with what they held
        static uint8_t kept[kPages];
        memcpy(kept, reinterpret_cast<void*>(stubs), kPages);
        CHECK(mmap(reinterpret_cast<void*>(stubs), kPages, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) != MAP_FAILED);
        memcpy(reinterpret_cast<void*>(stubs), kept, kPages);
    }
    const int loaded = pe::load_mods(static_cast<uint8_t*>(room), kRoom);
    CHECK(g_needs ? loaded == 3 : loaded == 1);
}
static bool turn(const std::string& until, int frames) { // frames of the game until that line stands in the log
    for (size_t seen = 0; frames-- > 0;) {
        g_ms += 16, tick_enter(&g_ms), g_shown.swap(g_paint), g_paint.clear();
        for (int i = 0; i < VP_READS; i++) { // the loader reads from the disk
            VpRead& r = disk_reads()[i];
            if (r.state == VP_READ_WANTED) r.got = read_crate(r.at, reinterpret_cast<char*>(r.dst), r.size), r.state = VP_READ_DONE;
        }
        for (Shot& s : g_shots) if (!s.state) { const std::vector<uint8_t> png = pe::png_write(screen(s.overlay).data(), 1920, 1080); s.state = vfs_write(s.path.c_str(), png.data(), png.size()) ? 1 : -1; for (char& c : s.path) c = c == '/' ? '\\' : c; if (FILE* const f = fopen(s.path.c_str(), "wb")) fwrite(png.data(), 1, png.size(), f), fclose(f); } // GDI+ opens files the way C does, here from the Mac's disk
        static int count;
        if (++count % 125 == 0) for (const char* const name : {"good_check.ini", "good_check/running.txt"}) // the loader keeps what mods write, every 2 s
            if (FILE* const f = fopen((std::string("disk/") + basename(const_cast<char*>(name))).c_str(), "wb")) { const std::string data = get(name); fwrite(data.data(), 1, data.size(), f), fclose(f); }
        for (; seen < g_log.size(); seen++) if (g_log[seen].find(until) != std::string::npos) return true;
    }
    return false;
}
static std::string with(const char* what) { return file(g_out + "/good_check.ini") + what; }
static std::string changed(std::string ini, const std::string& key, const std::string& value) {
    const size_t at = ini.find("\n" + key + "=") + 1;
    return ini.replace(at, ini.find('\n', at) - at, key + "=" + value);
}
extern "C" int gettimeofday(struct timeval* t, void*) { static uint64_t more; static const bool real = getenv("REAL"); const uint64_t us = real ? clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000 : uint64_t{g_ms} * 1000 + ++more; return reinterpret_cast<int64_t*>(t)[0] = static_cast<int64_t>(us / 1000000), reinterpret_cast<int64_t*>(t)[1] = static_cast<int64_t>(us % 1000000), 0; }

#include "mac_signals.h"

// a table of a few rows as tools/pcmap.py packs it: one block
static std::vector<uint8_t> table_of(uint64_t game, std::vector<std::pair<uint32_t, std::pair<const void*, const char*>>> rows) {
    std::vector<uint8_t> body, all;
    const auto number = [&](uint32_t v) { for (; v > 127; v >>= 7) body.push_back(static_cast<uint8_t>(v | 128)); body.push_back(static_cast<uint8_t>(v)); };
    std::string kinds;
    uint32_t rva = rows[0].first, place = 0, n = 0;
    for (const auto& [at, to] : rows) {
        const uint32_t here = static_cast<uint32_t>((reinterpret_cast<uint64_t>(to.first) - game + 0x400000) / 16);
        CHECK(reinterpret_cast<uint64_t>(to.first) % 16 == 0 && at >= rva);
        body.push_back(2 | 1 << 2), number(at - rva), number(here >= place ? (here - place) << 1 : ((place - here) << 1) - 1), number(n++);
        rva = at, place = here, kinds += std::string(to.second) + std::string(16 - strlen(to.second), '\0');
    }
    const uint32_t head[6] = {0x31524350, n, 1, n, static_cast<uint32_t>(24 + 8 + kinds.size()), static_cast<uint32_t>(body.size())}, block[2] = {rows[0].first, 0};
    all.insert(all.end(), reinterpret_cast<const uint8_t*>(head), reinterpret_cast<const uint8_t*>(head) + 24), all.insert(all.end(), reinterpret_cast<const uint8_t*>(block), reinterpret_cast<const uint8_t*>(block) + 8);
    return all.insert(all.end(), kinds.begin(), kinds.end()), all.insert(all.end(), body.begin(), body.end()), all;
}

static const char* g_wanted; // this crash is the test: the note that has to be there
static void crashed(int, siginfo_t* about, void* context) {
    if (g_wanted) {
        const bool good = vp_guard.culprit == 1 && strstr(vp_guard.note, g_wanted) && strstr(vp_guard.note, ": the stack is used up") && !line_with("frames 0 good_deep").empty();
        printf("%s\ngood_check, a mod without end: %s\n", vp_guard.note, good && !g_bad ? "ok" : "BAD"), fflush(stdout), _exit(!good || g_bad);
    }
    const auto& r = static_cast<ucontext_t*>(context)->uc_mcontext->__ss;
    printf("crashed on %p, after: %s\n", about->si_addr, g_log.empty() ? "" : g_log.back().c_str());
    uint64_t at = r.__rip;
    for (const uint64_t* frame = reinterpret_cast<const uint64_t*>(r.__rbp); at; at = frame[1], frame = reinterpret_cast<const uint64_t*>(frame[0])) {
        Dl_info i = {};
        dladdr(reinterpret_cast<void*>(at), &i), printf("  %#llx %s\n", at - kRoomAt < 1 << 20 ? at - kRoomAt : at, i.dli_sname ? i.dli_sname : "the mod"), fflush(stdout);
        if (!frame) break;
    }
    _exit(1);
}
int main(int, char** argv) {
    static char stack[1 << 16];
    const stack_t other = {stack, sizeof stack, 0};
    struct sigaction act = {};
    act.sa_sigaction = &crashed, act.sa_flags = SA_SIGINFO | SA_ONSTACK, sigaltstack(&other, nullptr);
    for (const int n : {SIGSEGV, SIGBUS, SIGILL, SIGFPE}) sigaction(n, &act, nullptr);
    g_out = argv[1];
    CHECK(!chdir(argv[1])), mkdir("disk", 0755);
    const std::string what = argv[2], ini = file(g_out + "/good_check.ini");
    W.drive[0x9C / 4] = 60, W.mass[0x4C / 4] = 1500, W.mass[0x5C / 4] = 1.f / 1500, W.mass[0x64 / 4] = 100, W.mass[0x68 / 4] = 10, W.rifle[0x20 / 4] = 2.5f, W.rifle[0x4C / 4] = W.rifle[0x54 / 4] = 1;
    *reinterpret_cast<void**>(g_test_blips) = &g_pool;
    const std::string before = world();
    const auto line = [](const char* step, const char* result) { return !line_with("STEP " + std::string(step) + ": " + result).empty(); };
    g_off = what == "refusing", g_dies = what == "dies52" ? 52 : what == "dies68" ? 68 : 0;
    if (what == "needs") {
        g_needs = true, start("");
        CHECK(turn("needs: the loop saw the other thread", 2000));
        for (const char* const step : {"own library", "SDL", "VISE is there", "device", "missing", "later library", "held thread"})
            if (line_with("needs: " + std::string(step) + " PASS").empty()) CHECK(!"a step of a_needs.asi"), printf("%s\n", step);
        CHECK(!line_with("polls without Sleep").empty());
    } else if (what == "good" || what == "refusing") {
        start(changed(changed(ini, "steps", "all,91,92"), "changes", "1"));
        CHECK(turn("RESULT", 400000));
        turn("no such line", 2000);
        int lines = 0, bad = 0;
        for (const std::string& s : g_log) {
            const bool end = !s.compare(0, 5, "STEP ") && s.find(": start") == std::string::npos;
            lines += end;
            if (end && what == "good" && s.find(": PASS") == std::string::npos) bad++, printf("%s\n", s.c_str());
        }
        printf("%s\n", line_with("RESULT").c_str());
        CHECK(lines == 92);
        CHECK(what != "good" || !bad || !getenv("AIRBOAT_STORE") || !getenv("AIRBOAT_MOVIES")); // without the game's pictures and letters some steps have nothing to show
        if (const std::string after = world(); after != before) CHECK(!"everything is as it was"), printf("before: %s\nafter:  %s\n", before.c_str(), after.c_str());
        CHECK(get("good_check/running.txt") == "0\n");
    } else if (what == "lists") { // which steps run
        start(changed(changed(ini, "steps", " 2, 5-7,33-33 ,90-,91"), "from", "3"));
        CHECK(turn("RESULT", 40000) && line("5 folder listed", "PASS") && line("7 thread that ends", "PASS") && line("33 catalogGet", "PASS") && line("90 vehiclePaintNearest", "SKIP changes=0"));
        CHECK(line_with("STEP 2 ").empty() && line_with("STEP 8 ").empty() && line("91 vehicleHandlingSet", "SKIP changes=0") && line("92 scriptFunctionCall", "SKIP runs only when its number stands"));
        CHECK(line_with("RESULT") == "RESULT 4 pass, 0 fail, 0 refused, 3 skipped");
    } else if (what == "dies52") { // three starts of the game, one after the other: the first two end in the middle of a step
        start(changed(ini, "steps", "50-54,68,70"));
        turn("RESULT", 40000);
        CHECK(!"the game closed in step 52");
    } else if (what == "dies68") {
        start(file("disk/good_check.ini")), put("good_check/running.txt", file("disk/running.txt"));
        turn("RESULT", 40000);
        CHECK(!"the game closed in step 68");
    } else if (what == "third") {
        start(file("disk/good_check.ini")), put("good_check/running.txt", file("disk/running.txt"));
        CHECK(turn("RESULT", 40000) && !line_with("the last start ended in the middle of step 68 phoneThreads").empty() && line("53 itemCount", "PASS") && line("70 phoneContacts", "PASS"));
        CHECK(line_with("STEP 52 ").empty() && line_with("STEP 68 ").empty() && get("good_check.ini").find("\ncrashed=52,68") != std::string::npos);
        printf("%s\n", line_with("RESULT").c_str());
        CHECK(line_with("RESULT") == "RESULT 5 pass, 0 fail, 0 refused, 0 skipped, crashed before and left out: 52 moneyGet, 68 phoneThreads");
    } else if (what == "rows") { // good_rows.asi calls functions at their places in the PC game, where nothing lies: the fault, the table, the bridge
        void* const image = mmap(nullptr, kPcImageSize, PROT_NONE, MAP_ANON | MAP_PRIVATE | MAP_NORESERVE, -1, 0);
        VpPcRequest* const pc = pe::pc_request();
        for (uint32_t i = 0; i < pc->count; i++) CHECK(!mprotect(static_cast<uint8_t*>(image) + pc->pieces[i].rva, pc->pieces[i].size, PROT_READ | PROT_WRITE | PROT_EXEC));
        pc->base = reinterpret_cast<uint64_t>(image), g_people[1].type = 3, g_people[1].entity = 1, W.has[0xf84b15c2] = 40;
        g_head.game_from = (reinterpret_cast<uint64_t>(&row_health) & ~0xffffull) - 0x100000, g_head.game_to = g_head.game_from + 0x1000000;
#define TO(f) reinterpret_cast<const void*>(&f)
        static const std::vector<uint8_t> table = table_of(g_head.game_from, {{0x14b7a0, {TO(row_no), ""}}, {0x1b95e00, {TO(row_model), "i"}}, {0x208db80, {TO(row_yes), ""}}, {0x208dc00, {TO(row_no), ""}}, {0x2104af0, {TO(row_yes), ""}}, {0x21451c0, {TO(row_ahead), "XHf"}},
            {0x4c20320, {TO(row_pickup), "H"}}, {0x4d1a300, {TO(row_field), "iik"}}, {0x5dab190, {TO(row_health), "H"}}, {0x5dad5b0, {TO(row_no), ""}}, {0x5e52510, {TO(row_script), "i"}}, {0x5e8bec0, {TO(row_ammo), "Hi"}}, {0x5e8f300, {TO(row_stamina), "H"}}});
        vp_pc_rows_at[0] = table.data(), vp_pc_rows_at[1] = table.data() + table.size();
        CHECK(pe::signals_install(&install, &signal_stack)), start_with("good_rows.asi"), CHECK(turn("good_rows: ", 4000));
        for (const std::string& s : g_log) if (s.find("WRONG") != std::string::npos || s.find("not here") != std::string::npos) printf("%s\n", s.c_str());
        CHECK(!line_with("good_rows: all agree, 23 answers").empty() && line_with("WRONG").empty() && !line_with("table of the PC game's functions: 13 rows").empty() && !line_with("good_rows.asi calls +0x5dab190 of the PC game").empty() && !line_with("the game gets good_rows.asi+0x").empty());
        printf("%s\n", line_with("one call takes").c_str());
    } else if (what == "deep" || what == "deep_start") { // endless recursion in a script, and on the game's own thread while the mods are loaded
        pthread_t loader; // takes the note
        pthread_create(&loader, nullptr, [](void*) -> void* { while (__atomic_load_n(&vp_guard.crash, __ATOMIC_ACQUIRE) != VP_CRASH_NOTED) usleep(1000); return vp_guard.crash = VP_CRASH_TAKEN, nullptr; }, nullptr);
        CHECK(pe::signals_install(&install, &signal_stack)), g_wanted = what == "deep" ? " at good_deep.asi+0x" : " at good_deep_start.asi+0x";
        put(what == "deep" ? "good_deep.asi" : "good_deep_start.asi", file(g_out + "/good_deep.asi")), start_with(nullptr), turn("nobody says this", 4000);
        CHECK(!"the mod went on");
    } else if (what == "blind") { // taking a screenshot has closed the game: the picture steps go on without
        start(changed(changed(ini, "steps", "25-28"), "crashed", "26"));
        CHECK(turn("RESULT", 40000) && line("27 createTextureFromPixels setTexturePixels getImageInfo", "PASS a green square on a magenta disc, 96 x 96; no screenshot") && g_shots.size() == 1);
    }
    printf("good_check, %s game: %s\n", what.c_str(), g_bad ? "BAD" : "ok");
    return g_bad != 0;
}
