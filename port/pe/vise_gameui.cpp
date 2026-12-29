// The game UI table of VISE (vise/game_ui.hpp, MIT, (c) 2026 letilav0): notices, prompts, pages, rows, settings pages, the radio, the phone's home screen, pictures and texts, put together
// from what this loader has. Everything else answers VISE_ERR_NOT_SUPPORTED, as the table's own rule says; calls off the script thread answer VISE_ERR_UNAVAILABLE.
#include <stdio.h>

#include <string>

#include "../../host/core/labels.h"
#include "../../host/core/phone.h"
#include "../../host/core/places.h"
#include "../../host/core/world_lists.h"
#include "../web/picture.h"
#include "hud_look.h"
#include "pause_rows.h"
#include "pauselayout.h"
#include "settings_page.h"
#include "vicehook.h"
#include "vise_core.h"

#include "../../ref/vise/core/include/vise/game_ui.hpp"

namespace vp {
namespace pe {
namespace {

using Status = vise_status_t;
constexpr size_t kText = 255;
constexpr uint32_t kOwnIds = 0x40000000; // of choices; the plain messages count from 1

bool fits(const char* s, bool may_be_empty = false) {
    if (!s || !*s) return may_be_empty;
    if (!good_text(s, kText)) return false;
    for (; *s; s++)
        if (static_cast<uint8_t>(*s) < 0x20 || *s == 0x7F) return false;
    return true;
}
Status given(int id, uint32_t* out, Status none = VISE_ERR_OUT_OF_MEMORY) { return *out = static_cast<uint32_t>(id), id ? VISE_OK : none; }
Status found(bool there) { return there ? VISE_OK : VISE_ERR_NOT_FOUND; }
#define ON_THREAD(...) do { if (!(__VA_ARGS__)) return VISE_ERR_INVALID_ARG; if (!tick_thread()) return VISE_ERR_UNAVAILABLE; } while (0)

VISE_CALL Status status(void*, const char** out) {
    if (!out) return VISE_ERR_INVALID_ARG;
    return *out = "hud=ready; prompt=ready; groups=prompts; pages=ready (up to 5 buttons); text=ready; pause=ready; settings=ready (on a page of its own); radio=ready; "
                  "pictures=ready (boxes and phone icons); phone=ready; phone_app_events=ready; map=not_supported; map_sprites=not_supported; map_rows=not_supported", VISE_OK;
}

// Pictures: kept small for the phone, and as a texture of the overlay for boxes
struct Picture { uint64_t key, icon; int image; char path[kText + 1]; uint32_t* small; };
constexpr int kPictures = 64, kSide = 128;
constexpr uint32_t kWidest = 2048;
Picture g_pictures[kPictures];
Picture* picture_of(uint64_t key) {
    for (Picture& p : g_pictures)
        if (key && p.key == key) return &p;
    return nullptr;
}
uint64_t key_of(const char* name) { // the first half of MurmurHash3 x64-128, letters small and slashes forward: the name of a picture in the game's store
    constexpr uint64_t a = 0x87C37B91114253D5ull, b = 0x4CF5AD432745937Full;
    const auto turn = [](uint64_t x, int r) { return x << r | x >> (64 - r); };
    const auto last = [](uint64_t k) { return k ^= k >> 33, k *= 0xFF51AFD7ED558CCDull, k ^= k >> 33, k *= 0xC4CEB9FE1A85EC53ull, k ^ k >> 33; };
    const size_t n = strlen(name);
    uint64_t h[2] = {};
    for (size_t at = 0; at <= n; at += 16) {
        uint64_t k[2] = {};
        for (size_t i = 0; i < 16 && at + i < n; i++) {
            const char c = name[at + i];
            k[i / 8] |= static_cast<uint64_t>(static_cast<uint8_t>(c >= 'A' && c <= 'Z' ? c + 32 : c == '\\' ? '/' : c)) << i % 8 * 8;
        }
        h[1] ^= at + 16 > n ? turn(k[1] * b, 33) * a : 0, h[0] ^= turn(k[0] * a, 31) * b;
        if (at + 16 > n) break;
        h[0] = (turn(h[0], 27) + h[1]) * 5 + 0x52DCE729, h[1] ^= turn(k[1] * b, 33) * a, h[1] = (turn(h[1], 31) + h[0]) * 5 + 0x38495AB5;
    }
    h[0] ^= n, h[1] ^= n, h[0] += h[1], h[1] += h[0], h[0] = last(h[0]), h[1] = last(h[1]);
    return h[0] + h[1];
}
// RGBA bytes to what the layer takes: 0xAARRGGBB with the colours already times alpha
uint32_t taken(const uint8_t* p) { const uint32_t a = p[3]; return a << 24 | (p[0] * a + 127) / 255 << 16 | (p[1] * a + 127) / 255 << 8 | (p[2] * a + 127) / 255; }
uint32_t* shrunk(const uint8_t* rgba, uint32_t w, uint32_t h) { // the middle of each cell; a phone icon is drawn at about this size
    uint32_t* const out = static_cast<uint32_t*>(malloc(kSide * kSide * sizeof(uint32_t)));
    for (uint32_t y = 0; out && y < kSide; y++)
        for (uint32_t x = 0; x < kSide; x++) {
            const uint32_t x0 = x * w / kSide, y0 = y * h / kSide, x1 = (x + 1) * w / kSide > x0 ? (x + 1) * w / kSide : x0 + 1, y1 = (y + 1) * h / kSide > y0 ? (y + 1) * h / kSide : y0 + 1;
            uint32_t sum[4] = {}, n = (x1 - x0) * (y1 - y0);
            for (uint32_t j = y0; j < y1; j++)
                for (uint32_t i = x0; i < x1; i++) {
                    const uint32_t px = taken(rgba + (static_cast<size_t>(j) * w + i) * 4);
                    for (int c = 0; c < 4; c++) sum[c] += px >> 8 * c & 0xFF;
                }
            out[y * kSide + x] = (sum[3] + n / 2) / n << 24 | (sum[2] + n / 2) / n << 16 | (sum[1] + n / 2) / n << 8 | (sum[0] + n / 2) / n;
        }
    return out;
}
Status keep(uint64_t key, const char* path, const uint8_t* rgba, uint32_t w, uint32_t h, uint64_t* out) {
    Picture* to = picture_of(key);
    for (Picture& p : g_pictures)
        if (!to && !p.key) to = &p;
    uint32_t* const small = to ? shrunk(rgba, w, h) : nullptr;
    if (!small) return VISE_ERR_OUT_OF_MEMORY;
    if (to->key && !*path && !*to->path && to->image >= 0) { // new pixels for a picture that is shown: into the same texture
        free(to->small), to->small = small, to->icon = 0;
    } else {
        free(to->small), *to = {key, 0, -1, {}, small}, strcpy(to->path, path);
    }
    return *out = key, VISE_OK;
}
bool image_name(const char* path) {
    const char* const dot = strrchr(path, '.');
    for (const char* const end : {".png", ".jpg", ".jpeg", ".bmp", ".gif"})
        if (dot && !strcasecmp(dot, end)) return true;
    return false;
}
VISE_CALL Status picture_load(void*, const char* path, const char* name, uint64_t* out) {
    constexpr long kLargest = 16 << 20;
    ON_THREAD(out && fits(path) && fits(name, true) && image_name(path));
    *out = 0;
    char full[kText + 16], local[kPathMax], stem[kText + 1];
    wchar_t wide[kText + 16];
    snprintf(full, sizeof full, "scripts\\%s", path);
    if (strstr(path, "..") || strchr(path, ':') || MultiByteToWideChar(CP_UTF8, 0, full, -1, wide, kText + 16) <= 0 || !local_path(wide, local, sizeof local)) return VISE_ERR_INVALID_ARG;
    const char* const slash = strrchr(local, '\\');
    snprintf(stem, sizeof stem, "%s", name && *name ? name : slash ? slash + 1 : local);
    if (!name || !*name) *strrchr(stem, '.') = '\0';
    const uint64_t key = key_of(stem);
    if (const Picture* const there = picture_of(key)) return strcmp(there->path, local) ? VISE_ERR_INVALID_ARG : (*out = key, VISE_OK);
    FILE* const f = fopen(local, "rb");
    if (!f) return VISE_ERR_INVALID_ARG;
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    std::string file(size > 0 && size <= kLargest ? static_cast<size_t>(size) : 0, '\0');
    const bool whole = !file.empty() && fread(&file[0], 1, file.size(), f) == file.size();
    fclose(f);
    int w = 0, h = 0;
    uint32_t* const px = whole && web::picture_size(file, &w, &h) && w > 0 && h > 0 && w <= static_cast<int>(2 * kWidest) && h <= static_cast<int>(2 * kWidest) ? web::picture_decode(file, &w, &h, &thread_breathe) : nullptr;
    if (!px) return logf("game UI: %s is no picture that can be read here", local), VISE_ERR_INVALID_ARG;
    const Status s = keep(key, local, reinterpret_cast<const uint8_t*>(px), static_cast<uint32_t>(w), static_cast<uint32_t>(h), out);
    return free(px), s;
}
VISE_CALL Status picture_rgba(void*, const char* name, uint32_t w, uint32_t h, const uint8_t* px, size_t size, uint64_t* out) {
    ON_THREAD(out && fits(name) && px && w && h && w <= 2 * kWidest && h <= 2 * kWidest && size == static_cast<size_t>(w) * h * 4);
    const Status s = keep(key_of(name), "", px, w, h, out);
    if (s != VISE_OK) return s;
    Picture& p = *picture_of(*out);
    uint32_t* const all = static_cast<uint32_t*>(malloc(size));
    for (size_t i = 0; all && i < size / 4; i++) all[i] = taken(px + i * 4);
    if (all) p.image = host_image_make(p.image, all, static_cast<int>(w), static_cast<int>(h));
    return free(all), VISE_OK;
}
VISE_CALL Status picture_release(void*, uint64_t key) {
    ON_THREAD(key);
    Picture* const p = picture_of(key);
    if (p) free(p->small), *p = {};
    return found(p);
}
VISE_CALL uint64_t picture_key(void*, const char* name) { return name && *name ? key_of(name) : 0; }
VISE_CALL Status picture_source(void*, uint64_t key, char* out, uint32_t cap) {
    if (!out || !cap) return VISE_ERR_INVALID_ARG;
    const Picture* const p = picture_of(key);
    *out = '\0';
    if (!p || !*p->path) return VISE_ERR_NOT_SUPPORTED;
    return strlen(p->path) < cap ? (strcpy(out, p->path), VISE_OK) : VISE_ERR_INVALID_ARG;
}
int image_of(uint64_t key) {
    static const auto open = vicehook_fn<int, const char*>("createTexture");
    Picture* const p = picture_of(key);
    if (p && p->image < 0 && *p->path) p->image = open(p->path);
    return p ? p->image : -1;
}
uint64_t icon_of(uint64_t key) { // a picture of ours as one the game can show; any other key is the game's own
    Picture* const p = picture_of(key);
    if (p && !p->icon) p->icon = host_app_icon(p->small, &thread_breathe);
    return p ? p->icon : key;
}

// A question with up to four answers, each on a button of its own: the notice "choice", and interaction groups
constexpr uint32_t kButtons[] = {label_hash_of("INPUT_CONTEXT_A"), label_hash_of("INPUT_CONTEXT_B"), label_hash_of("INPUT_CONTEXT_X"), label_hash_of("INPUT_CONTEXT_Y")};
constexpr uint32_t kMostAnswers = 4;
struct Asked { uint32_t id; int box, prompt[kMostAnswers]; uint32_t count; bool has_box; };
Asked g_asked[8];
uint32_t g_next_asked;
Asked* asked_of(uint32_t id) {
    for (Asked& a : g_asked)
        if (id && a.id == id) return &a;
    return nullptr;
}
void withdraw(Asked& a) {
    static const auto remove = vicehook_fn<void, int>("hudPromptDelete");
    for (uint32_t i = 0; i < a.count; i++) remove(a.prompt[i]);
    hud_drop(a.box), a = {};
}
Status ask_for(const char* heading, const char* const* answers, uint32_t count, int box, uint32_t* out) {
    static const auto show = vicehook_fn<int, const char*, uint32_t>("hudPromptFor");
    Asked* to = nullptr;
    for (Asked& a : g_asked)
        if (!a.id && !to) to = &a;
    if (!to) return VISE_ERR_OUT_OF_MEMORY;
    *to = {kOwnIds + ++g_next_asked, box, {}, 0, box != 0};
    for (uint32_t i = 0; i < count; i++) {
        char text[2 * kText + 2];
        snprintf(text, sizeof text, "%s%s%s", heading ? heading : "", heading && *heading ? " " : "", answers[i]);
        const int prompt = show(text, kButtons[i]);
        if (!prompt) return withdraw(*to), VISE_ERR_OUT_OF_MEMORY;
        to->prompt[to->count++] = prompt;
    }
    return *out = to->id, VISE_OK;
}
int answer_to(Asked& a) { // 1.. for the one that was pressed, which ends the question
    static const auto pressed = vicehook_fn<int, int>("hudPromptPressed");
    for (uint32_t i = 0; i < a.count; i++)
        if (pressed(a.prompt[i])) return withdraw(a), static_cast<int>(i) + 1;
    if (a.has_box && !hud_there(a.box)) withdraw(a);
    return 0;
}
bool answers_fit(const char* const* answers, uint32_t count) {
    if (!count || count > kMostAnswers || !answers) return false;
    for (uint32_t i = 0; i < count; i++)
        if (!fits(answers[i])) return false;
    return true;
}

VISE_CALL Status notice_show(void*, int32_t kind, const char* title, const char* body, uint64_t picture, float seconds, const char* const* answers, uint32_t count, uint32_t* out) {
    static constexpr float kUsual[] = {7.5f, 5, 4, 4, 5, 8};
    static const auto box = vicehook_fn<int, const char*, const char*, float>("hudHint");
    static const auto line = vicehook_fn<int, int, const char*, float>("hudNotice");
    ON_THREAD(out && kind >= VISE_GAMEUI_NOTICE_TIP && kind <= VISE_GAMEUI_NOTICE_CHOICE && fits(title, true) && fits(body, true) && seconds <= 60.f && (kind == VISE_GAMEUI_NOTICE_CHOICE ? answers_fit(answers, count) : !count));
    *out = 0;
    const bool titled = title && *title, told = body && *body;
    if (!titled && !told) return VISE_ERR_INVALID_ARG;
    const float time = seconds > 0 ? seconds : kUsual[kind];
    const int id = kind <= VISE_GAMEUI_NOTICE_TOAST && !(titled && told) ? line(kind == VISE_GAMEUI_NOTICE_TIP ? 4 : 11, told ? body : title, time) : box(told ? title : nullptr, told ? body : title, time);
    if (!id) return VISE_ERR_OUT_OF_MEMORY;
    if (kind == VISE_GAMEUI_NOTICE_CHOICE) return ask_for(nullptr, answers, count, id, out);
    if (kind == VISE_GAMEUI_NOTICE_BANNER || kind == VISE_GAMEUI_NOTICE_CARD) hud_picture(id, image_of(picture));
    return given(id, out);
}
VISE_CALL Status notice_cancel(void*, uint32_t id) {
    ON_THREAD(id);
    if (Asked* const a = asked_of(id)) return withdraw(*a), VISE_OK;
    return found(hud_drop(static_cast<int>(id)));
}
VISE_CALL Status hud_show(void* ctx, int32_t type, const char* title, const char* body, uint64_t picture, float seconds, const char* const* answers, uint32_t count, uint32_t* out) {
    static constexpr int8_t kKinds[] = {VISE_GAMEUI_NOTICE_BANNER, VISE_GAMEUI_NOTICE_BIG, -1, VISE_GAMEUI_NOTICE_BANNER, VISE_GAMEUI_NOTICE_TIP, -2, VISE_GAMEUI_NOTICE_BANNER, VISE_GAMEUI_NOTICE_CHOICE,
                                        VISE_GAMEUI_NOTICE_BANNER, -2, -2, VISE_GAMEUI_NOTICE_TOAST, VISE_GAMEUI_NOTICE_CARD, -2};
    if (type < 0 || type >= static_cast<int32_t>(sizeof kKinds) || kKinds[type] == -1) return VISE_ERR_INVALID_ARG;
    return kKinds[type] < 0 ? VISE_ERR_NOT_SUPPORTED : notice_show(ctx, kKinds[type], title, body, picture, seconds, answers, count, out);
}
VISE_CALL Status hud_poll(void*, uint32_t id, int32_t* out) {
    ON_THREAD(id && out);
    Asked* const a = asked_of(id);
    return *out = a ? answer_to(*a) : 0, found(a || hud_there(static_cast<int>(id)));
}

VISE_CALL Status prompt_show_for(void*, const char* text, uint32_t action, uint32_t* out) {
    static const auto show = vicehook_fn<int, const char*, uint32_t>("hudPromptFor");
    ON_THREAD(out && fits(text) && action);
    for (const uint32_t known : kButtons)
        if (action == known) return given(show(text, action), out);
    return *out = 0, VISE_ERR_NOT_SUPPORTED;
}
VISE_CALL Status prompt_show(void* ctx, const char* text, uint32_t* out) { return prompt_show_for(ctx, text, kButtons[0], out); }
int prompt_there(uint32_t id) { static const auto there = vicehook_fn<int, int>("hudPromptShown"); return there(static_cast<int>(id)); }
VISE_CALL Status prompt_pressed(void*, uint32_t id, int32_t* out) {
    static const auto pressed = vicehook_fn<int, int>("hudPromptPressed");
    ON_THREAD(id && out);
    return *out = pressed(static_cast<int>(id)), found(prompt_there(id));
}
VISE_CALL Status prompt_shown(void*, uint32_t id, int32_t* out) {
    ON_THREAD(id && out);
    return *out = prompt_there(id), VISE_OK;
}
VISE_CALL Status prompt_hide(void*, uint32_t id) {
    static const auto remove = vicehook_fn<void, int>("hudPromptDelete");
    ON_THREAD(id);
    const bool there = prompt_there(id);
    return remove(static_cast<int>(id)), found(there);
}
VISE_CALL Status group_show(void*, const char* heading, const char* const* choices, uint32_t count, uint32_t* out) {
    ON_THREAD(out && fits(heading, true) && answers_fit(choices, count));
    return *out = 0, ask_for(heading, choices, count, 0, out);
}
VISE_CALL Status group_poll(void*, uint32_t id, int32_t* out) {
    ON_THREAD(id && out);
    Asked* const a = asked_of(id);
    return *out = a ? answer_to(*a) : 0, found(a);
}
VISE_CALL Status group_close(void*, uint32_t id) {
    ON_THREAD(id);
    Asked* const a = asked_of(id);
    return a ? withdraw(*a), VISE_OK : VISE_ERR_NOT_FOUND;
}

// Pages. One without buttons gets our Back, so that nobody is shut in; its press is not told.
constexpr uint64_t kNoButtons = 1ull << 32;
bool joined(const char* const* buttons, uint32_t count, char* out, size_t room) {
    size_t n = 0;
    *out = '\0';
    if (count > 5 || (count && !buttons)) return false;
    for (uint32_t i = 0; i < count; i++) {
        if (!fits(buttons[i])) return false;
        n += static_cast<size_t>(snprintf(out + n, room - n, "%s%.63s", i ? "\n" : "", buttons[i]));
    }
    return true;
}
VISE_CALL Status page_show(void*, const char* heading, const char* body, const char* const* buttons, uint32_t count, uint32_t priority, uint32_t background, uint64_t* out) {
    char all[5 * 64 + 1];
    ON_THREAD(out && fits(heading) && fits(body, true) && priority <= 255 && background <= 6 && joined(buttons, count, all, sizeof all));
    const int id = hud_page(heading, body && *body ? body : " ", count ? all : nullptr);
    return *out = id ? static_cast<uint64_t>(id) | (count ? 0 : kNoButtons) : 0, id ? VISE_OK : VISE_ERR_OUT_OF_MEMORY;
}
VISE_CALL Status page_close(void*, uint64_t page) { ON_THREAD(page); return found(hud_page_close(static_cast<int>(page))); }
VISE_CALL Status page_update(void*, uint64_t page, const char* heading, const char* body) {
    ON_THREAD(page && fits(heading, true) && fits(body, true));
    return found(hud_page_change(static_cast<int>(page), heading && *heading ? heading : nullptr, body && *body ? body : " ", nullptr));
}
VISE_CALL Status page_update_buttons(void*, uint64_t page, const char* heading, const char* body, const char* const* buttons, uint32_t count) {
    char all[5 * 64 + 1];
    ON_THREAD(page && fits(heading, true) && fits(body, true) && joined(buttons, count, all, sizeof all));
    return found(hud_page_change(static_cast<int>(page), heading && *heading ? heading : nullptr, body && *body ? body : " ", count ? all : "Back"));
}
VISE_CALL Status page_poll(void*, uint64_t page, int32_t* out) {
    if (!page || !out) return VISE_ERR_INVALID_ARG;
    const int slot = hud_page_pressed(static_cast<int>(page));
    return *out = slot > 0 && !(page & kNoButtons) ? slot : 0, found(slot >= 0);
}

VISE_CALL Status pause_add(void*, const char* label, uint32_t* out) {
    ON_THREAD(out && fits(label));
    return given(pause_row_add(label, label, nullptr, nullptr), out);
}
VISE_CALL Status pause_remove(void*, uint32_t id) { ON_THREAD(id); return found(pause_row_remove(static_cast<int>(id))); }

// Settings: a section is a tab of the common page with one section in it
VISE_CALL Status section_add(void*, const char* name, uint32_t* out) {
    ON_THREAD(out && fits(name));
    const int tab = set_tab(0, name);
    if (tab && !set_section(tab, name)) return set_remove(tab), given(0, out);
    return given(tab, out);
}
VISE_CALL Status setting_add(void*, uint32_t section, const char* label, int32_t kind, int32_t value, uint32_t* out) {
    ON_THREAD(out && section && fits(label));
    SetRow row = {};
    row.kind = SetKind::Switch, row.value = value;
    return kind ? VISE_ERR_NOT_SUPPORTED : given(set_row(static_cast<int>(section) + 1, label, nullptr, row), out, VISE_ERR_NOT_FOUND);
}
VISE_CALL Status switch_add(void* ctx, uint32_t section, const char* label, uint32_t* out) { return setting_add(ctx, section, label, 0, 0, out); }
VISE_CALL Status setting_remove(void*, uint32_t id) { ON_THREAD(id); return found(set_remove(static_cast<int>(id))); }
VISE_CALL Status setting_poll(void*, uint32_t id, int32_t* value, float* real, int32_t* changed) {
    ON_THREAD(id && changed);
    const SetRow* const r = set_row_at(static_cast<int>(id));
    if (r && value) *value = r->value;
    if (r && real) *real = r->real;
    return *changed = set_changed(static_cast<int>(id)), found(r);
}
VISE_CALL Status switch_poll(void* ctx, uint32_t id, int32_t* value, int32_t* changed) { return value ? setting_poll(ctx, id, value, nullptr, changed) : VISE_ERR_INVALID_ARG; }
VISE_CALL Status page_create(void*, const char* title, uint32_t* out) { ON_THREAD(out && fits(title)); return given(set_page(title), out); }
VISE_CALL Status tab_add(void*, uint32_t page, const char* label, uint32_t* out) { ON_THREAD(out && page && fits(label)); return given(set_tab(static_cast<int>(page), label), out, VISE_ERR_NOT_FOUND); }
VISE_CALL Status tab_section_add(void*, uint32_t tab, const char* label, uint32_t* out) { ON_THREAD(out && tab && fits(label)); return given(set_section(static_cast<int>(tab), label), out, VISE_ERR_NOT_FOUND); }
VISE_CALL Status row_add(void*, uint32_t section, const vise_gameui_settings_row_desc_v1* d, uint32_t* out) {
    ON_THREAD(out && section && d && d->size >= sizeof *d && d->kind <= VISE_SETTINGS_ROW_ACTION && !d->flags && fits(d->label) && fits(d->help, true) && number(d->float_value) && number(d->float_min) && number(d->float_max) && number(d->float_step) && number(d->float_default));
    SetRow row = {};
    row.kind = static_cast<SetKind>(d->kind), row.value = d->int_value, row.standard = d->int_default;
    if (row.kind == SetKind::Number) row.min = d->int_min, row.max = d->int_max, row.step = d->int_step > 0 ? d->int_step : 1;
    if (row.kind == SetKind::Real) row.real = d->float_value, row.real_min = d->float_min, row.real_max = d->float_max, row.real_step = d->float_step > 0 ? d->float_step : 0.1f, row.real_standard = d->float_default;
    if (row.min > row.max || row.real_min > row.real_max) return VISE_ERR_INVALID_ARG;
    if (row.kind == SetKind::List) {
        if (!d->options || !d->option_count || d->option_count > 128) return VISE_ERR_INVALID_ARG;
        std::string all;
        for (uint32_t i = 0; i < d->option_count; i++) {
            if (!fits(d->options[i], true)) return VISE_ERR_INVALID_ARG;
            all += i ? "\n" : "", all += d->options[i] ? d->options[i] : "";
        }
        row.max = static_cast<int>(d->option_count) - 1, row.options = keep_text(all.c_str());
    }
    const int id = set_row(static_cast<int>(section), d->label, d->help, row);
    if (!id) free(row.options);
    return given(id, out, VISE_ERR_NOT_FOUND);
}
VISE_CALL Status row_set_int(void*, uint32_t id, int32_t v) { ON_THREAD(id); SetRow* const r = set_row_at(static_cast<int>(id)); return r ? set_put(r, v, r->real), VISE_OK : VISE_ERR_NOT_FOUND; }
VISE_CALL Status row_set_float(void*, uint32_t id, float v) { ON_THREAD(id && number(v)); SetRow* const r = set_row_at(static_cast<int>(id)); return r ? set_put(r, r->value, v), VISE_OK : VISE_ERR_NOT_FOUND; }
VISE_CALL Status row_set_range(void*, uint32_t id, int32_t min, int32_t max, int32_t step, float real_min, float real_max, float real_step) {
    ON_THREAD(id && min <= max && real_min <= real_max && number(real_step));
    SetRow* const r = set_row_at(static_cast<int>(id));
    if (!r) return VISE_ERR_NOT_FOUND;
    if (r->kind == SetKind::Number) r->min = min, r->max = max, r->step = step > 0 ? step : 1;
    else if (r->kind == SetKind::Real) r->real_min = real_min, r->real_max = real_max, r->real_step = real_step > 0 ? real_step : 0.1f;
    else return VISE_ERR_INVALID_ARG;
    return set_put(r, r->value, r->real), VISE_OK;
}
VISE_CALL Status row_help(void*, uint32_t id, const char* help) { ON_THREAD(id && fits(help, true)); return found(set_help(static_cast<int>(id), help)); }
VISE_CALL Status page_open(void*, uint32_t page) { ON_THREAD(page); return found(set_open(static_cast<int>(page))); }
VISE_CALL Status page_is_open(void*, uint32_t page, int32_t* out) { ON_THREAD(page && out); return *out = set_shown() == static_cast<int>(page), VISE_OK; }
VISE_CALL Status page_focus(void*, uint32_t page, uint32_t* out) { ON_THREAD(page && out); return *out = set_shown() == static_cast<int>(page) ? static_cast<uint32_t>(set_focus()) : 0, VISE_OK; }
VISE_CALL Status page_tab(void*, uint32_t page, uint32_t tab) { ON_THREAD(page && tab); return set_shown() != static_cast<int>(page) ? VISE_ERR_UNAVAILABLE : found(set_open(static_cast<int>(tab))); }

VISE_CALL Status station_tile(void*, uint32_t station, uint64_t picture) {
    static const auto icon = vicehook_fn<int, uint32_t, uint64_t>("radioStationIcon");
    ON_THREAD(station && picture);
    const uint64_t key = icon_of(picture);
    return !key ? VISE_ERR_OUT_OF_MEMORY : found(icon(station, key));
}
VISE_CALL Status station_add(void* ctx, const char* label, uint64_t picture, uint32_t* out) {
    static const auto add = vicehook_fn<uint32_t, const char*, const char*, const wchar_t*>("radioStationAdd");
    ON_THREAD(out && fits(label));
    const Status s = given(static_cast<int>(add(label, label, nullptr)), out, VISE_ERR_NOT_SUPPORTED);
    if (s == VISE_OK && picture) station_tile(ctx, *out, picture);
    return s;
}
VISE_CALL Status station_remove(void*, uint32_t station) { static const auto remove = vicehook_fn<int, uint32_t>("radioStationRemove"); ON_THREAD(station); return found(remove(station)); }

// The phone. A tile shows from the next time the phone opens, with a name of its own; its launches come as the event phone_select.
struct App { uint32_t id, label, opened; };
App g_apps[kPhoneApps];
App* app_of(uint32_t id) {
    for (App& a : g_apps)
        if (id && a.id == id) return &a;
    return nullptr;
}
void selected(const char*, const char* json, void*) {
    uint32_t id = 0;
    const char* const focused = strstr(json, "\"focused\":");
    if (!focused || !strstr(json, "\"home\":true") || sscanf(focused + 10, "%u", &id) != 1) return;
    if (App* const a = app_of(id)) a->opened++;
}
int phone_is_open() { static const auto open = vicehook_fn<int>("phoneScreenOpen"); return open(); }
VISE_CALL Status phone_open_now(void*, int32_t* out) { if (!out) return VISE_ERR_INVALID_ARG; return *out = phone_is_open(), VISE_OK; }
VISE_CALL Status app_add(void*, const char* name, const char* label, uint64_t picture, uint32_t* out) {
    static const auto add = vicehook_fn<int, uint32_t, uint64_t>("phoneAppAdd");
    static const auto listen = vicehook_fn<int, void*, const char*, void*, void*>("eventSubscribe");
    static int listening;
    ON_THREAD(out && fits(name) && fits(label, true) && picture);
    *out = 0;
    const uint32_t id = label_hash(name), text = label_hash((std::string(name) + "_vise_app").c_str());
    App* to = app_of(id);
    for (App& a : g_apps)
        if (!to && !a.id) to = &a;
    const uint64_t icon = icon_of(picture);
    if (!to || !icon || !add(id, icon)) return VISE_ERR_OUT_OF_MEMORY;
    if (!listening) listening = listen(nullptr, "phone_select", reinterpret_cast<void*>(&Ms<&selected>::call), nullptr);
    *to = {id, text, 0};
    if (label_set(text, label && *label ? label : name, true)) phone_app_label(id, text);
    return *out = id, phone_is_open() ? VISE_OK : VISE_ERR_UNAVAILABLE; // the id counts, the tile comes with the next opening
}
VISE_CALL Status app_remove(void*, uint32_t id) {
    static const auto remove = vicehook_fn<int, uint32_t>("phoneAppRemove");
    ON_THREAD(id);
    App* const a = app_of(id);
    if (a) remove(id), label_clear(a->label), *a = {};
    return found(a);
}
VISE_CALL Status app_poll(void*, uint32_t id, uint32_t* out) {
    ON_THREAD(out);
    *out = 0;
    for (App& a : g_apps)
        if (a.id && a.opened && (!id || a.id == id)) return a.opened--, *out = a.id, VISE_OK;
    return found(!id || app_of(id));
}
VISE_CALL Status app_dot(void*, uint32_t id, int32_t on) { static const auto badge = vicehook_fn<int, uint32_t, int>("phoneAppBadge"); ON_THREAD(id); return found(app_of(id) && badge(id, on != 0)); }
float g_screen[4];
VISE_CALL Status screen_rect_set(void*, float x, float y, float w, float h) {
    if (!number(x) || !number(y) || !number(w) || !number(h) || w <= 0 || h <= 0) return VISE_ERR_INVALID_ARG;
    return g_screen[0] = x, g_screen[1] = y, g_screen[2] = w, g_screen[3] = h, VISE_OK;
}
VISE_CALL Status screen_rect(void*, float* x, float* y, float* w, float* h) { // where the phone stands on the screen is not known here, only what a script has said
    if (!x || !y || !w || !h) return VISE_ERR_INVALID_ARG;
    return *x = g_screen[0], *y = g_screen[1], *w = g_screen[2], *h = g_screen[3], g_screen[2] > 0 ? VISE_OK : VISE_ERR_UNAVAILABLE;
}

// Texts under a label. The words of text_key are counted, so that two who want the same ones share them.
struct Shared { uint32_t label, holds; };
constexpr int kShared = 512;
Shared g_shared[kShared];
uint32_t g_set[kShared]; // the labels of text_set and text_override
bool set_here(uint32_t label, bool add) {
    for (uint32_t& s : g_set)
        if (s == label) return true;
    for (uint32_t& s : g_set)
        if (add && !s) return s = label, true;
    return false;
}
VISE_CALL Status text_key(void*, const char* text, uint32_t* out) {
    ON_THREAD(out && fits(text));
    const uint32_t label = label_hash((std::string("vise:") + text).c_str());
    Shared* to = nullptr;
    for (Shared& s : g_shared) if (s.label == label) to = &s;
    for (Shared& s : g_shared) if (!to && !s.label) to = &s;
    if (!to || (!to->holds && !label_set(label, text))) return *out = 0, VISE_ERR_OUT_OF_MEMORY;
    return to->label = label, to->holds++, *out = label, VISE_OK;
}
VISE_CALL Status text_key_release(void*, uint32_t label) {
    ON_THREAD(label);
    for (Shared& s : g_shared) {
        if (s.label != label) continue;
        if (!--s.holds) label_clear(label), s = {};
        return VISE_OK;
    }
    return VISE_ERR_NOT_FOUND;
}
VISE_CALL Status text_override(void*, uint32_t label, const char* text) {
    ON_THREAD(label && fits(text));
    return set_here(label, true) && label_set(label, text) ? VISE_OK : VISE_ERR_OUT_OF_MEMORY;
}
VISE_CALL Status text_set(void* ctx, uint32_t label, const char* text) {
    ON_THREAD(label && fits(text));
    const char* const theirs = set_here(label, false) ? nullptr : game_label(label);
    return theirs && *theirs ? VISE_ERR_INVALID_ARG : text_override(ctx, label, text);
}
VISE_CALL Status text_clear(void*, uint32_t label) {
    ON_THREAD(label);
    for (uint32_t& s : g_set)
        if (s == label) return label_clear(label), s = 0, VISE_OK;
    return VISE_ERR_NOT_FOUND;
}

VISE_CALL Status mission_flag(void*, int32_t* out) {
    ON_THREAD(out);
    uint8_t now = 0;
    const bool known = places_mission(&now);
    return *out = now != 0, known ? VISE_OK : VISE_ERR_NOT_SUPPORTED;
}
VISE_CALL Status sprite_budget(void*, vise_gameui_sprite_budget_v1* out) {
    if (!out || out->size < sizeof *out) return VISE_ERR_INVALID_ARG;
    return *out = {sizeof *out, static_cast<uint32_t>(host_ms() / 16), 0, 0, 400, 360, 0}, VISE_OK;
}
// Data of scripts inside the story's saves: never here, a save stays as the game wrote it.
Status no_saves() {
    static bool told;
    if (!told) told = true, logf("refused: data of a script in the story's saves");
    return VISE_ERR_UNAVAILABLE;
}
VISE_CALL Status save_get(void*, const char*, uint64_t* generation, char*, uint32_t, uint32_t* size, int32_t* present) {
    if (generation) *generation = 0;
    if (size) *size = 0;
    if (present) *present = 0;
    return no_saves();
}
VISE_CALL Status save_set(void*, const char*, uint64_t, const char*, uint32_t) { return no_saves(); }
VISE_CALL Status save_reset(void*, uint64_t* generation) { if (generation) *generation = 0; return no_saves(); }

VISE_CALL Status not_here() { return VISE_ERR_NOT_SUPPORTED; } // for every signature: the caller cleans up after itself

vise_gameui_api_v1 make() {
    vise_gameui_api_v1 t;
    memset(&t, 0, sizeof t);
    void** const first = reinterpret_cast<void**>(&t.status);
    for (void** p = first; p < reinterpret_cast<void**>(&t + 1); p++) *p = reinterpret_cast<void*>(&not_here);
    static int owner;
    t.size = sizeof t, t.version = VISE_GAMEUI_API_VERSION, t.available = 1, t.ctx = &owner;
    t.status = status, t.notice_show = notice_show, t.notice_cancel = notice_cancel, t.hud_show = hud_show, t.hud_poll = hud_poll;
    t.prompt_show = prompt_show, t.prompt_show_for = prompt_show_for, t.prompt_pressed = prompt_pressed, t.prompt_shown = prompt_shown, t.prompt_hide = prompt_hide;
    t.group_show = group_show, t.group_poll = group_poll, t.group_close = group_close;
    t.page_show = page_show, t.page_close = page_close, t.page_update = page_update, t.page_update_buttons = page_update_buttons, t.page_poll = page_poll;
    t.pause_row_add = pause_add, t.pause_row_remove = pause_remove;
    t.settings_section_add = section_add, t.settings_section_remove = setting_remove, t.settings_row_add = switch_add, t.settings_row_add_ex = setting_add, t.settings_row_remove = setting_remove, t.settings_row_poll = switch_poll;
    t.settings_page_create = page_create, t.settings_page_destroy = setting_remove, t.settings_page_tab_add = tab_add, t.settings_page_section_add = tab_section_add, t.settings_page_row_add = row_add;
    t.settings_page_row_set_int = row_set_int, t.settings_page_row_set_float = row_set_float, t.settings_page_row_set_range = row_set_range, t.settings_page_row_poll = setting_poll, t.settings_page_row_set_help = row_help;
    t.settings_page_open = page_open, t.settings_page_is_open = page_is_open, t.settings_page_get_focused_row = page_focus, t.settings_page_select_tab = page_tab;
    t.radio_station_add = station_add, t.radio_station_remove = station_remove, t.radio_tile_set = station_tile;
    t.picture_load = picture_load, t.picture_rgba = picture_rgba, t.picture_release = picture_release, t.picture_key = picture_key, t.picture_source = picture_source;
    t.phone_is_open = phone_open_now, t.phone_app_add = app_add, t.phone_app_remove = app_remove, t.phone_app_poll = app_poll, t.phone_app_dot = app_dot, t.phone_screen_rect = screen_rect, t.phone_set_screen_rect = screen_rect_set;
    t.text_key = text_key, t.text_key_release = text_key_release, t.text_set = text_set, t.text_override = text_override, t.text_clear = text_clear;
    t.mission_flag_get = mission_flag, t.sprite_budget = sprite_budget, t.save_data_get = save_get, t.save_data_set = save_set, t.save_data_reset = save_reset;
    return t;
}
}

const vise_gameui_api_v1* vise_gameui_table() {
    static vise_gameui_api_v1 table;
    if (!table.size) table = make();
    return &table;
}
int vise_give_table(void* out, uint32_t room, const void* table, uint32_t size) {
    if (!out || room < sizeof(uint32_t)) return 0;
    const uint32_t n = room < size ? room : size;
    return memcpy(out, table, n), memcpy(out, &n, sizeof n), 1;
}

}
}
