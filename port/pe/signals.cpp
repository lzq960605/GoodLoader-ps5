#include "signals.h"

#include <string.h>

#include "except.h"
#include "guard.h"
#include "host_api.h"
#include "pc_rows.h"
#include "stacks.h"
#include "thread.h"
#include "win.h"
#include "../../host/core/turn_meter.h"

#define VP_LOCAL __attribute__((visibility("hidden")))

extern "C" {
VP_LOCAL void vp_pe_probe(const vp::pe::FaultRegs* in, vp::pe::FaultRegs* out, uint64_t* sp);
VP_LOCAL extern const uint8_t vp_pe_probe_fault[], vp_pe_probe_back[];
VP_LOCAL void vp_pe_signal(int sig, void* info, uint8_t* context);
VP_LOCAL extern VpHead g_head;
}

namespace vp {
namespace pe {
namespace {

constexpr int kIll = 4, kTrap = 5, kFpe = 8, kBus = 10, kSegv = 11;
constexpr int kSignals[] = {kIll, kFpe, kBus, kSegv, kTrap};
constexpr int kSignalCount = sizeof kSignals / sizeof kSignals[0], kNeeded = kSignalCount - 1; // breakpoints are only nice to have
constexpr int kOnStack = 0x1, kRestart = 0x2, kNoDefer = 0x10, kSigInfo = 0x40;
constexpr uint32_t kContextMax = 0x800;
constexpr uint32_t kFlagsAfterRip = 16, kSpAfterRip = 24;
constexpr uint32_t kErrorBeforeRip = 8;
constexpr uint64_t kProbeAddress = 0x10;
constexpr int kRegs = 16;

struct SigInfo { int32_t signo, error, code, pid, uid, status; uint64_t address; };
struct Layout { uint32_t reg[kRegs], rip, xmm[kRegs]; bool address; };

enum class State { Off, Asking, Answered, On };
State g_state;
Layout g_at;
SigActionFn g_sigaction;
SigAction g_before[kSignalCount];
FaultRegs g_in, g_want, g_out;
uint64_t g_sp;
void* g_escape[5];

// The stacks for signals, fixed memory: one for each thread of the game that runs mods. Without one a used-up stack leaves no note, the kernel has nowhere to put what it hands over.
constexpr size_t kOwnStack = 64 << 10, kLeastStack = 48 << 10; // least: a thread's own one is left as it is when it is that large
constexpr int kOwnStacks = 4, kNoStack = 0x4;
constexpr uint64_t kRedZone = 128, kRoomNeeded = 48 << 10, kLargeFrame = 16 << 10;
struct SignalStack { uint64_t thread, from, size; bool holds(uint64_t a) const { return a - from < size; } };
SignalStack g_stacks[kOwnStacks];
int g_stack_count;
alignas(16) uint8_t g_stack_room[kOwnStacks][kOwnStack];
SigStackFn g_sigstack;
bool g_ran_there; // a fault has come in on one of them
const SignalStack* signal_stack_of(uint64_t address) {
    for (const SignalStack& s : g_stacks)
        if (s.holds(address)) return &s;
    return nullptr;
}

uint64_t load(const uint8_t* p) {
    uint64_t v;
    memcpy(&v, p, sizeof v);
    return v;
}
void store(uint8_t* p, uint64_t v) { memcpy(p, &v, sizeof v); }

uint32_t find(const uint8_t* context, uint64_t v) {
    for (uint32_t at = 8; at < kContextMax; at += 8)
        if (load(context + at) == v) return at;
    return 0;
}

bool learn(const SigInfo* info, const uint8_t* context) {
    Layout l{};
    l.rip = find(context, reinterpret_cast<uint64_t>(vp_pe_probe_fault));
    if (!l.rip || load(context + l.rip + kSpAfterRip) != g_sp) return false;
    for (int i = 0; i < kRegs; i++) {
        l.reg[i] = i == kRsp ? l.rip + kSpAfterRip : find(context, g_in.reg[i]);
        l.xmm[i] = find(context, g_in.xmm[i].low);
        if (!l.reg[i] || !l.xmm[i] || load(context + l.xmm[i] + 8) != g_in.xmm[i].high) return false;
    }
    l.address = info->address == kProbeAddress;
    g_at = l;
    return true;
}

FaultRegs read(const uint8_t* context) {
    FaultRegs r;
    for (int i = 0; i < kRegs; i++) r.reg[i] = load(context + g_at.reg[i]), memcpy(&r.xmm[i], context + g_at.xmm[i], sizeof r.xmm[i]);
    r.rip = load(context + g_at.rip), r.flags = load(context + g_at.rip + kFlagsAfterRip);
    return r;
}
void write(uint8_t* context, const FaultRegs& r) {
    for (int i = 0; i < kRegs; i++) store(context + g_at.reg[i], r.reg[i]), memcpy(context + g_at.xmm[i], &r.xmm[i], sizeof r.xmm[i]);
    store(context + g_at.rip, r.rip);
}

uint32_t code_of(int sig) { return sig == kIll ? kIllegal : sig == kFpe ? kDivideByZero : sig == kTrap ? kBreakpoint : kAccessViolation; }

constexpr uint64_t kStrangeStack = 64 << 10; // how far to look on a thread of the game's
constexpr uint64_t kStuckUs = 10000000;      // the game's own watchdog ends it after about 30 s
constexpr uint32_t kReadNoteUs = 3000000;
constexpr uint32_t kMostTurns = 40000000;
constexpr int kMostNotes = 4, kFrames = 40, kPerLine = 4;

unsigned long long wide(uint64_t v) { return v; }

// Several threads may crash at once and their lines mix: each note has a number, which every line of it begins with.
void note(int number, int sig, const SigInfo* info, const FaultRegs& r, bool used_up) {
    static const char* const kNames[kRegs] = {"rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi", "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15"};
    uint64_t sp = stack_open((r.reg[kRsp] + 7) & ~uint64_t{7});
    HostRegion there = host_region(sp);
    for (int i = 0; used_up && i < 2 && !there.readable && there.end - sp < kStrangeStack; i++) sp = there.end, there = host_region(sp); // a closed page or nothing at all, and above it the stack
    const uint64_t own = there.exists ? stack_end(sp) : sp, most = there.end - sp < kStrangeStack ? there.end : sp + kStrangeStack, end = own ? own : most;
    Spot at = {"no code we know", r.rip, 0}, s;
    guard_spot(r.rip, false, &at);
    const uint32_t ran = who(), anywhere = vp_guard.now & 0xff;
    const uint64_t since = real_us() - thread_entered_us();
    uint32_t mod = at.mod;
    char how[160] = "", line[400];
    // where no mod runs, what looks like one on a stack of the game's is left over from an earlier call
    for (uint64_t p = sp; !mod && (ran || own) && p + 8 <= end; p += 8)
        if (guard_spot(load(reinterpret_cast<const uint8_t*>(p)), true, &s) && s.mod) mod = s.mod, snprintf(how, sizeof how, ", called from %s+%#llx", s.name, wide(s.offset));
    if (!mod && ran) mod = ran & 0xff, snprintf(how, sizeof how, ", while %s ran", who_mod(ran)->file);
    if (!mod && anywhere && since > kStuckUs)
        mod = anywhere, snprintf(how, sizeof how, ", after %s had not given the game back for %u s", who_mod(mod)->file, static_cast<uint32_t>(since / 1000000));
    snprintf(line, sizeof line, "signal %d at %s+%#llx%s, address %#llx%s", sig, at.name, wide(at.offset), how, wide(info->address), used_up ? ": the stack is used up (endless recursion?)" : "");

    if (vp_guard.crash == VP_CRASH_NONE) strncpy(vp_guard.note, line, sizeof vp_guard.note - 1), vp_guard.culprit = mod; // the first one counts
    const uint32_t now = vp_guard.now, last = vp_guard.last;
    const uint64_t thread = vp_guard.thread;
    who_set(mod ? mod | (ran & ~0xffu) : 0); // these lines are about that mod
    logf("crash %d: %s", number, line);
    for (int i = 0; i < kRegs; i += kPerLine)
        logf("crash %d: %s %#llx, %s %#llx, %s %#llx, %s %#llx", number, kNames[i], wide(r.reg[i]), kNames[i + 1], wide(r.reg[i + 1]), kNames[i + 2], wide(r.reg[i + 2]), kNames[i + 3], wide(r.reg[i + 3]));
    char frames[600]; // four names of 95 letters fit
    int n = snprintf(frames, sizeof frames, "0 %s+%#llx", at.name, wide(at.offset)), count = 1;
    bool other = strcmp(at.name, "game") != 0, direct = false; // direct: the game's code, and below it on the stack comes the mod's, with nothing of ours between them
    for (uint64_t p = sp; p + 8 <= end && count < kFrames; p += 8) {
        if (!guard_spot(load(reinterpret_cast<const uint8_t*>(p)), true, &s)) continue;
        if (!other && strcmp(s.name, "game")) other = true, direct = s.mod;
        if (count % kPerLine == 0) logf("crash %d: frames %s", number, frames), n = 0;
        n += snprintf(frames + n, sizeof frames - static_cast<size_t>(n), "%s%d %s+%#llx", n ? ", " : "", count++, s.name, wide(s.offset));
    }
    logf("crash %d: frames %s", number, frames);
    if (const PcRow* const row = pc_row_open())
        logf("crash %d: inside the console's function for +%#x of the PC game (level %u, \"%s\"). If it happens again, write %#x into rows_off.txt", number, row->rva, row->level, row->way.kinds, row->rva);
    else if (direct) logf("crash %d: the mod called the game's code by itself, through the function table of an object: the console's functions do not understand a call from Windows code", number);
    logf("crash %d: game+0 is %#llx now, 0x400000 in its file; " APP_FILE "+0 is %#llx", number, wide(g_head.game_from), wide(reinterpret_cast<uint64_t>(&g_head)));
    vp_guard.thread = thread, vp_guard.now = now, vp_guard.last = last;
}
void leave_note(int sig, const SigInfo* info, const uint8_t* context, bool last, bool used_up) {
    static int notes, number;
    static uint64_t writer;
    if (g_state != State::On) return;
    if (vp_guard.crash == VP_CRASH_NONE && writer != thread_base()) notes = 0;
    if (vp_guard.crash != VP_CRASH_ASKED && writer != thread_base() && __atomic_fetch_add(&notes, 1, __ATOMIC_ACQ_REL) < kMostNotes)
        writer = thread_base(), note(__atomic_add_fetch(&number, 1, __ATOMIC_ACQ_REL), sig, info, read(context), used_up), writer = 0; // a fault in here leaves what is written so far
    uint32_t none = VP_CRASH_NONE;
    __atomic_compare_exchange_n(&vp_guard.crash, &none, VP_CRASH_NOTED, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
    // the loader reads the note out of this process: it has to live until then
    const uint64_t from = real_us();
    for (uint32_t i = 0; last && i < kMostTurns && __atomic_load_n(&vp_guard.crash, __ATOMIC_ACQUIRE) != VP_CRASH_TAKEN && real_us() - from < kReadNoteUs; i++) __builtin_ia32_pause();
}

void pass_on(int sig, SigInfo* info, uint8_t* context, bool used_up) {
    int i = 0;
    while (kSignals[i] != sig) i++;
    const bool other = reinterpret_cast<uint64_t>(g_before[i].handler) > 1 && g_before[i].flags & kSigInfo;
    leave_note(sig, info, context, !other, used_up);
    if (other)
        return reinterpret_cast<void (*)(int, SigInfo*, uint8_t*)>(g_before[i].handler)(sig, info, context);
    g_sigaction(sig, &g_before[i], nullptr);
}

void on_signal(int sig, SigInfo* info, uint8_t* context, bool used_up) {
    if (g_state == State::Asking) {
        if (!learn(info, context)) __builtin_longjmp(g_escape, 1);
        g_state = State::Answered;
        g_want.reg[kRsp] = g_sp;
        g_want.rip = reinterpret_cast<uint64_t>(vp_pe_probe_back);
        return write(context, g_want);
    }
    if (g_state == State::Answered) __builtin_longjmp(g_escape, 1);
    if (g_state != State::On) return pass_on(sig, info, context, used_up);
    FaultRegs r = read(context);
    if (sig == kTrap) r.rip--; // as Windows tells it: at the breakpoint, not behind it
    const bool writing = load(context + g_at.rip - kErrorBeforeRip) & 2;
    bool handled;
    {
        const Timed timed(kCostFault);
        handled = fault_handle(used_up ? kStackOverflow : code_of(sig), g_at.address ? info->address : 0, writing, &r);
    }
    if (handled) return write(context, r);
    pass_on(sig, info, context, used_up);
}

FaultRegs marks(uint64_t seed) {
    FaultRegs r{};
    for (uint64_t i = 0; i < kRegs; i++) r.reg[i] = seed + i, r.xmm[i] = {seed + 0x100 + i, seed + 0x200 + i};
    return r;
}

bool came_back() {
    for (int i = 0; i < kRegs; i++)
        if ((i != kRsp && g_out.reg[i] != g_want.reg[i]) || memcmp(&g_out.xmm[i], &g_want.xmm[i], sizeof g_out.xmm[i])) return false;
    return true;
}

__attribute__((noinline)) bool probe() {
    g_in = marks(0x5650a1a1c3c30000), g_want = marks(0x5650b2b2d4d40000);
    g_state = State::Asking;
    if (__builtin_setjmp(g_escape)) return false;
    vp_pe_probe(&g_in, &g_out, &g_sp);
    return g_state == State::Answered && came_back();
}

}

// signals_x64.S: what the console handed over lies on a stack for signals from here up. moved: how much of it has gone to the stack of the faulting code, 0 = nothing, the handling stays here.
struct SignalCall { int64_t sig; SigInfo* info; uint8_t* context; uint64_t moved; bool used_up; };
extern "C" {
VP_LOCAL SignalCall* vp_pe_signal_moves(SignalCall* c) {
    const uint64_t here = reinterpret_cast<uint64_t>(c);
    const SignalStack* const s = signal_stack_of(here);
    c->moved = 0, c->used_up = false;
    if (!s || !g_at.rip) return c;
    g_ran_there = true;
    const uint64_t sp = load(c->context + g_at.reg[kRsp]), size = s->from + s->size - here;
    if (s->holds(sp)) return c;
    // in the closed page of the stack it runs on, or, on a thread of the game's, this near to the stack pointer: the stack itself is not there. Else the code has been running on it all the time
    const uint64_t address = c->info->address, end = stack_end(sp);
    const bool gone = end ? stack_end(address) == end && stack_open(address) != address : address - (sp - kRoomNeeded) < kRoomNeeded + kLargeFrame;
    if (g_at.address && gone) return c->used_up = true, c;
    const uint64_t to = (sp - kRedZone - size) & ~uint64_t{63};
    c->moved = size;
    memcpy(reinterpret_cast<void*>(to), c, size);
    SignalCall* const there = reinterpret_cast<SignalCall*>(to);
    if (s->holds(reinterpret_cast<uint64_t>(c->info))) there->info = reinterpret_cast<SigInfo*>(reinterpret_cast<uint64_t>(c->info) - here + to);
    if (s->holds(reinterpret_cast<uint64_t>(c->context))) there->context = reinterpret_cast<uint8_t*>(reinterpret_cast<uint64_t>(c->context) - here + to);
    return there;
}
VP_LOCAL void vp_pe_on_signal(const SignalCall* c) { on_signal(static_cast<int>(c->sig), c->info, c->context, c->used_up); }
VP_LOCAL void vp_pe_signal_back(const SignalCall* from, SignalCall* to) {
    if (from->moved) memcpy(to, from, from->moved);
}
}

// shortcut: a new thread at the place of one that has ended is taken for that one and gets none. The game's threads that run mods live as long as the game; ask the kernel now and then if that changes.
void signals_thread() {
    const uint64_t me = thread_base();
    for (const SignalStack& s : g_stacks)
        if (s.thread == me) return;
    if (!g_sigstack || g_stack_count == kOwnStacks) return;
    const int mine = __atomic_fetch_add(&g_stack_count, 1, __ATOMIC_ACQ_REL);
    if (mine >= kOwnStacks) return static_cast<void>(__atomic_store_n(&g_stack_count, kOwnStacks, __ATOMIC_RELEASE));
    SignalStack& s = g_stacks[mine];
    s.thread = me; // whatever comes of it, once is enough
    SigStack had{};
    if (g_sigstack(nullptr, &had)) return;
    SigStack use = {g_stack_room[mine], kOwnStack, 0};
    if (!(had.flags & kNoStack) && had.size >= kLeastStack) use = had;
    else if (g_sigstack(&use, nullptr)) return;
    s.from = reinterpret_cast<uint64_t>(use.at), s.size = use.size;
}
bool on_signal_stack() {
    char here;
    return signal_stack_of(reinterpret_cast<uint64_t>(&here)) != nullptr;
}

bool signals_install(SigActionFn fn, SigStackFn stack) {
    if (!fn) return logf("no sigaction: a memory fault of a mod will close the game"), false;
    g_sigaction = fn;
    const auto ours = [](int more) { return SigAction{reinterpret_cast<void*>(&vp_pe_signal), kSigInfo | kNoDefer | kRestart | more, {}}; };
    const SigAction plain = ours(0), apart = ours(kOnStack);
    int done = 0;
    while (done < kNeeded && fn(kSignals[done], &plain, &g_before[done]) == 0) done++;
    if (done == kNeeded && probe()) {
        // the same once more on a stack for signals. Whatever is wrong with that, the way that has just worked stays
        const Layout known = g_at;
        g_sigstack = stack, signals_thread();
        const auto all = [&](const SigAction& a) { for (int i = 0; i < kNeeded; i++) fn(kSignals[i], &a, nullptr); };
        const bool own = g_stacks[0].size && (all(apart), probe()) && g_ran_there;
        if (!own) all(plain), g_sigstack = nullptr, g_stack_count = 0, memset(g_stacks, 0, sizeof g_stacks);
        g_at = known, g_state = State::On;
        host_memory_touch(&vp_pe_try_copy);
        fn(kTrap, own ? &apart : &plain, &g_before[kNeeded]);
        logf("memory faults: handled (rip at +%#x, xmm at +%#x%s)%s", g_at.rip, g_at.xmm[0], g_at.address ? "" : ", no address", own ? ", also when the stack is used up" : ", a used-up stack closes the game without a note");
        return true;
    }
    logf("memory faults: %s; left as they were", done < kNeeded ? "the handlers are refused" : g_state == State::Asking ? "the registers are not recognised" : "the way back does not work");
    g_state = State::Off;
    while (done-- > 0) fn(kSignals[done], &g_before[done], nullptr);
    return false;
}

}
}
