// The A-forms of functions the layer has as W-forms. The ANSI code page here is UTF-8 (GetACP), so text is only converted, never lost.
#include <stdlib.h>

#include "win.h"

namespace vp {
namespace pe {
namespace {

constexpr int kFits = 260;

bool is_text(const void* p) { return reinterpret_cast<uint64_t>(p) >= 0x10000; }  // the rest is null or an atom, and passes as it is
struct Wide {
    wchar_t room[kFits], *w;
    explicit Wide(const char* s, int n = -1) : w(reinterpret_cast<wchar_t*>(const_cast<char*>(s))) {
        if (!is_text(s)) return;
        const int need = MultiByteToWideChar(CP_UTF8, 0, s, n, nullptr, 0) + (n >= 0);
        w = need <= kFits ? room : static_cast<wchar_t*>(malloc(static_cast<size_t>(need) * sizeof *w));
        if (!w) return;
        MultiByteToWideChar(CP_UTF8, 0, s, n, w, need);
        if (n >= 0) w[need - 1] = 0;
    }
    Wide(const Wide&) = delete;
    Wide& operator=(const Wide&) = delete;
    ~Wide() { if (w != room && is_text(w)) free(w); }
};
int length_of(const wchar_t* w) { int n = 0; while (w[n]) n++; return n; }

// The W-form of a function, called with every text argument converted.
template <class T> struct Arg {
    using Theirs = T;
    T v;
    T give() const { return v; }
};
template <> struct Arg<const char*> {
    using Theirs = const wchar_t*;
    Wide v;
    explicit Arg(const char* s) : v(s) {}
    const wchar_t* give() const { return v.w; }
};
template <class Name, class R, class... A> struct Twin {
    static R call(A... a) {
        static const auto wide = reinterpret_cast<MsFn<R, typename Arg<A>::Theirs...>>(find_windows(Name::w));
        return wide(Arg<A>{a}.give()...);
    }
};
using Text = const char*;
using U = uint32_t;
#define EACH_TWIN(X)                                                                                                                                  \
    X(CreateFile, void*, Text, U, U, void*, U, U, void*) X(DeleteFile, int, Text) X(CopyFile, int, Text, Text, int) X(MoveFile, int, Text, Text)      \
    X(MoveFileEx, int, Text, Text, U) X(ReplaceFile, int, Text, Text, Text, U, void*, void*) X(CreateDirectory, int, Text, void*)                     \
    X(RemoveDirectory, int, Text) X(GetFileAttributesEx, int, Text, int, void*) X(SetFileAttributes, int, Text, U)                                    \
    X(CreateHardLink, int, Text, Text, void*) X(CreateSymbolicLink, int, Text, Text, U) X(FindFirstChangeNotification, void*, Text, int, U)           \
    X(CreateFileMapping, void*, void*, void*, U, U, U, Text) X(OpenFileMapping, void*, U, int, Text) X(OpenEvent, void*, U, int, Text)                \
    X(CreateWaitableTimerEx, void*, void*, Text, U, U)                                                                                                \
    X(GetPrivateProfileInt, U, Text, Text, int, Text) X(WritePrivateProfileString, int, Text, Text, Text, Text) X(lstrcmpi, int, Text, Text)          \
    X(CreateWindowEx, void*, U, Text, Text, U, int, int, int, int, void*, void*, void*, void*) X(UnregisterClass, int, Text, void*)                   \
    X(FindWindow, void*, Text, Text) X(FindWindowEx, void*, void*, void*, Text, Text) X(GetProp, void*, void*, Text) X(SetProp, int, void*, Text, void*) \
    X(RemoveProp, void*, void*, Text) X(LoadCursor, void*, void*, Text) X(RegisterWindowMessage, U, Text)                                            \
    X(CreateDirectoryEx, int, Text, Text, void*) X(CopyFileEx, int, Text, Text, void*, void*, void*, U) X(GetDiskFreeSpaceEx, int, Text, void*, void*, void*)   \
    X(GetDiskFreeSpace, int, Text, void*, void*, void*, void*) X(GetDriveType, U, Text) X(GetCompressedFileSize, U, Text, void*)                       \
    X(CreateFont, void*, int, int, int, int, int, U, U, U, U, U, U, U, U, Text)
#define NAME_OF(n, ...) struct n##Name { static constexpr char w[] = #n "W"; };
EACH_TWIN(NAME_OF)

// The other way: what a W-form answered, as the caller wants it. Answers the letters, or the room it needs when it does not fit.
uint32_t narrow(const wchar_t* w, int n, char* out, uint32_t cap) {
    const int need = WideCharToMultiByte(CP_UTF8, 0, w, n, nullptr, 0, nullptr, nullptr);
    if (!out || static_cast<uint32_t>(need) >= cap) return static_cast<uint32_t>(need) + 1;
    if (need) WideCharToMultiByte(CP_UTF8, 0, w, n, out, need, nullptr, nullptr);
    return out[need] = '\0', static_cast<uint32_t>(need);
}
// The same, cut off where the room ends, never inside a letter.
uint32_t narrow_cut(const wchar_t* w, int n, char* out, uint32_t cap, bool* whole) {
    uint32_t at = 0;
    *whole = true;
    for (int i = 0; i < n && *whole;) {
        const int units = (w[i] & 0xfc00) == 0xd800 && i + 1 < n ? 2 : 1;
        char part[8];
        const uint32_t k = static_cast<uint32_t>(WideCharToMultiByte(CP_UTF8, 0, w + i, units, part, sizeof part, nullptr, nullptr));
        *whole = at + k < cap;
        if (*whole) memcpy(out + at, part, k), at += k, i += units;
    }
    return out[at] = '\0', at;
}
#define WIDE(name, ...) static const auto wide = reinterpret_cast<MsFn<__VA_ARGS__>>(find_windows(name))
uint32_t whole_path(const wchar_t* w, uint32_t n, char* out, uint32_t cap) { return !n || n >= kPathMax ? 0 : narrow(w, static_cast<int>(n), out, cap); }

uint32_t GetModuleFileNameA(void* module, char* out, uint32_t cap) {
    WIDE("GetModuleFileNameW", uint32_t, void*, wchar_t*, uint32_t);
    wchar_t w[kPathMax];
    const uint32_t n = cap ? wide(module, w, kPathMax) : 0;
    if (!n) return 0;
    bool whole;
    const uint32_t got = narrow_cut(w, static_cast<int>(n), out, cap, &whole);
    return set_error(whole ? kErrNone : kErrTooSmall), whole ? got : cap;
}
uint32_t GetCurrentDirectoryA(uint32_t cap, char* out) { WIDE("GetCurrentDirectoryW", uint32_t, uint32_t, wchar_t*); wchar_t w[kPathMax]; return whole_path(w, wide(kPathMax, w), out, cap); }
uint32_t GetTempPathA(uint32_t cap, char* out) { WIDE("GetTempPathW", uint32_t, uint32_t, wchar_t*); wchar_t w[kPathMax]; return whole_path(w, wide(kPathMax, w), out, cap); }
uint32_t GetTempFileNameA(const char* folder, const char* prefix, uint32_t number, char* out) {
    WIDE("GetTempFileNameW", uint32_t, const wchar_t*, const wchar_t*, uint32_t, wchar_t*);
    wchar_t w[kPathMax];
    const uint32_t n = wide(Wide(folder).w, Wide(prefix).w, number, w);
    return n ? narrow(w, length_of(w), out, kPathMax), n : 0;
}
uint32_t GetWindowsDirectoryA(char* out, uint32_t cap) { WIDE("GetWindowsDirectoryW", uint32_t, wchar_t*, uint32_t); wchar_t w[kPathMax]; return whole_path(w, wide(w, kPathMax), out, cap); }
uint32_t GetFinalPathNameByHandleA(void* h, char* out, uint32_t cap, uint32_t flags) {
    WIDE("GetFinalPathNameByHandleW", uint32_t, void*, wchar_t*, uint32_t, uint32_t);
    wchar_t w[kPathMax];
    return whole_path(w, wide(h, w, kPathMax, flags), out, cap);
}
uint32_t GetFullPathNameA(const char* name, uint32_t cap, char* out, char** file) {
    WIDE("GetFullPathNameW", uint32_t, const wchar_t*, uint32_t, wchar_t*, wchar_t**);
    wchar_t w[kPathMax];
    const uint32_t n = whole_path(w, wide(Wide(name).w, kPathMax, w, nullptr), out, cap);
    if (file && n && n < cap) {
        char* const slash = strrchr(out, '\\');
        *file = slash ? slash + 1 : out;
    }
    return n;
}
uint32_t GetPrivateProfileStringA(const char* section, const char* key, const char* otherwise, char* out, uint32_t cap, const char* file) {
    WIDE("GetPrivateProfileStringW", uint32_t, const wchar_t*, const wchar_t*, const wchar_t*, wchar_t*, uint32_t, const wchar_t*);
    wchar_t* const w = out && cap ? static_cast<wchar_t*>(malloc(size_t{cap} * sizeof *w)) : nullptr;
    if (!w) return 0;
    const bool list = !section || !key;
    const uint32_t n = wide(Wide(section).w, Wide(key).w, Wide(otherwise).w, w, cap, Wide(file).w);
    bool whole;
    uint32_t got = narrow_cut(w, static_cast<int>(n), out, list && cap > 1 ? cap - 1 : cap, &whole);
    if (list && cap > 1) out[got + 1] = '\0';
    return free(w), got;
}
int GetClassNameA(void* h, char* out, int cap) {
    WIDE("GetClassNameW", int, void*, wchar_t*, int);
    wchar_t w[kFits];
    const int n = cap > 0 ? wide(h, w, kFits) : 0;
    bool whole;
    return n ? static_cast<int>(narrow_cut(w, n, out, static_cast<uint32_t>(cap), &whole)) : 0;
}

struct FindDataW { uint32_t head[11]; wchar_t name[kPathMax], short_name[14]; };
struct FindDataA { uint32_t head[11]; char name[kPathMax], short_name[14]; };
static_assert(sizeof(FindDataW) == 592 && sizeof(FindDataA) == 320, "WIN32_FIND_DATA");
void give_found(const FindDataW& w, FindDataA* out) {
    bool whole;
    memcpy(out->head, w.head, sizeof out->head);
    narrow_cut(w.name, length_of(w.name), out->name, sizeof out->name, &whole), out->short_name[0] = '\0';
}
int FindNextFileA(void* h, FindDataA* out) {
    WIDE("FindNextFileW", int, void*, FindDataW*);
    FindDataW w;
    return wide(h, &w) ? give_found(w, out), 1 : 0;
}
void* FindFirstFileExA(const char* pattern, int, FindDataA* out, int, void*, uint32_t) {
    WIDE("FindFirstFileW", void*, const wchar_t*, FindDataW*);
    FindDataW w;
    void* const h = wide(Wide(pattern).w, &w);
    if (reinterpret_cast<uint64_t>(h) != kBadHandle) give_found(w, out);
    return h;
}
void* FindFirstFileA(const char* pattern, FindDataA* out) { return FindFirstFileExA(pattern, 0, out, 0, nullptr, 0); }

struct ModuleW { uint32_t size, id, process, usage, process_usage; uint8_t* base; uint32_t base_size; void* handle; wchar_t name[256], path[kPathMax]; };
struct ModuleA { uint32_t size, id, process, usage, process_usage; uint8_t* base; uint32_t base_size; void* handle; char name[256], path[kPathMax]; };
static_assert(sizeof(ModuleW) == 1080 && sizeof(ModuleA) == 568, "MODULEENTRY32");
template <class Name> int module_step(void* h, ModuleA* out) {
    WIDE(Name::w, int, void*, ModuleW*);
    ModuleW w{};
    bool whole;
    w.size = sizeof w;
    if (!wide(h, &w)) return 0;
    *out = {sizeof *out, w.id, w.process, w.usage, w.process_usage, w.base, w.base_size, w.handle, {}, {}};
    return narrow_cut(w.name, length_of(w.name), out->name, sizeof out->name, &whole), narrow_cut(w.path, length_of(w.path), out->path, sizeof out->path, &whole), 1;
}
struct FirstName { static constexpr char w[] = "Module32FirstW"; };
struct NextName { static constexpr char w[] = "Module32NextW"; };

template <class C, class Name> uint16_t add_class(const C* c) {
    WIDE(Name::w, uint16_t, const C*);
    const Wide name(reinterpret_cast<const char*>(c->name));
    C w = *c;
    return w.menu = nullptr, w.name = name.w, wide(&w);
}
struct ClassPlain { uint32_t style; void* proc; int extra[2]; void *module, *icon, *cursor, *brush; const wchar_t *menu, *name; };
struct ClassMore { uint32_t size, style; void* proc; int extra[2]; void *module, *icon, *cursor, *brush; const wchar_t *menu, *name; void* small_icon; };
struct PlainName { static constexpr char w[] = "RegisterClassW"; };
struct MoreName { static constexpr char w[] = "RegisterClassExW"; };

template <class Name> int format_moment(uint32_t locale, uint32_t how, const void* time, const char* pattern, char* out, int cap) {
    WIDE(Name::w, int, uint32_t, uint32_t, const void*, const wchar_t*, wchar_t*, int);
    wchar_t w[kFits];
    if (!wide(locale, how, time, Wide(pattern).w, w, kFits)) return 0;
    const uint32_t n = narrow(w, length_of(w), cap > 0 ? out : nullptr, static_cast<uint32_t>(cap > 0 ? cap : 0));
    return cap <= 0 ? static_cast<int>(n) : n < static_cast<uint32_t>(cap) ? static_cast<int>(n) + 1 : answer(false, kErrTooSmall);
}
struct DateName { static constexpr char w[] = "GetDateFormatW"; };
struct TimeName { static constexpr char w[] = "GetTimeFormatW"; };
int CompareStringA(uint32_t locale, uint32_t how, const char* a, int na, const char* b, int nb) {
    WIDE("CompareStringW", int, uint32_t, uint32_t, const wchar_t*, int, const wchar_t*, int);
    return !a || !b ? answer(false, kErrBadParameter) : wide(locale, how, Wide(a, na).w, -1, Wide(b, nb).w, -1);
}
int LCMapStringA(uint32_t locale, uint32_t how, const char* s, int n, char* out, int cap) {
    WIDE("LCMapStringW", int, uint32_t, uint32_t, const wchar_t*, int, wchar_t*, int);
    if (!s || !n) return answer(false, kErrBadParameter);
    const Wide from(s, n < 0 ? static_cast<int>(strlen(s)) + 1 : n);
    const int units = MultiByteToWideChar(CP_UTF8, 0, s, n, nullptr, 0);
    wchar_t* const w = static_cast<wchar_t*>(malloc(static_cast<size_t>(units) * sizeof *w));
    const int got = w ? wide(locale, how, from.w, units, w, units) : 0;
    const int need = got ? WideCharToMultiByte(CP_UTF8, 0, w, got, nullptr, 0, nullptr, nullptr) : 0;
    if (cap && need <= cap && need) WideCharToMultiByte(CP_UTF8, 0, w, got, out, cap, nullptr, nullptr);
    free(w);
    return cap && need > cap ? answer(false, kErrTooSmall) : need;
}
int GetStringTypeA(uint32_t, uint32_t what, const char* s, int n, uint16_t* out) {
    WIDE("GetStringTypeW", int, uint32_t, const wchar_t*, int, uint16_t*);
    if (n < 0) n = static_cast<int>(strlen(s)) + 1;
    for (int i = 0; i < n; i++) {
        const wchar_t one = static_cast<uint8_t>(s[i]);
        if (!wide(what, &one, 1, &out[i])) return 0;
    }
    return 1;
}
int EnumSystemLocalesA(MsFn<int, const char*> each, uint32_t) { return each ? each("00000409"), 1 : answer(false, kErrBadParameter); }

int lstrlenA(const char* s) { return s ? static_cast<int>(strlen(s)) : 0; }
template <class C> C* copy_most(C* to, const C* from, int room) {
    if (!to || !from || room <= 0) return nullptr;
    int n = 0;
    for (; n < room - 1 && from[n]; n++) to[n] = from[n];
    return to[n] = 0, to;
}
template <class C> C* copy_all(C* to, const C* from) { return copy_most(to, from, INT32_MAX); }
template <class C> C* join(C* to, const C* from) {
    if (!to || !from) return nullptr;
    C* end = to;
    while (*end) end++;
    return copy_all(end, from), to;
}
int lstrcmpA(const char* a, const char* b) { return !a || !b ? (a != nullptr) - (b != nullptr) : strcmp(a, b); }
int lstrcmpW(const wchar_t* a, const wchar_t* b) {
    if (!a || !b) return (a != nullptr) - (b != nullptr);
    while (*a && *a == *b) a++, b++;
    return static_cast<int>(static_cast<uint16_t>(*a)) - static_cast<uint16_t>(*b);
}
template <class C> C moved(C c, bool up) {
    const uint32_t v = static_cast<uint32_t>(c) & (sizeof(C) == 1 ? 0xffu : 0xffffu);
    const bool wide = sizeof(C) > 1;  // a byte above 0x7f is a part of a letter, not a letter
    if (up) return static_cast<C>((v >= 'a' && v <= 'z') || (wide && v >= 0xe0 && v <= 0xfe && v != 0xf7) ? v - 32 : v);
    return static_cast<C>((v >= 'A' && v <= 'Z') || (wide && v >= 0xc0 && v <= 0xde && v != 0xd7) ? v + 32 : v);
}
template <class C, bool kUp> C* change_case(C* s) {
    if (!is_text(s)) return reinterpret_cast<C*>(static_cast<uint64_t>(static_cast<uint32_t>(moved(static_cast<C>(reinterpret_cast<uint64_t>(s)), kUp)) & (sizeof(C) == 1 ? 0xffu : 0xffffu)));
    for (C* p = s; *p; p++) *p = moved(*p, kUp);
    return s;
}
template <class C, bool kUp> uint32_t change_part(C* s, uint32_t n) {
    for (uint32_t i = 0; s && i < n; i++) s[i] = moved(s[i], kUp);
    return s ? n : 0;
}

#define TWIN_ROW(n, ...) VP_ROW_AS(#n "A", (Twin<n##Name, __VA_ARGS__>::call)),
const Row kRows[] = {
    EACH_TWIN(TWIN_ROW)
    VP_ROW(GetModuleFileNameA), VP_ROW(GetCurrentDirectoryA), VP_ROW(GetTempPathA), VP_ROW(GetTempFileNameA), VP_ROW_AS("GetTempPath2A", GetTempPathA), VP_ROW(GetWindowsDirectoryA), VP_ROW_AS("GetSystemWindowsDirectoryA", GetWindowsDirectoryA),
    VP_ROW(GetFinalPathNameByHandleA), VP_ROW(GetFullPathNameA), VP_ROW(GetPrivateProfileStringA), VP_ROW(GetClassNameA), VP_ROW(FindFirstFileA), VP_ROW(FindFirstFileExA), VP_ROW(FindNextFileA),
    VP_ROW_AS("Module32First", (module_step<FirstName>)), VP_ROW_AS("Module32Next", (module_step<NextName>)), VP_ROW_AS("RegisterClassA", (add_class<ClassPlain, PlainName>)),
    VP_ROW_AS("RegisterClassExA", (add_class<ClassMore, MoreName>)), VP_ROW_AS("GetDateFormatA", (format_moment<DateName>)), VP_ROW_AS("GetTimeFormatA", (format_moment<TimeName>)),
    VP_ROW(CompareStringA), VP_ROW(LCMapStringA), VP_ROW(GetStringTypeA), VP_ROW_AS("GetStringTypeExA", GetStringTypeA), VP_ROW(EnumSystemLocalesA),
    VP_ROW(lstrlenA), VP_ROW_AS("lstrlen", lstrlenA), VP_ROW(lstrcmpA), VP_ROW(lstrcmpW), VP_ROW_AS("lstrcpyA", copy_all<char>), VP_ROW_AS("lstrcpyW", copy_all<wchar_t>),
    VP_ROW_AS("lstrcpynA", copy_most<char>), VP_ROW_AS("lstrcpynW", copy_most<wchar_t>), VP_ROW_AS("lstrcatA", join<char>), VP_ROW_AS("lstrcatW", join<wchar_t>),
    VP_ROW_AS("CharLowerA", (change_case<char, false>)), VP_ROW_AS("CharUpperA", (change_case<char, true>)), VP_ROW_AS("CharLowerW", (change_case<wchar_t, false>)), VP_ROW_AS("CharUpperW", (change_case<wchar_t, true>)),
    VP_ROW_AS("CharLowerBuffA", (change_part<char, false>)), VP_ROW_AS("CharUpperBuffA", (change_part<char, true>)), VP_ROW_AS("CharLowerBuffW", (change_part<wchar_t, false>)), VP_ROW_AS("CharUpperBuffW", (change_part<wchar_t, true>)),
};
const Table kTable = table_of(kRows);

// No text in them (or none the layer looks at): the A-form is the W-form.
const char* const kSame[] = {
    "CallWindowProcA", "DefWindowProcA", "DispatchMessageA", "GetMessageA", "PeekMessageA", "PostMessageA", "PostThreadMessageA", "SendMessageA", "SendMessageTimeoutA", "SendNotifyMessageA", "GetWindowLongPtrA", "SetWindowLongPtrA",
    "GetWindowLongA", "SetWindowLongA", "GetClassLongPtrA", "SetWindowsHookExA", "GetStartupInfoA", "DragQueryFileA", "GetRawInputDeviceInfoA", "GetShortPathNameA", "SetupDiGetClassDevsA",
    "SetupDiGetDeviceInterfaceDetailA", "SHFileOperationA", "GetMonitorInfoA", "MapVirtualKeyA", "MapVirtualKeyExA",
};

}

const Table* ansi_table() { return &kTable; }
bool ansi_same(const char* name, char wide[64]) {
    for (const char* const same : kSame)
        if (!strcmp(same, name)) return strcpy(wide, name), wide[strlen(wide) - 1] = 'W', true;
    return false;
}

}
}
