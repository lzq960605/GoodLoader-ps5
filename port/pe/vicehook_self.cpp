// What ViceHook has for itself (MIT, see THIRD-PARTY.md): its two keys, how long each mod takes, the bundle for a bug
// report, the update check.
#include "../../host/core/turn_meter.h"
#include "../../host/core/who.h"
#include "../../host/ui/keyask.h"
#include "guard.h"
#include "thread.h"
#include "vicehook.h"
#include "vise_core.h"
#include "win_files.h"
#include "zip.h"

extern "C" {
extern __attribute__((visibility("hidden"))) VpHead g_head;
extern __attribute__((visibility("hidden"))) char vp_log_text[VP_LOG_SIZE];
}

namespace vp {
namespace pe {
namespace {

// Read and written as a mod does it with Windows: ViceHook's config functions keep mods off this file.
constexpr char kIni[] = "C:\\" APP_NAME "\\ViceHook.ini";
bool ini_get(const char* file, const wchar_t* section, const wchar_t* key, char* out, int cap) {
    static const auto get = reinterpret_cast<MsFn<uint32_t, const wchar_t*, const wchar_t*, const wchar_t*, wchar_t*, uint32_t, const wchar_t*>>(find_windows("GetPrivateProfileStringW"));
    constexpr uint32_t kMost = 256;
    wchar_t path[kPathMax] = {}, value[kMost] = {};
    MultiByteToWideChar(CP_UTF8, 0, file, -1, path, kPathMax);
    get(section, key, L"", value, kMost, path);
    if (WideCharToMultiByte(CP_UTF8, 0, value, -1, out, cap, nullptr, nullptr) > 1) return true;
    return out[0] = 0, false;
}
bool ini_set(const wchar_t* section, const wchar_t* key, const char* value) {
    static const auto set = reinterpret_cast<MsFn<int, const wchar_t*, const wchar_t*, const wchar_t*, const wchar_t*>>(find_windows("WritePrivateProfileStringW"));
    wchar_t path[kPathMax] = {}, wide[16] = {};
    MultiByteToWideChar(CP_UTF8, 0, kIni, -1, path, kPathMax), MultiByteToWideChar(CP_UTF8, 0, value, -1, wide, 16);
    return set(section, key, wide, path) != 0;
}

// ---- its keys: none until a mod or ViceHook.ini gives one, a console and a reload don't exist here and Insert is a key many mods wait for

enum { kConsole, kReload, kOwnKeys };
constexpr const wchar_t* kKeyLine[kOwnKeys] = {L"console_key", L"reload_key"};
int g_keys[kOwnKeys];
uint32_t g_swallowed;

bool usable(int vk) { return vk == 0 || (vk >= 0x08 && vk < 0xFF && !(vk >= 0xC3 && vk <= 0xDA)); }  // no mouse or pad button
int key_named(const char* s) {
    constexpr int kF1 = 0x70, kInsert = 0x2D, kHome = 0x24;
    const bool hex = s[0] == '0' && (s[1] | 32) == 'x', f = (s[0] | 32) == 'f' && s[1];
    const long number = hex ? strtol(s, nullptr, 16) : f ? strtol(s + 1, nullptr, 10) + kF1 - 1 : 0;
    if (hex || f) return number > 0 && number < (hex ? 0xFF : kF1 + 24) && usable(static_cast<int>(number)) ? static_cast<int>(number) : 0;
    if (!strcasecmp(s, "0")) return 0;
    if (!strcasecmp(s, "Insert") || !strcasecmp(s, "Home")) return (*s | 32) == 'i' ? kInsert : kHome;
    char name[24];
    for (int vk = 0x08; vk < 0xFF; vk++)
        if (usable(vk) && (keyask_name(static_cast<uint32_t>(vk), name, sizeof name), !strcasecmp(name, s))) return vk;
    return 0;
}
void read_keys() {
    static bool done;
    char text[32];
    for (int i = 0; !done && i < kOwnKeys; i++)
        if (ini_get(kIni, L"keys", kKeyLine[i], text, sizeof text)) g_keys[i] = key_named(text);
    done = true;
}
int get_key(int which) { return which < 0 || which >= kOwnKeys ? -1 : (read_keys(), g_keys[which]); }
int set_key(int which, int vk) {
    read_keys();
    if (!tick_thread() || which < 0 || which >= kOwnKeys || !usable(vk) || (vk && g_keys[1 - which] == vk)) return 0;
    char text[8] = "none";
    if (vk) snprintf(text, sizeof text, "0x%02X", static_cast<unsigned>(vk));
    g_keys[which] = vk;
    const bool saved = ini_set(L"keys", kKeyLine[which], text);
    logf("%s: %s%s", which == kReload ? "reload_key" : "console_key", text, saved ? "" : " (ViceHook.ini couldn't be written: for this run only)");
    return 1;
}

// ---- how long each mod takes

constexpr uint32_t kWindowUs = 1000000, kStoodUs = 500000, kReportMs = 10000;
struct Spent {
    uint64_t seen, sum, most, long_sum, long_most;  // in ticks: of the window of a second, and since the last report
    float ms, most_ms, most_before;
    bool named;
};
Spent g_spent[VP_MODS];
uint64_t g_ticks, g_us;
uint32_t g_frames, g_long_frames, g_reported;
bool g_report;

float in_ms(uint64_t ticks, uint32_t frames) { return g_ticks_a_ms > 0 && frames ? static_cast<float>(static_cast<double>(ticks) / g_ticks_a_ms / frames) : 0.f; }
struct Ms {
    char s[16];
    explicit Ms(float ms) { snprintf(s, sizeof s, "%u.%02u", static_cast<uint32_t>(ms), static_cast<uint32_t>(ms * 100.f) % 100); }
};
void report(uint32_t mods) {
    const bool known = g_us;  // the first time only sets the marks: what the mods did at their start is no frame
    for (uint32_t i = 0; g_report && known && i < mods; i++) {
        const Spent& s = g_spent[i];
        if (s.long_sum) logf("perf: %s: %s ms a frame, at most %s, over %u frames", vp_guard.mod[i].file, Ms(in_ms(s.long_sum, g_long_frames)).s, Ms(in_ms(s.long_most, 1)).s, g_long_frames);
    }
    // the loader makes the line "mods: .. ms a frame" and state.txt out of these
    static uint64_t ours, in[kTurnCosts];
    const auto since = [](uint64_t now, uint64_t& before) { const uint64_t took = now - before; return before = now, static_cast<uint32_t>(in_ms(took, g_long_frames) * 1000.f); };
    for (uint32_t i = 0; i < mods; i++) vp_guard.cost[i] = static_cast<uint32_t>(in_ms(g_spent[i].long_sum, g_long_frames) * 1000.f);
    vp_guard.cost_ours = since(g_ours_ran, ours);
    for (int i = 0; i < kTurnCosts; i++) vp_guard.cost_in[i] = since(g_cost_ticks[i], in[i]);
    if (known) __atomic_add_fetch(&vp_guard.costs, 1, __ATOMIC_RELEASE);
    for (Spent& s : g_spent) s.long_sum = s.long_most = 0;
    g_long_frames = 0, g_reported = host_ms();
}
void measure() {
    constexpr float kMuch = 5.f;
    const uint64_t ticks = __builtin_ia32_rdtsc(), us = real_us();
    const uint32_t mods = vp_guard.count < VP_MODS ? vp_guard.count : VP_MODS;
    static uint64_t last;
    if (us - last > kStoodUs) {  // no frame for that long (the pause menu, loading), but the mods' threads went on: begin anew
        for (uint32_t i = 0; i < VP_MODS; i++) g_spent[i].seen = g_who_ran[i], g_spent[i].sum = g_spent[i].most = g_spent[i].long_sum = g_spent[i].long_most = 0;
        g_us = 0, g_frames = g_long_frames = 0;
    }
    last = us;
    for (uint32_t i = 0; i < mods; i++) {
        Spent& s = g_spent[i];
        const uint64_t now = g_who_ran[i], took = now - s.seen;
        s.seen = now, s.sum += took, s.long_sum += took;
        if (took > s.most) s.most = took;
        if (took > s.long_most) s.long_most = took;
    }
    g_frames++, g_long_frames++;
    if (g_us && us - g_us < kWindowUs) return;
    if (g_us) g_ticks_a_ms = static_cast<double>(ticks - g_ticks) * 1000. / static_cast<double>(us - g_us);
    for (uint32_t i = 0; i < mods; i++) {
        Spent& s = g_spent[i];
        const float most = in_ms(s.most, 1);
        s.ms = in_ms(s.sum, g_frames), s.most_ms = most > s.most_before ? most : s.most_before, s.most_before = most, s.sum = s.most = 0;
        if (s.ms > kMuch && !s.named) s.named = true, logf("%s takes %s ms of every frame", vp_guard.mod[i].file, Ms(s.ms).s);
    }
    if (!g_us || host_ms() - g_reported >= kReportMs) report(mods);
    g_frames = 0, g_us = us, g_ticks = ticks;
}
float plugin_time(int index, float* most) {
    const Module* const m = module_plugin(index);
    const uint32_t mod = m ? guard_at(reinterpret_cast<uint64_t>(m->base)) : 0;
    if (!mod) return -1.f;
    if (most) *most = g_spent[mod - 1].most_ms;
    return g_spent[mod - 1].ms;
}
void perf_log(int on) {
    if (g_report != (on != 0)) logf(on ? "perf: on: the time each mod takes, every 10 s" : "perf: off");
    g_report = on != 0;
}

// ---- the bundle for a bug report

struct Time { uint16_t year, month, weekday, day, hour, minute, second, ms; };
template <class... A> void line(Bytes& to, const char* format, A... a) {
    char text[512];
    const int n = snprintf(text, sizeof text, format, a...);
    to.add(text, n < 0 ? 0 : static_cast<size_t>(n) < sizeof text ? static_cast<size_t>(n) : sizeof text - 1);
}
bool has_end(const char* s, const char* end) {
    const size_t n = strlen(s), m = strlen(end);
    return n > m && !strcasecmp(s + n - m, end);
}
const char* leaf_of(const char* path) {
    const char* const slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}
template <class F> void each_file(F f) {
    for (int i = 0; i < kVfsFiles; i++)
        if (const VfsFile& v = vfs_table()[i]; v.name[0] && !v.removed) f(v.name, uint64_t{v.size});
    for (int i = 0; i < disk_count(); i++)
        if (!(disk_at(i)->flags & VP_DISK_HIDDEN)) f(disk_name(i), uint64_t{disk_at(i)->size});
}
void who_and_what(Bytes& to, const Time& t) {
    const auto say = [&](const char* what, const char* row) {
        char text[256];
        vicehook_fn<int, char*, int>(row)(text, sizeof text), line(to, "%s: %s\n", what, text);
    };
    line(to, "ViceHook support bundle\nmade: %04u-%02u-%02u %02u:%02u:%02u (local time)\nloader: " APP_NAME " " APP_VERSION "\n", t.year, t.month, t.day, t.hour, t.minute, t.second);
    say("ViceHook", "getHookBuild"), say("game", "getGameBuildName"), say("layer", "getLayerName");
    line(to, "natives bound: %d\n\nplugins:\n", host_native_count());
    for (uint32_t i = 0; i < vp_guard.count && i < VP_MODS; i++) {
        const VpMod& m = vp_guard.mod[i];
        line(to, "  %s  %s%s%s, %s ms a frame\n", m.file, m.state == VP_MOD_LOADED ? "loaded" : m.state == VP_MOD_FAILED ? "failed" : "starting", m.why[0] ? ": " : "", m.why, Ms(g_spent[i].ms).s);
    }
}
// What the log's ring still holds: "[mod] text", without the time and the frame each line carries.
void last_lines(Bytes& to) {
    enum { kTime, kFrame, kNoName, kName, kText };
    const uint64_t end = __atomic_load_n(&g_head.log_total, __ATOMIC_ACQUIRE);
    uint64_t at = end > VP_LOG_SIZE ? end - VP_LOG_SIZE : 0;
    while (at < end && vp_log_text[at % VP_LOG_SIZE] != VP_LINE_HEAD) at++;  // the rest of a line that is gone
    for (int in = kTime; at < end; at++) {
        const char c = vp_log_text[at % VP_LOG_SIZE];
        if (c == VP_LINE_HEAD) in = kTime;
        else if (in < kNoName) in += c == ' ';
        else if (c == VP_LINE_TEXT) to.text(in == kName ? "] " : ""), in = kText;
        else to.text(in == kNoName ? "[" : ""), to.add(&c, 1), in = in == kNoName ? int{kName} : in;
    }
}
int support_bundle(char* path, int cap) {
    // In logs/: the loader saves what is there but doesn't read it back at the next start, where all saved files share 4 MB.
    constexpr char kName[] = "logs/ViceHook-support-";
    constexpr size_t kMost = 2u << 20, kTail = 1u << 20, kLoad = 4u << 20;
    static const auto now = reinterpret_cast<MsFn<void, Time*>>(find_windows("GetLocalTime"));
    Time t = {};
    now(&t);
    Zip zip((t.year - 1980u) << 25 | uint32_t{t.month} << 21 | uint32_t{t.day} << 16 | uint32_t{t.hour} << 11 | uint32_t{t.minute} << 5 | t.second / 2u);
    Bytes info, files, log;
    who_and_what(info, t), last_lines(log);
    zip.add("info.txt", info.p, info.n), zip.add("ViceHook.log", log.p, log.n);
    char name[kVfsName] = "";
    each_file([&](const char* its, uint64_t) { if (!strncmp(its, kName, sizeof kName - 1)) strcpy(name, its); });
    if (*name) vfs_remove(name);  // the one before: they are large
    size_t total = 0;
    each_file([&](const char* its, uint64_t size) {
        line(files, "%s  %llu\n", its, static_cast<unsigned long long>(size));
        const bool wanted = has_end(its, ".log") || has_end(its, ".ini") || (has_end(its, ".txt") && strstr(leaf_of(its), "crash"));
        size_t n = 0;
        char* const data = wanted && size <= kLoad && total < kMost ? vfs_load(its, &n) : nullptr;
        const size_t keep = n < kTail ? n : kTail;
        if (data) zip.add(its, data + n - keep, keep), total += keep;
        free(data);
    });
    zip.add("mods.txt", files.p, files.n);
    snprintf(name, sizeof name, "%s%04u%02u%02u-%02u%02u%02u.zip", kName, t.year, t.month, t.day, t.hour, t.minute, t.second);
    const Bytes* const all = info.ok && files.ok && log.ok ? zip.finish() : nullptr;
    if (!all || !vfs_write(name, all->p, all->n)) return logf("supportBundle: no memory for it"), give_text("", path, cap), 0;
    char full[sizeof kGameDir + kVfsName];
    snprintf(full, sizeof full, "%slogs\\%s", kGameDir, leaf_of(name));
    logf("supportBundle: %s, %u files, %u bytes", name, zip.count(), static_cast<uint32_t>(all->n));
    return give_text(full, path, cap), 1;
}

// ---- the update check. Mods have no network on the console, so it goes as on a PC that is offline: asked, and no answer.

struct Update { char name[64], current[24], latest[24]; int32_t newer, answered; char file[128], sha256[65], url[200]; };
static_assert(sizeof(Update) == 516, "ViceHook's");
constexpr uint32_t kFirstMs = 15000, kPauseMs = 60000, kTakesMs = 1000;
enum { kNoPass, kRunning, kDone };
int g_answer = -2, g_status, g_requests;  // -2: not read yet
uint32_t g_started;

int updates_state() {
    char text[8];
    if (g_answer == -2) g_answer = !ini_get(kIni, L"updates", L"check", text, sizeof text) || (strcmp(text, "0") && strcmp(text, "1")) ? -1 : *text - '0';
    return g_answer;
}
void updates_answer(int yes) {
    g_answer = yes != 0;
    ini_set(L"updates", L"check", yes ? "1" : "0");
    logf("update check: the answer is %s (ViceHook.ini [updates] check)", yes ? "yes" : "no");
}
int updates_check() {
    if (updates_state() != 1 || g_status == kRunning || (g_status == kDone && host_ms() - g_started < kPauseMs)) return 0;
    return g_status = kRunning, g_started = host_ms(), 1;
}
int updates_status(int* requests) {
    if (requests) *requests = g_requests;
    return g_status;
}
bool is_version(const char* s) {
    s += *s == 'v' || *s == 'V';
    for (int i = 0; i < 3; i++) {
        char* end;
        const long v = strtol(s, &end, 10);
        if (end == s || v < 0 || v > 255 || (i < 2 && *end != '.')) return false;
        s = end + 1;
    }
    return true;
}
bool is_repo(const char* s) {
    const char* const slash = strchr(s, '/');
    return slash && slash != s && slash[1] && !strchr(slash + 1, '/');
}
// ViceHook first, then each plug-in whose manifest says its version and where its releases are.
template <class F> int each_update(F put) {
    int n = 0;
    char version[24], repo[160], file[sizeof kGameDir + kVfsName];
    const uint32_t v = vicehook_fn<uint32_t>("getHookVersion")();
    snprintf(version, sizeof version, "%u.%u.%u", v >> 16, v >> 8 & 0xff, v & 0xff);
    put(n++, "ViceHook", version, "0x000NULL/vicehook");
    each_file([&](const char* its, uint64_t) {
        constexpr char kManifest[] = ".manifest.ini";
        VfsStat there;
        if (!has_end(its, kManifest)) return;
        snprintf(file, sizeof file, "%.*s.asi", static_cast<int>(strlen(its) - (sizeof kManifest - 1)), its);
        if (!vfs_stat(file, &there)) return;
        char plugin[kVfsName];
        strcpy(plugin, leaf_of(file)), snprintf(file, sizeof file, "%s%s", kGameDir, its);
        ini_get(file, L"plugin", L"version", version, sizeof version), ini_get(file, L"plugin", L"github", repo, sizeof repo);
        if (is_version(version) && is_repo(repo)) put(n++, plugin, version, repo);
    });
    return n;
}
int updates_list(Update* out, int cap) {
    if (!g_requests) return 0;
    return each_update([&](int i, const char* name, const char* version, const char* repo) {
        if (!out || i >= cap) return;
        out[i] = {};
        snprintf(out[i].name, sizeof out[i].name, "%s", name), snprintf(out[i].current, sizeof out[i].current, "%s", version);
        snprintf(out[i].url, sizeof out[i].url, "https://github.com/%s/releases", repo);
    });
}
void updates_frame() {
    static const uint32_t first = host_ms();
    if (g_status == kNoPass && host_ms() - first >= kFirstMs) updates_check();
    if (g_status != kRunning || host_ms() - g_started < kTakesMs) return;
    g_status = kDone;
    g_requests += each_update([](int, const char* name, const char*, const char*) { logf("update check: no answer from GitHub for %s", name); });
}

void every_frame() {
    static bool begun;
    char text[8];
    if (!begun && ini_get(kIni, L"debug", L"perf_log", text, sizeof text) && !strcmp(text, "1")) perf_log(1);
    begun = true;
    measure(), updates_frame();
}

const Row kRows[] = {
    VP_ROW_AS("getHookKey", get_key), VP_ROW_AS("setHookKey", set_key), VP_ROW_AS("getPluginTime", plugin_time), VP_ROW_AS("setPerfLog", perf_log),
    VP_ROW_AS("supportBundle", support_bundle), VP_ROW_AS("updatesState", updates_state), VP_ROW_AS("updatesAnswer", updates_answer),
    VP_ROW_AS("updatesCheck", updates_check), VP_ROW_AS("updatesStatus", updates_status), VP_ROW_AS("updatesList", updates_list),
};
}

bool own_key(uint32_t vk, bool was_down, bool is_up) {
    read_keys();
    if (is_up) return vk && vk == g_swallowed && (g_swallowed = 0, true);
    const bool reload = vk == static_cast<uint32_t>(g_keys[kReload]), console = vk == static_cast<uint32_t>(g_keys[kConsole]);
    if (!vk || (!reload && !console)) return false;
    g_swallowed = vk;
    if (!was_down && reload) vicehook_fn<void>("requestPluginReload")();
    if (!was_down && console) logf("the key of ViceHook's console: there is no console here");
    return true;
}

const Family kSelfFamily = {table_of(kRows), nullptr, &every_frame};

}
}
