// The converter of PC models and textures (payload/convert/): self-made files of every kind and many sizes, the PS5's rules, the same model as before, broken files. From the project's folder:
// xcrun clang++ -std=c++17 -Wall -Wextra -O1 -fsanitize=undefined -fno-sanitize-recover=all -o /tmp/models_test tests/models_test.cpp payload/convert/*.cpp && /tmp/models_test
// With GOODLOADER_PS5=<folder with streamed files of the PS5 game (RSC8 head and body)> their texture dictionaries are turned into the PC's form and back, too.
#include <dirent.h>

#include <random>

#include "pc_model.h"

using namespace convert;

static int g_checks, g_bad;
#define CHECK(what) check(what, #what, __LINE__, g_case)
static std::string g_case;
static bool check(bool good, const char* text, int line, const std::string& of) {
    g_checks++;
    if (!good && g_bad++ < 20) fprintf(stderr, "line %d, %s: %s\n", line, of.c_str(), text);
    return good;
}
static uint32_t to(const Body& b, uint32_t at) { return b.follow(at); }

static void one(const char* name, const Raw& raw, uint32_t version) {
    g_case = std::string(name) + ", system " + std::to_string(raw.system.size()) + ", graphics " + std::to_string(raw.graphics.size());
    const Parts p = pc_parts(raw, version);
    const rules::Seen before = rules::look(p.body, p.system, p.graphics);
    Bytes body = p.body;
    Changed done;
    const Why why = model(body, p.system, p.graphics, &done);
    CHECK(std::none_of(before.broken.begin(), before.broken.end(), [](const std::string& s) { return s.find("two blocks") != std::string::npos; }));
    if (!CHECK(!why)) return void(fprintf(stderr, "  %s\n", why));
    const rules::Seen after = rules::look(body, done.sysinfo, done.gfxinfo);
    const std::string other = rules::differs(before, after);
    if (!CHECK(after.broken.empty())) fprintf(stderr, "  %s\n", after.broken[0].c_str());
    if (!CHECK(other.empty())) fprintf(stderr, "  %s\n", other.c_str());
    CHECK(version_of(done.sysinfo, done.gfxinfo) == version && done.textures == before.textures.size() && (done.meshes > 0) == std::any_of(before.meshes.begin(), before.meshes.end(), [](const rules::Mesh& m) { return m.list.reach > 28; }));
    /* what is no pointer to a texture, no list and no block map is as it was */
    const Body was(const_cast<Bytes&>(p.body), p.system, p.graphics), now(body, done.sysinfo, done.gfxinfo);
    std::map<uint32_t, uint32_t> moved;
    for (size_t i = 0; i < before.textures.size(); i++) moved[before.textures[i].at] = after.textures[i].at, moved[before.textures[i].at + 0x50] = after.textures[i].at + 0x60;
    std::vector<Object> chip = objects(was);
    uint32_t strange = 0;
    for (uint32_t at = 0; at + 8 <= was.size; at += 8) {
        const uint64_t a = was.get<uint64_t>(at), b = now.get<uint64_t>(at);
        if (a == b || at == 8 || (at >= to(was, 8) && at < to(was, 8) + 16)) continue;
        if (to(was, at) != kNone && moved.count(to(was, at)) && moved[to(was, at)] == to(now, at)) continue;
        bool known = false;
        for (const auto& t : before.textures) known = known || (at >= t.at && at < t.at + 0x70);
        for (const Object& o : chip) known = known || at == o.at + 8 || at == o.at + 0x18;
        for (const Object& o : chip) known = known || (at >= 8 && was.get<uint64_t>(at - 8) == (uint64_t{0x50000000} | o.at)); /* the record of a list */
        strange += !known;
    }
    CHECK(!strange);
    for (const auto& m : moved) for (uint32_t at = 0; at + 8 <= was.size; at += 8) if (to(now, at) == m.first) strange++;
    CHECK(!strange); /* nobody points at the old place */
    /* once is enough */
    Bytes again = body;
    Changed twice;
    CHECK(!model(again, done.sysinfo, done.gfxinfo, &twice) && again == body && !twice.meshes && !twice.textures && twice.sysinfo == done.sysinfo && twice.gfxinfo == done.gfxinfo);
}

static const char* refusal(Raw raw, uint32_t version) {
    Parts p = pc_parts(raw, version);
    Changed done;
    const Why why = model(p.body, p.system, p.graphics, &done);
    return why ? why : "";
}

/* the texture dictionaries of the PS5 as the PC has them: the view 0x10 earlier */
static int game_files(const char* folder) {
    int n = 0;
    DIR* const d = opendir(folder);
    while (const dirent* const e = d ? readdir(d) : nullptr) {
        const std::string path = std::string(folder) + "/" + e->d_name;
        FILE* const f = fopen(path.c_str(), "rb");
        uint32_t head[4] = {};
        const bool good = f && fread(head, 4, 4, f) == 4 && head[0] == 0x38435352 && version_of(head[2], head[3]) == 3;
        Bytes body(good ? size_t{head[2] & kSize} + (head[3] & kSize) : 0);
        const bool whole = good && fread(body.data(), 1, body.size(), f) == body.size();
        if (f) fclose(f);
        if (!whole) continue;
        const rules::Seen game = rules::look(body, head[2], head[3]);
        for (const auto& t : game.textures) memmove(&body[t.at + 0x50], &body[t.at + 0x60], 0x20), memset(&body[t.at + 0x70], 0, 0x10), store(&body[t.at + 0x28], uint64_t{0x50000000} + t.at + 0x50);
        Changed done;
        g_case = e->d_name;
        const Why why = model(body, head[2], head[3], &done);
        const rules::Seen after = rules::look(body, done.sysinfo, done.gfxinfo);
        CHECK(!why && after.broken.empty() && rules::differs(game, after).empty() && done.textures == game.textures.size()), n++;
    }
    if (d) closedir(d);
    return n;
}

int main() {
    /* sizes on both sides of a block of 64 KB, in either part */
    for (int high = 1; high < 60; high += 7) one("drawable", pc_drawable({40, high, 1, 1}), 0xB1);
    for (int levels = 1; levels <= 4; levels++) one("levels", pc_drawable({64, 30, levels, 2}), 0xB1);
    one("near", pc_drawable({9, 9, 1, 0, false}), 0xB1); /* nothing to change: every corner is near enough */
    one("without own textures", pc_drawable({40, 6, 1, 0, false}), 0xB1), one("rubbish", pc_drawable({40, 40, 3, 1, true, false, true}), 0xB1), one("twins", pc_drawable({40, 12, 2, 1, true, false, false, true}), 0xB1);
    one("large", pc_drawable({200, 200, 1, 1}), 0xB1);
    for (int n = 1; n < 40; n += 6) one("dictionary", pc_dictionary({40, 9, 2, 1}, n), 0xB1);
    for (int high = 3; high < 40; high += 9) one("fragment", pc_fragment({40, high, 1, 1, true, true}), 0x62), one("fragment without bones", pc_fragment({40, high, 1, 1}), 0x62);
    for (int n = 0; n < 900; n += 57) one("textures", pc_textures(n), 0x03);
    one("rows", pc_textures(3, 0), 0x03), one("particles", pc_textures(5, 0), 0x6A);
    /* sums on the edge: one more texture makes one more block */
    for (int n = 380; n < 400; n++) one("edge", pc_textures(n), 0x03);

    g_case = "refused";
    CHECK(!strcmp(refusal(pc_textures(2, 9), 0x03), "a texture in tiles the PS5 lays out in another way"));
    Raw pointed = pc_drawable({40, 40, 1, 0, false, false, true});
    const size_t old = std::search_n(pointed.graphics.begin(), pointed.graphics.end(), 100, 0xAB) - pointed.graphics.begin();
    store(&pointed.system[0x90], uint64_t{0x60000000} + old);
    CHECK(!strcmp(refusal(pointed, 0xB1), "there is something else between the mesh buffers")); /* the same old data, and somebody points at it */
    Parts cut = pc_parts(pc_drawable({}), 0xB1);
    Changed done;
    cut.body.pop_back();
    CHECK(model(cut.body, cut.system, cut.graphics, &done));

    /* any byte may be wrong: refused or converted, never a crash */
    std::mt19937 dice(6);
    const Parts kinds[] = {pc_parts(pc_drawable({12, 4, 2, 1, true, false, true}), 0xB1), pc_parts(pc_fragment({12, 4, 1, 1, true, true}), 0x62), pc_parts(pc_textures(4), 0x03), pc_parts(pc_dictionary({6, 3, 1, 1}, 2), 0xB1)};
    int refused = 0;
    for (int i = 0; i < 24000; i++) {
        const Parts& from = kinds[i % 4];
        Bytes body = from.body;
        const uint32_t system = from.system & kSize;
        for (int k = 1 + static_cast<int>(dice() % 4); k--;) {
            const size_t at = dice() % 3 ? dice() % system : dice() % body.size();
            if (dice() % 2) body[at] = static_cast<uint8_t>(dice());
            else if ((at & ~size_t{3}) + 4 <= body.size()) store(&body[at & ~size_t{3}], static_cast<uint32_t>(dice() % 2 ? dice() : 0x50000000 + dice() % (2 * system)));
        }
        refused += model(body, from.system, from.graphics, &done) != nullptr;
    }
    g_case = "dice", CHECK(refused > 1000 && refused < 23000);
    const char* const game = getenv("GOODLOADER_PS5");
    const int files = game ? game_files(game) : 0;
    fprintf(stderr, "%d checks, %d wrong%s\n", g_checks, g_bad, files ? (", " + std::to_string(files) + " files of the game").c_str() : "");
    return g_bad != 0;
}
