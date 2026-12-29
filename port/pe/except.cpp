#include "except.h"
#include "host_api.h"

#include <string.h>

#include "guard.h"
#include "pc_absent.h"
#include "pc_natives.h"
#include "pc_rows.h"
#include "pcimage.h"
#include "vectored.h"
#include "win.h"
#include "zero_read.h"

extern "C" {
#define VP_LOCAL __attribute__((visibility("hidden")))
VP_LOCAL void vp_pe_capture();
VP_LOCAL void vp_pe_throw();
VP_LOCAL void vp_pe_raise();
VP_LOCAL void vp_pe_unwind();
VP_LOCAL void vp_pe_local_unwind();
VP_LOCAL void vp_pe_long_jump();
VP_LOCAL void vp_pe_set_jump();
VP_LOCAL void vp_pe_set_jump_ex();
VP_LOCAL void vp_pe_current();
VP_LOCAL void vp_pe_memcpy();
VP_LOCAL void vp_pe_memmove();
VP_LOCAL void vp_pe_memset();
VP_LOCAL extern const uint8_t vp_pe_copy_begin[], vp_pe_copy_end[], vp_pe_try_end[], vp_pe_try_failed[];
[[noreturn]] VP_LOCAL void vp_pe_resume(const vp::pe::Context* c);
VP_LOCAL uint64_t vp_pe_call(uint64_t fn, uint64_t a, uint64_t b, uint64_t c, uint64_t d, const void* mark);
VP_LOCAL extern const uint8_t vp_pe_call_back[];
}

namespace vp {
namespace pe {
namespace {

constexpr uint32_t kNoReturn = 1, kUnwinding = 2, kNoTarget = 4, kTargetUnwind = 0x20, kCollided = 0x40;
constexpr uint32_t kCppCode = 0xe06d7363u, kConsolidate = 0x80000029u, kLongJump = 0x80000026u, kPlainUnwind = 0xc0000027u;
constexpr uint8_t kForSearch = 1, kForUnwind = 2, kChained = 4;
constexpr uint32_t kHasFloats = 8;
constexpr int kMaxFrames = 10000, kMostNested = 16;
enum : int { kGoOn, kSearch };

struct Record {
    uint32_t code, flags;
    Record* next;
    uint64_t address;
    uint32_t count, pad;
    uint64_t info[15];
};
struct Dispatcher {
    uint64_t pc, image;
    const FunctionRow* function;
    uint64_t frame, target;
    Context* context;
    void* handler;
    const void* data;
    void* history;
    uint32_t scope, fill;
};
static_assert(offsetof(Dispatcher, context) == 0x28 && sizeof(Dispatcher) == 0x50, "DISPATCHER_CONTEXT");

// Where a dispatch waits for the unwind that ends it: a fault is left through its signal frame, which gives the rest of the registers back.
struct Exit { void* back[5]; Context* context; };

// Left on the stack by every call into the mod made while an exception is handled (vp_pe_call). A walk that comes from inside such a call
// goes on behind the layer's own frames, as Windows does: at the place of the exception, at the frame being left (a collided unwind),
// or at the frame whose catch block runs.
struct Mark {
    enum What : uint8_t { Raised, Leaving, Caught } what;
    bool exact;
    const Context* at;
    const Exit* exit;
    const Dispatcher* asked;
    int state;
    const Record* thrown;
};
// The catch block of a function that uses the layer's own __CxxFrameHandler3 or 4: its try begins at state `low`, and `outside` is the state once it is left.
// It answers where to go on, or with `ways` which of these places.
struct Block { uint64_t fn, frame; int low, outside; const Record* thrown; uint32_t ways; uint64_t way[2]; };
// The mods see a DISPATCHER_CONTEXT; the handlers of the layer also find the rest (self tells it from a copy a mod made).
struct Asked : Dispatcher {
    const Asked* self;
    const Mark* here;
    const Mark* over;
    const Block* block;
};

const Image* image_at(uint64_t pc) {
    const Module* const m = module_at(reinterpret_cast<const void*>(pc));
    return m ? m->image : nullptr;
}
uint64_t word_at(uint64_t p) { return *reinterpret_cast<const uint64_t*>(p); }

struct Unwound { uint64_t frame; void* handler; const void* data; };

Unwound unwind(const Image& m, uint64_t pc, const FunctionRow* f, uint8_t wanted, Context* c) {
    Unwound out{};
    const uint8_t* const base = m.base;
    uint32_t offset = static_cast<uint32_t>(pc - reinterpret_cast<uint64_t>(base)) - f->begin;
    bool first = true, whole = true, trapped = false;
    for (;;) {
        const uint8_t* const info = base + f->unwind;
        const uint8_t flags = info[0] >> 3, count = info[2], frame_reg = info[3] & 15, frame_at = info[3] >> 4;
        const uint16_t* const codes = reinterpret_cast<const uint16_t*>(info + 4);
        if (first) {
            whole = offset >= info[1];
            bool ready = whole;
            for (int i = 0; i < count && !ready; i++) ready = (codes[i] >> 8 & 15) == 3 && offset >= (codes[i] & 0xff);
            out.frame = frame_reg && ready ? c->reg[frame_reg] - 16ull * frame_at : c->reg[kRsp];
        }
        for (int i = 0; i < count;) {
            const uint8_t at = codes[i] & 0xff, op = codes[i] >> 8 & 15, arg = codes[i] >> 12;
            const bool done = at <= offset;
            const uint16_t* const more = codes + i + 1;
            const uint32_t far = op == 5 || op == 9 || (op == 1 && arg) ? more[0] | uint32_t{more[1]} << 16 : 0;
            uint64_t& rsp = c->reg[kRsp];
            i++;
            switch (op) {
                case 0: if (done) c->reg[arg] = word_at(rsp), rsp += 8; break;
                case 1: if (done) rsp += arg ? far : 8u * more[0]; i += arg ? 2 : 1; break;
                case 2: if (done) rsp += 8u * arg + 8; break;
                case 3: if (done) rsp = c->reg[frame_reg] - 16ull * frame_at; break;
                case 4: if (done) c->reg[arg] = word_at(out.frame + 8u * more[0]); i += 1; break;
                case 5: if (done) c->reg[arg] = word_at(out.frame + far); i += 2; break;
                case 6: i += 1; break;
                case 7: i += 2; break;
                case 8: if (done) memcpy(&c->xmm[arg], reinterpret_cast<const void*>(out.frame + 16u * more[0]), 16); i += 1; break;
                case 9: if (done) memcpy(&c->xmm[arg], reinterpret_cast<const void*>(out.frame + far), 16); i += 2; break;
                case 10: if (done) trapped = true, c->rip = word_at(rsp + (arg ? 8 : 0)), rsp = word_at(rsp + (arg ? 8 : 0) + 24); break;
                default: break;
            }
        }
        const uint8_t* const tail = info + 4 + 2 * ((count + 1) & ~1);
        if (flags & kChained) {
            f = reinterpret_cast<const FunctionRow*>(tail);
            offset = ~0u, first = false;
            continue;
        }
        if (flags & wanted && whole) {
            uint32_t at;
            memcpy(&at, tail, 4);
            out.handler = m.base + at;
            out.data = tail + 4;
        }
        break;
    }
    if (!trapped) c->rip = word_at(c->reg[kRsp]), c->reg[kRsp] += 8;
    return out;
}

struct Walk {
    Context now;
    bool exact;  // now.rip is the instruction itself, not the return address behind a call
    const Exit* exit;
    const Mark* over;
};
struct Frame {
    uint64_t pc;
    const Image* image;
    const FunctionRow* row;
    Unwound u;
    Context caller;
};
bool look(const Walk& w, uint8_t wanted, Frame* f) {
    f->pc = w.exact ? w.now.rip : w.now.rip - 1;
    f->image = image_at(f->pc);
    if (!f->image) return false;
    f->caller = w.now, f->u = {};
    f->row = function_at(*f->image, f->pc);
    if (f->row) f->u = unwind(*f->image, f->pc, f->row, wanted, &f->caller);
    else f->caller.rip = word_at(w.now.reg[kRsp]), f->caller.reg[kRsp] += 8;
    return f->caller.reg[kRsp] > w.now.reg[kRsp];
}
void leave(Walk* w, const Frame& f) {
    constexpr uint64_t kMarkAt = 32;
    w->now = f.caller, w->exact = false, w->over = nullptr;
    if (w->now.rip != reinterpret_cast<uint64_t>(vp_pe_call_back)) return;
    const Mark* const m = w->over = reinterpret_cast<const Mark*>(word_at(w->now.reg[kRsp] + kMarkAt));
    w->now = *m->at, w->exact = m->exact;
    if (m->exit) w->exit = m->exit;
}
int call_handler(const Frame& f, const Walk& w, Record* r, Context* c, Context* theirs, uint64_t target, const Block* block, Mark* here) {
    Asked d;
    static_cast<Dispatcher&>(d) = {f.pc, reinterpret_cast<uint64_t>(f.image->base), f.row, f.u.frame, target, theirs, f.u.handler, f.u.data, nullptr, 0, 0};
    if (w.over && w.over->what == Mark::Leaving) d.scope = w.over->asked->scope;
    d.self = &d, d.here = here, d.over = w.over, d.block = block;
    if (here->what == Mark::Leaving) here->asked = &d;
    return static_cast<int>(vp_pe_call(reinterpret_cast<uint64_t>(f.u.handler), reinterpret_cast<uint64_t>(r), f.u.frame, reinterpret_cast<uint64_t>(c), reinterpret_cast<uint64_t>(&d), here));
}

[[noreturn]] void give_up(const Record& r) {
    const Module* const m = module_at(reinterpret_cast<const void*>(r.address));
    logf("exception %#x that nobody handles, at %s+%#llx", r.code, m ? m->name : "?",
         static_cast<unsigned long long>(m ? r.address - reinterpret_cast<uint64_t>(m->base) : r.address));
    __builtin_trap();
}

struct JumpBuffer { uint64_t frame, rbx, rsp, rbp, rsi, rdi, r12, r13, r14, r15, rip; uint32_t mxcsr, fpu; Xmm xmm[10]; };
static_assert(offsetof(JumpBuffer, rip) == 0x50 && offsetof(JumpBuffer, xmm) == 0x60 && sizeof(JumpBuffer) == 0x100, "_JUMP_BUFFER");
void take_jump(const JumpBuffer& b, Context* c) {
    const uint64_t kept[] = {b.r12, b.r13, b.r14, b.r15};
    c->reg[kRbx] = b.rbx, c->reg[kRsp] = b.rsp, c->reg[kRbp] = b.rbp, c->reg[kRsi] = b.rsi, c->reg[kRdi] = b.rdi, c->rip = b.rip;
    memcpy(&c->reg[12], kept, sizeof kept), memcpy(&c->xmm[6], b.xmm, sizeof b.xmm);
    c->mxcsr = b.mxcsr, c->flags |= kHasFloats;
}
void destroy_thrown(const Record& r);

// The last step of an unwind and of RtlRestoreContext. A catch block (or the callback of a consolidated unwind) still runs on top of the
// stack, because the thrown object lives down there; what it answers is the place to go on.
[[noreturn]] void land(Context* c, bool exact, const Record* r, const Exit* exit, const Block* block) {
    const bool theirs = r && r->code == kConsolidate && r->count;
    if (r && r->code == kLongJump && r->count) take_jump(*reinterpret_cast<const JumpBuffer*>(r->info[0]), c);
    if (block || theirs) {
        const Mark here{Mark::Caught, exact, c, exit, nullptr, block ? block->outside : 0, block ? block->thrown : nullptr};
        const uint64_t on = block ? vp_pe_call(block->fn, block->frame, block->frame, 0, 0, &here) : vp_pe_call(r->info[0], reinterpret_cast<uint64_t>(r), 0, 0, 0, &here);
        if (block) destroy_thrown(*block->thrown);
        c->rip = block && block->ways ? block->way[on < block->ways ? on : 0] : on;
    }
    if (!exit) vp_pe_resume(c);
    *exit->context = *c;
    __builtin_longjmp(const_cast<void**>(exit->back), 1);
}

struct Goal { uint64_t frame, ip, value; Record* record; const Block* block; };
[[noreturn]] void unwind_to(Walk w, const Goal& g) {
    Record own{kPlainUnwind, 0, nullptr, w.now.rip, 0, 0, {}};
    Record& r = g.record ? *g.record : own;
    const uint32_t flags = (r.flags & kNoReturn) | kUnwinding | (g.frame ? 0 : kNoTarget);
    for (int i = 0; i < kMaxFrames; i++) {
        Frame f;
        if (!look(w, kForUnwind, &f)) break;
        const bool last = g.frame && f.u.frame == g.frame;
        if (g.frame && f.row && f.u.frame > g.frame) break;
        if (f.u.handler) {
            Mark here{Mark::Leaving, w.exact, &w.now, w.exit, nullptr, 0, nullptr};
            r.flags = flags | (last ? kTargetUnwind : 0) | (w.over && w.over->what == Mark::Leaving ? kCollided : 0);
            call_handler(f, w, &r, &w.now, &w.now, g.ip, last ? g.block : nullptr, &here);
        }
        if (last) {
            w.now.reg[kRax] = g.value;
            if (r.code != kConsolidate && !g.block) w.now.rip = g.ip;
            land(&w.now, w.exact, &r, w.exit, g.block);
        }
        leave(&w, f);
        if (w.over && w.over->thrown && w.over->thrown->info[1] != r.info[1]) destroy_thrown(*w.over->thrown);
    }
    w.now.reg[kRax] = g.value;
    if (r.code == kLongJump && r.count) land(&w.now, false, &r, w.exit, nullptr);
    logf("an unwind did not find the frame it goes to");
    give_up(r);
}
[[noreturn]] void unwind_from(const Mark& here, const Goal& g) { unwind_to({*here.at, here.exact, here.exit, nullptr}, g); }

enum class Outcome { Nobody, GoOn, Landed };
Outcome dispatch(Record* r, Context* c, bool exact) {
    Exit exit{{}, c};
    if (__builtin_setjmp(exit.back)) return Outcome::Landed;
    Mark here{Mark::Raised, exact, c, &exit, nullptr, 0, nullptr};
    const uint32_t flags = r->flags & kNoReturn;
    Walk w{*c, exact, &exit, nullptr};
    for (int i = 0, nested = 0; i < kMaxFrames && nested < kMostNested; i++) {
        Frame f;
        if (!look(w, kForSearch, &f)) break;
        if (f.u.handler) {
            r->flags = flags;
            if (call_handler(f, w, r, c, &f.caller, 0, nullptr, &here) == kGoOn) return flags ? Outcome::Nobody : Outcome::GoOn;
        }
        leave(&w, f);
        nested += w.over && w.over->what == Mark::Raised;
    }
    return Outcome::Nobody;
}

struct Scope { uint32_t begin, end, handler, target; };
VP_MS int c_specific_handler(Record* r, uint64_t frame, Context* c, Asked* d) {
    constexpr uint32_t kAlways = 1;
    if (d->self != d) return kSearch;
    const uint32_t count = *static_cast<const uint32_t*>(d->data), pc = static_cast<uint32_t>(d->pc - d->image), to = static_cast<uint32_t>(d->target - d->image);
    const Scope* const scopes = reinterpret_cast<const Scope*>(static_cast<const uint32_t*>(d->data) + 1);
    const bool unwinding = r->flags & (kUnwinding | kNoTarget), last = r->flags & kTargetUnwind;
    for (uint32_t i = d->scope; i < count; i++) {
        const Scope& s = scopes[i];
        if (pc < s.begin || pc >= s.end) continue;
        if (unwinding) {
            if (last && s.target && to == s.target) break;
            bool stays = false;
            for (uint32_t k = 0; last && k < count && !stays; k++) stays = to >= scopes[k].begin && to < scopes[k].end && scopes[k].handler == s.handler && scopes[k].target == s.target;
            if (stays) break;
            if (!s.target) d->scope = i + 1, vp_pe_call(d->image + s.handler, 1, frame, 0, 0, d->here);
            continue;
        }
        if (!s.target) continue;
        struct { Record* r; Context* c; } both{r, c};
        const int answer = s.handler == kAlways ? 1 : static_cast<int>(vp_pe_call(d->image + s.handler, reinterpret_cast<uint64_t>(&both), frame, 0, 0, d->here));
        if (answer < 0) return kGoOn;
        if (answer > 0) unwind_from(*d->here, {frame, d->image + s.target, r->code, r, nullptr});
    }
    return kSearch;
}

template <class T> const T* rva(const Dispatcher* d, uint32_t at) { return reinterpret_cast<const T*>(d->image + at); }
// What a compiler says of a function, whatever the form: the catch blocks of its tries, what is to be destroyed when a state is left, and which state a place is in.
struct Catch { int low, high; uint32_t adjectives, type, object, handler, frame, ways, way[2]; }; // frame: where the block keeps the frame of its function
struct Step { int to; uint32_t fn, object; enum { Frame, Object, Pointer } takes; };                // takes: the frame, the object that lies at `object`, or the one a pointer there leads to

struct FuncInfo { uint32_t magic, states, unwind_map, tries, try_map, ips, ip_map, help, types, flags; };
struct UnwindRow { int32_t to; uint32_t action; };
struct TryRow { int32_t low, high, catch_high; uint32_t catches, catch_map; };
struct CatchRow { uint32_t adjectives, type, object, handler, frame; };
struct IpRow { uint32_t ip; int32_t state; };
class Plain { // __CxxFrameHandler3: one table for a function and its catch blocks
public:
    explicit Plain(const Dispatcher* by) : d(by), f(*rva<FuncInfo>(by, *static_cast<const uint32_t*>(by->data))) {}
    bool only_cpp() const { return has(1); }
    bool no_throw() const { return has(4); }
    int state_at(uint64_t at) const {
        const uint32_t pc = static_cast<uint32_t>(at - d->image);
        const IpRow* const rows = rva<IpRow>(d, f.ip_map);
        int state = -1;
        for (uint32_t i = 0; i < f.ips && rows[i].ip <= pc; i++) state = rows[i].state;
        return state;
    }
    Step step(int state) const {
        if (state >= static_cast<int>(f.states)) return {-1, 0, 0, Step::Frame};
        const UnwindRow& row = rva<UnwindRow>(d, f.unwind_map)[state];
        return {row.to, row.action, 0, Step::Frame};
    }
    template <class Fn> bool each_catch(Fn fn) const { // until one answers yes
        const TryRow* const tries = rva<TryRow>(d, f.try_map);
        for (uint32_t t = 0; t < f.tries; t++) {
            const CatchRow* const rows = rva<CatchRow>(d, tries[t].catch_map);
            for (uint32_t i = 0; i < tries[t].catches; i++)
                if (fn(Catch{tries[t].low, tries[t].high, rows[i].adjectives, rows[i].type, rows[i].object, rows[i].handler, rows[i].frame, 0, {}})) return true;
        }
        return false;
    }
    // Inside a catch block the states of its try are over, and the frame is that of the function around it.
    int floor(uint64_t* frame) const {
        int below = -1;
        const uint64_t own = *frame;
        each_catch([&](const Catch& c) { return c.handler == d->function->begin && (below = c.high, *frame = word_at(own + c.frame), true); });
        return below;
    }

private:
    bool has(uint32_t flag) const { return (f.magic & 0x1fffffff) >= 0x19930522 && f.flags & flag; }
    const Dispatcher* d;
    const FuncInfo& f;
};

struct Packing { // numbers of 1 to 5 bytes: as many low bits as are set, so many bytes follow
    const uint8_t* at;
    uint32_t number() {
        const uint32_t low = *at & 15, n = !(low & 1) ? 1 : !(low & 2) ? 2 : !(low & 4) ? 3 : !(low & 8) ? 4 : 5;
        uint32_t v = 0;
        memcpy(&v, at + (n == 5), n < 4 ? n : 4), at += n;
        return n == 5 ? v : v >> n;
    }
    uint32_t place() { uint32_t v; return memcpy(&v, at, 4), at += 4, v; }
};
class Packed { // __CxxFrameHandler4: each catch block has tables and states of its own
public:
    explicit Packed(const Dispatcher* by) : d(by), unwinds(0), tries(0), ips(0), frame_at(0) {
        Packing p = open(*static_cast<const uint32_t*>(d->data));
        head = *p.at++;
        if (head & kMore) p.number();
        if (head & kUnwinds) unwinds = p.place();
        if (head & kTries) tries = p.place();
        ips = p.place();
        if (head & kPieces) { // the code lies in several pieces, each with its own list
            Packing pieces = open(ips);
            ips = 0;
            for (uint32_t n = pieces.number(); n; n--) {
                const uint32_t begin = pieces.place(), list = pieces.place();
                if (begin == d->function->begin) ips = list;
            }
        }
        if (head & kBlock) frame_at = p.number();
    }
    bool only_cpp() const { return head & kOnlyCpp; }
    bool no_throw() const { return head & kNoThrow; }
    int state_at(uint64_t at) const {
        const uint32_t pc = static_cast<uint32_t>(at - d->image) - d->function->begin;
        int state = -1;
        if (!ips) return state;
        Packing p = open(ips);
        uint32_t ip = 0;
        for (uint32_t n = p.number(); n; n--) {
            if ((ip += p.number()) > pc) break;
            state = static_cast<int>(p.number()) - 1;
        }
        return state;
    }
    Step step(int state) const {
        Step s{-1, 0, 0, Step::Frame}, other = s;
        if (!unwinds) return s;
        Packing p = open(unwinds);
        const int count = static_cast<int>(p.number());
        const uint8_t *const first = p.at, *to = nullptr;
        if (state >= count) return s;
        for (int i = 0; i <= state; i++) to = read(&p, &s); // an entry tells how far back the next one lies; before the first is outside
        p.at = first;
        for (int i = 0; p.at < to; i++) read(&p, &other), s.to = i + 1;
        if (to == first) s.to = 0;
        return s;
    }
    template <class Fn> bool each_catch(Fn fn) const {
        if (!tries) return false;
        Packing p = open(tries);
        for (uint32_t n = p.number(); n; n--) {
            Catch c{};
            c.low = static_cast<int>(p.number()), c.high = static_cast<int>(p.number()), p.number();
            Packing q = open(p.place());
            for (uint32_t k = q.number(); k; k--) {
                const uint8_t has = *q.at++;
                c.adjectives = has & 1 ? q.number() : 0, c.type = has & 2 ? q.place() : 0, c.object = has & 4 ? q.number() : 0, c.handler = q.place(), c.ways = has >> 4 & 3;
                for (uint32_t i = 0; i < c.ways; i++) {
                    const uint32_t way = has & 8 ? q.place() : d->function->begin + q.number();
                    if (i < 2) c.way[i] = way;
                }
                if (fn(c)) return true;
            }
        }
        return false;
    }
    int floor(uint64_t* frame) const { return head & kBlock ? *frame = word_at(*frame + frame_at) : 0, -1; }

private:
    enum { kBlock = 1, kPieces = 2, kMore = 4, kUnwinds = 8, kTries = 16, kOnlyCpp = 32, kNoThrow = 64 };
    Packing open(uint32_t at) const { return {rva<uint8_t>(d, at)}; }
    static const uint8_t* read(Packing* p, Step* s) {
        const uint8_t* const at = p->at;
        const uint32_t v = p->number(), kind = v & 3; // nothing to do, an object, a pointer to one, a function that knows itself
        s->fn = kind ? p->place() : 0, s->takes = kind == 1 ? Step::Object : kind == 2 ? Step::Pointer : Step::Frame, s->object = kind == 1 || kind == 2 ? p->number() : 0;
        return at - (v >> 2);
    }
    const Dispatcher* d;
    uint8_t head;
    uint32_t unwinds, tries, ips, frame_at;
};

struct ThrowInfo { uint32_t attributes, destroy, forward, types; };
struct Catchable { uint32_t properties, type; int32_t shift, table, in_table; uint32_t size, copy; };

const Catchable* matched(const Record* r, const Dispatcher* d, const Catch& c) {
    constexpr uint32_t kConstAndSo = 7, kByReference = 8, kOnlyByReference = 2;
    constexpr size_t kName = 16;
    const char* const want = rva<char>(d, c.type + kName);
    const uint64_t base = r->info[3];
    const ThrowInfo& thrown = *reinterpret_cast<const ThrowInfo*>(r->info[2]);
    const uint32_t* const list = reinterpret_cast<const uint32_t*>(base + thrown.types);
    for (uint32_t i = 0; i < list[0]; i++) {
        const Catchable& k = *reinterpret_cast<const Catchable*>(base + list[1 + i]);
        if (strcmp(want, reinterpret_cast<const char*>(base + k.type + kName)) || (thrown.attributes & kConstAndSo & ~c.adjectives)) continue;
        if (!(k.properties & kOnlyByReference) || c.adjectives & kByReference) return &k;
    }
    return nullptr;
}
uint64_t as_base(uint64_t object, const Catchable& k) {
    const uint64_t moved = object + static_cast<uint64_t>(int64_t{k.shift});
    if (k.table < 0) return moved;
    int32_t further;
    memcpy(&further, reinterpret_cast<const void*>(word_at(object + static_cast<uint64_t>(k.table)) + static_cast<uint64_t>(int64_t{k.in_table})), sizeof further);
    return moved + static_cast<uint64_t>(k.table) + static_cast<uint64_t>(int64_t{further});
}
void give_object(const Record* r, const Asked* d, const Catch& c, const Catchable& k, uint64_t frame) {
    constexpr uint32_t kByReference = 8, kSimple = 1;
    if (!c.object) return;
    uint64_t* const slot = reinterpret_cast<uint64_t*>(frame + static_cast<uint64_t>(int64_t{static_cast<int32_t>(c.object)}));
    const uint64_t object = r->info[1];
    if (c.adjectives & kByReference) return void(*slot = as_base(object, k));
    if (!(k.properties & kSimple) && k.copy) return void(vp_pe_call(r->info[3] + k.copy, reinterpret_cast<uint64_t>(slot), as_base(object, k), 1, 0, d->here));
    memcpy(slot, reinterpret_cast<const void*>(k.properties & kSimple ? object : as_base(object, k)), k.size);
    if (k.properties & kSimple && k.size == sizeof *slot && *slot) *slot = as_base(*slot, k);
}
void destroy_thrown(const Record& r) {
    const ThrowInfo* const thrown = r.code == kCppCode ? reinterpret_cast<const ThrowInfo*>(r.info[2]) : nullptr;
    if (thrown && thrown->destroy) reinterpret_cast<MsFn<void, uint64_t>>(r.info[3] + thrown->destroy)(r.info[1]);
}

// _set_se_translator: a fault becomes whatever the mod's function throws. When it throws nothing the search goes on.
void translate(Record* r, Context* c, const Asked* d) {
    void* const theirs = exceptions_now().translator;
    if (!theirs || r->flags & kNoReturn) return;
    struct { Record* r; Context* c; } both{r, c};
    vp_pe_call(reinterpret_cast<uint64_t>(theirs), r->code, reinterpret_cast<uint64_t>(&both), 0, 0, d->here);
}
template <class Tables> int frame_handler(Record* r, uint64_t frame, Context* c, Asked* d) {
    if (d->self != d) return kSearch;
    const Tables t(d);
    const bool cpp = r->code == kCppCode;
    if (!cpp && r->code != kLongJump && t.only_cpp()) return kSearch;
    uint64_t outer = frame;
    const int floor = t.floor(&outer), state = d->over && d->over->thrown ? d->over->state : t.state_at(d->pc);
    if (r->flags & kUnwinding) {
        const int to = !(r->flags & kTargetUnwind) ? floor : d->block ? d->block->low - 1 : t.state_at(d->target);
        exceptions_now().unwinding++;
        for (int s = state; s > to && s >= 0;) {
            const Step step = t.step(s);
            const uint64_t object = outer + step.object;
            if (step.fn && step.takes == Step::Frame) vp_pe_call(d->image + step.fn, outer, outer, 0, 0, d->here);
            else if (step.fn) vp_pe_call(d->image + step.fn, step.takes == Step::Object ? object : word_at(object), 0, 0, 0, d->here);
            s = step.to;
        }
        exceptions_now().unwinding--;
        return kSearch;
    }
    bool asked = cpp;
    t.each_catch([&](const Catch& k) {
        if (k.low <= floor || state < k.low || state > k.high) return false;
        if (!asked) asked = true, translate(r, c, d);
        const Catchable* const as = cpp && k.type ? matched(r, d, k) : nullptr;
        if (k.type && !as) return false;
        if (as) give_object(r, d, k, *as, outer);
        const Block block{d->image + k.handler, outer, k.low, t.step(k.low).to, r, k.ways, {d->image + k.way[0], d->image + k.way[1]}};
        unwind_from(*d->here, {frame, 0, r->code, r, &block});
    });
    if (cpp && t.no_throw()) end_program();
    return kSearch;
}
VP_MS int cxx_frame_handler(Record* r, uint64_t frame, Context* c, Asked* d) { return frame_handler<Plain>(r, frame, c, d); }
VP_MS int packed_frame_handler(Record* r, uint64_t frame, Context* c, Asked* d) { return frame_handler<Packed>(r, frame, c, d); }

// What the runtime offers of this by itself
void* AdjustPointer(void* object, const int32_t* moves) {
    Catchable k{};
    k.shift = moves[0], k.table = moves[1], k.in_table = moves[2];
    return reinterpret_cast<void*>(as_base(reinterpret_cast<uint64_t>(object), k));
}
void DestructExceptionObject(const Record* r, uint8_t) { if (r) destroy_thrown(*r); }
int is_exception_typeof(const char* type, const Record* const* both) { // is it that type, or one that is thrown as it?
    const Record* const r = both ? *both : nullptr;
    if (!type || !r || r->code != kCppCode || !r->info[2]) return 0;
    const uint32_t* const list = reinterpret_cast<const uint32_t*>(r->info[3] + reinterpret_cast<const ThrowInfo*>(r->info[2])->types);
    for (uint32_t i = 0; i < list[0]; i++)
        if (!strcmp(type + 16, reinterpret_cast<const char*>(r->info[3] + reinterpret_cast<const Catchable*>(r->info[3] + list[1 + i])->type + 16))) return 1;
    return 0;
}

const FunctionRow* RtlLookupFunctionEntry(uint64_t pc, uint64_t* base, void*) {
    const Image* const m = image_at(pc);
    if (!m) return nullptr;
    *base = reinterpret_cast<uint64_t>(m->base);
    return function_at(*m, pc);
}
void* RtlVirtualUnwind(uint32_t wanted, uint64_t, uint64_t pc, const FunctionRow* f, Context* c, const void** data, uint64_t* frame, void*) {
    const Image* const m = image_at(pc);
    if (!m || !f) return c->rip = 0, nullptr;
    const Unwound u = unwind(*m, pc, f, static_cast<uint8_t>(wanted), c);
    *data = u.data;
    *frame = u.frame;
    return u.handler;
}
void RtlRestoreContext(Context* c, Record* r) { land(c, false, r, nullptr, nullptr); }
int UnhandledExceptionFilter(void* both) {
    give_up(**static_cast<Record**>(both));
}

const void* g_no_context; // shortcut: a catch block does not learn the registers of the place that threw
const void** no_context() { return &g_no_context; }

const Row kRows[] = {
    {"RtlCaptureContext", reinterpret_cast<void*>(&vp_pe_capture)}, VP_ROW(RtlLookupFunctionEntry), VP_ROW(RtlVirtualUnwind),
    {"RtlUnwindEx", reinterpret_cast<void*>(&vp_pe_unwind)}, {"RtlUnwind", reinterpret_cast<void*>(&vp_pe_unwind)}, VP_ROW(RtlRestoreContext),
    {"_local_unwind", reinterpret_cast<void*>(&vp_pe_local_unwind)}, {"longjmp", reinterpret_cast<void*>(&vp_pe_long_jump)}, {"_setjmp", reinterpret_cast<void*>(&vp_pe_set_jump)}, {"__intrinsic_setjmp", reinterpret_cast<void*>(&vp_pe_set_jump)},
    {"_setjmpex", reinterpret_cast<void*>(&vp_pe_set_jump_ex)}, {"__intrinsic_setjmpex", reinterpret_cast<void*>(&vp_pe_set_jump_ex)},
    VP_ROW(UnhandledExceptionFilter), {"__C_specific_handler", reinterpret_cast<void*>(&c_specific_handler)},
    {"__C_specific_handler_noexcept", reinterpret_cast<void*>(&c_specific_handler)}, {"__current_exception", reinterpret_cast<void*>(&vp_pe_current)}, VP_ROW_AS("__current_exception_context", no_context),
    {"__CxxFrameHandler", reinterpret_cast<void*>(&cxx_frame_handler)}, {"__CxxFrameHandler2", reinterpret_cast<void*>(&cxx_frame_handler)}, {"__CxxFrameHandler3", reinterpret_cast<void*>(&cxx_frame_handler)}, {"__CxxFrameHandler4", reinterpret_cast<void*>(&packed_frame_handler)},
    VP_ROW_AS("__AdjustPointer", AdjustPointer), VP_ROW_AS("__DestructExceptionObject", DestructExceptionObject), VP_ROW_AS("_is_exception_typeof", is_exception_typeof), {"setjmp", reinterpret_cast<void*>(&vp_pe_set_jump)},
    {"_CxxThrowException", reinterpret_cast<void*>(&vp_pe_throw)},
    {"RaiseException", reinterpret_cast<void*>(&vp_pe_raise)}, {"memcpy", reinterpret_cast<void*>(&vp_pe_memcpy)},
    {"memmove", reinterpret_cast<void*>(&vp_pe_memmove)}, {"memset", reinterpret_cast<void*>(&vp_pe_memset)},
};
const Table kTable = table_of(kRows);

// The exception of the catch block that runs now.
const Record* caught(const Context& from) {
    Walk w{from, false, nullptr, nullptr};
    for (int i = 0; i < kMaxFrames; i++) {
        Frame f;
        if (!look(w, 0, &f)) return nullptr;
        leave(&w, f);
        if (w.over && w.over->thrown) return w.over->thrown;
    }
    return nullptr;
}
void rethrown(Record* r, const Context& from) { // `throw;`
    const Record* const now = caught(from);
    if (!now) return;
    const uint64_t address = r->address;
    *r = *now, r->address = address, r->flags = kNoReturn;
}
[[noreturn]] void raise(Record* r, Context* c) {
    if (!vectored_ask(r, c) && dispatch(r, c, false) == Outcome::Nobody) give_up(*r);
    vp_pe_resume(c);
}

}

const Table* except_table() { return &kTable; }

static bool to_native(FaultRegs* r) {
    uint64_t id;
    if (!pc_holds(r->rip) || !pc_native_at(static_cast<uint32_t>(r->rip - pc_base()), &id)) return false;
    r->reg[kRdx] = id;
    r->rip = pc_native_gate();
    return true;
}

static void give_back(const Context& c, FaultRegs* r) {
    memcpy(r->reg, c.reg, sizeof c.reg);
    memcpy(r->xmm, c.xmm, sizeof c.xmm);
    r->rip = c.rip;
}

// Nobody has a handler for a read that our own list of the memory had allowed a moment ago. On a PC the answer would have been right and the read never been tried.
// shortcut: every single read there costs a signal. A mod that goes through many MB of such a place word by word stands still for a while
static bool our_mistake(uint64_t address, FaultRegs* r) {
    static uint32_t told[VP_MODS / 32 + 1]; // a bit for every mod, the first one for whoever is not known
    if (!read_zeros(r)) return false;
    const uint32_t mod = who() & 0xff, bit = 1u << mod % 32;
    if (!(__atomic_fetch_or(&told[mod / 32], bit, __ATOMIC_RELAXED) & bit))
        logf("the game has just given back the memory at %#llx, and our list still had it: what is read there is zeros (said once)", static_cast<unsigned long long>(address));
    return true;
}

bool fault_handle(uint32_t code, uint64_t address, bool writing, FaultRegs* r) {
    const bool called = pc_holds(r->rip) && (code == kIllegal || !pc_page_runs(r->rip)); // no code lies there: a call, and not a fault of our own code in that place
    const bool ours = code == kAccessViolation && address && address != r->rip && !called && host_memory_fault(address, writing);
    if (r->rip >= reinterpret_cast<uint64_t>(&vp_pe_try_copy) && r->rip < reinterpret_cast<uint64_t>(vp_pe_try_end)) return r->rip = reinterpret_cast<uint64_t>(vp_pe_try_failed), true;
    const PcRow* row = nullptr;
    const uint64_t first[4] = {r->reg[kRcx], r->reg[kRdx], r->reg[kR8], r->reg[kR9]};
    const uint64_t* const more = reinterpret_cast<const uint64_t*>(r->reg[kRsp] + 0x28); // behind the way back and the four cells for the registers
    const RowTurn turn = to_native(r) ? RowTurn::Goes : called ? pc_row_turn(static_cast<uint32_t>(r->rip - pc_base()), first, more, &row) : RowTurn::Unknown;
    if (row) r->reg[kRax] = reinterpret_cast<uint64_t>(row), r->rip = pc_bridge();
    if (turn == RowTurn::Goes || (code == kAccessViolation && !writing && !pc_holds(r->rip) && pc_absent_read(address))) return true;
    Context c{};
    memcpy(c.reg, r->reg, sizeof c.reg);
    memcpy(c.xmm, r->xmm, sizeof c.xmm);
    c.rip = r->rip;
    const uint8_t* const at = reinterpret_cast<const uint8_t*>(c.rip);
    const bool copying = at >= vp_pe_copy_begin && at < vp_pe_copy_end;
    Record rec{code, 0, nullptr, c.rip, code == kAccessViolation ? 2u : 0u, 0, {writing, address}};
    if ((copying || pc_holds(c.rip) || image_at(c.rip)) && vectored_ask(&rec, &c)) return give_back(c, r), true;
    const bool moved = copying || pc_holds(c.rip);
    if (copying) {
        c.reg[kRdi] = c.reg[kR9];
        c.reg[kRsi] = c.reg[kR10];
        c.rip = word_at(c.reg[kRsp]);
        c.reg[kRsp] += 8;
        c.rip -= 1;
    }
    if (pc_holds(c.rip)) {
        if (turn == RowTurn::Unknown) logf("the mod calls a function of the PC game that is not here: +%#llx", static_cast<unsigned long long>(c.rip - pc_base()));
        c.rip = word_at(c.reg[kRsp]) - 1;
        c.reg[kRsp] += 8;
    }
    if (!image_at(c.rip)) return ours && guard_layer(r->rip) && our_mistake(address, r); // our own functions read for the mods too; the game's code must never be looked at
    rec.address = c.rip;
    const Outcome end = dispatch(&rec, &c, true);
    if (end == Outcome::Nobody) return ours && our_mistake(address, r);
    if (end == Outcome::Landed || !moved) give_back(c, r);
    return true;
}

}
}

extern "C" VP_LOCAL void vp_pe_on_throw(uint64_t object, uint64_t info, uint64_t, uint64_t, vp::pe::Context* c) {
    using namespace vp::pe;
    const Module* const m = module_at(reinterpret_cast<const void*>(info));
    Record r{kCppCode, 1, nullptr, c->rip, 4, 0, {0x19930520, object, info, m ? reinterpret_cast<uint64_t>(m->base) : 0}};
    if (!info) rethrown(&r, *c);
    if (r.code == kCppCode && !r.info[2]) give_up(r);
    raise(&r, c);
}
extern "C" VP_LOCAL void vp_pe_on_raise(uint64_t code, uint64_t flags, uint64_t count, const uint64_t* info, vp::pe::Context* c) {
    using namespace vp::pe;
    Record r{static_cast<uint32_t>(code), static_cast<uint32_t>(flags), nullptr, c->rip, static_cast<uint32_t>(count), 0, {}};
    for (uint64_t i = 0; info && i < count && i < 15; i++) r.info[i] = info[i];
    raise(&r, c);
}
extern "C" VP_LOCAL VP_MS const void** vp_pe_on_current(const vp::pe::Context* c) {
    static const void* now;
    return now = vp::pe::caught(*c), &now;
}
extern "C" VP_LOCAL void vp_pe_on_unwind(uint64_t frame, uint64_t ip, vp::pe::Record* r, uint64_t value, vp::pe::Context* c) {
    using namespace vp::pe;
    unwind_to({*c, false, nullptr, nullptr}, {frame, ip, value, r, nullptr});
}
extern "C" VP_LOCAL void vp_pe_on_long_jump(const vp::pe::JumpBuffer* b, uint64_t value, uint64_t, uint64_t, vp::pe::Context* c) {
    using namespace vp::pe;
    Record r{kLongJump, 0, nullptr, c->rip, 1, 0, {reinterpret_cast<uint64_t>(b)}};
    const uint64_t answer = static_cast<uint32_t>(value) ? static_cast<uint32_t>(value) : 1;
    if (b->frame) unwind_to({*c, false, nullptr, nullptr}, {b->frame, b->rip, answer, &r, nullptr});
    c->reg[kRax] = answer;
    land(c, false, &r, nullptr, nullptr);
}
