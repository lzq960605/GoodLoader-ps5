// What nobody serves. A function of that kind fails the way its library fails, so that no caller takes silence for success; the common makers of objects
// are served as refusals, because only they can leave the caller's pointers empty.
#include "../../host/core/who.h"
#include "win.h"
#include "win_missing.h"

namespace vp {
namespace pe {
namespace {

constexpr uint64_t kNotImpl = 0x80004001u, kNtNotImpl = 0xc0000002u, kNoSecurity = 0x80090029u, kMinusOne = ~0ull;
constexpr uint32_t kErrNotImpl = 120, kNoSocketCall = 10045, kNoWave = 8, kNoErrno = 40;

bool begins(const char* s, const char* with) { return !strncasecmp(s, with, strlen(with)); }
template <size_t N> bool any(const char* s, const char* const (&starts)[N]) {
    for (const char* a : starts)
        if (begins(s, a)) return true;
    return false;
}

constexpr int kMissing = 512;
constexpr size_t kStubSize = 24;
struct Missing { const char *dll, *name; uint64_t told; };
Missing g_missing[kMissing];
int g_missing_count;
alignas(16) uint8_t g_stubs[kMissing][kStubSize];

VP_MS uint64_t missing_called(uint32_t i) {
    Missing& m = g_missing[i];
    const uint64_t mod = 1ull << (who() & 63);
    if (!(m.told & mod)) m.told |= mod, logf("MISSING %s!%s: the mod called it", m.dll, m.name);
    const Failure f = missing_fails(m.dll, m.name);
    if (f.error) set_error(f.error);
    return f.value;
}

void write_stub(uint8_t* at, uint32_t i) {
    const uint64_t to = reinterpret_cast<uint64_t>(&missing_called);
    const uint8_t code[11] = {0xb9, uint8_t(i), uint8_t(i >> 8), 0, 0, 0xff, 0x25, 0, 0, 0, 0};
    memcpy(at, code, sizeof code);
    memcpy(at + sizeof code, &to, sizeof to);
}

// The makers of objects: E_NOTIMPL and nothing where the object was to come.
void none(void* out) {
    if (out) *static_cast<void**>(out) = nullptr;
}
uint32_t make_third(void*, const void*, void** out) { return none(out), static_cast<uint32_t>(kNotImpl); }
uint32_t make_second(const void*, void** out) { return none(out), static_cast<uint32_t>(kNotImpl); }
uint32_t make_fourth(void*, uint32_t, const void*, void** out) { return none(out), static_cast<uint32_t>(kNotImpl); }
uint32_t make_fifth(const void*, void*, uint32_t, const void*, void** out) { return none(out), static_cast<uint32_t>(kNotImpl); }
uint32_t D3D11CreateDevice(void*, uint32_t, void*, uint32_t, const void*, uint32_t, uint32_t, void** device, uint32_t* level, void** context) {
    none(device), none(context);
    if (level) *level = 0;
    return static_cast<uint32_t>(kNotImpl);
}
uint32_t D3D11CreateDeviceAndSwapChain(void*, uint32_t, void*, uint32_t, const void*, uint32_t, uint32_t, const void*, void** chain, void** device, uint32_t* level, void** context) {
    return none(chain), D3D11CreateDevice(nullptr, 0, nullptr, 0, nullptr, 0, 0, device, level, context);
}
uint32_t D3D12SerializeRootSignature(const void*, uint32_t, void** blob, void** errors) { return none(blob), none(errors), static_cast<uint32_t>(kNotImpl); }
uint32_t D3DCompile(const void*, uint64_t, const char*, const void*, void*, const char*, const char*, uint32_t, uint32_t, void** code, void** errors) {
    return none(code), none(errors), static_cast<uint32_t>(kNotImpl);
}

const Row kRows[] = {
    VP_ROW(D3D11CreateDevice), VP_ROW(D3D11CreateDeviceAndSwapChain), VP_ROW_AS("D3D12CreateDevice", make_fourth), VP_ROW_AS("D3D12GetDebugInterface", make_second),
    VP_ROW(D3D12SerializeRootSignature), VP_ROW(D3DCompile), VP_ROW_AS("CreateDXGIFactory", make_second), VP_ROW_AS("CreateDXGIFactory1", make_second),
    VP_ROW_AS("CreateDXGIFactory2", make_third), VP_ROW_AS("DirectInput8Create", make_fourth), VP_ROW_AS("D2D1CreateFactory", make_fourth),
    VP_ROW_AS("DWriteCreateFactory", make_third), VP_ROW_AS("CoGetClassObject", make_fifth), VP_ROW_AS("RoGetActivationFactory", make_third),
    VP_ROW_AS("RoActivateInstance", make_second),
};
const Table kTable = table_of(kRows);

}

Failure missing_fails(const char* dll, const char* name) {
    static const char* const kNt[] = {"Nt", "Zw", "BCrypt"};
    static const char* const kResults[] = {"d3d", "d2d1", "dxgi", "dwrite", "dinput", "dsound", "ole32", "combase", "xaudio", "x3daudio", "xapofx", "mf", "propsys",
                                           "shcore", "uxtheme", "dwmapi", "dcomp", "windowscodecs", "wmvcore", "api-ms-win-core-winrt", "api-ms-win-core-com"};
    static const char* const kResultNames[] = {"SHCreate", "SHGetFolder", "SHGetKnownFolder", "SHGetPropertyStore", "SHGetDesktopFolder", "SHGetMalloc", "SHParseDisplayName",
                                               "DirectInput8Create", "D3D", "DXGI"};
    static const char* const kSockets[] = {"ws2_32", "wsock32", "mswsock"};
    static const char* const kNumbered[] = {"dnsapi", "netapi32", "iphlpapi", "xinput"};
    static const char* const kRuntime[] = {"msvcrt", "ucrtbase", "api-ms-win-crt", "vcruntime", "msvcr", "msvcp"};
    static const char* const kMinus[] = {"CreateFile", "FindFirst"};
    if (any(name, kNt) && !(name[0] == 'N' && name[1] == 'C')) return {kNtNotImpl, 0};
    if (begins(name, "NCrypt")) return {kNoSecurity, 0};
    if (begins(name, "Reg") || (begins(name, "SHReg"))) return {kErrNotImpl, 0};
    if (any(dll, kResults) || any(name, kResultNames) || (begins(dll, "oleaut32") && (begins(name, "Var") || begins(name, "LoadTypeLib") || begins(name, "Dispatch"))))
        return {kNotImpl, 0};
    if (any(dll, kSockets)) // lookups give a pointer, the calls give SOCKET_ERROR
        return begins(name, "get") || begins(name, "inet_") ? Failure{0, kNoSocketCall} : Failure{0xffffffffu, kNoSocketCall};
    if (any(dll, kNumbered)) return {kErrNotImpl, 0};
    if (begins(dll, "winmm") && (begins(name, "wave") || begins(name, "midi") || begins(name, "joy") || begins(name, "time") || begins(name, "mci") || begins(name, "aux") || begins(name, "mixer")))
        return {kNoWave, 0};
    if (any(dll, kRuntime)) { // errno_t functions say 0 for done
        const size_t n = strlen(name);
        return {n > 2 && !strcmp(name + n - 2, "_s") ? kNoErrno : 0u, 0};
    }
    return {any(name, kMinus) ? kMinusOne : 0, kErrNotImpl};
}

void* missing_stub(const char* dll, const char* name) {
    for (int i = 0; i < g_missing_count; i++)
        if (!strcmp(g_missing[i].name, name) && !strcasecmp(g_missing[i].dll, dll)) return g_stubs[i];
    if (g_missing_count == kMissing) return nullptr;
    const int i = g_missing_count++;
    g_missing[i] = {dll, name, 0};
    write_stub(g_stubs[i], static_cast<uint32_t>(i));
    return g_stubs[i];
}
const Table* missing_table() { return &kTable; }

}
}
