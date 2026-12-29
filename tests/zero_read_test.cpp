// A read that fails is done again with zeros (port/pe/zero_read.cpp): every instruction below runs twice, once on memory full of zeros and once where nothing
// is, with real faults, and must leave the same registers and flags behind. tests/run.sh; an Intel build.
#include <assert.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/ucontext.h>
#include <unistd.h>

#include <initializer_list>

#include "../port/pe/zero_read.cpp"

// rax, r12, r13, r14: where to read; rcx = 5, r11 = 7
#define PLAIN(X) X("mov al, [rax]") X("mov dh, [rax]") X("mov bh, [rax + 8]") X("mov sil, [r12]") X("mov r9b, [r13 + r11*2 + 0x1234]") X("mov cx, [rax]") X("mov edx, [rax + rcx*4]") \
    X("mov rdx, [r12 + rcx*8 + 0x100]") X("mov r15, [r14]") X("mov rdx, [r13]") X("mov rax, [rax + r11 - 3]") X("mov edx, [r11*4 + r13 + 1]") \
    X("movzx edx, byte ptr [rax]") X("movzx r9d, word ptr [r12 + 2]") X("movsx rdx, byte ptr [rax]") X("movsx dx, byte ptr [rax]") X("movsx r8, word ptr [rax]") X("movsxd rdx, dword ptr [rax]") \
    X("cmp byte ptr [rax + rcx], dl") X("cmp [rax], rdx") X("cmp dl, [rax]") X("cmp rdx, [r12 + 0x7f]") X("cmp byte ptr [rax], 5") X("cmp word ptr [rax], 0x1234") \
    X("cmp dword ptr [rax + 0x200], 0x12345678") X("cmp qword ptr [rax], -5") X("cmp dword ptr [r13], 0") X("test [rax], edx") X("test byte ptr [rax], 1") X("test dword ptr [rax + 8], 0x10000") \
    X("test word ptr [rax], 0x100") X("add edx, [rax]") X("sub rdx, [rax]") X("and edx, [rax]") X("or r8, [rax]") X("xor dl, [rax]") X("adc rdx, [rax]") X("sbb edx, [rax]") \
    X("imul rdx, [rax]") X("imul edx, [rax], 5") X("imul rdx, [rax], 0x12345") X("imul dx, [rax], 0x1234") X("cmovz edx, [rax]") X("cmovnz rdx, [rax]") X("cmovb rdx, [rax]") X("bt dword ptr [rax], 3") \
    X("bsf edx, [rax]") X("popcnt rdx, [rax]") X("crc32 edx, byte ptr [rax]") X("crc32 rdx, qword ptr [rax]") X("movbe edx, [rax]") \
    X("movss xmm1, [rax]") X("movsd xmm9, [r12 + 8]") X("movups xmm1, [rax + 1]") X("movupd xmm1, [rax]") X("movaps xmm2, [rax]") X("movapd xmm12, [r13]") X("movdqu xmm1, [rax + 3]") X("movdqa xmm1, [rax]") \
    X("movd xmm1, dword ptr [rax]") X("movq xmm1, qword ptr [rax]") X("movlps xmm1, [rax]") X("movhps xmm1, [rax]") X("movlpd xmm1, [rax]") X("movhpd xmm1, [rax]") X("movddup xmm1, [rax]") \
    X("movsldup xmm1, [rax]") X("movshdup xmm1, [rax]") X("lddqu xmm1, [rax]") X("movntdqa xmm1, [rax]") X("addss xmm1, [rax]") X("mulss xmm1, [rax]") X("subsd xmm1, [rax]") X("divss xmm1, [rax]") \
    X("maxps xmm1, [rax]") X("sqrtss xmm1, [rax]") X("ucomiss xmm1, [rax]") X("comisd xmm1, [rax]") X("cvtsi2ss xmm1, dword ptr [rax]") X("cvtsi2sd xmm1, qword ptr [rax]") X("cvtss2sd xmm1, [rax]") \
    X("cvttss2si edx, [rax]") X("cvtdq2ps xmm1, [rax]") X("andps xmm1, [rax]") X("xorps xmm1, [rax]") X("unpcklps xmm1, [rax]") X("shufps xmm1, [rax], 0x1b") X("cmpps xmm1, [rax], 2") X("pshufd xmm1, [rax], 0x4e") \
    X("pinsrw xmm1, [rax], 3") X("pcmpeqb xmm1, [rax]") X("pcmpeqd xmm1, [rax]") X("pxor xmm1, [rax]") X("paddd xmm1, [rax]") X("psubb xmm1, [rax]") X("pshufb xmm1, [rax]") X("ptest xmm1, [rax]") \
    X("pmovzxbw xmm1, [rax]") X("pinsrd xmm1, [rax], 1") X("palignr xmm1, [rax], 5") X("roundss xmm1, [rax], 1") X("dpps xmm1, [rax], 0xff") X("pcmpestri xmm1, [rax], 12")
// (vpmaskmovd is not here: Rosetta gives up when that one faults)
#define WIDE(X) X("vmovups ymm1, [rax]") X("vmovdqu ymm9, [r12 + rcx*4 + 64]") X("vmovaps ymm1, [rax]") X("vmovdqu xmm1, [rax]") X("vmovss xmm1, [rax]") X("vpcmpeqb ymm1, ymm2, [rax]") \
    X("vpcmpeqb ymm10, ymm12, [r13]") X("vaddps ymm1, ymm2, [rax]") X("vucomiss xmm1, [rax]") X("vbroadcastss ymm1, [rax]") X("vpbroadcastb ymm1, [rax]") X("vinsertf128 ymm1, ymm2, [rax], 1") \
    X("vpshufd ymm1, [rax], 0x1b") X("vptest ymm1, [rax]") X("vfmadd231ps ymm1, ymm2, [rax]") X("vpermq ymm1, [rax], 0x4e") X("andn edx, ecx, [rax]") X("blsr rdx, [rax]") \
    X("bextr edx, [rax], ecx") X("rorx rdx, [rax], 7") X("shlx rdx, [rax], rcx") X("pext rdx, rcx, [rax]") X("tzcnt edx, [rax]") X("lzcnt rdx, [rax]")
#define REFUSED(X) X("mov [rax], ecx") X("mov byte ptr [rax], 1") X("mov dword ptr [rax], 1") X("add [rax], ecx") X("add dword ptr [rax], 1") X("and byte ptr [rax], 1") X("inc dword ptr [rax]") X("neg dword ptr [rax]") \
    X("not dword ptr [rax]") X("shl dword ptr [rax], 1") X("xchg [rax], ecx") X("lock xadd [rax], ecx") X("lock cmpxchg [rax], ecx") X("push qword ptr [rax]") X("pop qword ptr [rax]") X("call qword ptr [rax]") \
    X("jmp qword ptr [rax]") X("div dword ptr [rax]") X("bt [rax], ecx") X("bts dword ptr [rax], 3") X("sete [rax]") X("mov eax, gs:[0x30]") X("mov eax, fs:[rax]") X("mov eax, [eax]") X("mov ecx, edx") X("fld dword ptr [rax]") \
    X("ldmxcsr [rax]") X("movups [rax], xmm1") X("movd dword ptr [rax], xmm1") X("movq qword ptr [rax], xmm1") X("movdqa [rax], xmm1") X("movntdq [rax], xmm1") X("movbe [rax], ecx") X("pextrd [rax], xmm1, 1") \
    X("vmovups [rax], ymm1") X("vpmaskmovd [rax], ymm1, ymm2") X("vextracti128 [rax], ymm1, 1") X("vpgatherdd ymm1, [rax + ymm2*4], ymm3") X("stosb") X("lodsb") X("repne scasb") X("ret") X("nop") X("int3") X("syscall")
#define TEXT(s) s,
#define CODE(s) ".byte 99f - 98f\n98: " s "\n99:\n"
__asm__(".intel_syntax noprefix\n.text\n.globl _t_plain, _t_wide, _t_refused, _t_run, _t_back\n"
        "_t_plain:\n" PLAIN(CODE) ".byte 0\n_t_wide:\n" WIDE(CODE) ".byte 0\n_t_refused:\n" REFUSED(CODE) ".byte 0\n"
        // void (State* in and out, code): all registers but rsp, the flags and the low halves of the wide registers in, the code (it jumps to _t_back), and all of them out
        "_t_run:\n push rbx\n push rbp\n push r12\n push r13\n push r14\n push r15\n mov [rip + _t_state], rdi\n mov [rip + _t_code], rsi\n mov [rip + _t_sp], rsp\n"
        ".irp i, 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15\n movups xmm\\i, [rdi + 144 + 16 * \\i]\n .endr\n"
        " push qword ptr [rdi + 136]\n popfq\n mov rax, [rdi]\n mov rcx, [rdi + 8]\n mov rdx, [rdi + 16]\n mov rbx, [rdi + 24]\n mov rbp, [rdi + 40]\n mov rsi, [rdi + 48]\n"
        ".irp i, 8,9,10,11,12,13,14,15\n mov r\\i, [rdi + 8 * \\i]\n .endr\n mov rdi, [rdi + 56]\n jmp [rip + _t_code]\n"
        "_t_back:\n mov rsp, [rip + _t_sp]\n pushfq\n push rax\n mov rax, [rip + _t_state]\n mov [rax + 8], rcx\n mov [rax + 16], rdx\n mov [rax + 24], rbx\n mov [rax + 40], rbp\n mov [rax + 48], rsi\n mov [rax + 56], rdi\n"
        ".irp i, 8,9,10,11,12,13,14,15\n mov [rax + 8 * \\i], r\\i\n .endr\n pop rcx\n mov [rax], rcx\n pop rcx\n mov [rax + 136], rcx\n cld\n"
        ".irp i, 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15\n movups [rax + 144 + 16 * \\i], xmm\\i\n .endr\n"
        " pop r15\n pop r14\n pop r13\n pop r12\n pop rbp\n pop rbx\n ret\n"
        ".data\n.p2align 3\n_t_state: .quad 0\n_t_code: .quad 0\n_t_sp: .quad 0\n.text\n.att_syntax\n");
extern "C" const uint8_t t_plain[], t_wide[], t_refused[], t_back[];
extern "C" void t_run(vp::pe::FaultRegs*, const uint8_t*);

using namespace vp::pe;
namespace {
constexpr uint64_t kPage = 0x4000, kStatus = 0x8d5;
const char* const kPlain[] = {PLAIN(TEXT)};
const char* const kWide[] = {WIDE(TEXT)};
const char* const kRefused[] = {REFUSED(TEXT)};
uint8_t *g_code, *g_there, *g_gone;
int g_faults;

void on_fault(int, siginfo_t* info, void* context) {
    const mcontext_t m = static_cast<ucontext_t*>(context)->uc_mcontext;
    uint64_t* const at[16] = {&m->__ss.__rax, &m->__ss.__rcx, &m->__ss.__rdx, &m->__ss.__rbx, &m->__ss.__rsp, &m->__ss.__rbp, &m->__ss.__rsi, &m->__ss.__rdi,
                              &m->__ss.__r8, &m->__ss.__r9, &m->__ss.__r10, &m->__ss.__r11, &m->__ss.__r12, &m->__ss.__r13, &m->__ss.__r14, &m->__ss.__r15};
    FaultRegs r{};
    for (int i = 0; i < 16; i++) r.reg[i] = *at[i];
    r.rip = m->__ss.__rip, r.flags = m->__ss.__rflags, g_faults++;
    const uint64_t off = reinterpret_cast<uint64_t>(info->si_addr) - reinterpret_cast<uint64_t>(g_gone);
    if (off >= 4 * kPage || !read_zeros(&r)) {
        const uint8_t* const p = reinterpret_cast<const uint8_t*>(m->__ss.__rip);
        printf("not done: %02x %02x %02x %02x %02x %02x at %p\n", p[0], p[1], p[2], p[3], p[4], p[5], info->si_addr), fflush(stdout), _exit(1);
    }
    for (int i = 0; i < 16; i++) *at[i] = r.reg[i];
    m->__ss.__rip = r.rip;
}

FaultRegs start(const uint8_t* where, uint64_t flags) {
    FaultRegs r{};
    for (uint64_t i = 0; i < 16; i++) r.reg[i] = 0x8877665544332200 + i * 0x0101010101010101, r.xmm[i] = {0x3ff800003f800000 + i, 0xc008000040400000 + i};
    r.reg[kRax] = r.reg[12] = r.reg[13] = r.reg[14] = reinterpret_cast<uint64_t>(where), r.reg[kRcx] = 5, r.reg[11] = 7, r.flags = 0x202 | flags;
    return r;
}
// The code followed by a jump to t_back
const uint8_t* put(const uint8_t* bytes, size_t n) {
    static uint32_t used;
    static const uint8_t kJump[6] = {0xff, 0x25, 0, 0, 0, 0};
    const uint64_t to = reinterpret_cast<uint64_t>(t_back);
    uint8_t* const p = g_code + used;
    memcpy(p, bytes, n), memcpy(p + n, kJump, 6), memcpy(p + n + 6, &to, 8), used += 64;
    return p;
}
bool same(const FaultRegs& a, const FaultRegs& a0, const FaultRegs& b, const FaultRegs& b0) {
    for (int i = 0; i < 16; i++)
        if (i != kRsp && a.reg[i] != b.reg[i] && (a.reg[i] != a0.reg[i] || b.reg[i] != b0.reg[i])) return false;
    return !memcmp(a.xmm, b.xmm, sizeof a.xmm) && (a.flags & kStatus) == (b.flags & kStatus);
}
int both_ways(const uint8_t* list, const char* const* names) {
    int bad = 0;
    for (int i = 0; *list; list += 1 + *list, i++) {
        const uint8_t* const code = put(list + 1, *list);
        for (const uint64_t flags : {uint64_t{0}, kStatus}) {
            const FaultRegs a0 = start(g_there, flags), b0 = start(g_gone, flags);
            FaultRegs a = a0, b = b0;
            const int before = g_faults;
            t_run(&a, code);
            assert(g_faults == before);
            t_run(&b, code);
            if (g_faults != before + 1 || !same(a, a0, b, b0)) bad++, printf("%s: %d faults, %s\n", names[i], g_faults - before, same(a, a0, b, b0) ? "the same" : "NOT the same");
        }
    }
    return bad;
}
void copies() { // rep movs from [there | gone | gone | there], forwards and backwards
    static const uint8_t kCode[4][3] = {{0xf3, 0xa4, 0x90}, {0x66, 0xf3, 0xa5}, {0xf3, 0xa5, 0x90}, {0xf3, 0x48, 0xa5}};
    uint8_t* const from = static_cast<uint8_t*>(mmap(nullptr, 6 * kPage, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0));
    uint8_t* const to = static_cast<uint8_t*>(mmap(nullptr, 6 * kPage, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0));
    uint8_t* const middle = from + ((kPage - reinterpret_cast<uint64_t>(from) % kPage) % kPage); // our pages are bigger than the Mac's for Intel code
    static uint8_t want[4 * kPage];
    for (size_t i = 0; i < 4 * kPage; i++) middle[i] = want[i] = static_cast<uint8_t>(i % 251 + 1);
    mprotect(middle + kPage, 2 * kPage, PROT_NONE), memset(want + kPage, 0, 2 * kPage); // (unmapped, the Mac would put something of its own there)
    g_gone = middle;
    for (int k = 0; k < 4; k++)
        for (const bool back : {false, true}) {
            const uint64_t size = 1ull << k, skip = k * 3, count = (4 * kPage - 16) / size, last = back ? (count - 1) * size : 0;
            const uint8_t* const code = put(kCode[k], 3);
            memset(to, 0xee, 5 * kPage);
            FaultRegs r = start(nullptr, back ? 0x400 : 0);
            r.reg[kRsi] = reinterpret_cast<uint64_t>(middle + skip + last), r.reg[kRdi] = reinterpret_cast<uint64_t>(to + 32 + last), r.reg[kRcx] = count, g_faults = 0;
            t_run(&r, code);
            const uint64_t step = back ? -(count * size) : count * size;
            assert(!r.reg[kRcx] && r.reg[kRsi] == reinterpret_cast<uint64_t>(middle + skip + last) + step && r.reg[kRdi] == reinterpret_cast<uint64_t>(to + 32 + last) + step && g_faults <= 6);
            // a piece that lies half on a page that is there is zeros as a whole
            for (uint64_t i = 0; i < count * size; i++)
                if (to[32 + i] != want[skip + i] && (to[32 + i] || skip + i <= kPage - size || skip + i >= 3 * kPage + size)) printf("size %llu, %s, byte %llu\n", size, back ? "back" : "on", i), exit(1);
            assert(to[31] == 0xee && to[32 + count * size] == 0xee);
        }
    FaultRegs r{}; // one piece without rep
    static uint8_t one[2] = {0x48, 0xa5};
    uint64_t kept = ~0ull;
    r.rip = reinterpret_cast<uint64_t>(one), r.reg[kRsi] = reinterpret_cast<uint64_t>(middle + kPage), r.reg[kRdi] = reinterpret_cast<uint64_t>(&kept), r.reg[kRcx] = 9;
    assert(read_zeros(&r) && !kept && r.rip == reinterpret_cast<uint64_t>(one + 2) && r.reg[kRcx] == 9 && r.reg[kRsi] == reinterpret_cast<uint64_t>(middle + kPage + 8));
}
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    alarm(40);
    g_code = static_cast<uint8_t*>(mmap(nullptr, 1 << 16, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON, -1, 0));
    g_there = static_cast<uint8_t*>(mmap(nullptr, 4 * kPage, PROT_READ, MAP_PRIVATE | MAP_ANON, -1, 0));
    g_gone = static_cast<uint8_t*>(mmap(nullptr, 4 * kPage, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0));
    assert(mmap(&g_room, sizeof g_room, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) == &g_room); // on the console all of our memory may run
    struct sigaction ours = {};
    ours.sa_sigaction = &on_fault, ours.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &ours, nullptr), sigaction(SIGBUS, &ours, nullptr);

    int bad = both_ways(t_plain, kPlain);
    const int plain = static_cast<int>(sizeof kPlain / sizeof *kPlain), wide = getenv("NO_AVX") ? 0 : static_cast<int>(sizeof kWide / sizeof *kWide);
    if (wide) bad += both_ways(t_wide, kWide);
    int refused = 0;
    for (const uint8_t* p = t_refused; *p; p += 1 + *p, refused++) {
        const FaultRegs r0 = start(g_gone, 0);
        FaultRegs r = r0;
        r.rip = reinterpret_cast<uint64_t>(p + 1);
        if (read_zeros(&r) || r.rip != reinterpret_cast<uint64_t>(p + 1) || memcmp(r.reg, r0.reg, sizeof r.reg)) bad++, printf("NOT refused: %s\n", kRefused[refused]);
    }
    copies();
    for (const uint8_t z : g_room.zeros) assert(!z);

    // a slot for every place, not for every fault; other code in the same place gets one of its own; when there is no slot left it is said so
    int used = 0;
    while (used < kSlots && g_room.slot[used].from) used++;
    assert(used == plain + wide);
    memset(&g_room, 0, sizeof g_room);
    static uint8_t code[kSlots][3];
    FaultRegs r{};
    for (int i = 0; i < 4; i++) memcpy(code[0], "\x8b\x40\x08", 3), r.rip = reinterpret_cast<uint64_t>(code[0]), assert(read_zeros(&r) && r.rip == reinterpret_cast<uint64_t>(g_room.slot[0].code));
    code[0][2] = 0x10, r.rip = reinterpret_cast<uint64_t>(code[0]), assert(read_zeros(&r) && r.rip == reinterpret_cast<uint64_t>(g_room.slot[1].code));
    for (int i = 1; i < kSlots; i++) memcpy(code[i], "\x8b\x40\x08", 3), r.rip = reinterpret_cast<uint64_t>(code[i]), assert(read_zeros(&r) == (i < kSlots - 1));
    if (!bad) printf("zero_read: ok, %d instructions as on zeros, %d refused\n", plain + wide, refused);
    return bad != 0;
}
