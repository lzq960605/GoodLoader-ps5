// From the project's folder: clang++ -std=c++17 -Wall -O1 -Ihost/ui -o /tmp/drawlist_test tests/drawlist_test.cpp && /tmp/drawlist_test
// host/ui/drawlist.cpp on a list of its own: is everything of ours painted once in every frame, whoever else draws, paused or not?
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include "../host/ui/drawlist.cpp"
using namespace vp::ui;

static struct Block { uint8_t item[400][0x50]; uint32_t count; uint32_t more; } g_block[2];
static uint32_t g_active;
static bool g_testBelowHud;
static void add(float x, uint32_t pass = 0x24) {
    Block& b = g_block[g_active];
    if (b.count >= 400) return;
    memset(b.item[b.count], 0, 0x50), memcpy(b.item[b.count] + 0xc, &x, 4), memcpy(b.item[b.count] + 0x34, &pass, 4);
    b.count++;
}
static uint32_t pass_of(uint32_t i) { uint32_t v; memcpy(&v, g_block[g_active].item[i] + 0x34, 4); return v; }
static int g_painted;
static bool g_slips_in; // another thread puts a picture that never moves in between our count and our first sprite
static void turn(int ours) { // what vp_blob_frame does
    if (drawlist_kept()) return;
    const uint32_t from = drawlist_count();
    if (g_slips_in) add(77.f);
    for (int i = 0; i < ours; i++) add(1000.f + static_cast<float>(i));
    g_painted++;
    drawlist_below(from), drawlist_painted(from);
}
static int ours_in() { int n = 0; for (uint32_t i = 0; i < g_block[g_active].count; i++) { float x; memcpy(&x, g_block[g_active].item[i] + 0xc, 4); n += x >= 1000.f; } return n; }
static void frame(bool paused, int existing, int ours) {
    g_active ^= 1;
    if (!paused) { g_block[g_active].count = 0; for (int i = 0; i < existing; i++) add(static_cast<float>(i)); }
    turn(ours);
    if (!paused) add(500.f), add(501.f); // a script of the game
    turn(ours); // the pad is read twice in this frame
    assert(ours_in() == ours);
}

int main() {
    static_assert(sizeof(Block) == 0x7d08, "the game's own size");
    assert(drawlist_count() == 0 && !drawlist_kept()), drawlist_below(0), drawlist_painted(0); // nothing installed
    const DrawList list{reinterpret_cast<uint64_t>(g_block), reinterpret_cast<uint64_t>(&g_active), sizeof(Block), offsetof(Block, count)};
    drawlist_install(list);
    frame(false, 4, 3);
    assert(pass_of(3) == 0x24 && pass_of(4) == 0x24 && pass_of(6) == 0x24);
    drawlist_install(list, [] { return g_testBelowHud; });
    for (int i = 0; i < 6; i++) frame(false, 0, 5);
    for (int i = 0; i < 6; i++) frame(false, 300 - 50 * i, 5);
    for (int i = 0; i < 6; i++) frame(false, 7, 5 + i);         // the same number as before: ours of two frames ago lie exactly behind them
    frame(false, 7, 10), frame(false, 0, 10);
    const int before = g_painted;
    for (int i = 0; i < 9; i++) frame(true, 0, 10); // paused: the list stays as it is
    assert(g_painted == before);
    for (int i = 0; i < 3; i++) frame(false, 3, 2);
    for (int i = 0; i < 12; i++) { // that picture: sometimes in between, sometimes before us, and then at the very same place
        g_slips_in = i % 4 < 2;
        g_active ^= 1, g_block[g_active].count = 0;
        add(1.f);
        if (!g_slips_in) add(77.f);
        turn(3), assert(ours_in() == 3), turn(3), assert(ours_in() == 3);
    }
    g_slips_in = false;
    g_active ^= 1, g_active ^= 1, g_block[g_active].count = 0; // two frames went by without a turn of ours
    turn(2), assert(ours_in() == 2);
    g_testBelowHud = true, frame(false, 4, 3);
    assert(pass_of(3) == 0x24 && pass_of(4) == 0x22 && pass_of(6) == 0x22 && pass_of(7) == 0x24);
    frame(false, 399, 1), frame(false, 400, 0); // and a full list stays a full list
    assert(g_block[g_active].count == 400);
    puts("drawlist_test: ok");
}
