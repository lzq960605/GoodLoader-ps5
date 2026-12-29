// Small Windows functions with a short honest answer: one screen, one drive, a US keyboard, no devices beside the pad, nobody else running.
#include <stdlib.h>

#include <initializer_list>

#include "host_api.h"
#include "pcimage.h"
#include "win.h"

namespace vp {
namespace pe {
namespace {

constexpr uint32_t kErrNoMoreItems = 259, kErrMissing = 1168;
constexpr wchar_t kDrive[] = L"C:\\", kDevice[] = L"\\Device\\HarddiskVolume1";

int zero() { return 0; }
int one() { return 1; }
int denied() { return answer(false, kErrAccess); }
int no_device() { return answer(false, kErrMissing); }
int no_items() { return answer(false, kErrNoMoreItems); }
int unsupported() { return answer(false, kErrNotSupported); }

int length_of(const wchar_t* s) { int n = 0; while (s[n]) n++; return n; }
bool same(const wchar_t* a, const wchar_t* b) {
    const auto low = [](wchar_t c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; };
    while (*a && low(*a) == low(*b)) a++, b++;
    return low(*a) == low(*b);
}

void OutputDebugStringW(const wchar_t* s) {
    static const auto say = reinterpret_cast<MsFn<void, const char*>>(find_windows("OutputDebugStringA"));
    char text[512];
    if (!s) return;
    int n = length_of(s);
    if (n > 160) n = 160;
    text[WideCharToMultiByte(CP_UTF8, 0, s, n, text, sizeof text - 1, nullptr, nullptr)] = '\0', say(text);
}
uint32_t GetLogicalDrives() { return 1u << 2; }
uint32_t GetLogicalDriveStringsW(uint32_t cap, wchar_t* out) {
    constexpr uint32_t kAll = sizeof kDrive / sizeof *kDrive + 1;
    if (!out || cap < kAll) return kAll;
    return memcpy(out, kDrive, sizeof kDrive), out[kAll - 1] = 0, kAll - 1;
}
uint32_t GetDriveTypeW(const wchar_t* root) { return !root || ((root[0] | 32) == 'c' && root[1] == ':') ? 3 : 1; }
// The drive of the loader's folder. How full the console's disk is nobody can ask from inside a game, so there is room for whatever a mod writes.
constexpr uint64_t kDiskSize = 512ull << 30, kDiskFree = 64ull << 30;
int GetDiskFreeSpaceExW(const wchar_t*, uint64_t* available, uint64_t* size, uint64_t* left) {
    if (available) *available = kDiskFree;
    if (size) *size = kDiskSize;
    return left ? void(*left = kDiskFree) : void(), 1;
}
int GetDiskFreeSpaceW(const wchar_t*, uint32_t* sectors, uint32_t* bytes, uint32_t* left, uint32_t* all) {
    constexpr uint32_t kSectors = 8, kBytes = 512;
    if (sectors) *sectors = kSectors;
    if (bytes) *bytes = kBytes;
    if (left) *left = static_cast<uint32_t>(kDiskFree / (kSectors * kBytes));
    return all ? void(*all = static_cast<uint32_t>(kDiskSize / (kSectors * kBytes))) : void(), 1;
}
uint32_t QueryDosDeviceW(const wchar_t* name, wchar_t* out, uint32_t cap) {
    constexpr uint32_t kAll = sizeof kDevice / sizeof *kDevice + 1;
    if (!name || !same(name, L"c:")) return set_error(kErrFileNotFound), 0;
    if (cap < kAll) return set_error(kErrTooSmall), 0;
    return memcpy(out, kDevice, sizeof kDevice), out[kAll - 1] = 0, set_error(kErrNone), kAll;
}
uint32_t put_name(const char* a, const char* b, wchar_t* out, uint32_t cap) {
    uint32_t n = 0;
    for (const char* const part : {a, b})
        for (const char* p = part; *p && n + 1 < cap; p++) out[n++] = static_cast<wchar_t>(static_cast<uint8_t>(*p));
    if (cap) out[n] = 0;
    return set_error(kErrNone), n;
}
uint32_t K32GetMappedFileNameW(void*, const void* address, wchar_t* out, uint32_t cap) {
    const Module* const m = module_at(address);
    if (!m || !out) return set_error(m ? kErrBadParameter : 998), 0;
    return put_name(m->windows ? "\\Device\\HarddiskVolume1\\Windows\\System32\\" : "\\Device\\HarddiskVolume1\\" APP_NAME "\\", m->path, out, cap);
}
uint32_t K32GetModuleBaseNameW(void*, void* module, wchar_t* out, uint32_t cap) {
    static void* const kGame = reinterpret_cast<void*>(pc_base());
    const Module* const m = module_at(module ? module : kGame);
    return m && out ? put_name("", m->name, out, cap) : (set_error(kErrBadHandle), 0);
}
uint32_t K32GetModuleFileNameExW(void*, void* module, wchar_t* out, uint32_t cap) {
    static const auto name = reinterpret_cast<MsFn<uint32_t, void*, wchar_t*, uint32_t>>(find_windows("GetModuleFileNameW"));
    return name(module, out, cap);
}
struct ModuleInfo { void* base; uint32_t size, pad; void* entry; };
int K32GetModuleInformation(void*, void* module, ModuleInfo* out, uint32_t n) {
    const Module* const m = module_at(module);
    if (!m || !out || n < sizeof *out) return answer(false, m ? kErrTooSmall : kErrBadHandle);
    return *out = {m->base, static_cast<uint32_t>(m->size), 0, m->image ? m->image->entry : m->base}, answer(true, 0);
}

struct ThreadBasic { uint64_t status, teb, process, thread, mask; int32_t priority, base; };
uint32_t NtQueryInformationThread(void* h, uint32_t what, void* out, uint32_t n, uint32_t* wrote) {
    constexpr uint32_t kBasic = 0, kStart = 9, kBadLength = 0xc0000004u, kBadClass = 0xc0000003u, kBadHandle = 0xc0000008u, kStillActive = 259;
    const Thread* const t = handle_thread(h);
    if (!t) return kBadHandle;
    const ThreadBasic basic = {t->done ? t->exit_code : kStillActive, reinterpret_cast<uint64_t>(&t->teb), 1, t->id, 1, 8, 8};
    const uint64_t start = reinterpret_cast<uint64_t>(t->start);
    const uint32_t size = what == kBasic ? static_cast<uint32_t>(sizeof basic) : what == kStart ? static_cast<uint32_t>(sizeof start) : 0;
    if (!size) return kBadClass;
    if (n < size) return kBadLength;
    memcpy(out, what == kBasic ? static_cast<const void*>(&basic) : &start, size);
    return wrote ? (*wrote = size, 0) : 0;
}
int SetThreadContext(void*, const void*) { return answer(false, kErrBadHandle); }
int CancelIo(void* h) { return answer(handle_get(h) != nullptr, kErrBadHandle); }
uint32_t no_nt_object(void** out) { return out ? *out = nullptr : nullptr, 0xc0000022u; }  // STATUS_ACCESS_DENIED

struct MemoryStatus { uint32_t size, load; uint64_t physical, physical_free, pages, pages_free, address, address_free, more; };
int GlobalMemoryStatusEx(MemoryStatus* out) {
    constexpr uint64_t kGiga = 1ull << 30;
    if (!out || out->size != sizeof *out) return answer(false, kErrBadParameter);
    return *out = {sizeof *out, 75, 16 * kGiga, 4 * kGiga, 16 * kGiga, 4 * kGiga, 128ull << 40, 127ull << 40, 0}, 1;
}
int IsBadReadPtr(const void* p, uint64_t n) { return n && !host_readable(reinterpret_cast<uint64_t>(p), n); }
int IsBadWritePtr(void* p, uint64_t n) { return n && !host_writable(reinterpret_cast<uint64_t>(p), n); }

struct Rect { int32_t left, top, right, bottom; };
bool nothing_in(const Rect& r) { return r.right <= r.left || r.bottom <= r.top; }
int EqualRect(const Rect* a, const Rect* b) { return !memcmp(a, b, sizeof *a); }
int PtInRect(const Rect* r, POINT p) { return p.x >= r->left && p.x < r->right && p.y >= r->top && p.y < r->bottom; }
int IsRectEmpty(const Rect* r) { return nothing_in(*r); }
int SetRect(Rect* r, int l, int t, int right, int b) { return *r = {l, t, right, b}, 1; }
int CopyRect(Rect* to, const Rect* from) { return *to = *from, 1; }
int OffsetRect(Rect* r, int x, int y) { return *r = {r->left + x, r->top + y, r->right + x, r->bottom + y}, 1; }
int InflateRect(Rect* r, int x, int y) { return *r = {r->left - x, r->top - y, r->right + x, r->bottom + y}, 1; }
int IntersectRect(Rect* out, const Rect* a, const Rect* b) {
    const Rect r = {a->left > b->left ? a->left : b->left, a->top > b->top ? a->top : b->top, a->right < b->right ? a->right : b->right, a->bottom < b->bottom ? a->bottom : b->bottom};
    return *out = nothing_in(r) ? Rect{} : r, !nothing_in(r);
}
int UnionRect(Rect* out, const Rect* a, const Rect* b) {
    if (nothing_in(*a) || nothing_in(*b)) return *out = nothing_in(*a) ? *b : *a, !nothing_in(*out);
    return *out = {a->left < b->left ? a->left : b->left, a->top < b->top ? a->top : b->top, a->right > b->right ? a->right : b->right, a->bottom > b->bottom ? a->bottom : b->bottom}, 1;
}

void* const kMonitor = reinterpret_cast<void*>(0x10001ull);
void* any_monitor(void*, uint32_t) { return kMonitor; }
void* MonitorFromPoint(POINT, uint32_t) { return kMonitor; }
Rect screen() {
    float w, h;
    host_screen(&w, &h);
    return {0, 0, static_cast<int32_t>(w), static_cast<int32_t>(h)};
}
struct MonitorInfo { uint32_t size; Rect whole, work; uint32_t flags; };
int GetMonitorInfoW(void* monitor, MonitorInfo* out) {
    constexpr uint32_t kWithWideName = sizeof *out + 64, kWithName = sizeof *out + 32;
    static const char kName[] = "\\\\.\\DISPLAY1";
    if (monitor != kMonitor || !out || out->size < sizeof *out) return answer(false, 1461);
    out->whole = out->work = screen(), out->flags = 1;
    uint8_t* const name = reinterpret_cast<uint8_t*>(out + 1);
    for (size_t i = 0; i < sizeof kName; i++) {
        if (out->size == kWithWideName) reinterpret_cast<wchar_t*>(name)[i] = static_cast<wchar_t>(kName[i]);
        if (out->size == kWithName) name[i] = static_cast<uint8_t>(kName[i]);
    }
    return 1;
}
int EnumDisplayMonitors(void*, const void*, MsFn<int, void*, void*, Rect*, int64_t> each, int64_t user) {
    Rect r = screen();
    return each ? each(kMonitor, nullptr, &r, user) : 0;
}
void* dpi_context(void*) { return reinterpret_cast<void*>(~3ull); }  // per monitor, second version
uint32_t g_affinity;
int SetWindowDisplayAffinity(void*, uint32_t v) { return g_affinity = v, 1; }
int GetWindowDisplayAffinity(void*, uint32_t* out) { return out ? *out = g_affinity, 1 : 0; }
struct LastInput { uint32_t size, time; };
int GetLastInputInfo(LastInput* out) { return out && out->size == sizeof *out ? out->time = clock_ms(), 1 : 0; }

// Set 1 scan codes of a US keyboard; 0x100 marks an extended key.
struct Key { uint8_t vk; uint16_t scan; const char* name; };
constexpr Key kKeys[] = {
    {0x08, 0x0E, "Backspace"}, {0x09, 0x0F, "Tab"}, {0x0D, 0x1C, "Enter"}, {0x13, 0x45, "Pause"}, {0x14, 0x3A, "Caps Lock"}, {0x1B, 0x01, "Esc"}, {0x20, 0x39, "Space"}, {0x21, 0x149, "Page Up"}, {0x22, 0x151, "Page Down"},
    {0x23, 0x14F, "End"}, {0x24, 0x147, "Home"}, {0x25, 0x14B, "Left"}, {0x26, 0x148, "Up"}, {0x27, 0x14D, "Right"}, {0x28, 0x150, "Down"}, {0x2C, 0x137, "Prnt Scrn"}, {0x2D, 0x152, "Insert"}, {0x2E, 0x153, "Delete"},
    {0x30, 0x0B, "0"}, {0x31, 0x02, "1"}, {0x32, 0x03, "2"}, {0x33, 0x04, "3"}, {0x34, 0x05, "4"}, {0x35, 0x06, "5"}, {0x36, 0x07, "6"}, {0x37, 0x08, "7"}, {0x38, 0x09, "8"}, {0x39, 0x0A, "9"},
    {0x41, 0x1E, "A"}, {0x42, 0x30, "B"}, {0x43, 0x2E, "C"}, {0x44, 0x20, "D"}, {0x45, 0x12, "E"}, {0x46, 0x21, "F"}, {0x47, 0x22, "G"}, {0x48, 0x23, "H"}, {0x49, 0x17, "I"}, {0x4A, 0x24, "J"}, {0x4B, 0x25, "K"},
    {0x4C, 0x26, "L"}, {0x4D, 0x32, "M"}, {0x4E, 0x31, "N"}, {0x4F, 0x18, "O"}, {0x50, 0x19, "P"}, {0x51, 0x10, "Q"}, {0x52, 0x13, "R"}, {0x53, 0x1F, "S"}, {0x54, 0x14, "T"}, {0x55, 0x16, "U"}, {0x56, 0x2F, "V"},
    {0x57, 0x11, "W"}, {0x58, 0x2D, "X"}, {0x59, 0x15, "Y"}, {0x5A, 0x2C, "Z"}, {0x60, 0x52, "Num 0"}, {0x61, 0x4F, "Num 1"}, {0x62, 0x50, "Num 2"}, {0x63, 0x51, "Num 3"}, {0x64, 0x4B, "Num 4"}, {0x65, 0x4C, "Num 5"},
    {0x66, 0x4D, "Num 6"}, {0x67, 0x47, "Num 7"}, {0x68, 0x48, "Num 8"}, {0x69, 0x49, "Num 9"}, {0x6A, 0x37, "Num *"}, {0x6B, 0x4E, "Num +"}, {0x6D, 0x4A, "Num -"}, {0x6E, 0x53, "Num Del"}, {0x6F, 0x135, "Num /"},
    {0x70, 0x3B, "F1"}, {0x71, 0x3C, "F2"}, {0x72, 0x3D, "F3"}, {0x73, 0x3E, "F4"}, {0x74, 0x3F, "F5"}, {0x75, 0x40, "F6"}, {0x76, 0x41, "F7"}, {0x77, 0x42, "F8"}, {0x78, 0x43, "F9"}, {0x79, 0x44, "F10"}, {0x7A, 0x57, "F11"},
    {0x7B, 0x58, "F12"}, {0x90, 0x145, "Num Lock"}, {0x91, 0x46, "Scroll Lock"}, {0xA0, 0x2A, "Shift"}, {0xA1, 0x36, "Right Shift"}, {0xA2, 0x1D, "Ctrl"}, {0xA3, 0x11D, "Right Ctrl"}, {0xA4, 0x38, "Alt"}, {0xA5, 0x138, "Right Alt"},
    {0xBA, 0x27, ";"}, {0xBB, 0x0D, "="}, {0xBC, 0x33, ","}, {0xBD, 0x0C, "-"}, {0xBE, 0x34, "."}, {0xBF, 0x35, "/"}, {0xC0, 0x29, "`"}, {0xDB, 0x1A, "["}, {0xDC, 0x2B, "\\"}, {0xDD, 0x1B, "]"}, {0xDE, 0x28, "'"},
};
constexpr char kPlain[] = "0123456789;=,-./`[\\]'", kShifted[] = ")!@#$%^&*(:+<_>?~{|}\"";
constexpr uint8_t kSignKeys[] = {0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0xBA, 0xBB, 0xBC, 0xBD, 0xBE, 0xBF, 0xC0, 0xDB, 0xDC, 0xDD, 0xDE};
static_assert(sizeof kPlain == sizeof kShifted && sizeof kPlain == sizeof kSignKeys + 1, "one key for every sign");
const Key* key_of(uint32_t vk) {
    const uint32_t side = vk == 0x10 ? 0xA0 : vk == 0x11 ? 0xA2 : vk == 0x12 ? 0xA4 : vk;
    for (const Key& k : kKeys) if (k.vk == side) return &k;
    return nullptr;
}
const Key* key_at(uint32_t scan) {
    for (const Key& k : kKeys) if (k.scan == scan) return &k;
    return nullptr;
}
char sign_of(uint32_t vk, bool shift) {
    if (vk >= 'A' && vk <= 'Z') return static_cast<char>(shift ? vk : vk + 32);
    if (vk >= 0x60 && vk <= 0x69) return static_cast<char>('0' + vk - 0x60);
    if (vk == 0x20 || vk == 0x0D || vk == 0x09 || vk == 0x08 || vk == 0x1B) return static_cast<char>(vk);
    for (size_t i = 0; i < sizeof kSignKeys; i++) if (kSignKeys[i] == vk) return shift ? kShifted[i] : kPlain[i];
    return 0;
}
int16_t key_for(uint32_t c) {
    if (c >= 'a' && c <= 'z') return static_cast<int16_t>(c - 32);
    if (c >= 'A' && c <= 'Z') return static_cast<int16_t>(0x100 | c);
    if (c == 0x20 || c == 0x0D || c == 0x09 || c == 0x08 || c == 0x1B) return static_cast<int16_t>(c);
    for (size_t i = 0; i < sizeof kSignKeys; i++)
        if (c == static_cast<uint8_t>(kPlain[i]) || c == static_cast<uint8_t>(kShifted[i])) return static_cast<int16_t>((c == static_cast<uint8_t>(kPlain[i]) ? 0 : 0x100) | kSignKeys[i]);
    return -1;
}
int16_t VkKeyScanA(char c) { return key_for(static_cast<uint8_t>(c)); }
int16_t VkKeyScanW(wchar_t c) { return key_for(static_cast<uint16_t>(c)); }
int16_t VkKeyScanExA(char c, void*) { return VkKeyScanA(c); }
int16_t VkKeyScanExW(wchar_t c, void*) { return VkKeyScanW(c); }
uint32_t MapVirtualKeyW(uint32_t code, uint32_t how) {
    enum { kToScan, kToKey, kToChar, kToSideKey, kToScanMore };
    constexpr uint32_t kMore = 0xE000, kExtended = 0x100;
    if (how == kToScan || how == kToScanMore) {
        const Key* const k = key_of(code & 0xff);
        return !k ? 0 : (k->scan & 0xffu) | (how == kToScanMore && k->scan & kExtended ? kMore : 0);
    }
    if (how == kToChar) {
        const char c = sign_of(code & 0xff, false);
        return static_cast<uint32_t>(c >= 'a' && c <= 'z' ? c - 32 : c) & 0xff;
    }
    const uint32_t scan = code & 0xff;
    const Key* const k = (code & 0xff00) == kMore ? key_at(scan | kExtended) : key_at(scan) ? key_at(scan) : key_at(scan | kExtended);
    if (!k || (how != kToKey && how != kToSideKey)) return 0;
    return how == kToKey && k->vk >= 0xA0 && k->vk <= 0xA5 ? 0x10u + (k->vk - 0xA0u) / 2 : k->vk;
}
uint32_t MapVirtualKeyExW(uint32_t code, uint32_t how, void*) { return MapVirtualKeyW(code, how); }
template <class C> int key_name(int32_t what, C* out, int cap) {
    const Key* k = key_at((static_cast<uint32_t>(what) >> 16 & 0xff) | (what & 1 << 24 ? 0x100 : 0));
    if (!k || !out || cap <= 0) return 0;
    int n = 0;
    for (; k->name[n] && n < cap - 1; n++) out[n] = static_cast<C>(k->name[n]);
    return out[n] = 0, n;
}
int GetKeyboardState(uint8_t* out) {
    thread_polls();
    for (uint32_t vk = 0; vk < 256; vk++) {
        const int state = host_key_turned(vk);
        out[vk] = static_cast<uint8_t>((state >> 8 & 0x80) | (state & 1));
    }
    return 1;
}
int ToUnicode(uint32_t vk, uint32_t, const uint8_t* keys, wchar_t* out, int cap, uint32_t) {
    const bool shift = keys && keys[0x10] & 0x80, caps = keys && keys[0x14] & 1 && vk >= 'A' && vk <= 'Z';
    const char c = keys && keys[0x11] & 0x80 ? '\0' : sign_of(vk, shift != caps);
    if (!c || !out || cap < 1) return 0;
    out[0] = static_cast<wchar_t>(c);
    if (cap > 1) out[1] = 0;
    return 1;
}
int ToUnicodeEx(uint32_t vk, uint32_t scan, const uint8_t* keys, wchar_t* out, int cap, uint32_t flags, void*) { return ToUnicode(vk, scan, keys, out, cap, flags); }
uint64_t GetKeyboardLayout(uint32_t) { return 0x04090409; }

void HidD_GetHidGuid(uint8_t* out) {
    static const uint8_t kHid[16] = {0xB2, 0x55, 0x1E, 0x4D, 0x6F, 0xF1, 0xCF, 0x11, 0x88, 0xCB, 0x00, 0x11, 0x11, 0x00, 0x00, 0x30};
    memcpy(out, kHid, sizeof kHid);
}
uint32_t HidP_GetCaps(void*, void*) { return 0xC0110001u; }
uint32_t no_raw_input() { return set_error(kErrBadHandle), ~0u; }

// COM: a mod starts it before it plays sound or reads a picture; there are no classes to make objects of
constexpr uint32_t kNoClass = 0x80040154u;
uint32_t com_start() { return 0; }
uint32_t CoCreateInstance(const void*, void*, uint32_t, const void*, void** out) { return out ? *out = nullptr : nullptr, kNoClass; }

const Row kRows[] = {
    VP_ROW_AS("CoInitialize", com_start), VP_ROW_AS("CoInitializeEx", com_start), VP_ROW_AS("OleInitialize", com_start), VP_ROW_AS("CoUninitialize", com_start), VP_ROW_AS("OleUninitialize", com_start),
    VP_ROW(CoCreateInstance),
    VP_ROW(OutputDebugStringW), VP_ROW(GetLogicalDrives), VP_ROW(GetLogicalDriveStringsW), VP_ROW(GetDriveTypeW), VP_ROW(GetDiskFreeSpaceExW), VP_ROW(GetDiskFreeSpaceW), VP_ROW(QueryDosDeviceW), VP_ROW(K32GetMappedFileNameW), VP_ROW_AS("GetMappedFileNameW", K32GetMappedFileNameW),
    VP_ROW(K32GetModuleBaseNameW), VP_ROW_AS("GetModuleBaseNameW", K32GetModuleBaseNameW), VP_ROW(K32GetModuleFileNameExW), VP_ROW_AS("GetModuleFileNameExW", K32GetModuleFileNameExW),
    VP_ROW(K32GetModuleInformation), VP_ROW_AS("GetModuleInformation", K32GetModuleInformation), VP_ROW(NtQueryInformationThread), VP_ROW(SetThreadContext), VP_ROW(CancelIo),
    VP_ROW_AS("ReadFileEx", unsupported), VP_ROW_AS("WriteFileEx", unsupported), VP_ROW_AS("NtOpenFile", no_nt_object), VP_ROW_AS("NtCreateFile", no_nt_object), VP_ROW_AS("NtCreateNamedPipeFile", no_nt_object),
    VP_ROW(GlobalMemoryStatusEx), VP_ROW(IsBadReadPtr), VP_ROW(IsBadWritePtr), VP_ROW_AS("SetErrorMode", zero), VP_ROW_AS("GetErrorMode", zero), VP_ROW_AS("SetThreadErrorMode", one), VP_ROW_AS("GetThreadErrorMode", zero),
    VP_ROW(EqualRect), VP_ROW(PtInRect), VP_ROW(IsRectEmpty), VP_ROW(SetRect), VP_ROW(CopyRect), VP_ROW(OffsetRect), VP_ROW(InflateRect), VP_ROW(IntersectRect), VP_ROW(UnionRect),
    VP_ROW_AS("MonitorFromWindow", any_monitor), VP_ROW_AS("MonitorFromRect", any_monitor), VP_ROW(MonitorFromPoint), VP_ROW(GetMonitorInfoW), VP_ROW(EnumDisplayMonitors),
    VP_ROW_AS("SetThreadDpiAwarenessContext", dpi_context), VP_ROW_AS("GetThreadDpiAwarenessContext", dpi_context), VP_ROW_AS("GetWindowDpiAwarenessContext", dpi_context), VP_ROW_AS("SetProcessDpiAwarenessContext", one),
    VP_ROW_AS("SetProcessDPIAware", one), VP_ROW_AS("IsProcessDPIAware", one), VP_ROW(SetWindowDisplayAffinity), VP_ROW(GetWindowDisplayAffinity), VP_ROW(GetLastInputInfo), VP_ROW_AS("TrackMouseEvent", one), VP_ROW_AS("GetMessageExtraInfo", zero),
    VP_ROW(VkKeyScanA), VP_ROW(VkKeyScanW), VP_ROW(VkKeyScanExA), VP_ROW(VkKeyScanExW), VP_ROW(MapVirtualKeyW), VP_ROW(MapVirtualKeyExW), VP_ROW_AS("GetKeyNameTextA", key_name<char>), VP_ROW_AS("GetKeyNameTextW", key_name<wchar_t>),
    VP_ROW(GetKeyboardState), VP_ROW(ToUnicode), VP_ROW(ToUnicodeEx), VP_ROW(GetKeyboardLayout),
    VP_ROW_AS("CreateRectRgn", denied), VP_ROW_AS("CreateRoundRectRgn", denied), VP_ROW_AS("CombineRgn", zero), VP_ROW_AS("EqualRgn", zero), VP_ROW_AS("GetWindowRgn", zero), VP_ROW_AS("SetWindowRgn", denied),
    VP_ROW(HidD_GetHidGuid), VP_ROW_AS("HidD_GetAttributes", no_device), VP_ROW_AS("HidD_GetPreparsedData", no_device), VP_ROW_AS("HidD_FreePreparsedData", no_device), VP_ROW(HidP_GetCaps),
    VP_ROW_AS("SetupDiEnumDeviceInterfaces", no_items), VP_ROW_AS("SetupDiEnumDeviceInfo", no_items), VP_ROW_AS("SetupDiGetDeviceInterfaceDetailW", no_items), VP_ROW_AS("SetupDiDestroyDeviceInfoList", one),
    VP_ROW_AS("RegisterRawInputDevices", denied), VP_ROW_AS("GetRawInputData", no_raw_input), VP_ROW_AS("GetRawInputBuffer", no_raw_input), VP_ROW_AS("GetRegisteredRawInputDevices", zero),
};
const Table kTable = table_of(kRows);

}

const Table* more_table() { return &kTable; }

}
}
