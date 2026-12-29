// What a mod may not do here, whatever it is: start programs, use the network, write the registry. Every call gets the answer Windows gives
// where it is forbidden or where there is no connection, and the log says it once for each mod: "[mod] refused: <what>".
#include <stdlib.h>

#include <initializer_list>

#include "../../host/core/who.h"
#include "win.h"

namespace vp {
namespace pe {
namespace {

#define CALLER __builtin_return_address(0)
constexpr uint32_t kNoConnection = 12029, kNoHost = 11001, kSocketDenied = 10013;
constexpr uint64_t kNoSocket = ~0ull;

struct Said {
    char text[200];
    template <class... A> explicit Said(const char* format, A... a) { snprintf(text, sizeof text, format, a...); }
};
struct Narrow {
    char text[120] = "";
    explicit Narrow(const wchar_t* w) {
        int n = 0;
        while (reinterpret_cast<uint64_t>(w) >= 0x10000 && w[n] && n < 38) n++;
        if (n) text[WideCharToMultiByte(CP_UTF8, 0, w, n, text, sizeof text - 1, nullptr, nullptr)] = '\0';
    }
    explicit Narrow(const char* s) { if (reinterpret_cast<uint64_t>(s) >= 0x10000) snprintf(text, sizeof text, "%.110s", s); }
};
template <class C> void refuse_start(const C* what, const C* more, const void* caller) {
    const Narrow a(what), b(more);
    refused(Said("starting a program: %s", a.text[0] ? a.text : b.text).text, caller);
}

// Programs
template <class C> VP_MS int CreateProcess(const C* name, C* line, void*, void*, int, uint32_t, void*, const C*, void*, uint64_t* out) {
    if (out) out[0] = out[1] = out[2] = 0;
    return refuse_start(name, static_cast<const C*>(line), CALLER), answer(false, kErrAccess);
}
template <class C> VP_MS int CreateProcessAsUser(void*, const C* name, C* line, void*, void*, int, uint32_t, void*, const C*, void*, void*) { return refuse_start(name, static_cast<const C*>(line), CALLER), answer(false, kErrAccess); }
VP_MS uint32_t WinExec(const char* line, uint32_t) { return refuse_start(line, line, CALLER), set_error(kErrAccess), kErrAccess; }
template <class C> VP_MS uint64_t ShellExecute(void*, const C*, const C* file, const C*, const C*, int) { return refused(Said("opening %s", Narrow(file).text).text, CALLER), set_error(kErrAccess), kErrAccess; }
template <class C> struct Execute { uint32_t size, mask; void* window; const C *verb, *file, *parameters, *folder; int show; uint64_t instance; };
template <class C> VP_MS int ShellExecuteEx(Execute<C>* e) {
    if (!e) return answer(false, kErrBadParameter);
    return refused(Said("opening %s", Narrow(e->file).text).text, CALLER), e->instance = kErrAccess, answer(false, kErrAccess);
}
template <class C> VP_MS int run_system(const C* line) { return line ? refuse_start(line, line, CALLER), -1 : 0; }  // no line: is there a shell? No
template <class C> VP_MS void* open_pipe(const C* line, const C*) { return refuse_start(line, line, CALLER), nullptr; }
template <class C> VP_MS int64_t spawn(int, const C* file, const void*, const void*) { return refuse_start(file, file, CALLER), -1; }
template <class C> VP_MS int64_t replace(const C* file, const void*, const void*) { return refuse_start(file, file, CALLER), -1; }
int64_t failed() { return -1; }

// Pipes: there is no other program at the other end.
template <class C> VP_MS uint64_t CreateNamedPipe(const C* name, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, void*) {
    return refused(Said("a named pipe: %s", Narrow(name).text).text, CALLER), set_error(kErrAccess), ~0ull;
}
VP_MS int CreatePipe(void** read, void** write, void*, uint32_t) {
    if (read) *read = nullptr;
    if (write) *write = nullptr;
    return refused("a pipe", CALLER), answer(false, kErrAccess);
}
template <class C> VP_MS int WaitNamedPipe(const C*, uint32_t) { return answer(false, kErrFileNotFound); }
template <class C> VP_MS int CallNamedPipe(const C* name, void*, uint32_t, void*, uint32_t, uint32_t* got, uint32_t) {
    if (got) *got = 0;
    return refused(Said("a named pipe: %s", Narrow(name).text).text, CALLER), answer(false, kErrFileNotFound);
}

// The registry: nothing is there to read, and nothing can be written.
constexpr uint32_t kMissing = 2, kDenied = 5, kNoMore = 259;
template <class C> VP_MS uint32_t RegCreateKey(void*, const C* key, void** out) {
    if (out) *out = nullptr;
    return refused(Said("registry write: %s", Narrow(key).text).text, CALLER), kDenied;
}
template <class C> VP_MS uint32_t RegCreateKeyEx(void*, const C* key, uint32_t, C*, uint32_t, uint32_t, void*, void** out, uint32_t*) {
    if (out) *out = nullptr;
    return refused(Said("registry write: %s", Narrow(key).text).text, CALLER), kDenied;
}
template <class C> VP_MS uint32_t reg_change(void*, const C* name) { return refused(Said("registry write: %s", Narrow(name).text).text, CALLER), kDenied; }
template <class C> VP_MS uint32_t RegOpenKeyEx(void*, const C* key, uint32_t, uint32_t wants, void** out) {
    constexpr uint32_t kWrites = 0x40000000 | 0x10000000 | 2 | 4 | 0x20;
    if (out) *out = nullptr;
    return wants & kWrites ? refused(Said("registry write: %s", Narrow(key).text).text, CALLER), kDenied : kMissing;
}
uint32_t RegOpenKey(void*, const void*, void** out) { return out ? *out = nullptr : nullptr, kMissing; }
uint32_t reg_missing() { return kMissing; }
uint32_t reg_no_more() { return kNoMore; }
uint32_t reg_fine() { return kErrNone; }

// WinHTTP and WinINet: a computer without a connection. The handles are good until the first byte would leave.
uint8_t g_net[4];
void* net_handle() { return set_error(kErrNone), &g_net[0]; }
int net_fine() { return answer(true, 0); }
int net_down() { return answer(false, kNoConnection); }
VP_MS void* WinHttpConnect(void* session, const wchar_t* host, uint32_t, uint32_t) { return session ? refused(Said("network: %s", Narrow(host).text).text, CALLER), net_handle() : (set_error(kErrBadHandle), nullptr); }
template <class C> VP_MS void* InternetConnect(void*, const C* host, uint32_t, const C*, const C*, uint32_t, uint32_t, uint64_t) { return refused(Said("network: %s", Narrow(host).text).text, CALLER), net_handle(); }
template <class C> VP_MS void* InternetOpenUrl(void*, const C* url, const C*, uint32_t, uint32_t, uint64_t) { return refused(Said("network: %s", Narrow(url).text).text, CALLER), set_error(kNoConnection), nullptr; }
template <class C> VP_MS uint32_t URLDownloadToFile(void*, const C* url, const C*, uint32_t, void*) { constexpr uint32_t kCannotConnect = 0x800C0004u; return refused(Said("network: %s", Narrow(url).text).text, CALLER), kCannotConnect; }
int read_nothing(void*, void*, uint32_t, uint32_t* got) { if (got) *got = 0; return net_down(); }
int no_state(uint32_t* flags) { if (flags) *flags = 0; return 0; }

// Sockets: the program may start the library and ask it things, but gets no socket.
struct WsaData { uint16_t version, high, most, room; const char* vendor; char description[257], status[129]; };
int WSAStartup(uint16_t wants, WsaData* out) {
    if (out) memset(out, 0, sizeof *out), out->version = wants, out->high = 0x202;
    return 0;
}
VP_MS uint64_t socket(int, int, int) { return refused("network: a socket", CALLER), set_error(kSocketDenied), kNoSocket; }
VP_MS uint64_t WSASocketW(int, int, int, void*, uint32_t, uint32_t) { return refused("network: a socket", CALLER), set_error(kSocketDenied), kNoSocket; }
int socket_failed() { return set_error(kSocketDenied), -1; }
template <class C> VP_MS int getaddrinfo(const C* host, const C*, const void*, void** out) {
    if (out) *out = nullptr;
    return refused(Said("network: %s", Narrow(host).text).text, CALLER), set_error(kNoHost), static_cast<int>(kNoHost);
}
VP_MS void* gethostbyname(const char* host) { return refused(Said("network: %s", Narrow(host).text).text, CALLER), set_error(kNoHost), nullptr; }
int gethostname(char* out, int cap) {
    static const char kName[] = "console";
    return out && cap >= static_cast<int>(sizeof kName) ? memcpy(out, kName, sizeof kName), 0 : socket_failed();
}
uint32_t swap32(uint32_t v) { return __builtin_bswap32(v); }
uint16_t swap16(uint16_t v) { return __builtin_bswap16(v); }
uint32_t inet_addr(const char* s) {
    uint32_t parts[4], n = 0;
    for (; s && n < 4; n++) {
        if (*s < '0' || *s > '9') return ~0u;
        for (parts[n] = 0; *s >= '0' && *s <= '9' && parts[n] < 256; s++) parts[n] = parts[n] * 10 + static_cast<uint32_t>(*s - '0');
        if (parts[n] > 255 || (n < 3 ? *s++ != '.' : *s != '\0')) return ~0u;
    }
    return n == 4 ? parts[0] | parts[1] << 8 | parts[2] << 16 | parts[3] << 24 : ~0u;
}
void nothing() {}
int zero() { return 0; }

#define MS_ROW(name, f) {name, reinterpret_cast<void*>(&f)}
#define BOTH(name, f) MS_ROW(name "A", f<char>), MS_ROW(name "W", f<wchar_t>)
#define SAME(name, f) VP_ROW_AS(name "A", f), VP_ROW_AS(name "W", f)
const Row kRows[] = {
    BOTH("CreateProcess", CreateProcess), BOTH("CreateNamedPipe", CreateNamedPipe), MS_ROW("CreatePipe", CreatePipe), BOTH("WaitNamedPipe", WaitNamedPipe), BOTH("CallNamedPipe", CallNamedPipe), BOTH("CreateProcessAsUser", CreateProcessAsUser), MS_ROW("WinExec", WinExec), BOTH("ShellExecute", ShellExecute), BOTH("ShellExecuteEx", ShellExecuteEx),
    MS_ROW("system", run_system<char>), MS_ROW("_wsystem", run_system<wchar_t>), MS_ROW("_popen", open_pipe<char>), MS_ROW("_wpopen", open_pipe<wchar_t>),
#define SPAWN(n) MS_ROW("_spawn" n, spawn<char>), MS_ROW("_wspawn" n, spawn<wchar_t>), MS_ROW("_exec" n, replace<char>), MS_ROW("_wexec" n, replace<wchar_t>)
    SPAWN("l"), SPAWN("le"), SPAWN("lp"), SPAWN("lpe"), SPAWN("v"), SPAWN("ve"), SPAWN("vp"), SPAWN("vpe"), VP_ROW_AS("_pclose", failed), VP_ROW_AS("_cwait", failed),

    BOTH("RegCreateKey", RegCreateKey), BOTH("RegCreateKeyEx", RegCreateKeyEx), BOTH("RegOpenKeyEx", RegOpenKeyEx), SAME("RegOpenKey", RegOpenKey), BOTH("RegSetValueEx", reg_change), BOTH("RegSetValue", reg_change), BOTH("RegSetKeyValue", reg_change),
    BOTH("RegDeleteKey", reg_change), BOTH("RegDeleteKeyEx", reg_change), BOTH("RegDeleteValue", reg_change), BOTH("RegDeleteTree", reg_change), SAME("RegQueryValueEx", reg_missing), SAME("RegQueryValue", reg_missing), SAME("RegGetValue", reg_missing),
    SAME("RegEnumKeyEx", reg_no_more), SAME("RegEnumKey", reg_no_more), SAME("RegEnumValue", reg_no_more), SAME("RegQueryInfoKey", reg_missing), VP_ROW_AS("RegCloseKey", reg_fine), VP_ROW_AS("RegFlushKey", reg_fine),

    VP_ROW_AS("WinHttpOpen", net_handle), MS_ROW("WinHttpConnect", WinHttpConnect), VP_ROW_AS("WinHttpOpenRequest", net_handle), VP_ROW_AS("WinHttpSendRequest", net_down), VP_ROW_AS("WinHttpReceiveResponse", net_down),
    VP_ROW_AS("WinHttpAddRequestHeaders", net_fine), VP_ROW_AS("WinHttpSetOption", net_fine), VP_ROW_AS("WinHttpSetTimeouts", net_fine), VP_ROW_AS("WinHttpSetStatusCallback", zero), VP_ROW_AS("WinHttpCloseHandle", net_fine),
    VP_ROW_AS("WinHttpReadData", read_nothing), VP_ROW_AS("WinHttpWriteData", read_nothing), VP_ROW_AS("WinHttpQueryDataAvailable", net_down), VP_ROW_AS("WinHttpQueryHeaders", net_down), VP_ROW_AS("WinHttpQueryOption", net_down),
    VP_ROW_AS("WinHttpCrackUrl", net_down), VP_ROW_AS("WinHttpGetProxyForUrl", net_down), VP_ROW_AS("WinHttpGetIEProxyConfigForCurrentUser", net_down), VP_ROW_AS("WinHttpWebSocketCompleteUpgrade", zero),
    SAME("InternetOpen", net_handle), BOTH("InternetConnect", InternetConnect), BOTH("InternetOpenUrl", InternetOpenUrl), SAME("HttpOpenRequest", net_handle), SAME("HttpSendRequest", net_down), SAME("HttpAddRequestHeaders", net_fine),
    SAME("HttpQueryInfo", net_down), VP_ROW_AS("InternetReadFile", read_nothing), SAME("InternetSetOption", net_fine), SAME("InternetQueryOption", net_down), VP_ROW_AS("InternetQueryDataAvailable", net_down), VP_ROW_AS("InternetCloseHandle", net_fine),
    VP_ROW_AS("InternetGetConnectedState", no_state), SAME("InternetCheckConnection", net_down), SAME("InternetCrackUrl", net_down), BOTH("URLDownloadToFile", URLDownloadToFile), BOTH("URLDownloadToCacheFile", URLDownloadToFile),

    VP_ROW(WSAStartup), VP_ROW_AS("WSACleanup", zero), MS_ROW("socket", socket), MS_ROW("WSASocketW", WSASocketW), MS_ROW("WSASocketA", WSASocketW), VP_ROW_AS("closesocket", zero), VP_ROW_AS("shutdown", socket_failed),
    VP_ROW_AS("connect", socket_failed), VP_ROW_AS("WSAConnect", socket_failed), VP_ROW_AS("bind", socket_failed), VP_ROW_AS("listen", socket_failed), VP_ROW_AS("accept", socket_failed), VP_ROW_AS("send", socket_failed), VP_ROW_AS("sendto", socket_failed),
    VP_ROW_AS("recv", socket_failed), VP_ROW_AS("recvfrom", socket_failed), VP_ROW_AS("WSASend", socket_failed), VP_ROW_AS("WSARecv", socket_failed), VP_ROW_AS("select", socket_failed), VP_ROW_AS("WSAPoll", socket_failed),
    VP_ROW_AS("ioctlsocket", socket_failed), VP_ROW_AS("WSAIoctl", socket_failed), VP_ROW_AS("setsockopt", socket_failed), VP_ROW_AS("getsockopt", socket_failed), VP_ROW_AS("getsockname", socket_failed), VP_ROW_AS("getpeername", socket_failed),
    VP_ROW_AS("__WSAFDIsSet", zero), VP_ROW_AS("WSAEventSelect", socket_failed), VP_ROW_AS("WSACreateEvent", zero), MS_ROW("getaddrinfo", getaddrinfo<char>), MS_ROW("GetAddrInfoW", getaddrinfo<wchar_t>), VP_ROW_AS("freeaddrinfo", nothing),
    VP_ROW_AS("FreeAddrInfoW", nothing), MS_ROW("gethostbyname", gethostbyname), VP_ROW(gethostname), VP_ROW_AS("htonl", swap32), VP_ROW_AS("ntohl", swap32), VP_ROW_AS("htons", swap16), VP_ROW_AS("ntohs", swap16), VP_ROW(inet_addr),
    VP_ROW_AS("inet_ntoa", zero), VP_ROW_AS("inet_pton", zero), VP_ROW_AS("InetPtonW", zero), VP_ROW_AS("inet_ntop", zero), VP_ROW_AS("InetNtopW", zero),
};
const Table kTable = table_of(kRows);

struct Numbered { const char* dll; uint16_t number; const char* name; };
constexpr Numbered kNumbered[] = {
    {"ws2_32", 1, "accept"}, {"ws2_32", 2, "bind"}, {"ws2_32", 3, "closesocket"}, {"ws2_32", 4, "connect"}, {"ws2_32", 5, "getpeername"}, {"ws2_32", 6, "getsockname"}, {"ws2_32", 7, "getsockopt"}, {"ws2_32", 8, "htonl"}, {"ws2_32", 9, "htons"},
    {"ws2_32", 10, "ioctlsocket"}, {"ws2_32", 11, "inet_addr"}, {"ws2_32", 12, "inet_ntoa"}, {"ws2_32", 13, "listen"}, {"ws2_32", 14, "ntohl"}, {"ws2_32", 15, "ntohs"}, {"ws2_32", 16, "recv"}, {"ws2_32", 17, "recvfrom"}, {"ws2_32", 18, "select"},
    {"ws2_32", 19, "send"}, {"ws2_32", 20, "sendto"}, {"ws2_32", 21, "setsockopt"}, {"ws2_32", 22, "shutdown"}, {"ws2_32", 23, "socket"}, {"ws2_32", 52, "gethostbyname"}, {"ws2_32", 57, "gethostname"}, {"ws2_32", 111, "WSAGetLastError"},
    {"ws2_32", 112, "WSASetLastError"}, {"ws2_32", 115, "WSAStartup"}, {"ws2_32", 116, "WSACleanup"}, {"ws2_32", 151, "__WSAFDIsSet"}, {"oleaut32", 2, "SysAllocString"}, {"oleaut32", 4, "SysAllocStringLen"}, {"oleaut32", 6, "SysFreeString"},
    {"oleaut32", 7, "SysStringLen"}, {"oleaut32", 8, "VariantInit"}, {"oleaut32", 9, "VariantClear"}, {"oleaut32", 200, "GetErrorInfo"}, {"oleaut32", 201, "SetErrorInfo"},
};

}

const Table* refused_table() { return &kTable; }
// Some libraries are imported by number; the well-known numbers have names.
const char* name_of_number(const char* dll, uint32_t number) {
    for (const Numbered& n : kNumbered)
        if (n.number == number && !strncasecmp(dll, n.dll, strlen(n.dll))) return n.name;
    return nullptr;
}

void refused(const char* what, const void* caller) {
    constexpr int kTold = 96;
    static uint32_t told[kTold];
    static int count;
    const uint32_t mod = who() & 0xff;
    const Module* const m = mod ? nullptr : module_at(caller); // the log names the mod that runs by itself
    uint32_t h = 2166136261u ^ mod;
    for (const char* const part : {what, m ? m->name : ""})
        for (const char* s = part; *s; s++) h = (h ^ static_cast<uint8_t>(*s)) * 16777619u;
    for (int i = 0; i < count; i++)
        if (told[i] == h) return;
    if (count < kTold) told[count++] = h;
    m ? logf("refused: %s (%s)", what, m->name) : logf("refused: %s", what);
}

}
}
