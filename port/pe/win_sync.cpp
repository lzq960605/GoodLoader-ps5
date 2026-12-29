#include <stdlib.h>

#include <initializer_list>

#include "host_api.h"
#include "win.h"

namespace vp {
namespace pe {
namespace {

constexpr int kHandles = 256;
Object* g_handles[kHandles];
constexpr uint64_t kHandleBase = 0x100, kThisThread = ~1ull;

struct Event : Object { bool manual, set; };
struct Mutex : Object { Thread* owner; uint32_t depth; };
struct Semaphore : Object { int32_t count, most; };
struct Timer : Object { bool manual, armed, set; uint32_t at, period; };
void tick(Timer* t) {
    if (!t->armed || static_cast<int32_t>(clock_ms() - t->at) < 0) return;
    t->set = true, t->armed = t->period != 0;
    if (t->period) t->at += t->period * (1 + (clock_ms() - t->at) / t->period);
}
struct ThreadObject : Object { Thread* thread; };

int slot_of(void* h) {
    const uint64_t v = reinterpret_cast<uint64_t>(h);
    if (v < kHandleBase || v % 4) return -1;
    const uint64_t i = (v - kHandleBase) / 4;
    return i < static_cast<uint64_t>(kHandles) ? static_cast<int>(i) : -1;
}
bool grab(void* user) {
    Object* const o = static_cast<Object*>(user);
    switch (o->kind) {
        case Kind::Event: {
            Event* const e = static_cast<Event*>(o);
            const bool was = e->set;
            if (!e->manual) e->set = false;
            return was;
        }
        case Kind::Mutex: {
            Mutex* const m = static_cast<Mutex*>(o);
            if (m->owner && m->owner != thread_now()) return false;
            m->owner = thread_now();
            m->depth++;
            return true;
        }
        case Kind::Timer: {
            Timer* const t = static_cast<Timer*>(o);
            tick(t);
            const bool was = t->set;
            if (!t->manual) t->set = false;
            return was;
        }
        case Kind::Semaphore: {
            Semaphore* const s = static_cast<Semaphore*>(o);
            return s->count > 0 && s->count--;
        }
        case Kind::Thread: return static_cast<ThreadObject*>(o)->thread->done;
        default: return true;
    }
}

void* handle_again(Object* o) { // one more handle of the same object
    for (int i = 0; i < kHandles; i++)
        if (!g_handles[i]) return g_handles[i] = o, o->refs++, reinterpret_cast<void*>(kHandleBase + 4 * static_cast<uint64_t>(i));
    return set_error(kErrAccess), nullptr;
}
void close_thread(Object* o) {
    Thread* const t = static_cast<ThreadObject*>(o)->thread;
    t->closed = true;
    if (t->done) t->used = false;
}

uint32_t WaitForSingleObjectEx(void* h, uint32_t ms, int) {
    Object* const o = handle_get(h);
    if (!o) return set_error(kErrBadHandle), kWaitFailed;
    if (o->kind == Kind::Timer && static_cast<Timer*>(o)->armed && !static_cast<Timer*>(o)->set) {
        Timer* const t = static_cast<Timer*>(o);
        const int32_t left = static_cast<int32_t>(t->at - clock_ms());
        if (left > 0 && static_cast<uint32_t>(left) < ms) {
            if (thread_pause(&grab, o, static_cast<uint32_t>(left))) return kWaitOk;
            t->at = clock_ms();
            return grab(o) ? kWaitOk : kWaitTimeout;
        }
    }
    if (!ms) thread_polls();
    return thread_wait(&grab, o, ms) ? kWaitOk : kWaitTimeout;
}
uint32_t WaitForSingleObject(void* h, uint32_t ms) { return WaitForSingleObjectEx(h, ms, 0); }

struct Many { void* const* handles; uint32_t count; bool all; uint32_t got; };
bool grab_any(void* user) {
    Many* const m = static_cast<Many*>(user);
    for (uint32_t i = m->all ? m->got : 0; i < m->count; i++) {
        Object* const o = handle_get(m->handles[i]);
        const bool ok = o && grab(o);
        if (!m->all && ok) return m->got = i, true;
        if (m->all && !ok) return m->got = i, false;
    }
    return m->all && (m->got = 0, true);
}
uint32_t WaitForMultipleObjectsEx(uint32_t count, void* const* handles, int all, uint32_t ms, int) {
    constexpr uint32_t kMost = 64;
    if (!count || count > kMost || !handles) return set_error(kErrBadParameter), kWaitFailed;
    for (uint32_t i = 0; i < count; i++) if (!handle_get(handles[i])) return set_error(kErrBadHandle), kWaitFailed;
    Many m{handles, count, all != 0, 0};
    return thread_wait(&grab_any, &m, ms) ? m.got : kWaitTimeout;
}
uint32_t WaitForMultipleObjects(uint32_t count, void* const* handles, int all, uint32_t ms) { return WaitForMultipleObjectsEx(count, handles, all, ms, 0); }

int CloseHandle(void* h) { return answer(handle_drop(h), kErrBadHandle); }
int DuplicateHandle(void*, void* from, void*, void** to, uint32_t, int, uint32_t options) {
    constexpr uint32_t kCloseSource = 1;
    Object* const o = handle_get(from);
    if (reinterpret_cast<uint64_t>(from) == kThisThread) {
        ThreadObject* const t = make_object<ThreadObject>(Kind::Thread);
        if (!t) return answer(false, kErrAccess);
        t->thread = thread_now();
        return *to = handle_of(t), 1;
    }
    if (!o) return answer(false, kErrBadHandle);
    if (options & kCloseSource) return *to = from, 1;
    return (*to = handle_again(o)) != nullptr;
}

void* CreateThread(void*, uint64_t, MsFn<uint32_t, void*> start, void* arg, uint32_t flags, uint32_t* id) {
    constexpr uint32_t kSuspended = 4;
    ThreadObject* const o = make_object<ThreadObject>(Kind::Thread);
    Thread* const t = o ? thread_create(start, arg, flags & kSuspended) : nullptr;
    if (!t) {
        logf("could not create a thread");
        if (o) CloseHandle(handle_of(o));
        return set_error(kErrAccess), nullptr;
    }
    o->thread = t;
    o->close = &close_thread;
    if (id) *id = t->id;
    return handle_of(o);
}
int GetExitCodeThread(void* h, uint32_t* code) {
    constexpr uint32_t kStillActive = 259;
    const ThreadObject* const o = handle_as<ThreadObject>(h, Kind::Thread);
    if (!o) return answer(false, kErrBadHandle);
    const Thread* const t = o->thread;
    return *code = t->done ? t->exit_code : kStillActive, 1;
}
void ExitThread(uint32_t code) { thread_exit(code); }
void FreeLibraryAndExitThread(void*, uint32_t code) { thread_exit(code); }
uint32_t GetCurrentThreadId() { return thread_now()->id; }
void* GetCurrentThread() { return reinterpret_cast<void*>(kThisThread); }
int SetThreadStackGuarantee(uint32_t*) { return 1; }
int IsThreadAFiber() { return thread_now()->teb.fiber != 0; }
int32_t SetThreadDescription(void*, const wchar_t*) { return 0; }
constexpr int kNoPriority = 0x7fffffff;
int GetThreadPriority(void* h) { const Thread* const t = handle_thread(h); return t ? t->priority : (set_error(kErrBadHandle), kNoPriority); }
int SetThreadPriority(void* h, int p) { Thread* const t = handle_thread(h); return t ? t->priority = p, 1 : answer(false, kErrBadHandle); } // kept, and without effect: threads take turns
uint32_t GetThreadId(void* h) { const Thread* const t = handle_thread(h); return t ? t->id : (set_error(kErrBadHandle), 0); }
uint32_t SuspendThread(void* h) {
    Thread* const t = handle_thread(h);
    if (!t) return set_error(kErrBadHandle), ~0u;
    const int32_t was = t->held++;
    if (t == thread_now()) thread_yield(0);
    return static_cast<uint32_t>(was);
}
uint32_t ResumeThread(void* h) {
    Thread* const t = handle_thread(h);
    if (!t) return set_error(kErrBadHandle), ~0u;
    return static_cast<uint32_t>(t->held ? t->held-- : 0);
}
int TerminateThread(void* h, uint32_t code) {
    Thread* const t = handle_thread(h);
    if (!t || t == thread_game()) return answer(false, t ? kErrAccess : kErrBadHandle);
    if (t == thread_now()) thread_exit(code);
    if (!t->done) t->exit_code = code, t->ends = true;
    return 1;
}

bool never(void*) { return false; }
void Sleep(uint32_t ms) { ms ? static_cast<void>(thread_pause(&never, nullptr, ms)) : static_cast<void>(thread_yield(0)); }
uint32_t SleepEx(uint32_t ms, int) { return Sleep(ms), 0; }
int SwitchToThread() { return thread_yield(0); }

// Objects with a name are one object for all who ask by that name.
wchar_t* plain_name(const wchar_t* s) {
    for (const wchar_t* const space : {L"Global\\", L"Local\\"}) {
        size_t n = 0;
        while (space[n] && s[n] == space[n]) n++;
        if (!space[n]) return const_cast<wchar_t*>(s + n);
    }
    return const_cast<wchar_t*>(s);
}
bool same_name(const wchar_t* a, const wchar_t* b) { while (*a && *a == *b) a++, b++; return *a == *b; }
Object* named(const wchar_t* name) {
    for (Object* const o : g_handles) if (o && o->name && same_name(o->name, plain_name(name))) return o;
    return nullptr;
}
template <class T, class Make> void* create(Kind kind, const wchar_t* name, Make make) {
    if (Object* const o = name && *name ? named(name) : nullptr) {
        void* const h = o->kind == kind ? handle_again(o) : (set_error(kErrBadHandle), nullptr);
        return h ? set_error(kErrAlreadyExists), h : nullptr;
    }
    T* const o = make_object<T>(kind);
    if (!o) return set_error(kErrAccess), nullptr;
    if (name && *name) {
        size_t n = 0;
        while (plain_name(name)[n]) n++;
        o->name = static_cast<wchar_t*>(malloc(++n * sizeof *name));
        if (o->name) memcpy(o->name, plain_name(name), n * sizeof *name);
    }
    return make(o), set_error(kErrNone), handle_of(o);
}
void* open(Kind kind, const wchar_t* name) {
    Object* const o = name ? named(name) : nullptr;
    if (!o || o->kind != kind) return set_error(!name ? kErrBadParameter : o ? kErrBadHandle : kErrFileNotFound), nullptr;
    return handle_again(o);
}
struct WideName {
    wchar_t text[kPathMax];
    const wchar_t* at;
    explicit WideName(const char* s) : at(s && MultiByteToWideChar(CP_UTF8, 0, s, -1, text, kPathMax) > 0 ? text : nullptr) {}
};
void* CreateEventW(void*, int manual, int set, const wchar_t* name) { return create<Event>(Kind::Event, name, [&](Event* e) { e->manual = manual != 0, e->set = set != 0; }); }
void* CreateEventExW(void* rights, const wchar_t* name, uint32_t flags, uint32_t) { return CreateEventW(rights, flags & 1, flags & 2, name); }
void* OpenEventW(uint32_t, int, const wchar_t* name) { return open(Kind::Event, name); }
int SetEvent(void* h) {
    Event* const e = handle_as<Event>(h, Kind::Event);
    if (e) e->set = true;
    return answer(e != nullptr, kErrBadHandle);
}
int ResetEvent(void* h) {
    Event* const e = handle_as<Event>(h, Kind::Event);
    if (e) e->set = false;
    return answer(e != nullptr, kErrBadHandle);
}
int PulseEvent(void* h) { return SetEvent(h) && (thread_yield(0), ResetEvent(h)); } // who waits looks once in a frame
void* CreateMutexW(void*, int owned, const wchar_t* name) {
    return create<Mutex>(Kind::Mutex, name, [&](Mutex* m) { if (owned) m->owner = thread_now(), m->depth = 1; });
}
void* CreateMutexExW(void* rights, const wchar_t* name, uint32_t flags, uint32_t) { return CreateMutexW(rights, flags & 1, name); }
void* OpenMutexW(uint32_t, int, const wchar_t* name) { return open(Kind::Mutex, name); }
int ReleaseMutex(void* h) {
    constexpr uint32_t kNotOwner = 288;
    Mutex* const m = handle_as<Mutex>(h, Kind::Mutex);
    if (!m || m->owner != thread_now()) return answer(false, m ? kNotOwner : kErrBadHandle);
    if (--m->depth == 0) m->owner = nullptr;
    return 1;
}
void* CreateSemaphoreW(void*, int32_t count, int32_t most, const wchar_t* name) {
    if (most <= 0 || count < 0 || count > most) return set_error(kErrBadParameter), nullptr;
    return create<Semaphore>(Kind::Semaphore, name, [&](Semaphore* s) { s->count = count, s->most = most; });
}
void* CreateSemaphoreExW(void* rights, int32_t count, int32_t most, const wchar_t* name, uint32_t, uint32_t) { return CreateSemaphoreW(rights, count, most, name); }
void* OpenSemaphoreW(uint32_t, int, const wchar_t* name) { return open(Kind::Semaphore, name); }
int ReleaseSemaphore(void* h, int32_t n, int32_t* before) {
    constexpr uint32_t kTooMany = 298;
    Semaphore* const s = handle_as<Semaphore>(h, Kind::Semaphore);
    if (!s || n <= 0 || n > s->most - s->count) return answer(false, !s ? kErrBadHandle : n <= 0 ? kErrBadParameter : kTooMany);
    if (before) *before = s->count;
    return s->count += n, 1;
}
void* CreateWaitableTimerW(void*, int manual, const wchar_t* name) { return create<Timer>(Kind::Timer, name, [&](Timer* t) { t->manual = manual != 0; }); }
void* CreateWaitableTimerExW(void* rights, const wchar_t* name, uint32_t flags, uint32_t) { return CreateWaitableTimerW(rights, flags & 1, name); }
void* OpenWaitableTimerW(uint32_t, int, const wchar_t* name) { return open(Kind::Timer, name); }
int SetWaitableTimer(void* h, const int64_t* due, int32_t period, void*, void*, int) {
    constexpr int64_t kTicksPerMs = 10000;
    static const auto now = reinterpret_cast<MsFn<void, int64_t*>>(find_windows("GetSystemTimeAsFileTime"));
    Timer* const t = handle_as<Timer>(h, Kind::Timer);
    if (!t || !due || period < 0) return answer(false, t ? kErrBadParameter : kErrBadHandle);
    int64_t left = -*due, time;
    if (*due > 0) now(&time), left = *due - time; // a moment of the clock, not a span
    t->at = clock_ms() + (left > 0 ? static_cast<uint32_t>((left + kTicksPerMs - 1) / kTicksPerMs) : 0);
    t->armed = true, t->set = false, t->period = static_cast<uint32_t>(period);
    return 1;
}
int SetWaitableTimerEx(void* h, const int64_t* due, int32_t period, void* fn, void* arg, void*, uint32_t) { return SetWaitableTimer(h, due, period, fn, arg, 0); }
int CancelWaitableTimer(void* h) {
    Timer* const t = handle_as<Timer>(h, Kind::Timer);
    if (t) t->armed = false;
    return answer(t != nullptr, kErrBadHandle);
}
uint32_t SignalObjectAndWait(void* signal, void* h, uint32_t ms, int alertable) {
    const Object* const o = handle_get(signal);
    const bool ok = o && (o->kind == Kind::Event ? SetEvent(signal) : o->kind == Kind::Mutex ? ReleaseMutex(signal) : o->kind == Kind::Semaphore && ReleaseSemaphore(signal, 1, nullptr));
    return ok ? WaitForSingleObjectEx(h, ms, alertable) : (o ? void() : set_error(kErrBadHandle), kWaitFailed);
}
void* CreateEventA(void* rights, int manual, int set, const char* name) { return CreateEventW(rights, manual, set, WideName(name).at); }
void* CreateEventExA(void* rights, const char* name, uint32_t flags, uint32_t access) { return CreateEventExW(rights, WideName(name).at, flags, access); }
void* CreateMutexA(void* rights, int owned, const char* name) { return CreateMutexW(rights, owned, WideName(name).at); }
void* CreateMutexExA(void* rights, const char* name, uint32_t flags, uint32_t access) { return CreateMutexExW(rights, WideName(name).at, flags, access); }
void* OpenMutexA(uint32_t, int, const char* name) { return OpenMutexW(0, 0, WideName(name).at); }
void* CreateSemaphoreA(void* rights, int32_t count, int32_t most, const char* name) { return CreateSemaphoreW(rights, count, most, WideName(name).at); }
void* OpenSemaphoreA(uint32_t, int, const char* name) { return OpenSemaphoreW(0, 0, WideName(name).at); }
void* CreateWaitableTimerA(void* rights, int manual, const char* name) { return CreateWaitableTimerW(rights, manual, WideName(name).at); }

int GetHandleInformation(void* h, uint32_t* flags) {
    if (!flags || (!handle_get(h) && reinterpret_cast<uint64_t>(h) != kThisThread)) return answer(false, kErrBadHandle);
    return *flags = 0, 1;
}

struct Barrier { int32_t total, inside; uint64_t turn, rest[2]; };
static_assert(sizeof(Barrier) == 32, "SYNCHRONIZATION_BARRIER");
int InitializeSynchronizationBarrier(Barrier* b, int32_t total, int32_t) {
    if (!b || total <= 0) return answer(false, kErrBadParameter);
    return *b = {total, 0, 0, {}}, 1;
}
struct Past { const Barrier* b; uint64_t turn; };
bool past(void* user) { return static_cast<Past*>(user)->b->turn != static_cast<Past*>(user)->turn; }
int EnterSynchronizationBarrier(Barrier* b, uint32_t) {
    if (!b) return answer(false, kErrBadParameter);
    Past p{b, b->turn};
    if (++b->inside >= b->total) return b->inside = 0, b->turn++, 1; // the last one in is told so
    thread_wait(&past, &p, kForever);
    return 0;
}
int DeleteSynchronizationBarrier(Barrier* b) { return b ? 1 : answer(false, kErrBadParameter); }

struct Watch { const volatile void* at; const void* old; uint64_t size; };
bool changed(void* user) {
    const Watch* const w = static_cast<Watch*>(user);
    return memcmp(const_cast<const void*>(w->at), w->old, w->size) != 0;
}
int WaitOnAddress(const volatile void* at, void* old, uint64_t size, uint32_t ms) {
    constexpr uint32_t kTimeoutError = 1460;
    Watch w{at, old, size};
    return answer(thread_wait(&changed, &w, ms), kTimeoutError);
}
void WakeByAddressSingle(void*) {}
void WakeByAddressAll(void*) {}

bool word_free(void* at) { return *static_cast<volatile uint64_t*>(at) == 0; }
void wait_free(uint64_t* word) {
    if (!thread_wait(&word_free, word, kForever) && *word) logf("lock taken where waiting is not possible: going on without it");
}
void AcquireSRWLockExclusive(uint64_t* lock) { wait_free(lock), *lock = 1; }
void ReleaseSRWLockExclusive(uint64_t* lock) { *lock = 0; }
bool word_shareable(void* at) { return !(*static_cast<volatile uint64_t*>(at) & 1); }
void AcquireSRWLockShared(uint64_t* lock) {
    if (!thread_wait(&word_shareable, lock, kForever) && *lock & 1) logf("lock taken where waiting is not possible: going on without it");
    *lock += 2;
}
void ReleaseSRWLockShared(uint64_t* lock) { if (*lock >= 2) *lock -= 2; }
uint8_t TryAcquireSRWLockExclusive(uint64_t* lock) { return *lock ? 0 : (*lock = 1, 1); }
uint8_t TryAcquireSRWLockShared(uint64_t* lock) { return *lock & 1 ? 0 : (*lock += 2, 1); }
void zero_word(uint64_t* word) { *word = 0; }

// INIT_ONCE: 0 = nobody yet, 1 = somebody is at it, else done: 2 and the value for all who ask
bool once_settled(void* at) { return *static_cast<volatile uint64_t*>(at) != 1; }
constexpr uint64_t kOnceDone = 2;
void give_once(uint64_t once, void** context) { if (context) *context = reinterpret_cast<void*>(once & ~uint64_t{3}); }
int InitOnceBeginInitialize(uint64_t* once, uint32_t flags, int* pending, void** context) {
    constexpr uint32_t kOnlyAsk = 1, kTogether = 2, kErrGeneral = 31;
    if (!(flags & (kOnlyAsk | kTogether)) && *once == 1) thread_wait(&once_settled, once, kForever);
    const bool done = *once & kOnceDone;
    if (pending) *pending = !done;
    if (done) return give_once(*once, context), 1;
    if (flags & kOnlyAsk) return answer(false, kErrGeneral);
    return *once = 1, 1;
}
int InitOnceComplete(uint64_t* once, uint32_t flags, void* context) {
    constexpr uint32_t kFailed = 4;
    if (*once != 1) return answer(false, kErrBadParameter);
    return *once = flags & kFailed ? 0 : reinterpret_cast<uint64_t>(context) | kOnceDone, 1;
}
int InitOnceExecuteOnce(uint64_t* once, MsFn<int, uint64_t*, void*, void**> fn, void* given, void** context) {
    int pending;
    void* made = nullptr;
    InitOnceBeginInitialize(once, 0, &pending, context);
    if (!pending) return 1;
    const bool ok = fn(once, given, &made) != 0;
    if (InitOnceComplete(once, ok ? 0 : 4, made), ok) give_once(*once, context);
    return ok;
}

struct Critical { void* debug; int32_t locks, depth; uint64_t owner; void* semaphore; uint64_t spins; };
static_assert(sizeof(Critical) == 40, "CRITICAL_SECTION");
int critical_init(Critical* c) { return *c = {nullptr, -1, 0, 0, nullptr, 0}, 1; }
void InitializeCriticalSection(Critical* c) { critical_init(c); }
int InitializeCriticalSectionAndSpinCount(Critical* c, uint32_t) { return critical_init(c); }
int InitializeCriticalSectionEx(Critical* c, uint32_t, uint32_t) { return critical_init(c); }
void EnterCriticalSection(Critical* c) {
    if (c->owner != thread_now()->id) wait_free(&c->owner), c->depth = 0;
    c->owner = thread_now()->id;
    c->depth++;
}
int TryEnterCriticalSection(Critical* c) { thread_polls(); return c->owner && c->owner != thread_now()->id ? 0 : (EnterCriticalSection(c), 1); }
void LeaveCriticalSection(Critical* c) {
    if (--c->depth <= 0) c->owner = 0, c->depth = 0;
}
void DeleteCriticalSection(Critical* c) { critical_init(c); }

struct Turn { volatile uint64_t* count; uint64_t seen; };
bool turned(void* user) { return *static_cast<Turn*>(user)->count != static_cast<Turn*>(user)->seen; }
void WakeAllConditionVariable(uint64_t* v) { ++*v; }
int SleepConditionVariableSRW(uint64_t* v, uint64_t* lock, uint32_t ms, uint32_t) {
    Turn t{v, *v};
    ReleaseSRWLockExclusive(lock);
    const bool ok = thread_wait(&turned, &t, ms);
    AcquireSRWLockExclusive(lock);
    return answer(ok, 1460);
}
int SleepConditionVariableCS(uint64_t* v, Critical* c, uint32_t ms) {
    Turn t{v, *v};
    LeaveCriticalSection(c);
    const bool ok = thread_wait(&turned, &t, ms);
    EnterCriticalSection(c);
    return answer(ok, 1460);
}

// Lists that several threads push to and pop from: how many there are, then the first one.
struct Entry { Entry* next; };
struct SList { uint16_t count; uint16_t rest[3]; Entry* first; };
void InitializeSListHead(SList* l) { *l = {}; }
Entry* InterlockedFlushSList(SList* l) { Entry* const first = l->first; return *l = {}, first; }
Entry* InterlockedPushListSListEx(SList* l, Entry* first, Entry* last, uint32_t n) { Entry* const was = l->first; return last->next = was, l->first = first, l->count = static_cast<uint16_t>(l->count + n), was; }
Entry* InterlockedPushEntrySList(SList* l, Entry* e) { return InterlockedPushListSListEx(l, e, e, 1); }
Entry* InterlockedPopEntrySList(SList* l) { Entry* const e = l->first; return e ? l->first = e->next, l->count--, e : nullptr; }
uint16_t QueryDepthSList(const SList* l) { return l->count; }

const Row kRows[] = {
    VP_ROW(WaitForSingleObject), VP_ROW(WaitForSingleObjectEx), VP_ROW(WaitForMultipleObjects), VP_ROW(WaitForMultipleObjectsEx), VP_ROW(SignalObjectAndWait), VP_ROW(CloseHandle), VP_ROW(GetHandleInformation),
    VP_ROW(InitializeSynchronizationBarrier), VP_ROW(EnterSynchronizationBarrier), VP_ROW(DeleteSynchronizationBarrier),
    VP_ROW(DuplicateHandle), VP_ROW(CreateThread), VP_ROW(ExitThread), VP_ROW(GetExitCodeThread), VP_ROW(FreeLibraryAndExitThread), VP_ROW(GetCurrentThreadId), VP_ROW(GetCurrentThread),
    VP_ROW(SetThreadStackGuarantee), VP_ROW(IsThreadAFiber), VP_ROW(SetThreadDescription), VP_ROW(SetThreadPriority), VP_ROW(GetThreadPriority), VP_ROW(GetThreadId), VP_ROW(SuspendThread), VP_ROW(ResumeThread), VP_ROW(TerminateThread),
    VP_ROW(Sleep), VP_ROW(SleepEx), VP_ROW(SwitchToThread), VP_ROW(CreateEventW), VP_ROW(OpenEventW), VP_ROW(CreateMutexW), VP_ROW(SetEvent), VP_ROW(ResetEvent),
    VP_ROW(CreateMutexA), VP_ROW(ReleaseMutex), VP_ROW(CreateWaitableTimerExW), VP_ROW(SetWaitableTimer), VP_ROW(SetWaitableTimerEx), VP_ROW(CancelWaitableTimer), VP_ROW(CreateWaitableTimerW), VP_ROW(CreateWaitableTimerA), VP_ROW(OpenWaitableTimerW),
    VP_ROW(CreateEventExW), VP_ROW(CreateEventExA), VP_ROW(PulseEvent), VP_ROW(CreateMutexExW), VP_ROW(CreateMutexExA), VP_ROW(OpenMutexW), VP_ROW(OpenMutexA),
    VP_ROW(CreateSemaphoreW), VP_ROW(CreateSemaphoreA), VP_ROW(CreateSemaphoreExW), VP_ROW(OpenSemaphoreW), VP_ROW(OpenSemaphoreA), VP_ROW(ReleaseSemaphore),
    VP_ROW(WaitOnAddress), VP_ROW(WakeByAddressSingle), VP_ROW(WakeByAddressAll), VP_ROW(InitializeSListHead),
    VP_ROW(InterlockedFlushSList), VP_ROW(InterlockedPushEntrySList), VP_ROW(InterlockedPopEntrySList), VP_ROW(InterlockedPushListSListEx), VP_ROW(QueryDepthSList),
    VP_ROW(AcquireSRWLockExclusive), VP_ROW(ReleaseSRWLockExclusive), VP_ROW(TryAcquireSRWLockExclusive), VP_ROW(TryAcquireSRWLockShared), VP_ROW_AS("InitializeSRWLock", zero_word),
    VP_ROW_AS("InitializeConditionVariable", zero_word), VP_ROW_AS("InitOnceInitialize", zero_word), VP_ROW(InitOnceExecuteOnce), VP_ROW(InitOnceBeginInitialize), VP_ROW(InitOnceComplete), VP_ROW(CreateEventA),
    VP_ROW(AcquireSRWLockShared), VP_ROW(ReleaseSRWLockShared),
    VP_ROW(InitializeCriticalSection), VP_ROW(InitializeCriticalSectionAndSpinCount), VP_ROW(InitializeCriticalSectionEx),
    VP_ROW(EnterCriticalSection), VP_ROW(TryEnterCriticalSection), VP_ROW(LeaveCriticalSection), VP_ROW(DeleteCriticalSection),
    VP_ROW(WakeAllConditionVariable), VP_ROW_AS("WakeConditionVariable", WakeAllConditionVariable),
    VP_ROW(SleepConditionVariableSRW), VP_ROW(SleepConditionVariableCS),
};
const Table kTable = table_of(kRows);

}

bool handle_add(Object* o) {
    for (Object*& slot : g_handles)
        if (!slot) return slot = o, true;
    return false;
}
Object* handle_get(void* h) {
    const int i = slot_of(h);
    return i < 0 ? nullptr : g_handles[i];
}
void* handle_of(const Object* o) {
    for (int i = 0; i < kHandles; i++)
        if (g_handles[i] == o) return reinterpret_cast<void*>(kHandleBase + 4 * static_cast<uint64_t>(i));
    return nullptr;
}
Thread* handle_thread(void* h) {
    const ThreadObject* const o = handle_as<ThreadObject>(h, Kind::Thread);
    return reinterpret_cast<uint64_t>(h) == kThisThread ? thread_now() : o ? o->thread : nullptr;
}
bool handle_drop(void* h) {
    Object* const o = handle_get(h);
    if (!o) return false;
    g_handles[slot_of(h)] = nullptr;
    if (--o->refs == 0) {
        if (o->close) o->close(o);
        free(o->name), free(o);
    }
    return true;
}
const Table* sync_table() { return &kTable; }

}
}
