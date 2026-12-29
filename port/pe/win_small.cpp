// The rest of what Visual Studio programs import from kernel32: drives, paths, search folders, atoms and small questions.
#include <stdlib.h>

#include <initializer_list>

#include "host_api.h"
#include "win_files.h"

namespace vp {
namespace pe {
namespace {

template <class F> F* served(const char* name) { return reinterpret_cast<F*>(find_windows(name)); }
struct Wide {
    wchar_t text[kPathMax * 2];
    const wchar_t* w;
    explicit Wide(const char* s) : w(nullptr) {
        if (s && MultiByteToWideChar(CP_UTF8, 0, s, -1, text, kPathMax * 2) > 0) w = text;
    }
};
template <class C> int length(const C* s) { int n = 0; while (s[n]) n++; return n; }
// As Windows gives a text back: its length, or the room it needs with the end.
template <class C> uint32_t give(const char* s, C* out, uint32_t cap) {
    wchar_t w[kPathMax * 2];
    const int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, w, kPathMax * 2);
    if constexpr (sizeof(C) == 2) {
        if (n <= 0 || !out || cap < static_cast<uint32_t>(n)) return n > 0 ? n : 0;
        memcpy(out, w, static_cast<size_t>(n) * 2);
        return n - 1;
    } else {
        const uint32_t need = static_cast<uint32_t>(strlen(s)) + 1;
        if (!out || cap < need) return need;
        memcpy(out, s, need);
        return need - 1;
    }
}

int fine() { return answer(true, 0); }
int denied() { return answer(false, kErrAccess); }
int unsupported() { return answer(false, kErrNotSupported); }
uint32_t zero() { return 0; }

// Drives and volumes: there is one, C:
uint32_t GetDriveTypeA(const char* root) {
    static const auto wide = served<VP_MS uint32_t(const wchar_t*)>("GetDriveTypeW");
    return wide(root ? Wide(root).w : nullptr);
}
uint32_t GetLogicalDriveStringsA(uint32_t cap, char* out) {
    if (!out || cap < 5) return 5;
    return memcpy(out, "C:\\\0", 5), 4;
}
template <class C> int GetVolumeInformation(const C* root, C* name, uint32_t name_room, uint32_t* serial, uint32_t* longest, uint32_t* flags, C* system, uint32_t system_room) {
    constexpr uint32_t kFlags = 0x2 | 0x4; // keeps the case of names, Unicode
    if (root && (root[0] | 32) != 'c' && root[0] != '\\') return answer(false, kErrPathNotFound);
    if (name && name_room) give("", name, name_room);
    if (serial) *serial = 0x1234abcd;
    if (longest) *longest = 255;
    if (flags) *flags = kFlags;
    if (system && system_room) {
        if (system_room < 5) return answer(false, kErrBadParameter);
        give("NTFS", system, system_room);
    }
    return 1;
}
template <class C> int GetVolumePathName(const C* file, C* out, uint32_t cap) {
    if (!file || !out) return answer(false, kErrBadParameter);
    if (cap < 4) return answer(false, kErrTooSmall);
    give("C:\\", out, cap);
    return 1;
}

// Paths
template <class C> uint32_t GetLongPathName(const C* name, C* out, uint32_t cap) {
    static const auto attributes = served<VP_MS uint32_t(const wchar_t*)>("GetFileAttributesW");
    if (!name) return set_error(kErrBadParameter), 0;
    if constexpr (sizeof(C) == 2) {
        if (attributes(name) == kNoAttributes) return set_error(kErrFileNotFound), 0;
    } else {
        if (attributes(Wide(name).w) == kNoAttributes) return set_error(kErrFileNotFound), 0;
    }
    const uint32_t n = static_cast<uint32_t>(length(name));
    if (!out || cap <= n) return n + 1;
    memmove(out, name, (n + 1) * sizeof *name);
    return n;
}
uint32_t search(const wchar_t* folders, const wchar_t* name, const wchar_t* extension, wchar_t* full) {
    static const auto attributes = served<VP_MS uint32_t(const wchar_t*)>("GetFileAttributesW");
    static const auto whole = served<VP_MS uint32_t(const wchar_t*, uint32_t, wchar_t*, wchar_t**)>("GetFullPathNameW");
    bool dotted = false;
    for (const wchar_t* p = name; *p; p++) dotted = *p == '.' || (dotted && *p != '\\' && *p != '/');
    const wchar_t* from = folders ? folders : L""; // none given: the folder of the program
    for (;;) {
        wchar_t path[kPathMax * 2];
        uint32_t n = 0;
        const auto add = [&](const wchar_t* s, wchar_t end) {
            while (s && *s && *s != end && n + 1 < kPathMax * 2) path[n++] = *s++;
        };
        add(from, ';');
        if (n) path[n++] = L'\\';
        add(name, 0);
        if (!dotted) add(extension, 0);
        path[n] = 0;
        if (attributes(path) != kNoAttributes && !(attributes(path) & kAttrDir)) return whole(path, kPathMax, full, nullptr);
        while (*from && *from != ';') from++;
        if (!*from++) return 0;
    }
}
template <class C> uint32_t SearchPath(const C* folders, const C* name, const C* extension, uint32_t cap, C* out, C** file) {
    if (!name) return set_error(kErrBadParameter), 0;
    wchar_t full[kPathMax];
    uint32_t n;
    if constexpr (sizeof(C) == 2) n = search(folders, name, extension, full);
    else n = search(Wide(folders).w, Wide(name).w, Wide(extension).w, full);
    if (!n || n >= kPathMax) return set_error(kErrFileNotFound), 0;
    char text[kPathMax * 2];
    if (WideCharToMultiByte(CP_UTF8, 0, full, -1, text, sizeof text, nullptr, nullptr) <= 0) return 0;
    const uint32_t got = give(text, out, cap);
    if (out && got < cap && file) {
        *file = out;
        for (C* p = out; *p; p++)
            if (*p == '\\') *file = p + 1;
    }
    return got;
}
// Where libraries are looked for does not matter: what a mod loads is found by its name.
void* AddDllDirectory(const wchar_t* folder) {
    static int cookie;
    return folder ? &cookie : (set_error(kErrBadParameter), nullptr);
}
template <class C> uint32_t GetDllDirectory(uint32_t cap, C* out) {
    if (out && cap) out[0] = 0;
    return 0;
}
int NeedCurrentDirectoryForExePathW(const wchar_t* name) {
    for (const wchar_t* p = name; p && *p; p++)
        if (*p == '\\') return 1;
    return name != nullptr;
}
int ReplaceFileA(const char* old, const char* fresh, const char* backup, uint32_t flags, void* a, void* b) {
    static const auto wide = served<VP_MS int(const wchar_t*, const wchar_t*, const wchar_t*, uint32_t, void*, void*)>("ReplaceFileW");
    return wide(Wide(old).w, Wide(fresh).w, Wide(backup).w, flags, a, b);
}
int GetFileAttributesExA(const char* name, int level, void* out) {
    static const auto wide = served<VP_MS int(const wchar_t*, int, void*)>("GetFileAttributesExW");
    return name && out ? wide(Wide(name).w, level, out) : answer(false, kErrBadParameter);
}
uint32_t GetCompressedFileSizeW(const wchar_t* name, uint32_t* high) {
    static const auto wide = served<VP_MS int(const wchar_t*, int, void*)>("GetFileAttributesExW");
    struct { uint32_t attributes, times[6], high, low; } data;
    if (!name || !wide(name, 0, &data)) return 0xffffffffu;
    if (high) *high = data.high;
    return set_error(kErrNone), data.low;
}
int LockFile(void* h, uint32_t low, uint32_t high, uint32_t size_low, uint32_t size_high) {
    static const auto lock = served<VP_MS int(void*, uint32_t, uint32_t, uint32_t, uint32_t, void*)>("LockFileEx");
    struct { uint64_t internal[2]; uint32_t low, high; void* event; } o = {{}, low, high, nullptr};
    return lock(h, 1 | 2, 0, size_low, size_high, &o); // at once, and nobody else
}
int UnlockFile(void* h, uint32_t, uint32_t, uint32_t, uint32_t) {
    static const auto unlock = served<VP_MS int(void*, uint32_t, uint32_t, uint32_t, void*)>("UnlockFileEx");
    return unlock(h, 0, 0, 0, nullptr);
}
void* CreateFileMappingA(void* file, void* security, uint32_t protect, uint32_t high, uint32_t low, const char* name) {
    static const auto wide = served<VP_MS void*(void*, void*, uint32_t, uint32_t, uint32_t, const wchar_t*)>("CreateFileMappingW");
    return wide(file, security, protect, high, low, Wide(name).w);
}
void* OpenFileMappingA(uint32_t access, int inherit, const char* name) {
    static const auto wide = served<VP_MS void*(uint32_t, int, const wchar_t*)>("OpenFileMappingW");
    return wide(access, inherit, Wide(name).w);
}

// Atoms: numbers for texts, without regard to case.
constexpr int kAtoms = 64;
constexpr uint16_t kFirstAtom = 0xc000;
struct Atom { char* name; uint32_t uses; };
Atom g_atoms[2][kAtoms]; // the program's own and the global ones
uint16_t atom_find(int table, const char* name) { // sets the error when there is none
    for (int i = 0; i < kAtoms; i++)
        if (g_atoms[table][i].name && !strcasecmp(g_atoms[table][i].name, name)) return static_cast<uint16_t>(kFirstAtom + i);
    return set_error(kErrFileNotFound), 0;
}
uint16_t atom_add(int table, const char* name) {
    if (const uint16_t had = atom_find(table, name)) return g_atoms[table][had - kFirstAtom].uses++, had;
    for (int i = 0; i < kAtoms; i++) {
        Atom& a = g_atoms[table][i];
        if (a.name) continue;
        const size_t n = strlen(name) + 1;
        if (!(a.name = static_cast<char*>(malloc(n)))) break;
        memcpy(a.name, name, n), a.uses = 1;
        return set_error(kErrNone), static_cast<uint16_t>(kFirstAtom + i);
    }
    return set_error(kErrNoMemory), 0;
}
struct AtomName {
    char text[256] = "";
    bool ok;
    uint16_t number = 0; // MAKEINTATOM: the atom is the number itself
    explicit AtomName(const char* s) {
        ok = reinterpret_cast<uint64_t>(s) >= 0x10000 && strlen(s) < sizeof text;
        if (ok) strcpy(text, s);
        else number = reinterpret_cast<uint64_t>(s) < kFirstAtom ? static_cast<uint16_t>(reinterpret_cast<uint64_t>(s)) : 0;
    }
    explicit AtomName(const wchar_t* s) {
        ok = reinterpret_cast<uint64_t>(s) >= 0x10000 && WideCharToMultiByte(CP_UTF8, 0, s, -1, text, sizeof text, nullptr, nullptr) > 0;
        if (!ok) number = reinterpret_cast<uint64_t>(s) < kFirstAtom ? static_cast<uint16_t>(reinterpret_cast<uint64_t>(s)) : 0;
    }
};
template <class C, int kTable> uint16_t AddAtom(const C* name) {
    const AtomName a(name);
    if (a.ok) return atom_add(kTable, a.text);
    return a.number ? a.number : (set_error(kErrBadParameter), 0);
}
template <class C, int kTable> uint16_t FindAtom(const C* name) {
    const AtomName a(name);
    return a.ok ? atom_find(kTable, a.text) : a.number;
}
template <int kTable> uint16_t DeleteAtom(uint16_t atom) {
    if (atom < kFirstAtom) return 0;
    Atom* const a = atom - kFirstAtom < kAtoms ? &g_atoms[kTable][atom - kFirstAtom] : nullptr;
    if (!a || !a->name) return set_error(kErrBadHandle), atom;
    if (!--a->uses) free(a->name), a->name = nullptr;
    return set_error(kErrNone), 0;
}
template <class C, int kTable> uint32_t GetAtomName(uint16_t atom, C* out, int cap) {
    if (!out || cap <= 0) return set_error(kErrBadParameter), 0;
    char number[8];
    const char* name = nullptr;
    if (atom && atom < kFirstAtom) snprintf(number, sizeof number, "#%u", atom), name = number;
    else if (atom >= kFirstAtom && atom - kFirstAtom < kAtoms) name = g_atoms[kTable][atom - kFirstAtom].name;
    if (!name) return set_error(kErrBadHandle), 0;
    const uint32_t got = give(name, out, static_cast<uint32_t>(cap));
    return got < static_cast<uint32_t>(cap) ? got : (set_error(kErrTooSmall), 0);
}

// Small questions
int MulDiv(int a, int b, int by) {
    if (!by) return -1;
    const int64_t product = int64_t{a} * b;
    const int64_t half = (by < 0 ? -int64_t{by} : int64_t{by}) / 2;
    const int64_t got = (product + (product < 0 ? -half : half)) / by; // rounded, halves away from zero
    return got > 0x7fffffff || got < -int64_t{0x80000000} ? -1 : static_cast<int>(got);
}
int lstrcmpiA(const char* a, const char* b) {
    if (!a || !b) return (a != nullptr) - (b != nullptr);
    const int d = strcasecmp(a, b);
    return (d > 0) - (d < 0);
}
int IsBadCodePtr(const void* p) { return !host_readable(reinterpret_cast<uint64_t>(p), 1); }
template <class C> int IsBadStringPtr(const C* s, uint64_t most) {
    for (uint64_t i = 0; i < most; i++) {
        if (!host_readable(reinterpret_cast<uint64_t>(s + i), sizeof *s)) return 1;
        if (!s[i]) break;
    }
    return 0;
}
struct NlsVersion { uint32_t size, version, defined, id; uint64_t guid[2]; };
template <class N> int nls_version(uint32_t function, N, NlsVersion* out) {
    constexpr uint32_t kCompareString = 1, kSort = 0x00060305, kEnglish = 0x409;
    if (function != kCompareString || !out || (out->size != 12 && out->size != sizeof *out)) return answer(false, kErrBadParameter);
    out->version = out->defined = kSort;
    if (out->size == sizeof *out) out->id = kEnglish, out->guid[0] = out->guid[1] = 0;
    return 1;
}
int GetNLSVersion(uint32_t function, uint32_t locale, NlsVersion* out) { return nls_version(function, locale, out); }
int GetNLSVersionEx(uint32_t function, const wchar_t* locale, NlsVersion* out) { return nls_version(function, locale, out); }
int EnumSystemCodePagesW(MsFn<int, const wchar_t*> each, uint32_t) {
    if (!each) return answer(false, kErrBadParameter);
    for (const wchar_t* page : {L"437", L"1252", L"65001"})
        if (!each(page)) break;
    return 1;
}
int GetStringTypeExW(uint32_t, uint32_t what, const wchar_t* s, int n, uint16_t* out) {
    static const auto types = served<VP_MS int(uint32_t, const wchar_t*, int, uint16_t*)>("GetStringTypeW");
    return types(what, s, n, out);
}
void* system_pointer(void* p) { return p; }
void DebugBreak() {
    static const auto raise = served<VP_MS void(uint32_t, uint32_t, uint32_t, const uint64_t*)>("RaiseException");
    raise(0x80000003u, 0, 0, nullptr);
}
uint64_t GetEnabledXStateFeatures() { return 7; } // x87, SSE, AVX
uint16_t CaptureStackBackTrace(uint32_t, uint32_t, void**, uint32_t* hash) {
    if (hash) *hash = 0;
    return 0;
}
int GetSystemTimeAdjustment(uint32_t* step, uint32_t* interval, int* off) {
    if (!step || !interval || !off) return answer(false, kErrBadParameter);
    return *step = *interval = 156250, *off = 1, 1;
}
struct DynamicZone { int32_t bias; uint8_t rest[168]; wchar_t key[128]; uint8_t no_summer; };
uint32_t GetDynamicTimeZoneInformation(DynamicZone* out) { // the clock here is UTC, as GetTimeZoneInformation says
    if (!out) return answer(false, kErrBadParameter), 0xffffffffu;
    memset(out, 0, sizeof *out);
    memcpy(out->key, L"UTC", 4 * sizeof(wchar_t));
    return 0;
}
int GetTimeZoneInformationForYear(uint16_t, const DynamicZone*, void* out) { return out ? (memset(out, 0, 172), 1) : answer(false, kErrBadParameter); }

const Row kRows[] = {
    VP_ROW(GetDriveTypeA), VP_ROW(GetLogicalDriveStringsA), VP_ROW_AS("GetVolumeInformationW", GetVolumeInformation<wchar_t>),
    VP_ROW_AS("GetVolumeInformationA", GetVolumeInformation<char>), VP_ROW_AS("GetVolumePathNameW", GetVolumePathName<wchar_t>),
    VP_ROW_AS("GetVolumePathNameA", GetVolumePathName<char>), VP_ROW_AS("GetLongPathNameW", GetLongPathName<wchar_t>),
    VP_ROW_AS("GetLongPathNameA", GetLongPathName<char>), VP_ROW_AS("SearchPathW", SearchPath<wchar_t>), VP_ROW_AS("SearchPathA", SearchPath<char>),
    VP_ROW_AS("SetDllDirectoryW", fine), VP_ROW_AS("SetDllDirectoryA", fine), VP_ROW(AddDllDirectory), VP_ROW_AS("RemoveDllDirectory", fine),
    VP_ROW_AS("SetDefaultDllDirectories", fine), VP_ROW_AS("GetDllDirectoryW", GetDllDirectory<wchar_t>), VP_ROW_AS("GetDllDirectoryA", GetDllDirectory<char>),
    VP_ROW_AS("SetSearchPathMode", fine), VP_ROW(NeedCurrentDirectoryForExePathW), VP_ROW_AS("GetBinaryTypeW", denied), VP_ROW_AS("GetFileMUIPath", unsupported),
    VP_ROW(ReplaceFileA), VP_ROW(GetFileAttributesExA), VP_ROW_AS("GetFileAttributesTransactedW", unsupported), VP_ROW(GetCompressedFileSizeW),
    VP_ROW(LockFile), VP_ROW(UnlockFile), VP_ROW(CreateFileMappingA), VP_ROW(OpenFileMappingA),
    VP_ROW_AS("AddAtomW", (AddAtom<wchar_t, 0>)), VP_ROW_AS("AddAtomA", (AddAtom<char, 0>)), VP_ROW_AS("GlobalAddAtomW", (AddAtom<wchar_t, 1>)),
    VP_ROW_AS("GlobalAddAtomA", (AddAtom<char, 1>)), VP_ROW_AS("FindAtomW", (FindAtom<wchar_t, 0>)), VP_ROW_AS("FindAtomA", (FindAtom<char, 0>)),
    VP_ROW_AS("GlobalFindAtomW", (FindAtom<wchar_t, 1>)), VP_ROW_AS("GlobalFindAtomA", (FindAtom<char, 1>)), VP_ROW_AS("DeleteAtom", DeleteAtom<0>),
    VP_ROW_AS("GlobalDeleteAtom", DeleteAtom<1>), VP_ROW_AS("GetAtomNameW", (GetAtomName<wchar_t, 0>)), VP_ROW_AS("GetAtomNameA", (GetAtomName<char, 0>)),
    VP_ROW_AS("GlobalGetAtomNameW", (GetAtomName<wchar_t, 1>)), VP_ROW_AS("GlobalGetAtomNameA", (GetAtomName<char, 1>)),
    VP_ROW(MulDiv), VP_ROW(lstrcmpiA), VP_ROW_AS("lstrcmpi", lstrcmpiA), VP_ROW(IsBadCodePtr), VP_ROW_AS("IsBadStringPtrA", IsBadStringPtr<char>),
    VP_ROW_AS("IsBadStringPtrW", IsBadStringPtr<wchar_t>), VP_ROW(GetNLSVersion), VP_ROW(GetNLSVersionEx), VP_ROW(EnumSystemCodePagesW),
    VP_ROW_AS("IsDBCSLeadByte", zero), VP_ROW_AS("IsDBCSLeadByteEx", zero), VP_ROW(GetStringTypeExW),
    VP_ROW_AS("EncodeSystemPointer", system_pointer), VP_ROW_AS("DecodeSystemPointer", system_pointer), VP_ROW(DebugBreak),
    VP_ROW(GetEnabledXStateFeatures), VP_ROW_AS("RtlInstallFunctionTableCallback", zero), VP_ROW(CaptureStackBackTrace),
    VP_ROW_AS("RtlCaptureStackBackTrace", CaptureStackBackTrace), VP_ROW(GetSystemTimeAdjustment), VP_ROW(GetDynamicTimeZoneInformation),
    VP_ROW(GetTimeZoneInformationForYear),
};
const Table kTable = table_of(kRows);

}

const Table* small_table() { return &kTable; }

}
}
