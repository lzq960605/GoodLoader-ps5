// The environment of the program: one list of NAME=value for kernel32 and for the C runtime. It begins with what a mod finds on a PC, with the folders that
// SHGetKnownFolderPath names as well.
#include <stdlib.h>

#include "folders.h"
#include "pc_facts.h"
#include "win_crt.h"
#include "win_files.h"

namespace vp {
namespace pe {
namespace {

#define HOME "C:\\" APP_NAME "\\"
const char* const kAtFirst[] = {
    "ALLUSERSPROFILE=" HOME "user\\programdata", "APPDATA=" HOME "user\\appdata\\roaming", "CommonProgramFiles=C:\\Program Files\\Common Files", "COMPUTERNAME=GAMEPC", "ComSpec=C:\\Windows\\system32\\cmd.exe", "HOMEDRIVE=C:",
    "HOMEPATH=\\" APP_NAME "\\user", "LOCALAPPDATA=" HOME "user\\appdata\\local", "NUMBER_OF_PROCESSORS=1", "OS=Windows_NT", "Path=C:\\Windows\\system32;C:\\Windows", "PATHEXT=.COM;.EXE;.BAT;.CMD", "PROCESSOR_ARCHITECTURE=AMD64",
    "ProgramData=" HOME "user\\programdata", "ProgramFiles=C:\\Program Files", "ProgramFiles(x86)=C:\\Program Files (x86)", "PUBLIC=" HOME "user\\public", "SystemDrive=C:", "SystemRoot=C:\\Windows", "TEMP=" HOME "temp", "TMP=" HOME "temp",
    "USERDOMAIN=GAMEPC", "USERNAME=user", "USERPROFILE=" HOME "user", "windir=C:\\Windows",
};
static_assert(kCores == 1 && kComputer[0] == 'G' && sizeof kComputer == 7, "NUMBER_OF_PROCESSORS and COMPUTERNAME say the same");
char** g_list; // as _environ: ended by null
wchar_t** g_wide_list; // the same in the same order, as _wenviron
int g_count, g_room;

bool grow() {
    if (g_count + 1 < g_room) return true;
    const size_t n = static_cast<size_t>(g_room + 32), had = static_cast<size_t>(g_count + 1);
    char** const more = static_cast<char**>(crt_alloc(n * sizeof *more));
    wchar_t** const wide = static_cast<wchar_t**>(crt_alloc(n * sizeof *wide));
    if (!more || !wide) return false;
    if (g_list) memcpy(more, g_list, had * sizeof *more), memcpy(wide, g_wide_list, had * sizeof *wide); // the old ones stay: a mod may hold them
    g_list = more, g_wide_list = wide, g_room += 32;
    return g_list[g_count] = nullptr, g_wide_list[g_count] = nullptr, true;
}
bool put(int at, const char* name, size_t n, const char* value) { // at the end when `at` is below zero
    const size_t k = strlen(value), all = n + k + 2;
    char* const s = static_cast<char*>(crt_alloc(all));
    wchar_t* const w = static_cast<wchar_t*>(crt_alloc(all * sizeof *w));
    if (!s || !w || (at < 0 && !grow())) return crt_free(s), crt_free(w), false;
    memcpy(s, name, n), s[n] = '=', memcpy(s + n + 1, value, k + 1), recode(s, all - 1, w, all);
    if (at < 0) at = g_count++, g_list[g_count] = nullptr, g_wide_list[g_count] = nullptr;
    return g_list[at] = s, g_wide_list[at] = w, true; // what getenv gave of an old one stays valid
}
char** list() {
    if (!g_list)
        for (const char* const s : kAtFirst) { const char* const is = strchr(s, '='); put(-1, s, static_cast<size_t>(is - s), is + 1); }
    return g_list;
}
int find(const char* name, size_t n) {
    char** const all = list();
    for (int i = 0; i < g_count; i++)
        if (!strncasecmp(all[i], name, n) && all[i][n] == '=') return i;
    return -1;
}
const char* value_of(const char* name) {
    const size_t n = name ? strlen(name) : 0;
    const int i = n ? find(name, n) : -1;
    if (i < 0) return nullptr;
    const char* const v = g_list[i] + n + 1;
    char path[kVfsName];
    if (!strncasecmp(v, HOME, sizeof HOME - 1) && folder_path(v + sizeof HOME - 1, path)) folder_add(path); // on a PC these are there
    return v;
}
bool set(const char* name, const char* value) { // null: take it out
    const size_t n = name ? strlen(name) : 0;
    if (!n || strchr(name + 1, '=')) return false;
    const int at = find(name, n);
    if (value) return put(at, name, n, value);
    if (at < 0) return true;
    const size_t behind = static_cast<size_t>(g_count-- - at);
    return memmove(&g_list[at], &g_list[at + 1], behind * sizeof *g_list), memmove(&g_wide_list[at], &g_wide_list[at + 1], behind * sizeof *g_wide_list), true;
}
struct Narrow { // a text of either kind as UTF-8
    char room[600], *s;
    template <class C> explicit Narrow(const C* w) : s(nullptr) {
        if (!w) return;
        const size_t n = recode(w, length(w), room, sizeof room);
        s = n < sizeof room ? room : static_cast<char*>(crt_alloc(n + 1));
        if (s && s != room) recode(w, length(w), s, n + 1);
    }
    Narrow(const Narrow&) = delete;
    Narrow& operator=(const Narrow&) = delete;
    ~Narrow() { if (s != room) crt_free(s); }
};

// kernel32
template <class C> uint32_t get_variable(const C* name, C* out, uint32_t cap) {
    const Narrow n(name);
    const char* const v = value_of(n.s);
    if (!v) return set_error(kErrEnvNotFound), 0;
    set_error(kErrNone);
    const size_t need = recode(v, strlen(v), static_cast<C*>(nullptr), 0);
    return static_cast<uint32_t>(out && need < cap ? recode(v, strlen(v), out, cap) : need + 1);
}
template <class C> int set_variable(const C* name, const C* value) {
    const Narrow n(name), v(value);
    if (value && !v.s) return answer(false, kErrNoMemory);
    return answer(set(n.s, v.s), kErrBadParameter);
}
template <class C> uint32_t expand(const C* in, C* out, uint32_t cap) { // %NAME%; what is not known stays as it is
    const Narrow text(in);
    Out<C> o{out, out ? cap : 0, 0};
    const auto put = [&](const char* s, size_t n) { for (size_t i = 0; i < n;) o.code(next_code(s, n, &i)); };
    for (const char* s = text.s; s && *s;) {
        const char* const end = *s == '%' ? strchr(s + 1, '%') : nullptr;
        char name[128];
        const size_t n = end ? static_cast<size_t>(end - s) - 1 : 0;
        const char* v = nullptr;
        if (n && n < sizeof name) memcpy(name, s + 1, n), name[n] = 0, v = value_of(name);
        if (v) put(v, strlen(v)), s = end + 1;
        else {
            const char* const stop = strchr(s + 1, '%');
            const size_t k = stop ? static_cast<size_t>(stop - s) : strlen(s);
            put(s, k), s += k;
        }
    }
    o.put(0);
    if (out && cap && o.n > cap) out[cap - 1] = 0;
    return static_cast<uint32_t>(o.n);
}
template <class C> C* whole_block() { // all of them one behind the other, the empty text is the end
    size_t n = 1;
    for (char** p = list(); *p; p++) n += recode(*p, strlen(*p), static_cast<C*>(nullptr), 0) + 1;
    C *const all = static_cast<C*>(crt_alloc((n + 1) * sizeof *all)), *at = all;
    for (char** p = list(); all && *p; p++) at += recode(*p, strlen(*p), at, n) + 1;
    return all ? at[0] = at[1] = 0, all : nullptr;
}
int free_block(void* p) { return crt_free(p), 1; }

// the C runtime
char*** narrow_list() { return list(), &g_list; }
wchar_t*** wide_list() { return list(), &g_wide_list; }
char** narrow_start() { return list(); }
wchar_t** wide_start() { return list(), g_wide_list; }
char* c_getenv(const char* name) { return const_cast<char*>(value_of(name)); }
wchar_t* c_wgetenv(const wchar_t* name) {
    const Narrow n(name);
    return value_of(n.s) ? g_wide_list[find(n.s, strlen(n.s))] + length(name) + 1 : nullptr;
}
template <class C> int variable_to(uint64_t* need, C* out, uint64_t cap, const C* name) {
    if (!need || (!out && cap) || (out && !cap)) return crt_fail(kInvalid);
    const Narrow n(name);
    const char* const v = value_of(n.s);
    if (out) *out = 0;
    *need = v ? recode(v, strlen(v), static_cast<C*>(nullptr), 0) + 1 : 0;
    if (!v || !cap) return 0;
    if (*need > cap) return crt_fail(kOutOfRange);
    return recode(v, strlen(v), out, cap), 0;
}
template <class C> int variable_copy(C** out, uint64_t* count, const C* name) {
    if (!out || !name) return crt_fail(kInvalid);
    const Narrow n(name);
    const char* const v = value_of(n.s);
    const size_t need = v ? recode(v, strlen(v), static_cast<C*>(nullptr), 0) + 1 : 0;
    if (count) *count = need;
    *out = nullptr;
    if (!v) return 0;
    if (!(*out = static_cast<C*>(crt_alloc(need * sizeof(C))))) return kNoMemory;
    return recode(v, strlen(v), *out, need), 0;
}
template <class C> int put_pair(const C* name, const C* value) { // an empty value takes the variable out, as with every runtime of Microsoft
    const Narrow n(name), v(value);
    return n.s && v.s && set(n.s, *v.s ? v.s : nullptr) ? 0 : crt_fail(kInvalid);
}
template <class C> int put_line(const C* line) {
    const Narrow l(line);
    char* const is = l.s && *l.s ? strchr(l.s + 1, '=') : nullptr;
    if (!is) return crt_fail(kInvalid), -1;
    *is = 0;
    return set(l.s, is[1] ? is + 1 : nullptr) ? 0 : (crt_fail(kInvalid), -1);
}
// The first folder of a list in a variable that has the file; the folder one stands in comes before all.
template <class C> int search_to(const C* file, const C* variable, C* out, uint64_t cap) {
    if (!file || !variable || !out || !cap) return crt_fail(kInvalid);
    const Narrow f(file), n(variable);
    const char* v = value_of(n.s);
    char path[2 * kPathMax];
    *out = 0;
    if (!f.s) return crt_fail(kInvalid);
    for (const char* s = ""; s;) {
        const char* const end = strchr(s, ';');
        const size_t k = end ? static_cast<size_t>(end - s) : strlen(s);
        const bool slash = k && s[k - 1] != '\\' && s[k - 1] != '/';
        if (k + 1 + strlen(f.s) < sizeof path) {
            wchar_t w[2 * kPathMax];
            char there[kVfsName];
            memcpy(path, s, k), path[k] = '\\', strcpy(path + k + slash, f.s);
            recode(path, strlen(path), w, sizeof w / sizeof *w);
            if (to_local(w, there) && attributes_of(there) != kNoAttributes) return recode(path, strlen(path), out, cap) < cap ? 0 : (*out = 0, crt_fail(kOutOfRange));
        }
        if (!*s && v) s = v, v = nullptr;
        else s = end ? end + 1 : nullptr;
    }
    return crt_fail(kNoEntry);
}
template <class C> void search(const C* file, const C* variable, C* out) { search_to(file, variable, out, kPathMax); }

using N = char;
using W = wchar_t;
const Row kRows[] = {
    VP_ROW_AS("GetEnvironmentVariableA", get_variable<N>), VP_ROW_AS("GetEnvironmentVariableW", get_variable<W>), VP_ROW_AS("SetEnvironmentVariableA", set_variable<N>), VP_ROW_AS("SetEnvironmentVariableW", set_variable<W>),
    VP_ROW_AS("ExpandEnvironmentStringsA", expand<N>), VP_ROW_AS("ExpandEnvironmentStringsW", expand<W>), VP_ROW_AS("GetEnvironmentStringsW", whole_block<W>), VP_ROW_AS("GetEnvironmentStringsA", whole_block<N>), VP_ROW_AS("GetEnvironmentStrings", whole_block<N>),
    VP_ROW_AS("FreeEnvironmentStringsW", free_block), VP_ROW_AS("FreeEnvironmentStringsA", free_block),
    VP_ROW_AS("__p__environ", narrow_list), VP_ROW_AS("__p__wenviron", wide_list), VP_ROW_AS("_get_initial_narrow_environment", narrow_start), VP_ROW_AS("_get_initial_wide_environment", wide_start),
    VP_ROW_AS("getenv", c_getenv), VP_ROW_AS("_wgetenv", c_wgetenv), VP_ROW_AS("getenv_s", variable_to<N>), VP_ROW_AS("_wgetenv_s", variable_to<W>), VP_ROW_AS("_dupenv_s", variable_copy<N>), VP_ROW_AS("_wdupenv_s", variable_copy<W>),
    VP_ROW_AS("_putenv", put_line<N>), VP_ROW_AS("_wputenv", put_line<W>), VP_ROW_AS("_putenv_s", put_pair<N>), VP_ROW_AS("_wputenv_s", put_pair<W>),
    {"_environ", &g_list}, {"_wenviron", &g_wide_list}, {"__initenv", &g_list}, {"__winitenv", &g_wide_list}, // msvcrt.dll has the lists themselves
    VP_ROW_AS("_searchenv", search<N>), VP_ROW_AS("_wsearchenv", search<W>), VP_ROW_AS("_searchenv_s", search_to<N>), VP_ROW_AS("_wsearchenv_s", search_to<W>),
};
const Table kTable = table_of(kRows);

}

const Table* env_table() { return list(), &kTable; }

}
}
