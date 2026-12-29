// ViceHook's own keys, timings, support bundle and update check, with the game and Windows made up. It calls with the
// calling convention of Windows, so it needs an Intel computer or an Apple one that runs Intel programs. tests/run.sh builds and
// runs it; given a file name it also writes the bundle there, for unzip -t.
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <map>
#include <string>

#include "../port/pe/vicehook_self.cpp"

VpHead g_head;
char vp_log_text[VP_LOG_SIZE];
VpGuard vp_guard;

namespace {
uint32_t g_ms = 1000;
bool g_tick = true;
std::string g_last_line;
int g_reloads;
std::map<std::string, std::string> g_ini;
std::string plain(const wchar_t* w) { std::string s; while (*w) s += static_cast<char>(*w++); return s; }
std::string ini_key(const wchar_t* file, const wchar_t* section, const wchar_t* key) { return plain(file) + "|" + plain(section) + "|" + plain(key); }
__attribute__((ms_abi)) uint32_t get_ini(const wchar_t* section, const wchar_t* key, const wchar_t*, wchar_t* out, uint32_t room, const wchar_t* file) {
    const std::string v = g_ini[ini_key(file, section, key)];
    uint32_t n = 0;
    for (; n < v.size() && n + 1 < room; n++) out[n] = static_cast<wchar_t>(v[n]);
    return out[n] = 0, n;
}
__attribute__((ms_abi)) int put_ini(const wchar_t* section, const wchar_t* key, const wchar_t* value, const wchar_t* file) { return g_ini[ini_key(file, section, key)] = plain(value), 1; }
__attribute__((ms_abi)) void local(vp::pe::Time* t) { *t = {2026, 12, 1, 28, 18, 5, 9, 0}; }
__attribute__((ms_abi)) int name_of(char* out, int cap) { return snprintf(out, static_cast<size_t>(cap), "0.36.0 dev"); }
__attribute__((ms_abi)) uint32_t version() { return 0x002400; }
__attribute__((ms_abi)) void reload() { g_reloads++; }

vp::VfsFile g_files[vp::kVfsFiles];
void file(const char* name, const std::string& text) {
    for (vp::VfsFile& f : g_files) {
        if (f.name[0] && strcmp(f.name, name)) continue;
        strcpy(f.name, name), f.removed = 0, f.size = static_cast<uint32_t>(text.size());
        f.data = static_cast<char*>(malloc(text.size() + 1)), memcpy(f.data, text.data(), text.size());
        return;
    }
}
const vp::VfsFile* find(const char* name) {
    for (const vp::VfsFile& f : g_files)
        if (!strcmp(f.name, name) && !f.removed) return &f;
    return nullptr;
}
void ring(const std::string& s) { for (const char c : s) vp_log_text[g_head.log_total++ % VP_LOG_SIZE] = c; }
}

int MultiByteToWideChar(uint32_t, uint32_t, const char* s, int, wchar_t* out, int cap) {
    int n = 0;
    for (; s[n] && n + 1 < cap; n++) out[n] = static_cast<wchar_t>(s[n]);
    return out[n] = 0, n + 1;
}
int WideCharToMultiByte(uint32_t, uint32_t, const wchar_t* s, int, char* out, int cap, const char*, int*) {
    int n = 0;
    for (; s[n]; n++) {
        if (n + 1 >= cap) return 0;
        out[n] = static_cast<char>(s[n]);
    }
    return out[n] = 0, n + 1;
}
namespace vp {
uint64_t thread_base() { return 0x1000; }
uint32_t host_ms() { return g_ms; }
int host_native_count() { return 6000; }
void keyask_name(uint32_t vk, char* out, uint32_t room) { vk == 0x21 ? snprintf(out, room, "Page Up") : vk >= '0' && vk <= '9' ? snprintf(out, room, "%c", vk) : snprintf(out, room, "Key %u", vk); }
VfsFile* vfs_table() { return g_files; }
bool vfs_stat(const char* path, VfsStat* out) { return *out = {}, find(path) != nullptr; }
char* vfs_load(const char* path, size_t* size) { const VfsFile* const f = find(path); *size = f->size; char* const p = static_cast<char*>(malloc(f->size + 1)); return static_cast<char*>(memcpy(p, f->data, f->size)); }
bool vfs_write(const char* path, const void* data, size_t size) { return file(path, std::string(static_cast<const char*>(data), size)), true; }
bool vfs_remove(const char* path) { const_cast<VfsFile*>(find(path))->removed = 1; return true; }
int disk_count() { return 0; }
VpDiskFile* disk_at(int) { return nullptr; }
const char* disk_name(int) { return ""; }
namespace pe {
uint64_t real_us() { return uint64_t{g_ms} * 1000; }
bool tick_thread() { return g_tick; }
int give_text(const char* s, char* out, int cap) { return snprintf(out, static_cast<size_t>(cap), "%s", s); }
void logf(const char* format, ...) {
    char text[600];
    va_list a;
    va_start(a, format), vsnprintf(text, sizeof text, format, a), va_end(a);
    g_last_line = text;
}
void* find_windows(const char* name) { return !strcmp(name, "GetLocalTime") ? reinterpret_cast<void*>(&local) : !strcmp(name, "GetPrivateProfileStringW") ? reinterpret_cast<void*>(&get_ini) : reinterpret_cast<void*>(&put_ini); }
void* vicehook_row(const char* name) { return !strcmp(name, "getHookVersion") ? reinterpret_cast<void*>(&version) : !strcmp(name, "requestPluginReload") ? reinterpret_cast<void*>(&reload) : reinterpret_cast<void*>(&name_of); }
const Module* module_plugin(int index) { static const Module m[2] = {{"A.asi", "A.asi", reinterpret_cast<uint8_t*>(1), 1, nullptr, nullptr, false}, {"B.asi", "B.asi", nullptr, 1, nullptr, nullptr, false}}; return index == 0 || index == 1 ? &m[index] : nullptr; }
uint32_t guard_at(uint64_t address) { return static_cast<uint32_t>(address); }
}
}

using namespace vp::pe;

int main(int argc, char** argv) {
    const std::string own = "C:\\" APP_NAME "\\ViceHook.ini|", game = "C:\\" APP_NAME "\\";
    // keys
    g_ini[own + "keys|reload_key"] = "Page Up";
    assert(get_key(0) == 0 && get_key(1) == 0x21 && get_key(2) == -1 && get_key(-1) == -1);
    assert(key_named("0x2D") == 0x2D && key_named("insert") == 0x2D && key_named("F5") == 0x74 && key_named("f24") == 0x87 && key_named("F25") == 0 && key_named("0") == 0 && key_named("none") == 0 && key_named("5") == '5' && key_named("0x30") == '0' && key_named("0xC3") == 0 && key_named("0x1") == 0 && key_named("home") == 0x24);
    assert(!set_key(0, 0x21) && !set_key(0, 0xC4) && !set_key(0, 2) && !set_key(2, 0x74) && set_key(0, 0x74) && get_key(0) == 0x74 && g_ini[own + "keys|console_key"] == "0x74");
    g_tick = false, assert(!set_key(0, 0x75)), g_tick = true;
    assert(set_key(1, 0) && g_ini[own + "keys|reload_key"] == "none" && set_key(1, 0x2D));
    assert(!own_key(0x2D, false, true) && own_key(0x2D, false, false) && g_reloads == 1 && own_key(0x2D, true, false) && g_reloads == 1 && own_key(0x2D, true, true) && !own_key(0x2D, true, true) && !own_key(0x41, false, false) && !own_key(0, false, false));

    // time: mod 1 runs 3 ms of each 16 ms frame, 20 ms once
    vp_guard.count = 2, strcpy(vp_guard.mod[0].file, "A.asi"), strcpy(vp_guard.mod[1].file, "B.asi"), vp_guard.mod[0].state = VP_MOD_LOADED, vp_guard.mod[1].state = VP_MOD_FAILED, strcpy(vp_guard.mod[1].why, "no such dll");
    float most = -5.f;
    assert(plugin_time(0, &most) == 0.f && most == 0.f && plugin_time(1, nullptr) == -1.f && plugin_time(7, nullptr) == -1.f);
    perf_log(1);
    const uint64_t from = __builtin_ia32_rdtsc();
    for (int i = 0; i < 700; i++) {
        g_ms += 16;
        while (__builtin_ia32_rdtsc() - from < uint64_t{40000} * static_cast<uint64_t>(i)) {}  // a "ms" here is 2500 ticks of the clock
        vp::g_who_ran[0] += i == 650 ? 50000 : 7500, vp::g_ours_ran += 1250;
        measure();
    }
    const float ms = plugin_time(0, &most);
    printf("time: %.2f ms, at most %.2f; %s\n", static_cast<double>(ms), static_cast<double>(most), g_last_line.c_str());
    assert(ms > 2.f && ms < 4.f && most > 10.f && most < 25.f && g_last_line.find("perf: A.asi: ") == 0);
    // the same for the loader; the start is no frame and is not told
    assert(vp_guard.costs == 1 && vp_guard.cost[0] > 2000 && vp_guard.cost[0] < 4000 && !vp_guard.cost[1] && vp_guard.cost_ours > 300 && vp_guard.cost_ours < 700);

    // the bundle: the ring has run over, so it begins inside a line
    const std::string mark(1, VP_LINE_HEAD), text(1, VP_LINE_TEXT);
    while (g_head.log_total < VP_LOG_SIZE + 100) ring(mark + "19b 1f A.asi" + text + "old line\n");
    ring(mark + "19b 20 My mod.asi" + text + "hello there\n" + mark + "19b 21 " + text + "nobody's: line\n");
    Bytes log;
    last_lines(log);
    const std::string all(log.p, log.n), end = "[My mod.asi] hello there\nnobody's: line\n";
    assert(all.find("[A.asi] old line\n") == 0 && all.size() > end.size() && all.substr(all.size() - end.size()) == end);
    file("A/A.ini", "x=1\r\n"), file("B.log", std::string((1 << 20) + 5, 'b') + "the end"), file("notes.txt", "no"), file("B-crash.txt", "boom"), file("logs/ViceHook-support-old.zip", "zip");
    char path[128];
    assert(support_bundle(path, sizeof path) == 1 && path == game + "logs\\ViceHook-support-20261228-180509.zip" && !find("logs/ViceHook-support-old.zip"));
    const vp::VfsFile* const made = find("logs/ViceHook-support-20261228-180509.zip");
    assert(made && made->size < (3u << 20));
    if (argc > 1) {
        FILE* const f = fopen(argv[1], "wb");
        assert(f && fwrite(made->data, 1, made->size, f) == made->size && !fclose(f));
    }

    // the update check: nothing without a yes, then a pass that gets no answer
    int requests = 5;
    Update u[4];
    assert(updates_state() == -1 && !updates_check() && updates_status(&requests) == kNoPass && !requests && updates_list(u, 4) == 0);
    file("X.manifest.ini", ""), file("X.asi", ""), file("sub/Y.manifest.ini", ""), file("sub/Y.asi", ""), file("Z.manifest.ini", ""), file("W.manifest.ini", ""), file("W.asi", "");
    for (const char* m : {"X", "Z"}) g_ini[game + m + ".manifest.ini|plugin|version"] = "1.2.0", g_ini[game + m + ".manifest.ini|plugin|github"] = "own/er";
    g_ini[game + "sub/Y.manifest.ini|plugin|version"] = "v0.3.10", g_ini[game + "sub/Y.manifest.ini|plugin|github"] = "o/r";
    g_ini[game + "W.manifest.ini|plugin|version"] = "1.2", g_ini[game + "W.manifest.ini|plugin|github"] = "o/r";
    updates_answer(1), assert(updates_state() == 1 && g_ini[own + "updates|check"] == "1");
    updates_frame(), g_ms += 14000, updates_frame(), assert(updates_status(nullptr) == kNoPass);
    g_ms += 1000, updates_frame(), assert(updates_status(nullptr) == kRunning && !updates_check());
    g_ms += 1000, updates_frame(), assert(updates_status(&requests) == kDone && requests == 3 && !updates_check());
    assert(updates_list(nullptr, 0) == 3 && updates_list(u, 2) == 3 && !strcmp(u[0].name, "ViceHook") && !strcmp(u[0].current, "0.36.0") && !u[0].answered && !u[0].newer && !*u[0].latest);
    assert(!strcmp(u[1].name, "X.asi") && !strcmp(u[1].current, "1.2.0") && !strcmp(u[1].url, "https://github.com/own/er/releases"));
    assert(updates_list(u, 4) == 3 && !strcmp(u[2].name, "Y.asi") && !strcmp(u[2].current, "v0.3.10"));
    g_ms += 60000, assert(updates_check() && updates_status(nullptr) == kRunning && updates_list(nullptr, 0) == 3);
    updates_answer(0), assert(updates_state() == 0);
    puts("self: ok");
}
