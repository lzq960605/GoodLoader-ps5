// Texts of ours in the game's tables, against the game's own way of looking (its lookup written down from the disassembly). From the project folder, with O a folder for the result:
// S=$(xcrun --show-sdk-path); /opt/homebrew/opt/llvm@18/bin/clang++ -arch x86_64 -isysroot $S --sysroot=$S -std=c++17 -O1 -g -fsanitize=undefined -fno-sanitize=function -fsanitize-trap=undefined -Wall -Wextra -Ihost/core -o $O/labels tests/labels.cpp && $O/labels
#include <stdio.h>

#include <map>
#include <random>
#include <string>
#include <vector>

#include "../host/core/labels.cpp"

static int g_bad, g_held;
#define CHECK(...) ((__VA_ARGS__) ? void() : void((g_bad++, printf("%d: %s\n", __LINE__, #__VA_ARGS__))))
static void take(uint64_t) { g_held++; }
static void release(uint64_t) { g_held--; }
using namespace vp;

// The game: entries of its own, tables as its files bring them (up to 7/8 full, or packed tighter), packs of tables, and the list it goes through from the last to the first.
struct GameEntry { const void* const* table; const char* text; };
static const void* const g_game_table[4] = {nullptr, nullptr, reinterpret_cast<const void*>(&give), nullptr};
struct File { uint32_t groups, unused; Group* group; std::vector<Group> room; std::map<uint32_t, std::string> texts; std::vector<GameEntry*> entries; };
struct Object { File* file; };
static std::vector<uint64_t> g_slots(3 * 64), g_list, g_packs(64);
static std::vector<uint8_t> g_used(8);
static std::vector<Pack*> g_pack_room(64);
static uint8_t g_store[0x200] __attribute__((aligned(16)));
template <class T> static void put_at(uint32_t o, T v) { memcpy(g_store + o, &v, sizeof v); }
static void publish() {
    put_at(kFirst, uint32_t{0x05000100}), put_at(kSlots, g_slots.data()), put_at(kStride, uint32_t{24}), put_at(kSlotCount, uint32_t{64}), put_at(kUsed, g_used.data());
    put_at(kPacks, g_packs.data()), put_at(kListed, static_cast<uint32_t>(g_list.size())), put_at(kList, g_list.data());
}
static File* make_file(const std::map<uint32_t, std::string>& texts, uint32_t groups) {
    File* const f = new File{groups, 0, nullptr, std::vector<Group>(groups), texts, {}};
    f->group = f->room.data();
    for (Group& g : f->room) memset(g.mark, kEmpty, sizeof g.mark);
    for (const auto& [label, text] : texts) {
        f->entries.push_back(new GameEntry{g_game_table, strdup(text.c_str())});
        for (uint32_t i = 0;; i++) {
            Group& g = f->room[((label >> 7) + i) & (groups - 1)];
            int free = 0;
            while (free < 16 && g.mark[free] != kEmpty) free++;
            if (free == 16) continue;
            g.mark[free] = label & 0x7F, g.cell[free] = {label, 0, reinterpret_cast<uint64_t>(f->entries.back())};
            break;
        }
    }
    return f;
}
static void load(uint32_t slot, File* f) {
    g_slots[slot * 3] = reinterpret_cast<uint64_t>(new Object{f}), g_used[slot / 8] |= static_cast<uint8_t>(1 << slot % 8);
    uint32_t* const ref = new uint32_t[2]{0, 0x05000100 + slot};
    g_packs[slot] = reinterpret_cast<uint64_t>(new Pack{0, 1, reinterpret_cast<uint64_t>(ref)});
    g_list.push_back(static_cast<uint64_t>(slot) << 32 | 1), publish();
}
static void unload(uint32_t slot) {
    File* const f = reinterpret_cast<Object*>(g_slots[slot * 3])->file;
    memset(f->room.data(), 0xCC, f->room.size() * sizeof(Group));
    g_slots[slot * 3] = 0, g_used[slot / 8] &= static_cast<uint8_t>(~(1 << slot % 8));
    for (size_t i = 0; i < g_list.size(); i++) if (g_list[i] >> 32 == slot) g_list.erase(g_list.begin() + static_cast<long>(i));
    publish();
}
static int g_steps;
static const char* game_text(uint32_t label) { // 0x236B340 with 0x8FE9B30, then the entry's function 2
    for (size_t i = g_list.size(); i--;) {
        const Pack* const p = reinterpret_cast<Pack*>(g_packs[g_list[i] >> 32]);
        for (uint32_t r = p->count; r--;) {
            const uint32_t slot = (reinterpret_cast<uint32_t*>(p->refs)[2 * r + 1] - 0x05000100) & 0x3FFFFF;
            if (slot >= 64 || !(g_used[slot / 8] >> slot % 8 & 1) || !g_slots[slot * 3]) continue;
            const File* const f = reinterpret_cast<Object*>(g_slots[slot * 3])->file;
            for (uint32_t g = label >> 7 & (f->groups - 1);; g = (g + 1) & (f->groups - 1)) {
                if (++g_steps > 1000000) return "ENDLESS";
                const Group& here = f->group[g];
                bool ends = false;
                for (int k = 0; k < 16; k++) {
                    if (here.mark[k] == (label & 0x7F) && here.cell[k].label == label) {
                        uint8_t record[0x20] = {};
                        const char* text;
                        const void* const* const table = *reinterpret_cast<const void* const**>(here.cell[k].entry);
                        const bool ok = reinterpret_cast<bool (*)(uint64_t, int, uint8_t*)>(const_cast<void*>(table[2]))(here.cell[k].entry, 0, record);
                        return memcpy(&text, record + 0x18, 8), ok ? text : "NO";
                    }
                    ends |= here.mark[k] == kEmpty;
                }
                if (ends) break;
            }
        }
    }
    return nullptr;
}
static bool says(uint32_t label, const char* want) { g_steps = 0; const char* const t = game_text(label); return want ? t && !strcmp(t, want) : !t; }

int main() {
    std::mt19937 dice(28);
    const auto texts = [&](int n, uint32_t low) { std::map<uint32_t, std::string> all; while (static_cast<int>(all.size()) < n) { const uint32_t h = (dice() & ~0x3FFu) | (dice() & low); if (h) all[h] = "game " + std::to_string(h); } return all; };
    const auto small = texts(14, 0x3FF), large = texts(7168, 0x3FF), tight = texts(127, 0x7F);
    CHECK(!label_set(1, "x")), label_clear(1), labels_frame(); // nothing installed
    labels_install({reinterpret_cast<uint64_t>(g_store), reinterpret_cast<uint64_t>(&take), reinterpret_cast<uint64_t>(&release)}, [](uint64_t, uint64_t) { return true; });
    CHECK(label_set(5, "early")), publish(), labels_frame(); // nothing loaded yet
    load(3, make_file(small, 1)), load(7, make_file(large, 512)), load(9, make_file(tight, 8));
    labels_frame(), CHECK(says(5, "early")), label_clear(5), CHECK(says(5, nullptr));

    // One of the game's: ours, changed, and back
    const uint32_t known = large.begin()->first;
    CHECK(says(known, large.begin()->second.c_str()) && label_set(known, "mine") && says(known, "mine") && label_set(known, "mine again") && says(known, "mine again"));
    label_clear(known), CHECK(says(known, large.begin()->second.c_str()));
    // The same label in two files, one of which goes, and comes back
    auto both = small;
    both[known] = "from the small one";
    load(12, make_file(both, 2)), CHECK(says(known, "from the small one") && label_set(known, "mine") && says(known, "mine"));
    unload(7), CHECK(says(known, "mine")), load(7, make_file(large, 512)), CHECK(says(known, large.begin()->second.c_str())), labels_frame(), CHECK(says(known, "mine"));
    label_clear(known), CHECK(says(known, large.begin()->second.c_str())), unload(12), CHECK(says(known, large.begin()->second.c_str()));
    // Limits
    const std::string long_text(511, 'a'), too_long(512, 'a');
    CHECK(label_set(77, long_text.c_str()) && says(77, long_text.c_str()) && !label_set(77, too_long.c_str()) && says(77, long_text.c_str()) && !label_set(77, nullptr) && !label_set(0, "x")), label_clear(77);

    // Many of them at random, against a plain list: every label says what it should, the game's others are untouched, and no search runs for ever
    std::map<uint32_t, std::string> mine;
    std::vector<uint32_t> pool;
    for (int i = 0; i < 1400; i++) pool.push_back(i % 3 ? (dice() & ~0xFFFu) | (dice() & 0x7F) | 0x480 : i % 2 ? dice() | 1 : std::next(large.begin(), dice() % 7168)->first); // a third share one group
    for (int round = 0; round < 30000; round++) {
        const uint32_t label = pool[dice() % pool.size()];
        if (dice() % 5 < 3) {
            const std::string text = "mine " + std::to_string(round);
            const bool room = mine.count(label) || mine.size() < static_cast<size_t>(kLabels - kLabelsKept), set = label_set(label, text.c_str());
            CHECK(set == room);
            if (set) mine[label] = text;
        } else {
            label_clear(label), mine.erase(label);
        }
        const auto game = large.find(label);
        const auto it = mine.find(label);
        CHECK(says(label, it != mine.end() ? it->second.c_str() : game != large.end() ? game->second.c_str() : nullptr));
        if (round % 997 == 0) unload(7), load(7, make_file(large, 512));
        if (round % 997 == 0) for (int i = 0; i < 80; i++) labels_frame();
        if (g_bad > 20) break;
    }
    for (const auto& [label, text] : mine) CHECK(says(label, text.c_str()));
    for (const auto& [label, text] : large) CHECK(mine.count(label) || says(label, text.c_str()));
    for (int i = 0; i < 20000; i++) { const uint32_t label = dice(); if (!large.count(label) && !small.count(label) && !tight.count(label) && !mine.count(label)) CHECK(says(label, nullptr)); }
    CHECK(label_set(0xABCDEF01, "one of our own", true) && says(0xABCDEF01, "one of our own")), label_clear(0xABCDEF01);
    // Everything cleared: the game's tables answer as if we had never been there
    for (const uint32_t label : pool) label_clear(label);
    for (const auto& [label, text] : large) CHECK(says(label, text.c_str()));
    for (const uint32_t label : pool) CHECK(large.count(label) || says(label, nullptr));
    CHECK(!g_held);
    // Out of room: refused, and a table with a single free cell left is never filled up
    std::vector<uint32_t> all;
    while (!g_list.empty()) unload(static_cast<uint32_t>(g_list.back() >> 32));
    load(20, make_file(texts(15, 0x3FF), 1)), CHECK(!label_set(4242, "no room") && says(4242, nullptr) && says(4243, nullptr));
    load(21, make_file(texts(12, 0x3FF), 1));
    for (uint32_t i = 0; i < 5; i++) CHECK(label_set(5000 + i, "a cell") == (i < 3) && says(5000 + i, i < 3 ? "a cell" : nullptr));
    printf(g_bad ? "%d wrong\n" : "labels: all good\n", g_bad);
    return g_bad != 0;
}
