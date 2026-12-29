// The exception engine (port/pe/except.cpp) against real Windows DLLs, on the Mac in an x86-64 process. run.sh builds and starts it.
// Our own test DLLs only: a mod is never run here.
#include <signal.h>
#include <stdarg.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <initializer_list>
#include <sys/ucontext.h>
#include <unistd.h>

#include "except.h"
#include "guard.h"
#include "image.h"
#include "pc_absent.h"
#include "pc_natives.h"
#include "pc_rows.h"
#include "pcimage.h"
#include "win.h"
#include "../../port/pe/zero_read.cpp"

VpGuard vp_guard;
namespace vp {
uint64_t thread_base() { return 1; }
uint64_t pc_base() { return 0x10; }
uint64_t pc_size() { return 0; }
bool pc_page_runs(uint64_t) { return false; }
bool host_memory_fault(uint64_t at, bool writing) { return !writing && at - 0x123400000000 < 0x4000; }  // nothing is there, and our list had it a moment ago (cases_seh.cpp)
namespace pe {
bool pc_native_at(uint32_t, uint64_t*) { return false; }
uint64_t pc_native_gate() { return 0; }
bool pc_absent_read(uint64_t) { return false; }
RowTurn pc_row_turn(uint32_t, const uint64_t*, const uint64_t*, const PcRow**) { return RowTurn::Unknown; }
uint64_t pc_bridge() { return 0; }
__attribute__((noinline)) static uint64_t our_strlen(const char* s) { uint64_t n = 0; while (s[n]) n++; return n; }  // a function of ours that reads for a mod
bool guard_layer(uint64_t at) { return at - reinterpret_cast<uint64_t>(&our_strlen) < 0x80; }

namespace {
Image g_image;
Module g_module;
int g_seen, g_said;
}
const Module* module_at(const void* address) { return g_image.base && g_image.holds(reinterpret_cast<uint64_t>(address)) ? &g_module : nullptr; }
ExceptionThread& exceptions_now() { static ExceptionThread t; return t; }
void end_program() { printf("terminate\n"), fflush(stdout), _Exit(3); }
void logf(const char* format, ...) {
    va_list args;
    va_start(args, format);
    if (strstr(format, "our list still had it")) g_said++;
    else vprintf(format, args), putchar('\n');
    va_end(args);
}

namespace {
[[noreturn]] void c_abort() { printf("abort\n"), fflush(stdout), _Exit(3); }
using Fn = MsFn<int>;
void init(Fn* p, Fn* end) { for (; p < end; p++) if (*p) (*p)(); }
int init_e(Fn* p, Fn* end) { init(p, end); return 0; }
void* c_malloc(uint64_t n) { return malloc(n); }
void c_free(void* p) { free(p); }
void* c_calloc(uint64_t n, uint64_t e) { return calloc(n, e); }
void* c_realloc(void* p, uint64_t n) { return realloc(p, n); }
int zero() { return 0; }
int on_their_way() { return exceptions_now().unwinding; }
void* set_translator(void* f) { void* const was = exceptions_now().translator; return exceptions_now().translator = f, was; }
int one() { return 1; }
void nothing() {}
void* g_slots[64];
uint32_t tls_new() { static uint32_t n; return n++; }
void* tls_get(uint32_t i) { return g_slots[i & 63]; }
int tls_set(uint32_t i, void* v) { return g_slots[i & 63] = v, 1; }
void now(uint64_t* out) { *out = 133000000000000000ull; }
int counter(int64_t* out) { static int64_t n; return *out = ++n * 1000, 1; }
const void* c_memchr(const void* p, int c, uint64_t n) { return memchr(p, c, n); }
const char* c_strchr(const char* p, int c) { return strchr(p, c); }
uint64_t query(const void* p, uint8_t* out, uint64_t n) { memset(out, 0, n); *reinterpret_cast<uint64_t*>(out) = reinterpret_cast<uint64_t>(p) & ~0xfffull; *reinterpret_cast<uint32_t*>(out + 36) = 0x40; return 48; }
void* pc_to_header(uint64_t, void** base) { return *base = g_image.base; }
int c_errno_value;
int* c_errno() { return &c_errno_value; }

const Row kRows[] = {
    VP_ROW_AS("__uncaught_exceptions", on_their_way), VP_ROW_AS("_set_se_translator", set_translator), // the C runtime's in the game
    VP_ROW_AS("malloc", c_malloc), VP_ROW_AS("free", c_free), VP_ROW_AS("calloc", c_calloc), VP_ROW_AS("realloc", c_realloc), VP_ROW_AS("abort", c_abort),
    VP_ROW_AS("strlen", our_strlen), VP_ROW_AS("strcmp", strcmp), VP_ROW_AS("strncmp", strncmp), VP_ROW_AS("memcmp", memcmp), VP_ROW_AS("memchr", c_memchr), VP_ROW_AS("strchr", c_strchr),
    VP_ROW_AS("_initterm", init), VP_ROW_AS("_initterm_e", init_e), VP_ROW_AS("_initialize_onexit_table", zero), VP_ROW_AS("_register_onexit_function", zero), VP_ROW_AS("_errno", c_errno),
    VP_ROW_AS("TlsAlloc", tls_new), VP_ROW_AS("TlsGetValue", tls_get), VP_ROW_AS("TlsSetValue", tls_set), VP_ROW_AS("EnterCriticalSection", nothing), VP_ROW_AS("LeaveCriticalSection", nothing),
    VP_ROW_AS("InitializeCriticalSection", nothing), VP_ROW_AS("DeleteCriticalSection", nothing), VP_ROW_AS("TryEnterCriticalSection", one), VP_ROW_AS("GetLastError", zero), VP_ROW_AS("SetLastError", nothing),
    VP_ROW_AS("GetSystemTimeAsFileTime", now), VP_ROW_AS("QueryPerformanceCounter", counter), VP_ROW_AS("QueryPerformanceFrequency", counter), VP_ROW_AS("GetCurrentProcessId", one),
    VP_ROW_AS("GetCurrentThreadId", one), VP_ROW_AS("GetCurrentThread", one), VP_ROW_AS("GetCurrentProcess", one), VP_ROW_AS("GetTickCount", one), VP_ROW_AS("VirtualQuery", query),
    VP_ROW_AS("VirtualProtect", one), VP_ROW_AS("RtlPcToFileHeader", pc_to_header), VP_ROW_AS("GetModuleHandleA", zero), VP_ROW_AS("CreateEventA", one), VP_ROW_AS("DuplicateHandle", one),
    VP_ROW_AS("GetThreadPriority", zero), VP_ROW_AS("CreateSemaphoreA", one), VP_ROW_AS("Sleep", nothing), VP_ROW_AS("SetEvent", one), VP_ROW_AS("CloseHandle", one), VP_ROW_AS("WaitForSingleObject", zero),
};
struct Missing { const char* name; } g_missing[256];
int g_missing_count;
VP_MS uint64_t missing(uint32_t i) { return printf("not here: %s\n", g_missing[i].name), 0; }

void* resolve(const char*, const char* name, uint32_t) {
    const Table& ours = *except_table();
    for (size_t i = 0; i < ours.count; i++)
        if (name && !strcmp(ours.rows[i].name, name)) return ours.rows[i].fn;
    for (const Row& r : kRows)
        if (name && !strcmp(r.name, name)) return r.fn;
    static uint8_t* const stubs = static_cast<uint8_t*>(mmap(nullptr, 0x4000, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON, -1, 0));
    const int i = g_missing_count++;
    g_missing[i].name = name ? strdup(name) : "(a number)";
    uint8_t* const at = stubs + i * 24;
    const uint8_t code[11] = {0xb9, static_cast<uint8_t>(i), 0, 0, 0, 0xff, 0x25, 0, 0, 0, 0};
    const uint64_t to = reinterpret_cast<uint64_t>(&missing);
    memcpy(at, code, sizeof code), memcpy(at + sizeof code, &to, sizeof to);
    return at;
}

// What signals.cpp does on the console: a fault goes to fault_handle, and through the signal frame back.
void on_fault(int sig, siginfo_t* info, void* context) {
    const mcontext_t m = static_cast<ucontext_t*>(context)->uc_mcontext;
    uint64_t* const at[16] = {&m->__ss.__rax, &m->__ss.__rcx, &m->__ss.__rdx, &m->__ss.__rbx, &m->__ss.__rsp, &m->__ss.__rbp, &m->__ss.__rsi, &m->__ss.__rdi,
                              &m->__ss.__r8, &m->__ss.__r9, &m->__ss.__r10, &m->__ss.__r11, &m->__ss.__r12, &m->__ss.__r13, &m->__ss.__r14, &m->__ss.__r15};
    FaultRegs r;
    for (int i = 0; i < 16; i++) r.reg[i] = *at[i];
    memcpy(r.xmm, &m->__fs.__fpu_xmm0, sizeof r.xmm), r.rip = m->__ss.__rip, r.flags = m->__ss.__rflags;
    g_seen++;
    if (!fault_handle(sig == SIGFPE ? kDivideByZero : sig == SIGILL ? kIllegal : kAccessViolation, reinterpret_cast<uint64_t>(info->si_addr), m->__es.__err & 2, &r))
        printf("fault nobody handles at %#llx (dll %#llx)\n", static_cast<unsigned long long>(r.rip), static_cast<unsigned long long>(r.rip - reinterpret_cast<uint64_t>(g_image.base))), fflush(stdout), _Exit(4);
    for (int i = 0; i < 16; i++) *at[i] = r.reg[i];
    memcpy(&m->__fs.__fpu_xmm0, r.xmm, sizeof r.xmm), m->__ss.__rip = r.rip;
}
}
}
}

using namespace vp::pe;
int main(int argc, char** argv) {
    if (argc < 2) return printf("host test.dll\n"), 2;
    alarm(10);  // an unwind that goes round in circles must not keep the machine busy
    FILE* const f = fopen(argv[1], "rb");
    if (!f) return perror(argv[1]), 2;
    fseek(f, 0, SEEK_END);
    const size_t size = static_cast<size_t>(ftell(f));
    rewind(f);
    uint8_t* const file = static_cast<uint8_t*>(malloc(size));
    if (fread(file, 1, size, f) != size) return 2;
    fclose(f);
    struct sigaction ours = {};
    ours.sa_sigaction = &on_fault, ours.sa_flags = SA_SIGINFO | SA_NODEFER;
    for (const int sig : {SIGSEGV, SIGBUS, SIGILL, SIGFPE}) sigaction(sig, &ours, nullptr);
    if (mmap(&g_room, sizeof g_room, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) != &g_room) return perror("g_room"), 2;  // on the console all of our memory may run
    static uint64_t teb[64];
    teb[6] = reinterpret_cast<uint64_t>(teb), teb[1] = ~0ull;
    __asm__("movq %0, %%gs:0x30" : : "r"(teb));
    const uint32_t room = image_room(file, size);
    uint8_t* const at = static_cast<uint8_t*>(mmap(nullptr, room, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON, -1, 0));
    const Status s = image_load(file, size, at, room, &resolve, &g_image);
    if (s != Status::Ok) return printf("%s\n", status_name(s)), 2;
    g_module = {"test.dll", "test.dll", g_image.base, g_image.size, &g_image, nullptr, false};
    if (g_image.entry && !reinterpret_cast<MsFn<int, void*, uint32_t, void*>>(g_image.entry)(g_image.base, 1, nullptr)) return printf("DllMain says no\n"), 2;
    const auto count = reinterpret_cast<MsFn<int>>(image_export(g_image, "eh_count"));
    const auto name = reinterpret_cast<MsFn<const char*, int>>(image_export(g_image, "eh_name")), want = reinterpret_cast<MsFn<const char*, int>>(image_export(g_image, "eh_want")),
               run = reinterpret_cast<MsFn<const char*, int>>(image_export(g_image, "eh_run"));
    int bad = 0;
    for (int i = 0; i < count(); i++) {
        printf("%-24s ", name(i)), fflush(stdout);
        const char* const got = run(i);
        const bool same = !strcmp(got, want(i));
        bad += !same;
        printf("%s %s%s%s\n", got, same ? "ok" : "BAD", same ? "" : ", wanted ", same ? "" : want(i));
    }
    printf("%s: %d of %d good, %d faults handled, told %d times that our list was behind\n", argv[1], count() - bad, count(), g_seen, g_said);
    return bad != 0;
}
