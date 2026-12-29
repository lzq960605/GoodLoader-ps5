#pragma once
#include <stddef.h>
#include <stdint.h>

#include "abi.h"

extern "C" __attribute__((visibility("hidden"))) int vp_pe_try_copy(void* to, const void* from, uint64_t n);

namespace vp {
namespace pe {

struct alignas(16) Xmm { uint64_t low, high; };
struct alignas(16) Context {
    uint64_t home[6];
    uint32_t flags, mxcsr;
    uint16_t segments[6];
    uint32_t eflags;
    uint64_t debug[6];
    uint64_t reg[16];
    uint64_t rip;
    uint8_t fx_head[160];
    Xmm xmm[16];
    uint8_t rest[1232 - 0x2a0];
};
static_assert(offsetof(Context, reg) == 0x78 && offsetof(Context, rip) == 0xf8, "CONTEXT");
static_assert(offsetof(Context, xmm) == 0x1a0 && sizeof(Context) == 1232, "CONTEXT");
enum Reg { kRax, kRcx, kRdx, kRbx, kRsp, kRbp, kRsi, kRdi, kR8, kR9, kR10 };

struct FaultRegs {
    uint64_t reg[16], rip, flags; // flags: only to be read
    Xmm xmm[16];
};
constexpr uint32_t kAccessViolation = 0xc0000005u, kIllegal = 0xc000001du, kDivideByZero = 0xc0000094u, kBreakpoint = 0x80000003u, kStackOverflow = 0xc00000fdu;

bool fault_handle(uint32_t code, uint64_t address, bool writing, FaultRegs* r);
// memcpy for memory that may be gone although it was there a moment ago: false when it is.
inline bool try_copy(void* to, const void* from, uint64_t n) { return vp_pe_try_copy(to, from, n); }

// What each thread has of its own; the C runtime's part keeps it (win_vcruntime.cpp).
struct ExceptionThread { void *translator, *unexpected; int32_t unwinding; }; // unwinding: how many exceptions are on their way through destructors
ExceptionThread& exceptions_now();
[[noreturn]] void end_program(); // std::terminate

}
}
