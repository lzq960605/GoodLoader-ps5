#include <stdarg.h>
#include <stdlib.h>

#include "guard.h"
#include "host_api.h"
#include "pc_facts.h"
#include "win.h"

extern "C" int gettimeofday(void* tv, void* zone);

namespace vp {
namespace pe {
namespace {

// The heap of the program is the game's own; what HeapCreate makes keeps a list of its blocks, for they all go with it.
void* const kHeap = reinterpret_cast<void*>(0x10000ull);
constexpr uint32_t kZero = 8, kInPlace = 0x10;
struct Block { uint64_t size, raw; };
struct Link { Link *next, *before; };
struct Heap { Link all; };
bool made(const Heap* h) { return h && h != kHeap; }
void* HeapAlloc(Heap* heap, uint32_t flags, uint64_t n) {
    const size_t more = made(heap) ? sizeof(Link) : 0;
    if (n > ~0ull - sizeof(Block) - more) return nullptr;
    uint8_t* const raw = static_cast<uint8_t*>(malloc(n + sizeof(Block) + more));
    if (!raw) return nullptr;
    if (more) {
        Link* const l = reinterpret_cast<Link*>(raw);
        *l = {heap->all.next, &heap->all}, l->next->before = l, heap->all.next = l;
    }
    Block* const b = reinterpret_cast<Block*>(raw + more);
    b->size = n, b->raw = reinterpret_cast<uint64_t>(raw); // as the C runtime's blocks: its free() takes those of the program's heap too
    if (flags & kZero) memset(b + 1, 0, n);
    return b + 1;
}
Block& head(const void* p) { return static_cast<Block*>(const_cast<void*>(p))[-1]; }
int HeapFree(Heap* heap, uint32_t, void* p) {
    if (!p) return 1;
    if (made(heap)) { const Link* const l = reinterpret_cast<Link*>(head(p).raw); l->next->before = l->before, l->before->next = l->next; }
    return free(reinterpret_cast<void*>(head(p).raw)), 1;
}
void* HeapReAlloc(Heap* heap, uint32_t flags, void* old, uint64_t n) {
    if (!old) return nullptr;
    const uint64_t had = head(old).size;
    if (n <= had && (flags & kInPlace || n > had / 2)) return head(old).size = n, old;
    void* const p = flags & kInPlace ? nullptr : HeapAlloc(heap, flags, n);
    if (!p) return nullptr;
    memcpy(p, old, had < n ? had : n);
    return HeapFree(heap, 0, old), p;
}
uint64_t HeapSize(void*, uint32_t, const void* p) { return head(p).size; }
Heap* GetProcessHeap() { return static_cast<Heap*>(kHeap); }
Heap* HeapCreate(uint32_t, uint64_t, uint64_t) {
    Heap* const h = static_cast<Heap*>(malloc(sizeof *h));
    return h ? h->all = {&h->all, &h->all}, h : (set_error(kErrNoMemory), nullptr);
}
int HeapDestroy(Heap* h) {
    if (!made(h)) return answer(false, kErrBadHandle);
    for (Link *l = h->all.next, *next; l != &h->all; l = next) next = l->next, free(l);
    return free(h), 1;
}
int heap_fine() { return 1; }
int HeapWalk(void*, void*) { return answer(false, 259); }
uint64_t HeapCompact(void*, uint32_t) { return 16u << 20; }
int HeapQueryInformation(void*, int what, uint32_t* out, uint64_t cap, uint64_t* need) {
    constexpr uint32_t kLowFragmentation = 2;
    if (need) *need = sizeof *out;
    if (what || !out || cap < sizeof *out) return answer(false, what ? kErrBadParameter : kErrTooSmall);
    return *out = kLowFragmentation, 1;
}
uint32_t GetProcessHeaps(uint32_t n, void** out) { return n ? void(*out = kHeap) : void(), 1; }

uint64_t file_time() {
    constexpr uint64_t kFrom1601 = 11644473600ull;
    int64_t tv[2] = {};
    gettimeofday(tv, nullptr);
    const uint64_t us = static_cast<uint64_t>(tv[1] & 0xffffffff);
    return ((static_cast<uint64_t>(tv[0]) + kFrom1601) * 1000000 + us) * 10;
}
void GetSystemTimeAsFileTime(uint64_t* out) { thread_polls(); *out = file_time(); }
constexpr int64_t kTicks = 10000000, kAwake = 3600 * kTicks;
int QueryPerformanceFrequency(int64_t* out) { return *out = kTicks, 1; }
int QueryPerformanceCounter(int64_t* out) {
    thread_polls();
    static const uint64_t first = clock_fine_us();
    return *out = static_cast<int64_t>(clock_fine_us() - first) * (kTicks / 1000000) + kAwake, 1;
}
int CompareFileTime(const uint64_t* a, const uint64_t* b) { return *a < *b ? -1 : *a > *b; }
struct SystemInfo { uint32_t arch, page; uint64_t low, high, mask; uint32_t count, type, granularity; uint16_t level, revision; };
static_assert(sizeof(SystemInfo) == 48, "SYSTEM_INFO");
void GetSystemInfo(SystemInfo* out) { *out = {9, 0x1000, 0x10000, 0x7ffffffeffff, kCoreMask, kCores, 8664, 0x10000, 23, 0}; }
uint64_t GetTickCount64() { thread_polls(); return clock_ms(); }
uint32_t GetTickCount() { thread_polls(); return clock_ms(); }

uint32_t time_period(uint32_t) { return 0; }

uint32_t GetLastError() { return thread_now()->last_error; }
void SetLastError(uint32_t e) { set_error(e); }
void* GetCurrentProcess() { return reinterpret_cast<void*>(~0ull); }
uint32_t GetCurrentProcessId() { return 1; }
int GetExitCodeProcess(void*, uint32_t* out) { return *out = 259, 1; }
int TerminateProcess(void*, uint32_t code) {
    logf("the mod closes the game (code %#x)", code);
    if (!code) guard_asked();
    __builtin_trap();
}
void ExitProcess(uint32_t code) { TerminateProcess(nullptr, code); }
void* same_pointer(void* p) { return p; }
void GetStartupInfoW(uint32_t* out) {
    constexpr uint32_t kSize = 104;
    memset(out, 0, kSize);
    out[0] = kSize;
}
const char* GetCommandLineA() { return "game.exe"; }
const wchar_t* GetCommandLineW() { return L"game.exe"; }
int IsProcessorFeaturePresent(uint32_t f) { // of a PS5's processor. Not 23: then a runtime that gives up would stop with int 29h instead of an exception
    constexpr uint64_t kHas = 1ull << 3 | 1ull << 6 | 1ull << 8 | 1ull << 9 | 1ull << 10 | 1ull << 12 | 1ull << 13 | 1ull << 14 | 1ull << 17 | 1ull << 28 | 1ull << 32 | 1ull << 36 | 1ull << 37 | 1ull << 38 | 1ull << 39 | 1ull << 40;
    return f < 64 && kHas >> f & 1;
}
int IsDebuggerPresent() { return 0; }
void* SetUnhandledExceptionFilter(void*) { return nullptr; }

void OutputDebugStringA(const char* s) { host_log(s); }

int lstrlenW(const wchar_t* s) {
    int n = 0;
    while (s && s[n]) n++;
    return n;
}
int CompareStringOrdinal(const wchar_t* a, int na, const wchar_t* b, int nb, int ignore_case) {
    constexpr int kLess = 1, kEqual = 2, kMore = 3;
    if (na < 0) na = lstrlenW(a);
    if (nb < 0) nb = lstrlenW(b);
    auto fold = [&](wchar_t c) { return ignore_case && c >= 'a' && c <= 'z' ? static_cast<wchar_t>(c - 32) : c; };
    for (int i = 0; i < na && i < nb; i++)
        if (fold(a[i]) != fold(b[i])) return fold(a[i]) < fold(b[i]) ? kLess : kMore;
    return na == nb ? kEqual : na < nb ? kLess : kMore;
}
int narrow_text(uint32_t page, uint32_t flags, const wchar_t* in, int n, char* out, int cap, const char* other, int* used) {
    if (used) *used = 0;
    if (!in || !n) return answer(false, kErrBadParameter);
    const int got = WideCharToMultiByte(page, flags, in, n, out, cap, other, nullptr);
    return got ? got : answer(false, kErrTooSmall);
}
int wide_text(uint32_t page, uint32_t flags, const char* in, int n, wchar_t* out, int cap) {
    if (!in || !n) return answer(false, kErrBadParameter);
    const int got = MultiByteToWideChar(page, flags, in, n, out, cap);
    return got ? got : answer(false, kErrTooSmall);
}

const Row kRows[] = {
    VP_ROW(HeapAlloc), VP_ROW(HeapFree), VP_ROW(HeapReAlloc), VP_ROW(HeapSize), VP_ROW(GetProcessHeap), VP_ROW(GetProcessHeaps), VP_ROW(HeapCreate), VP_ROW(HeapDestroy), VP_ROW(HeapWalk), VP_ROW(HeapCompact),
    VP_ROW(HeapQueryInformation), VP_ROW_AS("HeapSetInformation", heap_fine), VP_ROW_AS("HeapValidate", heap_fine), VP_ROW_AS("HeapLock", heap_fine), VP_ROW_AS("HeapUnlock", heap_fine),
    VP_ROW(CompareFileTime), VP_ROW(GetSystemInfo), VP_ROW_AS("GetNativeSystemInfo", GetSystemInfo), VP_ROW(GetSystemTimeAsFileTime), VP_ROW_AS("GetSystemTimePreciseAsFileTime", GetSystemTimeAsFileTime),
    VP_ROW(QueryPerformanceFrequency), VP_ROW(QueryPerformanceCounter), VP_ROW(GetTickCount64), VP_ROW(GetTickCount), VP_ROW_AS("timeGetTime", GetTickCount), VP_ROW_AS("timeBeginPeriod", time_period), VP_ROW_AS("timeEndPeriod", time_period),
    VP_ROW(GetLastError), VP_ROW(SetLastError), VP_ROW_AS("WSAGetLastError", GetLastError), VP_ROW_AS("WSASetLastError", SetLastError), VP_ROW(GetCurrentProcess), VP_ROW(GetCurrentProcessId),
    VP_ROW(GetExitCodeProcess), VP_ROW(TerminateProcess), VP_ROW(ExitProcess), VP_ROW_AS("EncodePointer", same_pointer),
    VP_ROW_AS("DecodePointer", same_pointer), VP_ROW(GetStartupInfoW), VP_ROW(GetCommandLineA), VP_ROW(GetCommandLineW),
    VP_ROW(IsProcessorFeaturePresent), VP_ROW(IsDebuggerPresent),
    VP_ROW(SetUnhandledExceptionFilter),
    VP_ROW(OutputDebugStringA),
    VP_ROW(lstrlenW), VP_ROW(CompareStringOrdinal),
    VP_ROW_AS("WideCharToMultiByte", narrow_text), VP_ROW_AS("MultiByteToWideChar", wide_text),
};
const Table kTable = table_of(kRows);

}

void logf(const char* format, ...) {
    char line[1024];
    va_list ap;
    va_start(ap, format);
    vsnprintf(line, sizeof line, format, ap);
    va_end(ap);
    host_log(line);
}

const Table* kernel_table() { return &kTable; }

}
}
