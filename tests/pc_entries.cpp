// The first bytes of the PC game's functions that this layer stands in for: each is run, and must hand on its arguments with the stack and the registers as they were. From the project folder, with O a folder for the result:
// S=$(xcrun --show-sdk-path); /opt/homebrew/opt/llvm@18/bin/clang++ -arch x86_64 -isysroot $S --sysroot=$S -std=c++17 -O1 -g -fshort-wchar -fdeclspec -Wall -Wno-ignored-attributes -Iport/win32 -Iport/pe -Iport/rt -Itests -Ihost/core -o $O/pc_entries tests/pc_entries.cpp && $O/pc_entries
#include "console.h"

#include <sys/mman.h>

// A function of ours at the end of a stand-in: it keeps what it is given.
struct Seen { uint64_t rsp, rcx, rdx, r8, r9, rbx, rbp, rsi, rdi, r12, r13, r14, r15; };
extern "C" { Seen g_seen; uint64_t g_target; Seen g_after; }
__asm__(R"(
.globl _probe
_probe:
    movq %rsp, _g_seen(%rip)
    movq %rcx, _g_seen+8(%rip)
    movq %rdx, _g_seen+16(%rip)
    movq %r8, _g_seen+24(%rip)
    movq %r9, _g_seen+32(%rip)
    movq %rbx, _g_seen+40(%rip)
    movq %rbp, _g_seen+48(%rip)
    movq %rsi, _g_seen+56(%rip)
    movq %rdi, _g_seen+64(%rip)
    movq %r12, _g_seen+72(%rip)
    movq %r13, _g_seen+80(%rip)
    movq %r14, _g_seen+88(%rip)
    movq %r15, _g_seen+96(%rip)
    ret
.globl _call_it
_call_it:                          # (arguments in rdi: the pointer all four of them get)
    pushq %rbx
    pushq %rbp
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    subq $0x108, %rsp
    movq %rdi, %rcx
    movq %rdi, %rdx
    movq %rdi, %r8
    movq %rdi, %r9
    movq $0x1111, %rbx
    movq $0x2222, %rbp
    movq $0x3333, %rsi
    movq $0x4444, %rdi
    movq $0x5555, %r12
    movq $0x6666, %r13
    movq $0x7777, %r14
    movq $0x8888, %r15
    movq %rsp, _g_after(%rip)
    callq *_g_target(%rip)
    addq $0x108, %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbp
    popq %rbx
    ret
)");
extern "C" void probe();
extern "C" void call_it(const void* argument);

#include "../port/pe/pc_code.cpp"

using namespace vp;
using namespace vp::pe;
static uint64_t g_base;
#define TO_PROBE { return reinterpret_cast<uint64_t>(&probe); }
namespace vp {
void pc_known(uint32_t, uint32_t) {}
void pc_code_page(uint32_t) {}
void pc_place(uint64_t) {}
namespace pe {
uint64_t pc_money_call(PcCall) TO_PROBE
uint64_t pc_script_call(PcCall) TO_PROBE
uint64_t pc_tick_call(PcCall) TO_PROBE
uint64_t pc_tuning_call() TO_PROBE
uint64_t pc_crowd_call() TO_PROBE
uint64_t pc_pose_call(PcCall) TO_PROBE
uint64_t pc_menu_call(PcCall) TO_PROBE
uint64_t pc_world_call(PcCall) TO_PROBE
uint64_t pc_blip_call(PcCall) TO_PROBE
uint64_t pc_lock_call(PcCall) TO_PROBE
void pc_lock_install(uint64_t) {}
uint64_t pc_crowd_table() { return 0; }
void pc_world_install(uint64_t) {}
void pc_tick_install(uint64_t) {}
void pc_player_install(uint64_t) {}
void pc_camera_install(uint64_t) {}
void pc_places_install(uint64_t) {}
void pc_tuning_install(uint64_t) {}
void pc_weather_install(uint64_t) {}
void pc_menu_install(uint64_t) {}
void pc_pose_install(uint64_t) {}
}
}

int main(int argc, char**) {
    static uint8_t object[0x1000];
    memset(object, 1, sizeof object);
    void* const room = mmap(nullptr, kPcImageSize, PROT_NONE, MAP_ANON | MAP_PRIVATE | MAP_NORESERVE, -1, 0);
    g_base = reinterpret_cast<uint64_t>(room), g_request.base = g_base;
    for (uint32_t i = 0; i < g_request.count; i++) {
        const uint32_t rva = g_request.pieces[i].rva, size = g_request.pieces[i].size;
        CHECK(!mprotect(reinterpret_cast<uint8_t*>(room) + rva, size, PROT_READ | PROT_WRITE | PROT_EXEC));
    }
    CHECK(pc_code_install());
    int run = 0;
    const auto check = [&](uint32_t rva, uint32_t n) { // calls it: ours has to get the arguments, the stack and the registers as they were
        static uint32_t* const count = reinterpret_cast<uint32_t*>(object) + 4;
        *count = 1; // a lock held once
        g_seen = {}, g_target = g_base + rva;
        if (argc > 1) printf("0x%07X %u\n", rva, n), fflush(stdout); // the last one before a crash
        call_it(object);
        const uint64_t p = reinterpret_cast<uint64_t>(object);
        const bool stack = g_seen.rsp == g_after.rsp - 8, kept = g_seen.rbx == 0x1111 && g_seen.rbp == 0x2222 && g_seen.rsi == 0x3333 && g_seen.rdi == 0x4444 && g_seen.r12 == 0x5555 && g_seen.r13 == 0x6666 && g_seen.r14 == 0x7777 && g_seen.r15 == 0x8888;
        if (!stack || !kept) failures()++, printf("0x%07X, %u bytes: %s%s\n", rva, n, stack ? "" : "the stack is not as it was; ", kept ? "" : "a register is lost");
        const bool number = rva == kPcBlipOf || rva == 0x3338D40; // takes only a number, 32 bits of it
        if ((number ? g_seen.rcx != static_cast<uint32_t>(p) && g_seen.rcx != p : g_seen.rcx != p) && rva != 0x0FE83B0) failures()++, printf("0x%07X, %u bytes: the first argument is lost\n", rva, n);
        run++;
    };
    const auto small = [](PcCall c) { return c >= PcCall::Nothing || c == PcCall::None; };
    for (const Place& p : kPlaces)
        if (!small(p.call) && !(p.call >= PcCall::ScriptEnter && p.call <= PcCall::ScriptFind) && p.rva != 0x2EB6D14) check(p.rva, 0);
    // The first bytes come out of a mod's file: eight registers put on the stack, as compilers begin a long function. Ours goes on behind them, in the middle of the file and with something else around
    uint8_t file[64] = {0x41, 0x57, 0x41};
    const uint8_t pushes[12] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53};
    memcpy(file + 21, pushes, 11), pc_code_confirm(file, sizeof file), CHECK(!g_form[place_at(kPcEvalPose)]);
    file[32] = pushes[11], pc_code_confirm(file, 32), CHECK(!g_form[place_at(kPcEvalPose)]), pc_code_confirm(file, 33), CHECK(pc_code_confirmed() == 1 && g_form[place_at(kPcEvalPose)] && !memcmp(reinterpret_cast<void*>(g_base + kPcEvalPose), pushes, 12));
    check(kPcEvalPose, 12);
    uint64_t was = 0;
    const uint64_t ours = reinterpret_cast<uint64_t>(&probe);
    CHECK(pc_hook(kPcEvalPose, 0x1234, &was, pushes, 12) == PcHook::Ok && was == ours), CHECK(pc_leads_to(kPcEvalPose) == 0x1234), CHECK(pc_unhook(kPcEvalPose) && !pc_hooked(kPcEvalPose));
    CHECK(pc_hook(kPcLayout, 0x1234, &was, nullptr, 0) == PcHook::Ok && was == ours), CHECK(pc_leads_to(kPcLayout) == 0x1234 && pc_unhook(kPcLayout) && !pc_hooked(kPcLayout)); // one where only the jump lies
    CHECK(pc_hook(kPcEvent, 0x1234, &was, pushes, 12) == PcHook::Different);
    // With the PC game at hand (PC_PROGRAM=<its .exe>, only on the Mac of whoever makes the fingerprints): every form there is
    if (FILE* const f = getenv("PC_PROGRAM") ? fopen(getenv("PC_PROGRAM"), "rb") : nullptr) {
        for (const Form& form : kForms) {
            uint8_t first[72];
            if (!form.n || fseek(f, static_cast<long>(form.rva - 0x1000 + 0x400), SEEK_SET) || fread(first, 1, form.n, f) != form.n) continue;
            const int place = place_at(form.rva);
            if (place >= 0) g_form[place] = nullptr;
            pc_code_confirm(first, form.n);
            CHECK(!memcmp(reinterpret_cast<void*>(g_base + form.rva), first, form.n) && (place < 0 || g_form[place] == &form));
            const PcCall c = place < 0 ? PcCall::None : kPlaces[place].call;
            if (form.ends) g_seen = {}, g_target = g_base + form.rva, reinterpret_cast<uint32_t*>(object)[4] = 1, form.rva == kPcPlayerNative ? void() : call_it(object), run++; // comes back by itself
            else if (!small(c) || form.rva == kPcLockFree) check(form.rva, form.n);
        }
        fclose(f);
    }
    // a lock held twice is not free after the first time: the function comes back by itself
    int lock[8] = {0, -1, 0, 0, 2};
    g_seen = {}, g_target = g_base + kPcLockFree, call_it(lock), CHECK(lock[4] == 1 && !g_seen.rsp), call_it(lock), CHECK(!lock[4] && g_seen.rcx == reinterpret_cast<uint64_t>(lock));
    // and a wrong byte is noticed: two registers taken back in the wrong order
    uint8_t* const pops = reinterpret_cast<uint8_t*>(g_base + kPcEvalPose + 12);
    std::swap(pops[0], pops[1]), g_target = g_base + kPcEvalPose, call_it(object), CHECK(g_seen.rbx == 0x2222 && g_seen.rbp == 0x1111);
    printf(failures() ? "%d wrong\n" : "pc_entries: all good, %d run\n", failures() ? failures() : run);
    return failures() != 0;
}
