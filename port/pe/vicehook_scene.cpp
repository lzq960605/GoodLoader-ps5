#include "../../host/core/scenes.h"
#include "../../host/core/spawn.h"
#include "vicehook.h"

namespace vp {
namespace pe {
namespace {

// An animation scene is a script object. The game throws it away within a second unless something holds it, and moves it about while it is held.
constexpr int kMostScenes = 16;
struct Scene { int id; ScriptHold hold; uint64_t about; uint8_t request[0x40]; };
Scene g_scenes[kMostScenes];
int g_last_id;

Scene* find(int id) {
    for (Scene& s : g_scenes)
        if (id && s.id == id && tick_thread()) return &s;
    return nullptr;
}
bool run(const Scene* s, SceneDo what, const uint64_t* args, int count, uint64_t result[2]) {
    const uint64_t object = s ? script_held(s->hold) : 0;
    return object && *reinterpret_cast<const uint64_t*>(object) == s->about && scene_do(object, what, args, count, result);
}
bool yes(const Scene* s, SceneDo what) {
    const uint64_t none = 0;
    uint64_t r[2];
    return run(s, what, &none, 1, r) && static_cast<uint8_t>(r[0]);
}
void let_go(Scene* s) { script_drop(&s->hold), *s = {}; }

int make(uint32_t scene, const float* origin) {
    constexpr uint64_t kMake = 0x6E60C14FB1196778ull;
    if (!tick_thread()) return 0;
    for (int i = 0; origin && i < 4; i++)
        if (!number(origin[i])) return 0;
    Scene* s = nullptr;
    for (Scene& each : g_scenes)
        if (!s && !each.id) s = &each;
    if (!s) return logf("animSceneMake: %d scenes are held already", kMostScenes), 0;
    const uint64_t object = ask(kMake, scene, 0, 0, 0, 1)[0];
    if (!script_hold(object, &s->hold)) return logf("animSceneMake: the game made no scene for 0x%08X", scene), 0;
    s->id = ++g_last_id, s->about = *reinterpret_cast<const uint64_t*>(object);
    if (!run(s, SceneDo::Handle, nullptr, 0, nullptr)) return let_go(s), logf("animSceneMake: what the game made is no scene"), 0;
    if (origin) {
        const float at[8] = {origin[0], origin[1], origin[2], 0.f, 0.f, 0.f, origin[3], 0.f};
        uint64_t args[5] = {0, 0, 0, 0, 2};  // the last one is what the game's own scripts give
        memcpy(args, at, sizeof at);
        run(s, SceneDo::Place, args, 5, nullptr);
    }
    return s->id;
}
int release(int id) {
    Scene* const s = find(id);
    return s ? let_go(s), 1 : 0;
}
int bind(int id, uint32_t entry, WorldRef who) {
    const uint64_t args[4] = {entry, who.a, who.b, 0};
    uint64_t r[2];
    return run(find(id), SceneDo::Bind, args, 4, r) && !static_cast<uint8_t>(r[0]);  // 0 when it took
}
int start(int id) { return run(find(id), SceneDo::Start, nullptr, 0, nullptr); }
int enter(int id, WorldRef ped, uint32_t entry) {
    constexpr uint64_t kEnter = 0xF9BD99BB3DCD64FDull;
    constexpr float kItsOwn = -1.f;
    struct Request { uint64_t head, handle[2]; uint32_t entry; float speed; uint64_t flags; uint32_t ms; float rest[3]; };
    static_assert(sizeof(Request) == 0x38 && sizeof(Request) <= sizeof(Scene::request), "what the enter native reads");
    Scene* const s = find(id);
    Request q = {0, {}, entry, kItsOwn, 9, 20000, {kItsOwn, kItsOwn, kItsOwn}};
    if (!entity_there(ped) || !run(s, SceneDo::Handle, nullptr, 0, q.handle)) return 0;
    memcpy(s->request, &q, sizeof q);
    return ask(kEnter, ped.a, ped.b, &s->request)[0] != 0;
}
int state(int id, uint32_t* out) {
    const Scene* const s = find(id);
    uint64_t now[2];
    if (out) *out = 0;
    if (!run(s, SceneDo::State, nullptr, 0, now)) return -1;
    if (out) *out = static_cast<uint32_t>(now[0]);
    const bool plays = yes(s, SceneDo::Playing);  // while it plays the game says no to "started"
    return (yes(s, SceneDo::Loaded) ? 1 : 0) | (plays || yes(s, SceneDo::Started) ? 2 : 0) | (plays ? 4 : 0);
}

enum Kind { kBool = 1, kInt, kFloat, kHash };
int set(int id, uint32_t name, int kind, double value) {
    const float f = static_cast<float>(value);
    uint64_t args[4] = {name, 0, 0, 0};
    if (!number(value) || (kind == kFloat && !number(f))) return 0;
    switch (kind) {
    case kBool: args[1] = value != 0.; return run(find(id), SceneDo::SetBool, args, 3, nullptr);
    case kInt: args[1] = static_cast<uint32_t>(static_cast<int32_t>(value)); return run(find(id), SceneDo::SetInt, args, 3, nullptr);
    case kHash: args[1] = static_cast<uint32_t>(static_cast<int64_t>(value)); return run(find(id), SceneDo::SetHash, args, 3, nullptr);
    case kFloat: args[1] = cell(f); return run(find(id), SceneDo::SetFloat, args, 4, nullptr);
    }
    return 0;
}
int get(int id, uint32_t name, int kind, double* out) {
    const uint64_t arg = name;
    uint64_t r[2];
    if (!out) return 0;
    *out = 0;
    if (kind < kBool || kind > kHash) return 0;
    const SceneDo what = kind == kBool ? SceneDo::GetBool : kind == kInt ? SceneDo::GetInt : kind == kHash ? SceneDo::GetHash : SceneDo::GetFloat;
    if (!run(find(id), what, &arg, 1, r)) return 0;
    float f;
    memcpy(&f, r, sizeof f);
    *out = kind == kBool ? static_cast<uint8_t>(r[0]) != 0 : kind == kInt ? static_cast<int32_t>(r[0]) : kind == kHash ? static_cast<uint32_t>(r[0]) : static_cast<double>(f);
    return 1;
}
int list(int* out, int cap) {
    int n = 0;
    if (cap < 0 || (cap && !out)) return -1;
    for (const Scene& s : g_scenes) {
        if (!s.id) continue;
        if (n < cap) out[n] = s.id;
        n++;
    }
    return n;
}

const Row kRows[] = {
    VP_ROW_AS("animSceneMake", make), VP_ROW_AS("animSceneRelease", release), VP_ROW_AS("animSceneBind", bind), VP_ROW_AS("animSceneStart", start),
    VP_ROW_AS("animSceneEnter", enter), VP_ROW_AS("animSceneState", state), VP_ROW_AS("animSceneSet", set), VP_ROW_AS("animSceneGet", get),
    VP_ROW_AS("animSceneList", list),
};
}

const Family kSceneFamily = {table_of(kRows), nullptr, nullptr};

}
}
