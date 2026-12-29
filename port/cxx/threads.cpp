// Threads, mutexes, waiting and clocks of the C++ library, on kernel32's.
#include "std.h"

extern "C" {
FROM unsigned long GetCurrentThreadId();
FROM int SwitchToThread();
FROM void Sleep(unsigned long);
FROM int CloseHandle(void*);
FROM unsigned long WaitForSingleObject(void*, unsigned long);
FROM int GetExitCodeThread(void*, unsigned long*);
FROM void AcquireSRWLockExclusive(uint64_t*);
FROM void ReleaseSRWLockExclusive(uint64_t*);
FROM unsigned char TryAcquireSRWLockExclusive(uint64_t*);
FROM void AcquireSRWLockShared(uint64_t*);
FROM void ReleaseSRWLockShared(uint64_t*);
FROM unsigned char TryAcquireSRWLockShared(uint64_t*);
FROM int SleepConditionVariableSRW(uint64_t*, uint64_t*, unsigned long, unsigned long);
FROM void WakeConditionVariable(uint64_t*);
FROM void WakeAllConditionVariable(uint64_t*);
FROM void InitializeCriticalSection(void*);
FROM void EnterCriticalSection(void*);
FROM void LeaveCriticalSection(void*);
FROM void DeleteCriticalSection(void*);
FROM int InitOnceExecuteOnce(void*, int (*)(void*, void*, void**), void*, void**);
FROM int WaitOnAddress(const volatile void*, const void*, size_t, unsigned long);
FROM void WakeByAddressSingle(const void*);
FROM void WakeByAddressAll(const void*);
FROM int QueryPerformanceCounter(long long*);
FROM int QueryPerformanceFrequency(long long*);
FROM void GetSystemTimeAsFileTime(uint64_t*);
FROM uint64_t GetTickCount64();
FROM void GetNativeSystemInfo(void*);
FROM uintptr_t _beginthreadex(void*, unsigned, unsigned (*)(void*), void*, unsigned, unsigned*);
FROM void _endthreadex(unsigned);
FROM void terminate();
FROM void* CreateThreadpoolWork(void (*)(void*, void*, void*), void*, void*);
FROM void SubmitThreadpoolWork(void*);
FROM void CloseThreadpoolWork(void*);
FROM void WaitForThreadpoolWorkCallbacks(void*, int);
}

enum Result { kDone, kNoMemory, kTimedOut, kBusy, kFailed };
enum { kPlain = 1, kTry = 2, kTimed = 4, kRecursive = 0x100 };
constexpr unsigned long kForever = 0xffffffff;
struct Moment { long long seconds; long ns; }; // _timespec64, xtime
struct Mutex { int type; void* unused; uint64_t lock; char rest[48]; unsigned owner; int count; };
struct Condition { void* unused; uint64_t wakes; char rest[56]; };
struct Thread { void* handle; unsigned id; };
static_check(sizeof(Mutex) == 80 && __builtin_offsetof(Mutex, owner) == 72 && sizeof(Condition) == 72);

static long long ticks() { // of 100 ns since 1970
    constexpr uint64_t kFrom1601 = 116444736000000000;
    uint64_t t;
    return GetSystemTimeAsFileTime(&t), static_cast<long long>(t - kFrom1601);
}
static long long left_until(const Moment& m) { return m.seconds * 10000000 + (m.ns + 99) / 100 - ticks(); }
static unsigned long as_ms(long long t) { return t <= 0 ? 0 : t / 10000 >= 0x7fffffff ? 0x7fffffff : static_cast<unsigned long>((t + 9999) / 10000); }
static int lock(Mutex* m, const Moment* until) {
    const unsigned me = GetCurrentThreadId();
    const bool mine = m->count > 0 && m->owner == me;
    if (mine && !(m->type & (kRecursive | kPlain))) return until && until->seconds ? kTimedOut : kBusy;
    if (!mine && !until) AcquireSRWLockExclusive(&m->lock);
    else if (!mine)
        while (!TryAcquireSRWLockExclusive(&m->lock)) {
            if (left_until(*until) <= 0) return until->seconds ? kTimedOut : kBusy;
            Sleep(1);
        }
    return m->owner = me, m->count++, kDone;
}

extern "C" {
API void _Mtx_init_in_situ(Mutex* m, int type) { memset(m, 0, sizeof *m), m->type = type; }
API void _Mtx_destroy_in_situ(Mutex*) {}
API int _Mtx_init(Mutex** out, int type) { return (*out = static_cast<Mutex*>(malloc(sizeof(Mutex)))) ? _Mtx_init_in_situ(*out, type), kDone : kNoMemory; }
API void _Mtx_destroy(Mutex* m) { free(m); }
API int _Mtx_lock(Mutex* m) { return lock(m, nullptr); }
API int _Mtx_trylock(Mutex* m) { static const Moment past = {0, 0}; return lock(m, &past); }
API int _Mtx_timedlock(Mutex* m, const Moment* until) { return lock(m, until); }
API int _Mtx_unlock(Mutex* m) {
    if (--m->count == 0) m->owner = ~0u, ReleaseSRWLockExclusive(&m->lock);
    return kDone;
}
API int _Mtx_current_owns(Mutex* m) { return m->count && m->owner == GetCurrentThreadId(); }
API void* _Mtx_getconcrtcs(Mutex* m) { return &m->unused; }
API void _Mtx_clear_owner(Mutex* m) { m->owner = ~0u, --m->count; }
API void _Mtx_reset_owner(Mutex* m) { m->owner = GetCurrentThreadId(), ++m->count; }

API void _Cnd_init_in_situ(Condition* c) { memset(c, 0, sizeof *c); }
API void _Cnd_destroy_in_situ(Condition*) {}
API int _Cnd_init(Condition** out) { return (*out = static_cast<Condition*>(malloc(sizeof(Condition)))) ? _Cnd_init_in_situ(*out), kDone : kNoMemory; }
API void _Cnd_destroy(Condition* c) { free(c); }
static int wait(Condition* c, Mutex* m, unsigned long ms) {
    _Mtx_clear_owner(m);
    const int woken = SleepConditionVariableSRW(&c->wakes, &m->lock, ms, 0);
    return _Mtx_reset_owner(m), woken ? kDone : kTimedOut;
}
API int _Cnd_wait(Condition* c, Mutex* m) { return wait(c, m, kForever); }
API int _Cnd_timedwait(Condition* c, Mutex* m, const Moment* until) {
    if (!until) return wait(c, m, kForever);
    if (wait(c, m, as_ms(left_until(*until))) == kDone) return kDone;
    return left_until(*until) > 0 ? kDone : kTimedOut; // woken too early: whoever waits looks again
}
API int _Cnd_signal(Condition* c) { return WakeConditionVariable(&c->wakes), kDone; }
API int _Cnd_broadcast(Condition* c) { return WakeAllConditionVariable(&c->wakes), kDone; }

// std::notify_all_at_thread_exit, set_value_at_thread_exit
static struct AtExit { unsigned thread; Mutex* m; Condition* c; int* done; } g_at_exit[64];
API void _Cnd_register_at_thread_exit(Condition* c, Mutex* m, int* done) {
    for (AtExit& e : g_at_exit) if (!e.m) return void(e = {static_cast<unsigned>(GetCurrentThreadId()), m, c, done});
}
API void _Cnd_unregister_at_thread_exit(Mutex* m) { for (AtExit& e : g_at_exit) if (e.m == m) e = {}; }
API void _Cnd_do_broadcast_at_thread_exit() {
    const unsigned me = GetCurrentThreadId();
    for (AtExit& e : g_at_exit) {
        if (!e.m || e.thread != me) continue;
        if (e.done) *e.done = 1;
        _Mtx_unlock(e.m), _Cnd_broadcast(e.c), e = {};
    }
}

API void _Smtx_lock_exclusive(uint64_t* l) { AcquireSRWLockExclusive(l); }
API void _Smtx_lock_shared(uint64_t* l) { AcquireSRWLockShared(l); }
API int _Smtx_try_lock_exclusive(uint64_t* l) { return TryAcquireSRWLockExclusive(l); }
API int _Smtx_try_lock_shared(uint64_t* l) { return TryAcquireSRWLockShared(l); }
API void _Smtx_unlock_exclusive(uint64_t* l) { ReleaseSRWLockExclusive(l); }
API void _Smtx_unlock_shared(uint64_t* l) { ReleaseSRWLockShared(l); }
API void _Mtxinit(void* m) { InitializeCriticalSection(m); }
API void _Mtxdst(void* m) { DeleteCriticalSection(m); }
API void _Mtxlock(void* m) { EnterCriticalSection(m); }
API void _Mtxunlock(void* m) { LeaveCriticalSection(m); }
API void _Lock_shared_ptr_spin_lock() {} // nobody gives a turn away under it
API void _Unlock_shared_ptr_spin_lock() {}

struct Start { int (*fn)(void*); void* arg; };
static unsigned run(void* p) {
    const Start s = *static_cast<Start*>(p);
    free(p);
    const int answer = s.fn(s.arg);
    return _Cnd_do_broadcast_at_thread_exit(), static_cast<unsigned>(answer);
}
API int _Thrd_start(Thread* t, unsigned (*fn)(void*), void* arg) { return (t->handle = reinterpret_cast<void*>(_beginthreadex(nullptr, 0, fn, arg, 0, &t->id))) ? kDone : kNoMemory; }
API int _Thrd_create(Thread* t, int (*fn)(void*), void* arg) {
    Start* const s = static_cast<Start*>(malloc(sizeof *s));
    if (!s) return kNoMemory;
    *s = {fn, arg};
    const int answer = _Thrd_start(t, &run, s);
    if (answer != kDone) free(s);
    return answer;
}
API void _Thrd_exit(int code) { _Cnd_do_broadcast_at_thread_exit(), _endthreadex(static_cast<unsigned>(code)); }
API void _Thrd_abort(const char*) { terminate(); }
API int _Thrd_join(Thread t, int* code) {
    unsigned long answer = 0;
    if (WaitForSingleObject(t.handle, kForever) || !GetExitCodeThread(t.handle, &answer)) return kFailed;
    if (code) *code = static_cast<int>(answer);
    return CloseHandle(t.handle) ? kDone : kFailed;
}
API int _Thrd_detach(Thread t) { return CloseHandle(t.handle) ? kDone : kFailed; }
API int _Thrd_equal(Thread a, Thread b) { return a.id == b.id; }
API Thread _Thrd_current() { return {nullptr, static_cast<unsigned>(GetCurrentThreadId())}; }
API unsigned _Thrd_id() { return GetCurrentThreadId(); }
API void _Thrd_yield() { SwitchToThread(); }
API void _Thrd_sleep(const Moment* until) { for (long long left; (left = left_until(*until)) > 0;) Sleep(as_ms(left)); }
API void _Thrd_sleep_for(unsigned long ms) { Sleep(ms); }
API unsigned _Thrd_hardware_concurrency() {
    struct { unsigned kind, page; void *low, *high; uint64_t mask; unsigned count, more[3]; } info;
    return GetNativeSystemInfo(&info), info.count;
}

API long long _Query_perf_counter() { long long v; return QueryPerformanceCounter(&v), v; }
API long long _Query_perf_frequency() { long long v; return QueryPerformanceFrequency(&v), v; }
API long long _Xtime_get_ticks() { return ticks(); }
API int xtime_get(Moment* out, int kind) {
    if (!out || kind != 1) return 0;
    const long long t = ticks();
    return *out = {t / 10000000, static_cast<long>(t % 10000000 * 100)}, kind;
}
API long _Xtime_diff_to_millis2(const Moment* to, const Moment* from) { return static_cast<long>(as_ms((to->seconds - from->seconds) * 10000000 + (to->ns - from->ns) / 100)); }
API long _Xtime_diff_to_millis(const Moment* to) { return static_cast<long>(as_ms(left_until(*to))); }

// ---- std::atomic::wait, semaphores, latches and parallel algorithms (msvcp140_atomic_wait)
API int __std_atomic_wait_direct(const void* at, void* old, size_t n, unsigned long ms) { return WaitOnAddress(at, old, n, ms); }
API void __std_atomic_notify_one_direct(const void* at) { WakeByAddressSingle(at); }
API void __std_atomic_notify_all_direct(const void* at) { WakeByAddressAll(at); }
API int __std_atomic_wait_indirect(const void* at, void* old, size_t n, void* extra, bool (*equal)(const void*, void*, size_t, void*), unsigned long ms) {
    const uint64_t end = GetTickCount64() + ms;
    while (equal(at, old, n, extra)) {
        if (ms != kForever && GetTickCount64() >= end) return 0;
        Sleep(1);
    }
    return 1;
}
API void __std_atomic_notify_one_indirect(const void*) {}
API void __std_atomic_notify_all_indirect(const void*) {}
API uint64_t __std_atomic_wait_get_deadline(uint64_t ms) { return ms == ~0ull ? ms : GetTickCount64() + ms; }
API unsigned long __std_atomic_wait_get_remaining_timeout(uint64_t deadline) {
    if (deadline == ~0ull) return kForever;
    const uint64_t now = GetTickCount64();
    return now >= deadline ? 0 : deadline - now < 864000000 ? static_cast<unsigned long>(deadline - now) : 864000000;
}
API int __std_atomic_set_api_level(unsigned long) { return 2; }
API char __std_atomic_has_cmpxchg16b() { return 1; }
API unsigned __std_parallel_algorithms_hw_threads() { return _Thrd_hardware_concurrency(); }
API void* __std_create_threadpool_work(void (*fn)(void*, void*, void*), void* extra, void* pool) { return CreateThreadpoolWork(fn, extra, pool); }
API void __std_submit_threadpool_work(void* w) { SubmitThreadpoolWork(w); }
API void __std_bulk_submit_threadpool_work(void* w, size_t n) { while (n--) SubmitThreadpoolWork(w); }
API void __std_close_threadpool_work(void* w) { CloseThreadpoolWork(w); }
API void __std_wait_for_threadpool_work_callbacks(void* w, int cancel) { WaitForThreadpoolWorkCallbacks(w, cancel); }
API void __std_execution_wait_on_uchar(const volatile unsigned char* at, unsigned char old) { WaitOnAddress(at, &old, 1, kForever); }
API void __std_execution_wake_by_address_all(const volatile void* at) { WakeByAddressAll(const_cast<const void*>(at)); }
}

namespace std {
struct once_flag { void* _Opaque; };
API int _Execute_once(once_flag& flag, int (*fn)(void*, void*, void**), void* extra) { return InitOnceExecuteOnce(&flag, fn, extra, nullptr); }
}
namespace stdext { namespace threads {
API void _Mtx_new(void*& m) { InitializeCriticalSection(m = operator new(40)); }
API void _Mtx_delete(void* m) { DeleteCriticalSection(m), operator delete(m); }
API void _Mtx_lock(void* m) { EnterCriticalSection(m); }
API void _Mtx_unlock(void* m) { LeaveCriticalSection(m); }
} }

// ---- what std::async and the tasks of ppl stand on
namespace std {
template <class> class function;
template <> class function<void()> { // as a mod hands it over; the last of its eight words is the object that knows how to call
public:
    void operator()() const { (*reinterpret_cast<void (***)(void*)>(_Words[7]))[2](_Words[7]); }
    ~function() { if (_Words[7]) (*reinterpret_cast<void (***)(void*, bool)>(_Words[7]))[4](_Words[7], _Words[7] != this); }

private:
    void* _Words[8];
};
static_check(sizeof(function<void()>) == 64);
}
namespace Concurrency { namespace details {
struct _Threadpool_chore { void* _M_work; void (*_M_callback)(void*); void* _M_data; };
API int _Reschedule_chore(const _Threadpool_chore* c) { return SubmitThreadpoolWork(c->_M_work), 0; }
API int _Schedule_chore(_Threadpool_chore* c) {
    if (!c->_M_work) c->_M_work = CreateThreadpoolWork([](void*, void* p, void*) { const _Threadpool_chore& me = *static_cast<_Threadpool_chore*>(p); me._M_callback(me._M_data); }, c, nullptr);
    return c->_M_work ? _Reschedule_chore(c) : -1;
}
API void _Release_chore(_Threadpool_chore* c) { CloseThreadpoolWork(c->_M_work), c->_M_work = nullptr; }
[[noreturn]] API void _ReportUnobservedException() { terminate(); __builtin_unreachable(); }
namespace platform {
API long GetCurrentThreadId() { return static_cast<long>(::GetCurrentThreadId()); }
API unsigned GetNextAsyncId() { static unsigned last; return ++last; }
API size_t CaptureCallstack(void**, size_t, size_t) { return 0; }
}
class API _ContextCallback { // there are no apartments here: everything runs where it is
public:
    void _CallInContext(std::function<void()> f, bool = false) const { f(); }

private:
    void _Assign(void*) {}
    void _Capture() {}
    void _Reset() {}
    static bool _IsCurrentOriginSTA() { return false; }
    void* _M_context;
};
} // where a task goes on: anywhere
class task_continuation_context : public details::_ContextCallback {
    API task_continuation_context() { memset(static_cast<void*>(this), 0, sizeof *this); }
};
namespace details {
struct API _TaskEventLogger { // for a debugger that watches tasks
    void _LogScheduleTask(bool) {}
    void _LogTaskCompleted() {}
    void _LogTaskExecutionCompleted() {}
    void _LogCancelTask() {}
    void _LogWorkItemStarted() {}
    void _LogWorkItemCompleted() {}
};
struct _Task_impl_base { static API bool _IsNonBlockingThread() { return false; } };
struct _ExceptionHolder {
private:
    API void ReportUnhandledError() {}
};
} }
