#include "../../host/core/radio.h"
#include "../../host/core/who.h"
#include "../../host/ui/ui_natives.h"
#include "folders.h"
#include "vicehook.h"
#include "vise_core.h"
#include "win_files.h"
#include "win_sound.h"

namespace vp {
namespace pe {
namespace {

constexpr uint64_t kStationNow = 0x0329D4DB2FC4C2D5ull, kRadioOn = 0x53342055DCF38688ull;
constexpr uint32_t kMediaPlayer = 0x48548C26u;  // the game's words "Media Player": the name when a text of our own can't be set
constexpr int kStations = 48;
constexpr uint32_t kLookMs = 1000, kTooShortMs = 1000;

struct Station { uint32_t name; char folder[kVfsName]; };
Station g_stations[kStations];
int g_count, g_sound, g_failed;
uint32_t g_hearing, g_since, g_looked;
char g_song[kVfsName];
bool g_idle;  // nothing there that can be played: until the radio comes back to the station

Station* of(uint32_t name) {
    for (int i = 0; name && i < g_count; i++)
        if (g_stations[i].name == name) return &g_stations[i];
    return nullptr;
}
bool ends(const char* s, const char* end) {
    const size_t n = strlen(s), m = strlen(end);
    return n > m && !strcasecmp(s + n - m, end);
}
// The song after LAST by name, the first one at the end; how many there are, and how many of the kinds nobody here can read.
int next_song(const char* folder, const char* last, char out[kVfsName], int* unread = nullptr) {
    char first[kVfsName] = "";
    FolderItem item;
    int songs = 0;
    out[0] = 0;
    for (int at = 0; *folder && folder_item(folder, &at, &item);) {
        if (item.folder) continue;
        for (const char* other : {".flac", ".wma", ".m4a", ".aac"})
            if (unread && ends(item.name, other)) (*unread)++;
        if (!ends(item.name, ".mp3") && !ends(item.name, ".wav")) continue;
        songs++;
        if (!*first || strcasecmp(item.name, first) < 0) strcpy(first, item.name);
        if (strcasecmp(item.name, last) > 0 && (!*out || strcasecmp(item.name, out) < 0)) strcpy(out, item.name);
    }
    if (!*out) strcpy(out, first);
    return songs;
}
void hush() {
    if (g_sound) sound_file_stop(g_sound);
    g_sound = 0;
}
void forget_text(uint32_t station) {
    if (const auto clear = vicehook_fn<void, uint32_t>("textLabelClear")) clear(station);
}

uint32_t add(const char* id, const char* name, const wchar_t* folder) {
    const auto no = [&](const char* why) { return logf("radioStationAdd: %s: %s", id ? id : "", why), 0u; };
    if (!id || !*id || !name || !*name) return no("it takes an id and a name");
    if (!tick_thread()) return no("from a script only");
    if (g_count == kStations) return no("no room for another station");
    const uint32_t hash = ui::joaat(id);
    if (of(hash)) return no("there is a station of that name already");
    const auto set_text = vicehook_fn<int, uint32_t, const char*>("textLabelSet");
    const bool named = set_text && set_text(hash, name);
    if (const char* const why = radio_add(hash, named ? hash : kMediaPlayer)) return forget_text(hash), no(why);
    Station& s = g_stations[g_count++];
    s = {hash, {}};
    if (folder && !to_local(folder, s.folder)) s.folder[0] = 0;
    char song[kVfsName];
    int unread = 0;
    const int songs = next_song(s.folder, "", song, &unread);
    logf("radioStationAdd: %s (0x%08X) \"%s\", %d tracks%s", id, hash, name, songs, named ? "" : "; the wheel shows it as Media Player, the game takes no text for it");
    if (unread) logf("radioStationAdd: %s: %d files are left out, only MP3 and WAV can be played here", id, unread);
    return hash;
}
int remove(uint32_t station) {
    Station* const s = of(station);
    if (!tick_thread() || !s || !radio_remove(station)) return 0;
    if (g_hearing == station) hush(), g_hearing = 0;
    forget_text(station);
    return *s = g_stations[--g_count], 1;
}
int icon(uint32_t station, uint64_t picture) { return tick_thread() && of(station) && radio_picture(station, picture); }
int tune(uint32_t station) {
    if (!tick_thread()) return 0;
    const char* const why = radio_tune(station, who_mod(who()));
    if (why) logf("radioStationTune: 0x%08X: %s", station, why);
    return !why;
}
uint32_t now() { return tick_thread() ? static_cast<uint32_t>(ask(kStationNow)[0]) : 0; }

void every_frame() {
    if (!g_count) return;
    if (host_ms() - g_looked >= kLookMs) g_looked = host_ms(), radio_look();
    const uint32_t on = (ask(kRadioOn, 1)[0] & 0xff) ? now() : 0;
    Station* const s = of(on);
    if (g_hearing != (s ? on : 0)) {
        if (g_sound) logf("radio: 0x%08X stops (%s)", g_hearing, on ? "another station" : "the radio is off");
        hush(), g_hearing = s ? on : 0, g_failed = 0, g_idle = false, g_song[0] = 0;
    }
    if (!s || g_idle || (g_sound && sound_file_playing(g_sound))) return;
    if (g_sound) g_failed = host_ms() - g_since < kTooShortMs ? g_failed + 1 : 0;
    hush();
    char song[kVfsName];
    if ((g_idle = g_failed >= next_song(s->folder, g_song, song))) return;
    strcpy(g_song, song);
    char full[2 * kVfsName + sizeof kGameDir];
    wchar_t path[kPathMax];
    snprintf(full, sizeof full, "%s%s\\%s", kGameDir, s->folder, song);
    MultiByteToWideChar(CP_UTF8, 0, full, -1, path, kPathMax);
    g_since = host_ms(), g_sound = sound_file(path, false);
    if (!g_sound) g_failed++;
    logf("radio: %s %s on 0x%08X", song, g_sound ? "plays" : "can't be played", on);
}

const Row kRows[] = {
    VP_ROW_AS("radioStationAdd", add), VP_ROW_AS("radioStationRemove", remove), VP_ROW_AS("radioStationIcon", icon),
    VP_ROW_AS("radioStationTune", tune), VP_ROW_AS("radioStationNow", now),
};
}

const Family kRadioFamily = {table_of(kRows), nullptr, &every_frame};

}
}
