#pragma once
#include <stddef.h>
#include <stdint.h>

#define VP_MS __attribute__((ms_abi))

namespace vp {
namespace pe {

// From a mod's calling convention to ours, with the function in rax. One way in for all of them: a wrapper of its own for each has to keep ten vector registers,
// rdi and rsi, some 200 bytes each time.
#define VP_EACH_XMM(op) op(6, 0x00) op(7, 0x10) op(8, 0x20) op(9, 0x30) op(10, 0x40) op(11, 0x50) op(12, 0x60) op(13, 0x70) op(14, 0x80) op(15, 0x90)
#define VP_KEEP(n, at) "movaps %%xmm" #n ", " #at "(%%rsp)\n\t"
#define VP_GIVE(n, at) "movaps " #at "(%%rsp), %%xmm" #n "\n\t"
#define VP_MORE(at) "pushq " #at "(%%rbp)\n\t"
#define VP_WAY_IN(before, after)                                                                                                                       \
    __asm__("pushq %%rbp\n\tmovq %%rsp, %%rbp\n\tpushq %%rdi\n\tpushq %%rsi\n\tsubq $0xa0, %%rsp\n\t" VP_EACH_XMM(VP_KEEP)                           \
            "movq %%rcx, %%rdi\n\tmovq %%rdx, %%rsi\n\tmovq %%r8, %%rdx\n\tmovq %%r9, %%rcx\n\tmovq 0x30(%%rbp), %%r8\n\tmovq 0x38(%%rbp), %%r9\n\t" \
            before "callq *%%rax\n\t" after VP_EACH_XMM(VP_GIVE) "addq $0xa0, %%rsp\n\tpopq %%rsi\n\tpopq %%rdi\n\tpopq %%rbp\n\tret" ::)
__attribute__((naked)) inline void ms_way_in() { VP_WAY_IN("", ""); }
__attribute__((naked)) inline void ms_way_in_14() { // for more than six arguments, up to fourteen
    VP_WAY_IN(VP_MORE(0x78) VP_MORE(0x70) VP_MORE(0x68) VP_MORE(0x60) VP_MORE(0x58) VP_MORE(0x50) VP_MORE(0x48) VP_MORE(0x40), "addq $0x40, %%rsp\n\t");
}
// Both conventions have the arguments in the same order when all are whole numbers or pointers (one smaller than an int needs widening first), or all are reals.
template <class T> constexpr bool kWhole = __is_pointer(T) || ((__is_integral(T) || __is_enum(T)) && sizeof(T) >= 4);
template <> inline constexpr bool kWhole<void> = true;
template <class R, class... A> constexpr bool same_order(R (*)(A...)) {
    return (kWhole<R> || __is_floating_point(R)) && ((sizeof...(A) <= 14 && (kWhole<A> && ...)) || (sizeof...(A) <= 4 && (__is_floating_point(A) && ...)));
}
#ifdef __APPLE__ // the tests: there a function may lie in one of the Mac's own libraries
#define VP_FUNCTION_IN_RAX "movq %p0@GOTPCREL(%%rip), %%rax\n\t"
#else
#define VP_FUNCTION_IN_RAX "leaq %p0(%%rip), %%rax\n\t"
#endif
template <auto F, bool kSameOrder> struct MsForm;
template <class R, class... A, R (*F)(A...)> struct MsForm<F, false> {
    static VP_MS R call(A... a) { return F(a...); }
};
template <class R, class... A, R (*F)(A...)> struct MsForm<F, true> {
    __attribute__((naked)) static VP_MS R call(A...) { __asm__(VP_FUNCTION_IN_RAX "jmp %p1" : : "Ws"(F), "Ws"(sizeof...(A) > 6 ? &ms_way_in_14 : &ms_way_in)); }
};
template <auto F> struct Ms : MsForm<F, same_order(F)> {};

template <class R, class... A> using MsFn = R(VP_MS*)(A...);

struct Row {
    const char* name;
    void* fn;
};
#define VP_ROW(f) {#f, reinterpret_cast<void*>(&::vp::pe::Ms<&f>::call)}
#define VP_ROW_AS(name, f) {name, reinterpret_cast<void*>(&::vp::pe::Ms<&f>::call)}

struct Table {
    const Row* rows;
    size_t count;
};
template <size_t N> constexpr Table table_of(const Row (&rows)[N]) { return {rows, N}; }

}
}
