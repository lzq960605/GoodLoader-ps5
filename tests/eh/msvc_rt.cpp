// The little that clang's MSVC target wants from a C++ runtime. With EH_STATIC the DLL also brings its own __CxxFrameHandler3, which works
// like the one a mod with a static runtime carries: it asks RtlUnwindEx for a consolidated unwind and runs the catch block in the callback.
typedef unsigned long long u64;
typedef decltype(sizeof 0) size_t;
extern "C" int _fltused = 0;
class type_info { public: virtual ~type_info(); void* spare; char name[1]; };
type_info::~type_info() {}
__attribute__((used)) static type_info g_brings_the_table{};
extern "C" [[noreturn]] void __std_terminate() { __builtin_trap(); }
void operator delete(void*) noexcept {}
void operator delete(void*, size_t) noexcept {}
extern "C" int atexit(void (*)()) { return 0; }
extern "C" int DllMainCRTStartup(void*, unsigned, void*) { return 1; }

#ifdef EH_STATIC
extern "C" const bool kStaticRuntime = true;
extern "C" char __ImageBase;
struct Record { unsigned code, flags; Record* next; void* address; unsigned count, pad; u64 info[15]; };
struct Row { unsigned begin, end, unwind; };
struct Asked { u64 pc, image; const Row* fn; u64 frame, target; void* context; void* handler; const unsigned* data; void* history; unsigned scope, fill; };
struct FuncInfo { unsigned magic, states, unwind_map, tries, try_map, ips, ip_map, help, types, flags; };
struct UnwindRow { int to; unsigned action; };
struct TryRow { int low, high, catch_high; unsigned catches, catch_map; };
struct CatchRow { unsigned adjectives, type; int object; unsigned handler, frame; };
struct IpRow { unsigned ip; int state; };
struct Thrown { unsigned attributes, destroy, forward, types; };
struct Type { unsigned properties, type; int shift, table, in_table; unsigned size, copy; };
extern "C" __declspec(dllimport) void RaiseException(unsigned code, unsigned flags, unsigned count, const u64* info);
extern "C" __declspec(dllimport) void RtlUnwindEx(void* frame, void* ip, Record* r, void* value, void* context, void* history);
template <class T> static const T* at(u64 base, unsigned rva) { return reinterpret_cast<const T*>(base + rva); }

struct Caught { const Record* record; Caught* outer; bool again; };
static Caught* g_caught;
constexpr unsigned kCpp = 0xE06D7363, kConsolidate = 0x80000029;
constexpr int kNoHelp = -2;

extern "C" [[noreturn]] void _CxxThrowException(void* object, const void* info) {
    u64 args[4] = {0x19930520, reinterpret_cast<u64>(object), reinterpret_cast<u64>(info), reinterpret_cast<u64>(&__ImageBase)};
    if (!info) { g_caught->again = true; for (int i = 0; i < 4; i++) args[i] = g_caught->record->info[i]; }
    RaiseException(kCpp, 1, 4, args);
    __builtin_unreachable();
}
static void destroy(const Record* r) { const Thrown* const t = reinterpret_cast<const Thrown*>(r->info[2]); if (t->destroy) reinterpret_cast<void (*)(u64)>(r->info[3] + t->destroy)(r->info[1]); }

static u64 call_catch(Record* r) {
    const u64 frame = r->info[1];
    const FuncInfo& f = *reinterpret_cast<const FuncInfo*>(r->info[2]);
    int* const help = reinterpret_cast<int*>(frame + f.help);
    Caught me = {reinterpret_cast<const Record*>(r->info[4]), g_caught, false};
    g_caught = &me;
    u64 to = 0;
    __try { to = reinterpret_cast<u64 (*)(u64, u64)>(r->info[5])(frame, frame); }
    __finally { g_caught = me.outer; if (!me.again) destroy(me.record); }
    *help = kNoHelp;
    return to;
}
static int state_at(const Asked* d, const FuncInfo& f) {
    const IpRow* const rows = at<IpRow>(d->image, f.ip_map);
    int state = -1;
    for (unsigned i = 0; i < f.ips && rows[i].ip <= d->pc - d->image; i++) state = rows[i].state;
    return state;
}
static bool same(const char* a, const char* b) { while (*a && *a == *b) a++, b++; return *a == *b; }
static const Type* match(const Record* r, const Asked* d, const CatchRow& c) {
    const u64 base = r->info[3];
    const Thrown* const t = reinterpret_cast<const Thrown*>(r->info[2]);
    const unsigned* const list = at<unsigned>(base, t->types);
    for (unsigned i = 0; i < list[0]; i++) {
        const Type* const k = at<Type>(base, list[1 + i]);
        if (same(at<char>(d->image, c.type + 16), at<char>(base, k->type + 16)) && !(t->attributes & 7 & ~c.adjectives)) return k;
    }
    return nullptr;
}
static u64 moved(u64 p, const Type& k) { return p + static_cast<u64>(static_cast<long long>(k.shift)) + (k.table < 0 ? 0 : static_cast<u64>(static_cast<long long>(k.table + *reinterpret_cast<const int*>(*reinterpret_cast<const u64*>(p + static_cast<u64>(k.table)) + static_cast<u64>(k.in_table))))); }

extern "C" int __CxxFrameHandler3(Record* r, u64 frame, void*, Asked* d) {
    const FuncInfo& f = *at<FuncInfo>(d->image, *d->data);
    const TryRow* const tries = at<TryRow>(d->image, f.try_map);
    u64 parent = frame;
    const TryRow* in = nullptr;
    for (unsigned t = 0; t < f.tries; t++)
        for (unsigned i = 0; i < tries[t].catches; i++) {
            const CatchRow& c = at<CatchRow>(d->image, tries[t].catch_map)[i];
            if (c.handler == d->fn->begin) in = &tries[t], parent = *reinterpret_cast<const u64*>(frame + c.frame);
        }
    int* const help = reinterpret_cast<int*>(parent + f.help);
    int state = state_at(d, f);
    if (r->flags & 0x66) {
        const bool here = (r->flags & 0x20) && r->code == kConsolidate;
        if (*help != kNoHelp) state = *help;
        const int stop = here ? static_cast<int>(r->info[3]) : in ? in->high : -1;
        while (state > stop) {
            const UnwindRow row = at<UnwindRow>(d->image, f.unwind_map)[state];
            *help = row.to;
            if (row.action) reinterpret_cast<void (*)(u64, u64)>(d->image + row.action)(parent, parent);
            state = row.to;
        }
        return 1;
    }
    if (r->code != kCpp) return 1;
    if (state > *help) *help = state; else state = *help;
    for (unsigned t = 0; t < f.tries; t++) {
        if (state < tries[t].low || state > tries[t].high || (in && tries[t].low <= in->high)) continue;
        for (unsigned i = 0; i < tries[t].catches; i++) {
            const CatchRow& c = at<CatchRow>(d->image, tries[t].catch_map)[i];
            const Type* const k = c.type ? match(r, d, c) : nullptr;
            if (c.type && !k) continue;
            if (k && c.object) {
                u64* const slot = reinterpret_cast<u64*>(parent + static_cast<u64>(static_cast<long long>(c.object)));
                if (c.adjectives & 8) *slot = moved(r->info[1], *k);
                else if (!(k->properties & 1) && k->copy) reinterpret_cast<void (*)(u64, u64, int)>(r->info[3] + k->copy)(reinterpret_cast<u64>(slot), moved(r->info[1], *k), 1);
                else for (unsigned n = 0; n < k->size; n++) reinterpret_cast<char*>(slot)[n] = reinterpret_cast<const char*>(r->info[1])[n];
                if (!(c.adjectives & 8) && k->properties & 1 && k->size == 8 && *slot) *slot = moved(*slot, *k);
            }
            Record w = {kConsolidate, 1, nullptr, nullptr, 6, 0, {reinterpret_cast<u64>(&call_catch), parent, reinterpret_cast<u64>(&f), static_cast<u64>(static_cast<long long>(tries[t].low - 1)), reinterpret_cast<u64>(r), d->image + c.handler}};
            RtlUnwindEx(reinterpret_cast<void*>(frame), reinterpret_cast<void*>(d->pc), &w, nullptr, d->context, d->history);
        }
    }
    return 1;
}
#endif
#ifndef EH_STATIC
extern "C" const bool kStaticRuntime = false;
// for pack.py: the way to the handler of the packed tables
extern "C" int __CxxFrameHandler4(...);
extern "C" __declspec(dllexport) int (*const eh_packed)(...) = &__CxxFrameHandler4;
#endif
