// The lock of the PC game over that of the console's game. From the project folder, with O a folder for the results:
// S=$(xcrun --show-sdk-path); echo 'extern "C" void game_take(uint64_t), game_free(uint64_t);' > $O/host_world.h; echo '#define VP_WORLD_LOCK_TAKE &game_take' >> $O/host_world.h; echo '#define VP_WORLD_LOCK_RELEASE &game_free' >> $O/host_world.h; echo '#define VP_ITEMS_LOCK 4711' > $O/host_money.h; /opt/homebrew/opt/llvm@18/bin/clang++ -arch x86_64 -isysroot $S --sysroot=$S -std=c++17 -O1 -g -fshort-wchar -fdeclspec -Wall -Wno-ignored-attributes -Iport/win32 -Iport/pe -Iport/rt -Itests -Ihost/core -I$O -o $O/lock tests/lock.cpp port/pe/pc_lock.cpp && $O/lock
#include "console.h"

#include "pc_lock.h"
#include "thread.h"

using namespace vp;
using namespace vp::pe;
static int g_held;
static bool g_tick = true;
static uint8_t g_image[kPcLock + 0x100];
extern "C" void game_take(uint64_t lock) { CHECK(lock == 4711), g_held++; }
extern "C" void game_free(uint64_t lock) { CHECK(lock == 4711), g_held--; }
namespace vp { namespace pe {
bool tick_thread() { return g_tick; }
} }

int main() {
    pc_lock_install(reinterpret_cast<uint64_t>(g_image));
    int32_t* const lock = reinterpret_cast<int32_t*>(g_image + kPcLock);
    int32_t other[8] = {0, -1};
    const auto take = reinterpret_cast<void (VP_MS*)(void*)>(pc_lock_call(PcCall::LockTake)), last = reinterpret_cast<void (VP_MS*)(void*)>(pc_lock_call(PcCall::LockFree));
    const auto free = [&](int32_t* l) { if (!--l[4]) last(l); }; // what the first bytes of the function do
    CHECK(lock[0] == 0 && lock[1] == -1 && !lock[4]);
    take(lock), CHECK(g_held == 1 && lock[4] == 1 && lock[1] == 0x1000), take(lock), CHECK(g_held == 1 && lock[4] == 2), free(lock), CHECK(g_held == 1), free(lock), CHECK(!g_held && lock[1] == -1);
    // a mod waits with the lock in hand: the console's game has it back until the mod goes on
    take(lock), pc_lock_rest(), CHECK(!g_held && lock[4] == 1), pc_lock_rest(), CHECK(!g_held), pc_lock_again(), CHECK(g_held == 1), free(lock), CHECK(!g_held), pc_lock_again(), CHECK(!g_held), pc_lock_rest(), CHECK(!g_held);
    // another lock is the mod's own affair, and off the scripts' thread the console's is left alone
    take(other), CHECK(!g_held && other[4] == 1 && other[1] == 0x1000), free(other), CHECK(other[1] == -1), g_tick = false, take(lock), CHECK(!g_held && lock[4] == 1), free(lock), CHECK(!g_held && lock[1] == -1), take(nullptr);
    printf(failures() ? "%d wrong\n" : "lock: all good\n", failures());
    return failures() != 0;
}
