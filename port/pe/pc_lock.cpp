// The lock of the PC game: one thread at a time, as often as it likes. Every native takes the one at kPcLock, and a mod does the same around what it changes by itself.
// The PS5 game has that lock too, so whoever holds the one of the PC game holds it as well, but only while it is a mod's turn: a mod that waits with the lock in hand must not stop the console's game.
#include "pc_lock.h"

#include "host_money.h"
#include "host_world.h"
#include "thread.h"
#include "vicehook.h"

namespace vp {
namespace pe {
namespace {

struct Lock { uint64_t owner, none; int32_t count, more[2]; uint32_t spin; };
static_assert(sizeof(Lock) == kPcLockSize, "as on PC");
constexpr uint64_t kNobodys = 0xFFFFFFFF00000000ull;
Lock* g_lock;
bool g_held;

void game(bool hold) {
    if (hold == g_held || (hold && !tick_thread())) return;
    g_held = hold;
    reinterpret_cast<void (*)(uint64_t)>(hold ? VP_WORLD_LOCK_TAKE : VP_WORLD_LOCK_RELEASE)(VP_ITEMS_LOCK);
}
void take(Lock* l) {
    if (!l) return;
    if (l->count <= 0) l->count = 0, l->owner = uint64_t{thread_now()->id} << 32 | 1;
    l->count++;
    if (l == g_lock) game(true);
}
void last_free(Lock* l) { // the function's first bytes have counted down to nothing
    l->owner = kNobodys;
    if (l == g_lock) game(false);
}

}

void pc_lock_install(uint64_t image) { *(g_lock = reinterpret_cast<Lock*>(image + kPcLock)) = {kNobodys, 0, 0, {}, 0}; }
void pc_lock_rest() { game(false); }
void pc_lock_again() { if (g_lock && g_lock->count > 0) game(true); }
uint64_t pc_lock_call(PcCall which) { return which == PcCall::LockTake ? reinterpret_cast<uint64_t>(&Ms<&take>::call) : reinterpret_cast<uint64_t>(&Ms<&last_free>::call); }

}
}
