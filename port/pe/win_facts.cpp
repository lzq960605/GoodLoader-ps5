// What a program asks about the computer, the system and itself; and what it may not do to other processes.
#include <initializer_list>

#include "host_api.h"
#include "pc_facts.h"
#include "win.h"

namespace vp {
namespace pe {
namespace {

constexpr uint32_t kErrOverflow = 111, kErrNoMore = 18, kErrNoPackage = 15700, kErrOldVersion = 1150, kErrPrivilege = 1314;
constexpr uint32_t kSuiteSingleUser = 0x100, kWorkstation = 1, kNormalPriority = 0x20;
constexpr int32_t kNotImpl = static_cast<int32_t>(0x80004001u);
void* const kSelf = reinterpret_cast<void*>(~0ull);

int fine() { return answer(true, 0); }
int denied() { return answer(false, kErrAccess); }
int unsupported() { return answer(false, kErrNotSupported); }
uint32_t zero() { return 0; }
void nothing() {}

// The system's version
uint32_t GetVersion() { return kWinMajor | kWinMinor << 8 | kWinBuild << 16; }
template <class C> struct Version {
    uint32_t size, major, minor, build, platform;
    C csd[128];
    uint16_t service_major, service_minor, suite;
    uint8_t product, reserved;
};
static_assert(sizeof(Version<wchar_t>) == 284 && sizeof(Version<char>) == 156, "OSVERSIONINFOEX");
template <class C> int GetVersionEx(Version<C>* v) {
    constexpr uint32_t kShort = 20 + 128 * sizeof(C), kLong = sizeof(Version<C>);
    if (!v || (v->size != kShort && v->size != kLong)) return answer(false, kErrBadParameter);
    const uint32_t size = v->size;
    memset(static_cast<void*>(v), 0, size);
    v->size = size, v->major = kWinMajor, v->minor = kWinMinor, v->build = kWinBuild, v->platform = kWinPlatform;
    if (size == kLong) v->suite = kSuiteSingleUser, v->product = kWorkstation;
    return 1;
}
uint32_t RtlGetVersion(Version<wchar_t>* v) { return GetVersionEx(v) ? 0 : 0xc000000du; }
constexpr uint32_t kMinor = 1, kMajor = 2, kBuild = 4, kPlatform = 8, kServiceMinor = 0x10, kServiceMajor = 0x20, kSuite = 0x40, kProduct = 0x80;
uint64_t VerSetConditionMask(uint64_t mask, uint32_t types, uint8_t condition) {
    for (int i = 0; i < 8; i++)
        if (types & 1u << i) mask |= static_cast<uint64_t>(condition & 7) << 3 * i;
    return mask;
}
uint32_t condition_of(uint64_t mask, uint32_t type) { return static_cast<uint32_t>(mask >> 3 * __builtin_ctz(type)) & 7; }
bool holds(uint32_t have, uint32_t want, uint32_t condition) {
    switch (condition) {
    case 1: return have == want;
    case 2: return have > want;
    case 3: return have >= want;
    case 4: return have < want;
    case 5: return have <= want;
    default: return false;
    }
}
template <class C> int VerifyVersionInfo(const Version<C>* v, uint32_t types, uint64_t mask) {
    if (!v || !types || !mask) return answer(false, kErrBadParameter);
    const struct { uint32_t type, have, want; } kAlone[] = {{kBuild, kWinBuild, v->build}, {kPlatform, kWinPlatform, v->platform}, {kProduct, kWorkstation, v->product}};
    for (const auto& a : kAlone)
        if ((types & a.type) && !holds(a.have, a.want, condition_of(mask, a.type))) return answer(false, kErrOldVersion);
    if (types & kSuite) {
        const uint32_t common = v->suite & kSuiteSingleUser, c = condition_of(mask, kSuite);
        if (c == 6 ? common != v->suite : !common) return answer(false, kErrOldVersion);
    }
    // Version and service pack count as one number: a greater part settles it, and the condition of the first part asked holds for all of them.
    const struct { uint32_t type, have, want; } kOrder[] = {{kMajor, kWinMajor, v->major}, {kMinor, kWinMinor, v->minor}, {kServiceMajor, 0, v->service_major}, {kServiceMinor, 0, v->service_minor}};
    uint32_t condition = 0;
    for (const auto& p : kOrder) {
        if (!(types & p.type)) continue;
        if (!condition) condition = condition_of(mask, p.type);
        if (p.have != p.want) return condition != 1 && holds(p.have, p.want, condition) ? 1 : answer(false, kErrOldVersion);
    }
    return !condition || condition == 1 || condition == 3 || condition == 5 ? 1 : answer(false, kErrOldVersion);
}
int GetProductInfo(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t* out) {
    constexpr uint32_t kProfessional = 0x30;
    return out ? (*out = kProfessional, 1) : 0;
}
int IsWow64Process(void*, int* out) { return out ? (*out = 0, 1) : answer(false, kErrBadParameter); }
int IsWow64Process2(void*, uint16_t* process, uint16_t* machine) {
    if (!process) return answer(false, kErrBadParameter);
    *process = 0;
    if (machine) *machine = 0x8664;
    return 1;
}

template <class C> int GetComputerName(C* out, uint32_t* size) {
    constexpr uint32_t kLength = sizeof kComputer - 1;
    if (!size) return answer(false, kErrBadParameter);
    if (!out || *size <= kLength) return *size = kLength + 1, answer(false, kErrOverflow);
    for (uint32_t i = 0; i <= kLength; i++) out[i] = static_cast<C>(kComputer[i]);
    return *size = kLength, 1;
}
template <class C> int GetComputerNameEx(int format, C* out, uint32_t* size) {
    constexpr int kFormats = 8;
    if (format < 0 || format >= kFormats || !size) return answer(false, kErrBadParameter);
    if (format % 4 == 2) { // the domain: there is none
        if (!out || !*size) return *size = 1, answer(false, 234);
        return out[0] = 0, *size = 0, 1;
    }
    if (GetComputerName(out, size)) return 1;
    return answer(false, 234); // ERROR_MORE_DATA here, not the overflow of the short form
}

// Processors
struct Processor { uint64_t mask; uint32_t relation, pad; uint64_t info[2]; };
struct Cache { uint8_t level, ways; uint16_t line; uint32_t size, type; };
static_assert(sizeof(Processor) == 32 && sizeof(Cache) == 12, "SYSTEM_LOGICAL_PROCESSOR_INFORMATION");
constexpr uint32_t kCore = 0, kNuma = 1, kCache = 2, kPackage = 3, kGroup = 4, kAll = 0xffff;
constexpr Cache kLevels[] = {{1, 8, 64, 32 << 10, 2}, {1, 8, 64, 32 << 10, 1}, {2, 8, 64, 512 << 10, 0}};
constexpr Cache kShared = {3, 16, 64, 8 << 20, 0};
template <class F> void each_part(F part) { // relation, processors it covers, the cache if it is one
    for (uint32_t i = 0; i < kCores; i++) {
        part(kCore, 1ull << i, nullptr);
        for (const Cache& c : kLevels) part(kCache, 1ull << i, &c);
    }
    part(kCache, kCoreMask, &kShared);
    part(kNuma, kCoreMask, nullptr);
    part(kPackage, kCoreMask, nullptr);
}
int GetLogicalProcessorInformation(Processor* out, uint32_t* size) {
    if (!size) return answer(false, kErrBadParameter);
    uint32_t need = 0;
    each_part([&](uint32_t, uint64_t, const Cache*) { need += sizeof(Processor); });
    if (!out || *size < need) return *size = need, answer(false, kErrTooSmall);
    *size = need;
    each_part([&](uint32_t relation, uint64_t mask, const Cache* c) {
        *out = {mask, relation, 0, {}};
        if (c) memcpy(out->info, c, sizeof *c);
        out++;
    });
    return 1;
}
int GetLogicalProcessorInformationEx(uint32_t want, uint8_t* out, uint32_t* size) {
    if (!size || (want > kGroup && want != kAll)) return answer(false, kErrBadParameter);
    uint32_t need = 0;
    const uint32_t room = out ? *size : 0;
    const auto record = [&](uint32_t relation, uint32_t n, uint64_t mask, uint32_t mask_at, const Cache* c) {
        if (want != kAll && want != relation) return;
        if (need + n <= room) {
            uint8_t* const r = out + need;
            memset(r, 0, n);
            memcpy(r, &relation, 4), memcpy(r + 4, &n, 4);
            const uint16_t groups = 1;
            if (relation == kGroup) {
                r[8] = r[10] = 1; // maximum and active groups; the one group follows
                r[32] = r[33] = kCores;
                memcpy(r + 72, &mask, 8);
            } else {
                if (c) memcpy(r + 8, c, sizeof *c);
                memcpy(r + mask_at - 2, &groups, 2);
                memcpy(r + mask_at, &mask, 8);
            }
        }
        need += n;
    };
    each_part([&](uint32_t relation, uint64_t mask, const Cache* c) { record(relation, c ? 56 : 48, mask, c ? 40 : 32, c); });
    record(kGroup, 80, kCoreMask, 72, nullptr);
    *size = need;
    return need > room ? answer(false, kErrTooSmall) : 1;
}
struct ProcessorNumber { uint16_t group; uint8_t number, reserved; };
void GetCurrentProcessorNumberEx(ProcessorNumber* out) { if (out) *out = {}; }
uint32_t GetActiveProcessorCount(uint16_t group) { return group == 0 || group == 0xffff ? kCores : (set_error(kErrBadParameter), 0); }
uint16_t GetActiveProcessorGroupCount() { return 1; }
int GetNumaHighestNodeNumber(uint32_t* out) { return out ? (*out = 0, 1) : answer(false, kErrBadParameter); }
int GetNumaNodeProcessorMask(uint8_t node, uint64_t* out) { return !node && out ? (*out = kCoreMask, 1) : answer(false, kErrBadParameter); }
int GetNumaProcessorNode(uint8_t processor, uint8_t* node) { return node && processor < kCores ? (*node = 0, 1) : answer(false, kErrBadParameter); }
int GetProcessAffinityMask(void*, uint64_t* process, uint64_t* system) {
    if (!process || !system) return answer(false, kErrBadParameter);
    return *process = *system = kCoreMask, 1;
}
uint64_t SetThreadAffinityMask(void* h, uint64_t mask) {
    if (!handle_thread(h)) return set_error(kErrBadHandle), 0;
    return mask & kCoreMask ? kCoreMask : (set_error(kErrBadParameter), 0);
}

// Priorities and times
uint32_t GetPriorityClass(void*) { return kNormalPriority; }
int GetThreadPriorityBoost(void* h, int* off) { return handle_thread(h) && off ? (*off = 0, 1) : answer(false, kErrBadHandle); }
int SetThreadPriorityBoost(void* h, int) { return answer(handle_thread(h) != nullptr, kErrBadHandle); }
uint32_t SetThreadIdealProcessor(void* h, uint32_t) { return handle_thread(h) ? 0 : (set_error(kErrBadHandle), ~0u); }
int SetThreadIdealProcessorEx(void* h, const ProcessorNumber*, ProcessorNumber* old) {
    if (old) *old = {};
    return answer(handle_thread(h) != nullptr, kErrBadHandle);
}
int32_t GetThreadDescription(void*, wchar_t** out) { return out ? (*out = nullptr, kNotImpl) : kNotImpl; }
uint32_t GetProcessId(void* h) { return h == kSelf ? 1 : (set_error(kErrBadHandle), 0); }
void* CreateRemoteThread(void* process, void* security, uint64_t stack, void* start, void* arg, uint32_t how, uint32_t* id) {
    if (process != kSelf) return refused("a thread in another process", __builtin_return_address(0)), set_error(kErrAccess), nullptr;
    static const auto create = reinterpret_cast<MsFn<void*, void*, uint64_t, void*, void*, uint32_t, uint32_t*>>(find_windows("CreateThread"));
    return create(security, stack, start, arg, how, id);
}
uint64_t ticks_100ns() { return clock_fine_us() * 10; }
int GetThreadTimes(void* h, uint64_t* made, uint64_t* ended, uint64_t* kernel, uint64_t* user) {
    static const auto times = reinterpret_cast<MsFn<int, void*, uint64_t*, uint64_t*, uint64_t*, uint64_t*>>(find_windows("GetProcessTimes"));
    if (!handle_thread(h) || !made || !ended || !kernel || !user) return answer(false, kErrBadHandle);
    return times(kSelf, made, ended, kernel, user);
}
int QueryCycleTime(void*, uint64_t* out) { return out ? (*out = __builtin_ia32_rdtsc(), 1) : answer(false, kErrBadParameter); }
void QueryInterruptTime(uint64_t* out) { if (out) *out = ticks_100ns(); }
int QueryUnbiasedInterruptTime(uint64_t* out) { return out ? (*out = ticks_100ns(), 1) : 0; }
int GetSystemTimes(uint64_t* idle, uint64_t* kernel, uint64_t* user) {
    // shortcut: a computer that idles half the time; nobody measures the console's cores here.
    const uint64_t all = ticks_100ns() * kCores;
    if (idle) *idle = all / 2;
    if (kernel) *kernel = all / 2; // includes the idle time, as Windows counts it
    if (user) *user = all / 2;
    return 1;
}

// Memory
struct MemoryOld { uint32_t length, load; uint64_t physical, physical_free, page, page_free, virtual_, virtual_free; };
void GlobalMemoryStatus(MemoryOld* out) { if (out) *out = {sizeof *out, 75, kMemory, kMemory / 4, kMemory, kMemory / 4, 128ull << 40, 127ull << 40}; }
int GetPhysicallyInstalledSystemMemory(uint64_t* kb) { return kb ? (*kb = kMemory >> 10, 1) : answer(false, kErrBadParameter); }
int GetProcessMemoryInfo(void*, uint8_t* out, uint32_t size) {
    constexpr uint32_t kShort = 72, kLong = 80;
    if (!out || size < kShort) return answer(false, kErrTooSmall);
    const uint32_t n = size < kLong ? kShort : kLong;
    memset(out, 0, n);
    memcpy(out, &n, 4);
    const uint64_t used = 2ull << 30;
    for (uint32_t at : {8u, 16u, 56u, 64u}) memcpy(out + at, &used, 8); // working set and page file, now and at most
    if (n == kLong) memcpy(out + 72, &used, 8);
    return 1;
}
int GetProcessWorkingSetSize(void*, uint64_t* least, uint64_t* most) {
    if (!least || !most) return answer(false, kErrBadParameter);
    return *least = 200 << 10, *most = 1380 << 10, 1;
}
void* VirtualAllocEx(void* process, void* where, uint64_t n, uint32_t type, uint32_t protect) {
    static const auto alloc = reinterpret_cast<MsFn<void*, void*, uint64_t, uint32_t, uint32_t>>(find_windows("VirtualAlloc"));
    return process == kSelf ? alloc(where, n, type, protect) : (set_error(kErrAccess), nullptr);
}
uint64_t VirtualQueryEx(void* process, const void* at, void* out, uint64_t n) {
    static const auto query = reinterpret_cast<MsFn<uint64_t, const void*, void*, uint64_t>>(find_windows("VirtualQuery"));
    return process == kSelf ? query(at, out, n) : (set_error(kErrAccess), 0);
}
int VirtualProtectEx(void* process, void* at, uint64_t n, uint32_t protect, uint32_t* old) {
    static const auto protect_here = reinterpret_cast<MsFn<int, void*, uint64_t, uint32_t, uint32_t*>>(find_windows("VirtualProtect"));
    return process == kSelf ? protect_here(at, n, protect, old) : answer(false, kErrAccess);
}

// The list of processes: the game is the only one.
struct ProcessEntry { uint32_t size, usage, id; uint64_t heap; uint32_t module, threads, parent; int32_t priority; uint32_t flags; };
template <class C> int ProcessFirst(void* snapshot, ProcessEntry* out) {
    constexpr uint32_t kName = 44; // the name follows the numbers
    if (!handle_get(snapshot)) return answer(false, kErrBadHandle);
    if (!out || out->size < kName + 260 * sizeof(C)) return answer(false, kErrBadParameter);
    const uint32_t size = out->size;
    memset(out, 0, size);
    out->size = size, out->id = 1, out->threads = 1, out->priority = 8;
    C* const name = reinterpret_cast<C*>(reinterpret_cast<uint8_t*>(out) + kName);
    for (const char* p = "game.exe"; *p; p++) name[p - "game.exe"] = static_cast<C>(*p);
    return 1;
}
int no_more() { return answer(false, kErrNoMore); }
int EnumProcesses(uint32_t* ids, uint32_t size, uint32_t* got) {
    if (!ids || !got) return answer(false, kErrBadParameter);
    *got = 0;
    if (size >= 4) ids[0] = 1, *got = 4;
    return 1;
}

// Sessions, power, packages, debugging
uint32_t WTSGetActiveConsoleSessionId() { return 1; }
int ProcessIdToSessionId(uint32_t process, uint32_t* out) { return out && process == 1 ? (*out = 1, 1) : answer(false, kErrBadParameter); }
struct PowerStatus { uint8_t line, battery, percent, saver; uint32_t lifetime, full; };
int GetSystemPowerStatus(PowerStatus* out) { return out ? (*out = {1, 128, 255, 0, ~0u, ~0u}, 1) : answer(false, kErrBadParameter); }
void* PowerCreateRequest(const void*) {
    static const auto event = reinterpret_cast<MsFn<void*, void*, int, int, const wchar_t*>>(find_windows("CreateEventW"));
    return event(nullptr, 1, 0, nullptr);
}
uint32_t SetThreadExecutionState(uint32_t state) {
    static uint32_t last = 0x80000000u;
    const uint32_t before = last;
    if (state & 0x80000000u) last = state;
    return before;
}
int32_t GetNoPackage(uint32_t* length, void*) { return length ? (*length = 0, kErrNoPackage) : kErrBadParameter; }
int32_t GetNoPackageOf(void*, uint32_t* length, void*) { return GetNoPackage(length, nullptr); }
int CheckRemoteDebuggerPresent(void*, int* out) { return out ? (*out = 0, 1) : answer(false, kErrBadParameter); }
int GetProcessMitigationPolicy(void*, int, void* out, uint64_t n) {
    if (!out) return answer(false, kErrBadParameter);
    return memset(out, 0, n < 256 ? n : 256), 1;
}
void RaiseFailFastException(void*, void*, uint32_t) {
    static const auto exit_process = reinterpret_cast<MsFn<void, uint32_t>>(find_windows("ExitProcess"));
    exit_process(0xc0000602u);
}
int SetSystemClock(const void*) { return answer(false, kErrPrivilege); }

const Row kRows[] = {
    VP_ROW(GetVersion), VP_ROW_AS("GetVersionExW", GetVersionEx<wchar_t>), VP_ROW_AS("GetVersionExA", GetVersionEx<char>), VP_ROW(RtlGetVersion),
    VP_ROW(VerSetConditionMask), VP_ROW_AS("VerifyVersionInfoW", VerifyVersionInfo<wchar_t>), VP_ROW_AS("VerifyVersionInfoA", VerifyVersionInfo<char>),
    VP_ROW(GetProductInfo), VP_ROW(IsWow64Process), VP_ROW(IsWow64Process2),
    VP_ROW_AS("GetComputerNameW", GetComputerName<wchar_t>), VP_ROW_AS("GetComputerNameA", GetComputerName<char>),
    VP_ROW_AS("GetComputerNameExW", GetComputerNameEx<wchar_t>), VP_ROW_AS("GetComputerNameExA", GetComputerNameEx<char>),
    VP_ROW(GetLogicalProcessorInformation), VP_ROW(GetLogicalProcessorInformationEx), VP_ROW_AS("GetCurrentProcessorNumber", zero),
    VP_ROW(GetCurrentProcessorNumberEx), VP_ROW(GetActiveProcessorCount), VP_ROW_AS("GetMaximumProcessorCount", GetActiveProcessorCount),
    VP_ROW(GetActiveProcessorGroupCount), VP_ROW_AS("GetMaximumProcessorGroupCount", GetActiveProcessorGroupCount),
    VP_ROW(GetNumaHighestNodeNumber), VP_ROW(GetNumaNodeProcessorMask), VP_ROW(GetNumaProcessorNode), VP_ROW(GetProcessAffinityMask),
    VP_ROW_AS("SetProcessAffinityMask", fine), VP_ROW(SetThreadAffinityMask),
    VP_ROW(GetPriorityClass), VP_ROW_AS("SetPriorityClass", fine), VP_ROW(GetThreadPriorityBoost), VP_ROW(SetThreadPriorityBoost),
    VP_ROW(SetThreadIdealProcessor), VP_ROW(SetThreadIdealProcessorEx), VP_ROW(GetThreadDescription), VP_ROW(GetProcessId),
    VP_ROW(CreateRemoteThread), VP_ROW(GetThreadTimes), VP_ROW_AS("QueryThreadCycleTime", QueryCycleTime),
    VP_ROW_AS("QueryProcessCycleTime", QueryCycleTime), VP_ROW(QueryInterruptTime), VP_ROW_AS("QueryInterruptTimePrecise", QueryInterruptTime),
    VP_ROW(QueryUnbiasedInterruptTime), VP_ROW_AS("QueryUnbiasedInterruptTimePrecise", QueryInterruptTime), VP_ROW(GetSystemTimes),
    VP_ROW(GlobalMemoryStatus), VP_ROW(GetPhysicallyInstalledSystemMemory), VP_ROW_AS("K32GetProcessMemoryInfo", GetProcessMemoryInfo),
    VP_ROW(GetProcessMemoryInfo), VP_ROW(GetProcessWorkingSetSize), VP_ROW_AS("SetProcessWorkingSetSize", fine),
    VP_ROW(VirtualAllocEx), VP_ROW(VirtualQueryEx), VP_ROW(VirtualProtectEx), VP_ROW_AS("VirtualLock", fine), VP_ROW_AS("VirtualUnlock", fine),
    VP_ROW_AS("Process32First", ProcessFirst<char>), VP_ROW_AS("Process32FirstW", ProcessFirst<wchar_t>), VP_ROW_AS("Process32Next", no_more),
    VP_ROW_AS("Process32NextW", no_more), VP_ROW_AS("Heap32ListFirst", no_more), VP_ROW_AS("Heap32ListNext", no_more),
    VP_ROW_AS("K32EnumProcesses", EnumProcesses), VP_ROW(EnumProcesses),
    VP_ROW(WTSGetActiveConsoleSessionId), VP_ROW(ProcessIdToSessionId), VP_ROW(GetSystemPowerStatus), VP_ROW(PowerCreateRequest),
    VP_ROW_AS("PowerSetRequest", fine), VP_ROW_AS("PowerClearRequest", fine), VP_ROW(SetThreadExecutionState),
    VP_ROW_AS("GetCurrentPackageId", GetNoPackage), VP_ROW_AS("GetCurrentPackageFullName", GetNoPackage), VP_ROW_AS("GetCurrentPackageFamilyName", GetNoPackage),
    VP_ROW_AS("GetPackageFamilyName", GetNoPackageOf), VP_ROW_AS("GetPackageFullName", GetNoPackageOf), VP_ROW_AS("GetApplicationUserModelId", GetNoPackageOf),
    VP_ROW(CheckRemoteDebuggerPresent), VP_ROW_AS("DebugActiveProcess", denied), VP_ROW_AS("ContinueDebugEvent", denied), VP_ROW_AS("WaitForDebugEvent", denied),
    VP_ROW_AS("RegisterApplicationRestart", zero), VP_ROW_AS("UnregisterApplicationRestart", zero),
    VP_ROW(GetProcessMitigationPolicy), VP_ROW_AS("SetProcessMitigationPolicy", fine),
    VP_ROW_AS("SetProcessInformation", fine), VP_ROW_AS("SetThreadInformation", fine), VP_ROW_AS("GetProcessInformation", unsupported), VP_ROW_AS("GetThreadInformation", unsupported),
    VP_ROW_AS("InitializeProcThreadAttributeList", unsupported), VP_ROW_AS("UpdateProcThreadAttribute", unsupported), VP_ROW_AS("DeleteProcThreadAttributeList", nothing),
    VP_ROW(RaiseFailFastException), VP_ROW_AS("SetLocalTime", SetSystemClock), VP_ROW_AS("SetSystemTime", SetSystemClock),
    VP_ROW_AS("FlushProcessWriteBuffers", nothing),
};
const Table kTable = table_of(kRows);

}

const Table* facts_table() { return &kTable; }

}
}
