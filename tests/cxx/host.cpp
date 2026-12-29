// Our C++ library (port/cxx) started by the part of the loader that starts it in the game, and a test mod of ours that uses it. run.sh builds and starts it.
// Our own test mod only: a stranger's is never run here.
#include "../threads.h"

#include "cxx.h"
#include "except.h"
#include "folders.h"
#include "pc_absent.h"
#include "pc_natives.h"
#include "pc_rows.h"
#include "vfs.h"
#include "win_crt.h"

extern "C" int getPadState(void*) { return 0; }
using namespace vp;
using namespace vp::pe;

namespace vp {
bool host_memory_fault(uint64_t, bool) { return false; }
bool pc_page_runs(uint64_t) { return false; }
namespace pe {
bool guard_layer(uint64_t) { return false; }
bool read_zeros(FaultRegs*) { return false; }
bool pc_native_at(uint32_t, uint64_t*) { return false; }
uint64_t pc_native_gate() { return 0; }
bool pc_absent_read(uint64_t) { return false; }
RowTurn pc_row_turn(uint32_t, const uint64_t*, const uint64_t*, const PcRow**) { return RowTurn::Unknown; }
uint64_t pc_bridge() { return 0; }
void refused(const char*, const void*) {}
static void* pc_to_header(const void* p, void** base) { const Module* const m = module_at(p); return *base = m ? m->base : nullptr; }
static uint8_t g_windows;
static void* module_handle(const char* name) { return name ? &g_windows : g_more_modules.back().base; }
static int module_handle_ex(uint32_t, const void* name, void** out) { return *out = module_handle(static_cast<const char*>(name)), 1; }
static void* function_of(void* h, const char* name) { return h == &g_windows ? find_windows(name) : nullptr; }
static int fine() { return 1; }
static uint64_t query(const void* p, uint64_t* out, uint64_t n) { // one page, open for everything
    memset(out, 0, n), out[0] = out[1] = reinterpret_cast<uint64_t>(p) & ~0xfffull, out[3] = 0x1000;
    return reinterpret_cast<uint32_t*>(out)[8] = 0x1000, reinterpret_cast<uint32_t*>(out)[9] = 0x40, 48;
}
static const Row kHere[] = {VP_ROW_AS("RtlPcToFileHeader", pc_to_header), VP_ROW_AS("GetModuleHandleA", module_handle), VP_ROW_AS("GetModuleHandleW", module_handle), VP_ROW_AS("GetModuleHandleExW", module_handle_ex),
    VP_ROW_AS("GetProcAddress", function_of), VP_ROW_AS("FreeLibrary", fine), VP_ROW_AS("VirtualProtect", fine), VP_ROW_AS("VirtualQuery", query)}; // win_module.cpp and the memory functions serve these in the game
static const Table kHereTable = table_of(kHere);
void* find_windows(const char* name) {
    for (const Table* const t : {crt_table(), crt_text_table(), crt_math_table(), crt_bytes_table(), crt_complex_table(), conio_table(), stdio_table(), stream_table(), vcruntime_table(), msvcrt_table(), except_table(), misc_table(), fiber_table(), async_table(), facts_table(), sync_table(), pool_table(), env_table(), message_table(), console_table(), file_table(), path_table(), kernel_table(), shell_table(), absent_table(), locale_table(), more_table(), &kHereTable})
        if (void* const f = find_row(*t, name)) return f;
    void* const f = crt_twin(name);
    return f ? f : cxx_find(name);
}
static std::vector<std::string> g_absent;
static VP_MS uint64_t missing(uint32_t i) { return printf("MISSING, and called: %s\n", g_absent[i].c_str()), fflush(stdout), _Exit(5), 0; } // in the game it answers 0
void* resolve_import(const char*, const char* name, uint32_t) {
    if (void* const f = find_windows(name)) return f;
    static uint8_t* const stubs = static_cast<uint8_t*>(mmap(nullptr, 0x4000, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON, -1, 0));
    const size_t i = g_absent.size();
    g_absent.push_back(name);
    const uint8_t code[11] = {0xb9, static_cast<uint8_t>(i), 0, 0, 0, 0xff, 0x25, 0, 0, 0, 0};
    const uint64_t to = reinterpret_cast<uint64_t>(&missing);
    return memcpy(stubs + i * 24, code, sizeof code), memcpy(stubs + i * 24 + sizeof code, &to, sizeof to), stubs + i * 24;
}
}
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    alarm(20);
    FILE* const f = argc < 2 ? nullptr : fopen(argv[1], "rb");
    if (!f) return printf("host mod.dll [the only case to run]\n"), 2;
    std::vector<uint8_t> file(1 << 22);
    const size_t size = fread(file.data(), 1, file.size(), f);
    fclose(f);
    thread_now(); // the program's own thread is there from now on
    vfs_write("mods/first.ini", "x", 1);
    cxx_announce();
    static Image mod;
    const uint32_t room = image_room(file.data(), size);
    uint8_t* const at = static_cast<uint8_t*>(mmap(nullptr, room, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON, -1, 0));
    const Status s = image_load(file.data(), size, at, room, &resolve_import, &mod);
    for (const std::string& a : g_absent) printf("not served: %s\n", a.c_str());
    for (const std::string& line : said()) if (line.find("C++ library") != std::string::npos) printf("%s\n", line.c_str());
    if (s != Status::Ok) return printf("%s\n", status_name(s)), 2;
    module_add({"cxxmod.dll", "mods\\cxxmod.dll", mod.base, mod.size, &mod, nullptr, false});
    if (!reinterpret_cast<MsFn<int, void*, uint32_t, void*>>(mod.entry)(mod.base, 1, nullptr)) return printf("DllMain says no\n"), 2;
    const auto count = reinterpret_cast<MsFn<int>>(image_export(mod, "cxx_count"));
    const auto name = reinterpret_cast<MsFn<const char*, int>>(image_export(mod, "cxx_name")), want = reinterpret_cast<MsFn<const char*, int>>(image_export(mod, "cxx_want")),
               run = reinterpret_cast<MsFn<const char*, int>>(image_export(mod, "cxx_run"));
    int bad = 0;
    for (int i = 0; i < count(); i++) {
        if (argc > 2 && strcmp(argv[2], name(i))) continue;
        printf("%-20s ", name(i));
        const char* const got = run(i);
        const bool same = !strcmp(got, want(i));
        bad += !same;
        printf(same ? "ok\n" : "BAD\n    got    %s\n    wanted %s\n", got, want(i));
    }
    const char* line = argc < 3 ? reinterpret_cast<MsFn<const char*>>(image_export(mod, "cxx_said"))() : "";
    for (const char* end; (end = strchr(line, '\n')); line = end + 1) {
        const std::string one(line, end);
        if (!was_said(one.c_str())) bad++, printf("not in the log: %s\n", one.c_str());
    }
    return printf("cxx %s: %s, %d of %d wrong\n", strrchr(argv[1], '/') + 1, bad ? "BAD" : "all good", bad, count()), bad != 0;
}
