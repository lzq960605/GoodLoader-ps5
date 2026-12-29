// Signals as the console hands them over, on a Mac. The console has a thread's registers inside of what it hands over, the Mac behind a pointer: the layer gets a flat copy, and what it changes
// goes back. And who has left the stack for signals has to say so here, the console sees it by the stack pointer.
#pragma once
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <signal.h>
#include <string.h>
#include <sys/syscall.h>
#include <sys/ucontext.h>
#include <unistd.h>

#include "host_api.h"
#include "signals.h"

namespace vp {
HostRegion host_region(uint64_t at) {
    mach_vm_address_t from = at;
    mach_vm_size_t size = 0;
    vm_region_basic_info_data_64_t info;
    mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
    mach_port_t object;
    if (mach_vm_region(mach_task_self(), &from, &size, VM_REGION_BASIC_INFO_64, reinterpret_cast<vm_region_info_t>(&info), &count, &object)) return {at, ~0ull, false, false, false};
    if (from > at) return {at, from, false, false, false};
    return {from, from + size, true, (info.protection & VM_PROT_READ) != 0, (info.protection & VM_PROT_WRITE) != 0};
}
}

static void (*g_theirs)(int, void*, uint8_t*);
static void flat(int sig, siginfo_t* about, void* context) {
    alignas(16) uint8_t all[0x800];
    auto& m = *static_cast<ucontext_t*>(context)->uc_mcontext;
    auto& s = m.__ss;
    uint64_t* const places[16] = {&s.__rax, &s.__rcx, &s.__rdx, &s.__rbx, &s.__rsp, &s.__rbp, &s.__rsi, &s.__rdi, &s.__r8, &s.__r9, &s.__r10, &s.__r11, &s.__r12, &s.__r13, &s.__r14, &s.__r15};
    constexpr int kRip = 0x90, kWhole = 0x100, kReal = 0x200;
    const uint64_t error = m.__es.__err;
    memset(all, 0, sizeof all), memcpy(all + kRip - 8, &error, 8), memcpy(all + kRip, &s.__rip, 8), memcpy(all + kRip + 16, &s.__rflags, 8), memcpy(all + kRip + 24, &s.__rsp, 8), memcpy(all + kReal, &m.__fs.__fpu_xmm0, 256);
    for (int i = 0; i < 16; i++) if (i != 4) memcpy(all + kWhole + 8 * i, places[i], 8);
    g_theirs(sig, about, all);
    memcpy(&s.__rip, all + kRip, 8), memcpy(&s.__rsp, all + kRip + 24, 8), memcpy(&m.__fs.__fpu_xmm0, all + kReal, 256);
    for (int i = 0; i < 16; i++) if (i != 4) memcpy(places[i], all + kWhole + 8 * i, 8);
}
static void crashed(int, siginfo_t* about, void* context); // the handler that was there before ours
static int g_flags = ~0; // which of the layer's wishes the console listens to
static int install(int sig, const vp::pe::SigAction* now, vp::pe::SigAction* before) {
    struct sigaction a = {};
    a.sa_flags = SA_SIGINFO | SA_NODEFER | (now->flags & g_flags & SA_ONSTACK), a.sa_sigaction = &flat;
    if (before) *before = {reinterpret_cast<void*>(&crashed), 0x40, {}};
    if (now->handler != reinterpret_cast<void*>(&crashed)) g_theirs = reinterpret_cast<void (*)(int, void*, uint8_t*)>(now->handler);
    return sigaction(sig, &a, nullptr);
}
static int signal_stack(const vp::pe::SigStack* now, vp::pe::SigStack* before) {
    static_assert(sizeof(stack_t) == sizeof(vp::pe::SigStack) && offsetof(stack_t, ss_size) == 8 && offsetof(stack_t, ss_flags) == 16 && SS_DISABLE == 4, "the same on both");
    return sigaltstack(reinterpret_cast<const stack_t*>(now), reinterpret_cast<stack_t*>(before));
}
static void left_signal_stack() {
    constexpr uint32_t kReset = 0x80000000u; // UC_RESET_ALT_STACK
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    syscall(SYS_sigreturn, nullptr, kReset, nullptr);
#pragma clang diagnostic pop
}
