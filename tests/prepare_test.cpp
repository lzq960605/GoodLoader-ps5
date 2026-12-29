// The loader's preparation of a PC mod's streamed files (payload/prepare.cpp and convert/): what is made, kept, made again, refused and said. From the project's folder:
// xcrun clang++ -std=c++17 -Wall -Wextra -O1 -fsanitize=undefined -fno-sanitize-recover=all -o /tmp/prepare_test tests/prepare_test.cpp payload/prepare.cpp payload/convert/*.cpp && /tmp/prepare_test
#include <sys/stat.h>
#include <unistd.h>

#include <fstream>
#include <iostream>
#include <sstream>

#include "../payload/convert/find.h"
#include "../payload/prepare.h"
#include "pc_model.h"

static std::vector<std::string> g_said, g_noticed;
static std::string g_off;
static const PrepareHooks kHooks = {[](const char* mod, const char* text) { g_said.push_back(std::string("[") + mod + "] " + text); }, [](const char* text) { g_noticed.push_back(text); }, [](const char* entry) { return static_cast<int>(g_off == entry); }};
static int g_checks, g_bad;
#define CHECK(what) check(what, #what, __LINE__)
static void check(bool good, const char* text, int line) {
    g_checks++;
    if (!good) g_bad++, fprintf(stderr, "line %d: %s\n", line, text);
}
static bool said(const char* part) {
    for (const std::string& s : g_said) if (s.find(part) != std::string::npos) return true;
    return false;
}
static void put(const std::string& path, const Bytes& file) {
    for (size_t at = 1; (at = path.find('/', at)) != std::string::npos; at++) mkdir(path.substr(0, at).c_str(), 0777);
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
}
static bool there(const std::string& path) { return !access(path.c_str(), F_OK); }
static time_t made_at(const std::string& path) { struct stat st; return stat(path.c_str(), &st) ? 0 : st.st_ino; }

static const char* const kRoots[] = {"m/asi", "m/dll"};
static void forget() { g_said.clear(), g_noticed.clear(); }
static PrepareState work() { // the loader looks every few seconds; a look after a change only waits
    PrepareState s = prepare_look(kRoots, 2, 1);
    return s == PREPARE_WAIT ? prepare_look(kRoots, 2, 1) : s;
}
static std::string folder(int n) {
    int over = -1;
    const char* const at = prepare_folder(n, &over);
    return at ? at : "";
}

int main() {
    char home[] = "/tmp/prepare_test.XXXXXX";
    if (!mkdtemp(home) || chdir(home)) return 1;
    const Bytes model = pc_file(pc_drawable({}), 0xB1), textures = pc_file(pc_textures(3), 0x03);
    put("m/asi/Lights/mods/stream/a/light.zdr", model), put("m/asi/Lights/mods/stream/deep/Pictures.ZTD", textures), put("m/dll/Other/stream/ball.zdr", model);
    prepare_begin(&kHooks, "store");
    CHECK(work() == PREPARE_READY && g_noticed.empty()); // quick work is no notice
    CHECK(said("[Lights] models: 2 files of the PC made fit for the PS5") && said("[Other] models: 1 file of the PC made"));
    const std::string one = folder(0), two = folder(1);
    CHECK(!one.empty() && !two.empty() && folder(2).empty() && there(one + "/light.pdr") && there(one + "/Pictures.ptd") && there(two + "/ball.pdr"));
    CHECK(prepare_refused("m/asi/Lights/mods/stream/a/light.zdr") == PREPARE_REPLACED && prepare_refused("m/asi/Lights/mods/stream/deep/Pictures.ZTD") == PREPARE_REPLACED && prepare_refused("m/asi/x") == PREPARE_USE);
    {
        std::ifstream f(one + "/light.pdr", std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(f)), {});
        uint32_t head[4];
        memcpy(head, text.data(), sizeof head);
        const rules::Seen s = rules::look(Bytes(text.begin() + 16, text.end()), head[2], head[3]);
        CHECK(!memcmp(head, "RSC8", 4) && head[1] == 0x1FB1 && s.broken.empty() && s.meshes.size() == 2);
    }

    // another start: nothing is made again; a changed, a new and a removed file: only what has to be
    const time_t was = made_at(one + "/light.pdr"), pictures = made_at(one + "/Pictures.ptd");
    forget(), prepare_begin(&kHooks, "store");
    CHECK(work() == PREPARE_READY && g_noticed.empty() && said("[Lights] models: 2 files of the PC are ready for the PS5, 0 left out") && !said("made fit") && made_at(one + "/light.pdr") == was);
    CHECK(prepare_look(kRoots, 2, 1) == PREPARE_SAME);
    put("m/asi/Lights/mods/stream/a/light.zdr", pc_file(pc_drawable({24, 24, 1, 0}), 0xB1)), put("m/asi/Lights/mods/stream/a/late.zdr", model), unlink("m/dll/Other/stream/ball.zdr");
    forget();
    CHECK(work() == PREPARE_READY && said("[Lights] models: 2 files of the PC made fit") && made_at(one + "/light.pdr") != was && made_at(one + "/Pictures.ptd") == pictures && there(one + "/late.pdr"));
    CHECK(folder(0) == one && folder(1).empty() && !there(two));
    unlink("m/asi/Lights/mods/stream/a/late.zdr"), forget();
    CHECK(work() == PREPARE_READY && !there(one + "/late.pdr") && there(one + "/light.pdr") && !said("made fit"));

    // what cannot be: the reason, and the others go on
    Bytes cut = model, tree = pc_file(pc_drawable({}), 0x06), older = pc_file(pc_drawable({}), 0xB0), tiles = pc_file(pc_textures(1, 9), 0x03), packed = model;
    cut.resize(cut.size() - 100), packed[5] = 0;
    put("m/asi/Bad/cut.zdr", cut), put("m/asi/Bad/tree.zbdr", tree), put("m/asi/Bad/older.zdr", older), put("m/asi/Bad/tiles.ztd", tiles), put("m/asi/Bad/packed.zdr", packed), put("m/asi/Bad/good.zdr", model);
    put("m/asi/Bad/text.zdr", Bytes(100, 'x')), put("m/asi/Bad/map.zmap", pc_file(pc_drawable({}), 0x03));
    forget();
    CHECK(work() == PREPARE_READY && g_noticed.empty() && said("[Bad] models: 1 file of the PC made fit") && said(", 5 left out"));
    CHECK(said("cut.zdr is left out: it cannot be read, or is not complete") && said("tree.zbdr is left out: a tree for ray tracing") && said("older.zdr is left out: it is made for another version") && said("tiles.ztd is left out: a texture in tiles") && said("packed.zdr is left out: it is compressed"));
    CHECK(prepare_refused("m/asi/Bad/cut.zdr") == PREPARE_REFUSED && prepare_refused("m/asi/Bad/good.zdr") == PREPARE_REPLACED && prepare_refused("m/asi/Bad/text.zdr") == PREPARE_USE && prepare_refused("m/asi/Bad/map.zmap") == PREPARE_USE);
    forget(), prepare_begin(&kHooks, "store");
    CHECK(work() == PREPARE_READY && said("[Bad] models: 1 files of the PC are ready for the PS5, 5 left out") && prepare_refused("m/asi/Bad/cut.zdr") == PREPARE_REFUSED);

    // a file that is new when the game opens: said, and the good ones stay; then the notice comes although the work is short
    put("m/asi/Lights/mods/stream/a/late.zdr", model), forget();
    CHECK(prepare_look(kRoots, 2, 0) == PREPARE_MISSING && prepare_refused("m/asi/Lights/mods/stream/a/late.zdr") == PREPARE_REFUSED && prepare_refused("m/asi/Lights/mods/stream/a/light.zdr") == PREPARE_REPLACED);
    CHECK(work() == PREPARE_READY && g_noticed.size() == 2 && g_noticed[1] == "Mods ready. You can open the game now." && prepare_refused("m/asi/Lights/mods/stream/a/late.zdr") == PREPARE_REPLACED);
    CHECK(prepare_look(kRoots, 2, 0) == PREPARE_SAME);

    // switched off: its files are not looked at; a damaged store is made anew
    g_off = "Lights", forget(), CHECK(work() == PREPARE_READY && !there(one + "/light.pdr"));
    g_off.clear(), CHECK(work() == PREPARE_READY && there(one + "/light.pdr"));
    put(one + "/light.pdr", Bytes(5, 'x')), put(one + "/stale.pdr", model), forget(), prepare_begin(&kHooks, "store");
    CHECK(work() == PREPARE_READY && said("[Lights] models: 1 file of the PC made fit") && !there(one + "/stale.pdr"));
    // the same name twice in one mod: one file, of the later one
    put("m/dll/Twice/a/x.zdr", model), put("m/dll/Twice/b/X.zdr", cut), forget();
    CHECK(work() == PREPARE_READY && said("[Twice] models: "));

    fprintf(stderr, "%d checks, %d wrong\n", g_checks, g_bad);
    return g_bad != 0;
}
