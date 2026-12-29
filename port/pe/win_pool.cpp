// The thread pool of kernel32: work, timers and waits, their older forms (QueueUserWorkItem, timer queues, RegisterWaitForSingleObject), and the actions a callback leaves for its end.
// The callbacks run on threads that come when there is something to do and go when there was nothing for a while.
#include <stdlib.h>

#include "../../host/core/who.h"
#include "win.h"

namespace vp {
namespace pe {
namespace {

constexpr int kWorkers = 8;
constexpr uint32_t kIdleMs = 10000;
constexpr uint64_t kAtOnce = ~0ull; // INVALID_HANDLE_VALUE as the event to tell: wait here

enum class Shape { Instance, Routine, Fired }; // called with (instance, context, item, result), with (context), with (context, did the time run out)
struct Item;
struct Group { Item* first; };
struct Environment { uint64_t version; void* pool; Group* group; MsFn<void, void*, void*> cancelled; void *library, *activation; MsFn<void, void*, void*> finalize; }; // TP_CALLBACK_ENVIRON
struct Item { // what the mod holds as PTP_WORK, PTP_TIMER, PTP_WAIT or as the handle of the older forms
    void *fn, *context;
    Shape shape;
    bool closed, watched, once;
    uint32_t waiting, running, mod;
    Group* group;
    Item *next_of_group, *next_watched;
    MsFn<void, void*, void*> cancelled, finalize;
    uint32_t at, period; // a timer, and the end of a wait
    bool limited;
    void *object, *tell; // what is waited for; an event for the one who deletes
};
struct Job { Job* next; Item* item; uint32_t result; };
struct Instance { Item* item; bool left; void *event, *semaphore, *mutex, *critical, *module; uint32_t releases; };
Job *g_first, **g_last = &g_first;
Item* g_watched;
int g_workers, g_busy;

template <class R, class... A> R call(const char* name, A... a) { return reinterpret_cast<MsFn<R, A...>>(find_windows(name))(a...); }
bool past(uint32_t at) { return static_cast<int32_t>(clock_ms() - at) >= 0; }
void set_event(void* h) { if (h) call<int, void*>("SetEvent", h); }

void unwatch(Item* i) {
    for (Item** p = &g_watched; *p; p = &(*p)->next_watched)
        if (*p == i) { *p = i->next_watched; break; }
    i->watched = false;
}
void leave_group(Item* i) {
    if (!i->group) return;
    for (Item** p = &i->group->first; *p; p = &(*p)->next_of_group)
        if (*p == i) { *p = i->next_of_group; break; }
    i->group = nullptr;
}
bool quiet(void* p) { const Item* const i = static_cast<Item*>(p); return !i->waiting && !i->running; }
void drop_when_done(Item* i) {
    if (!i->closed || !quiet(i)) return;
    leave_group(i), set_event(i->tell), free(i);
}
void run(Item* i, uint32_t result) {
    Instance in = {};
    in.item = i;
    i->waiting--, i->running++;
    const uint32_t was = who();
    who_set(i->mod);
    if (i->shape == Shape::Instance) reinterpret_cast<MsFn<void, Instance*, void*, Item*, uint64_t>>(i->fn)(&in, i->context, i, result);
    else reinterpret_cast<MsFn<void, void*, uint64_t>>(i->fn)(i->context, result);
    if (i->finalize) i->finalize(&in, i->context);
    if (in.critical) call<void, void*>("LeaveCriticalSection", in.critical);
    if (in.mutex) call<int, void*>("ReleaseMutex", in.mutex);
    if (in.semaphore) call<int, void*, uint32_t, void*>("ReleaseSemaphore", in.semaphore, in.releases, nullptr);
    set_event(in.event);
    if (in.module) call<int, void*>("FreeLibrary", in.module);
    who_set(was);
    if (!in.left) i->running--;
    drop_when_done(i);
}
void watch();
bool need_worker();
bool work_there(void*) { return watch(), g_first != nullptr; }
VP_MS uint32_t worker(void*) {
    while (thread_wait(&work_there, nullptr, g_watched ? kForever : kIdleMs) || g_watched) {
        Job* const j = g_first;
        if (!j) break; // the game ends: waiting is over
        if (!(g_first = j->next)) g_last = &g_first;
        Item* const i = j->item;
        const uint32_t result = j->result;
        free(j), g_busy++;
        need_worker(), run(i, result), g_busy--;
    }
    return g_workers--, 0;
}
bool need_worker() { // one that is free, for each time; false: there is none at all, and none to be had
    if ((!g_first && !g_watched) || g_workers > g_busy || g_workers == kWorkers) return true;
    g_workers++;
    return thread_create(&worker, nullptr) || (logf("could not create a thread for a mod's jobs"), --g_workers);
}
void put(Item* i, uint32_t result) {
    Job* const j = static_cast<Job*>(malloc(sizeof *j));
    if (!j) return;
    *j = {nullptr, i, result}, *g_last = j, g_last = &j->next, i->waiting++;
    if (!need_worker()) g_first = nullptr, g_last = &g_first, free(j), run(i, result); // then here and now
}
void watch() {
    static bool watching;
    if (watching) return;
    watching = true;
    for (Item *i = g_watched, *next; i; i = next) {
        next = i->next_watched;
        const bool ready = i->object && call<uint32_t, void*, uint32_t>("WaitForSingleObject", i->object, 0) == kWaitOk;
        if (!ready && ((i->object && !i->limited) || !past(i->at))) continue;
        const uint32_t late = clock_ms() - i->at;
        if (i->once || (!i->object && !i->period)) unwatch(i);
        else i->at = i->object ? clock_ms() + i->period : i->at + i->period * (1 + late / i->period);
        const uint32_t result = i->shape == Shape::Fired ? !ready : !i->object || ready ? 0 : kWaitTimeout;
        if (!i->waiting) put(i, result); // one that has not run yet stands for both
    }
    watching = false;
}
void start_watch(Item* i) {
    if (!i->watched) i->next_watched = g_watched, g_watched = i, i->watched = true;
    need_worker();
}

Item* make(void* fn, void* context, const Environment* e, Shape shape = Shape::Instance) {
    Item* const i = fn ? static_cast<Item*>(calloc(1, sizeof *i)) : nullptr;
    if (!i) return set_error(fn ? kErrNoMemory : kErrBadParameter), nullptr;
    i->fn = fn, i->context = context, i->shape = shape, i->mod = who();
    if (!e) return i;
    i->finalize = e->finalize, i->cancelled = e->cancelled;
    if (e->group) i->group = e->group, i->next_of_group = e->group->first, e->group->first = i;
    return i;
}
void cancel(Item* i) { // what has not begun
    for (Job** p = &g_first; *p;) {
        Job* const j = *p;
        if (j->item == i) *p = j->next, i->waiting--, free(j);
        else p = &j->next;
    }
    g_last = &g_first;
    while (*g_last) g_last = &(*g_last)->next;
}
void wait_for(Item* i, int cancels) {
    if (cancels) cancel(i);
    thread_wait(&quiet, i, kForever);
}
void close(Item* i) { unwatch(i), i->closed = true, drop_when_done(i); }
Item* make_plain(void* fn, void* context, const Environment* e) { return make(fn, context, e); }
void submit(Item* i) { put(i, 0); }
int submit_simple(void* fn, void* context, const Environment* e) {
    Item* const i = make(fn, context, e);
    return i ? i->closed = true, put(i, 0), 1 : 0;
}

constexpr int64_t kTicksPerMs = 10000;
uint32_t when(const int64_t* due) { // a FILETIME: a moment, or below zero a span
    int64_t left = -*due, now;
    if (*due > 0) call<void, int64_t*>("GetSystemTimeAsFileTime", &now), left = *due - now;
    return clock_ms() + static_cast<uint32_t>(left > 0 ? (left + kTicksPerMs - 1) / kTicksPerMs : 0);
}
int SetThreadpoolTimerEx(Item* i, const int64_t* due, uint32_t period, uint32_t) {
    const bool was = i->watched;
    if (!due) return cancel(i), unwatch(i), was;
    i->at = when(due), i->period = period;
    return start_watch(i), was;
}
void SetThreadpoolTimer(Item* i, const int64_t* due, uint32_t period, uint32_t window) { SetThreadpoolTimerEx(i, due, period, window); }
int IsThreadpoolTimerSet(Item* i) { return i->watched; }
int SetThreadpoolWaitEx(Item* i, void* object, const int64_t* until, void*) {
    const bool was = i->watched;
    if (!object) return cancel(i), unwatch(i), was;
    i->object = object, i->limited = until != nullptr, i->once = true;
    if (until) i->at = when(until);
    return start_watch(i), was;
}
void SetThreadpoolWait(Item* i, void* object, const int64_t* until) { SetThreadpoolWaitEx(i, object, until, nullptr); }

int CallbackMayRunLong(Instance*) { return g_workers < kWorkers; }
void DisassociateCurrentThreadFromCallback(Instance* in) { if (!in->left) in->left = true, in->item->running--; }
void SetEventWhenCallbackReturns(Instance* in, void* h) { in->event = h; }
void ReleaseSemaphoreWhenCallbackReturns(Instance* in, void* h, uint32_t n) { in->semaphore = h, in->releases = n; }
void ReleaseMutexWhenCallbackReturns(Instance* in, void* h) { in->mutex = h; }
void LeaveCriticalSectionWhenCallbackReturns(Instance* in, void* c) { in->critical = c; }
void FreeLibraryWhenCallbackReturns(Instance* in, void* h) { in->module = h; }

Group* new_group() { return static_cast<Group*>(calloc(1, sizeof(Group))); }
void close_members(Group* g, int cancels, void* context) {
    while (Item* const i = g->first) {
        if (cancels && i->waiting && i->cancelled) i->cancelled(i->context, context);
        i->closed = false; // a simple one would be gone when its turn is over
        unwatch(i), wait_for(i, cancels), leave_group(i), close(i);
    }
}
void free_group(Group* g) { free(g); }
void* new_pool(void*) { static char pool; return &pool; } // there is one, whatever its name
void nothing() {}
int one() { return 1; }

int QueueUserWorkItem(void* fn, void* context, uint32_t) {
    Item* const i = make(fn, context, nullptr, Shape::Routine);
    return i ? i->closed = true, put(i, 0), 1 : 0;
}
constexpr uint32_t kOnce = 8; // WT_EXECUTEONLYONCE
int RegisterWaitForSingleObject(Item** out, void* object, void* fn, void* context, uint32_t ms, uint32_t flags) {
    Item* const i = object && out ? make(fn, context, nullptr, Shape::Fired) : nullptr;
    if (!i) return answer(false, kErrBadParameter);
    i->object = object, i->limited = ms != kForever, i->period = ms, i->at = clock_ms() + ms, i->once = flags & kOnce;
    return *out = i, start_watch(i), 1;
}
int let_go(Item* i, void* event) {
    constexpr uint32_t kErrStillRuns = 997;
    if (!i) return answer(false, kErrBadHandle);
    const bool waits = reinterpret_cast<uint64_t>(event) == kAtOnce;
    unwatch(i), cancel(i);
    if (waits) wait_for(i, 0);
    else i->tell = event;
    const bool done = quiet(i);
    return close(i), answer(done, kErrStillRuns);
}
int UnregisterWait(Item* i) { return let_go(i, nullptr); }
Group* g_usual_queue() { static Group g; return &g; }
int CreateTimerQueueTimer(Item** out, Group* queue, void* fn, void* context, uint32_t due, uint32_t period, uint32_t flags) {
    const Environment e = {3, nullptr, queue ? queue : g_usual_queue(), nullptr, nullptr, nullptr, nullptr};
    Item* const i = out ? make(fn, context, &e, Shape::Fired) : nullptr;
    if (!i) return answer(false, kErrBadParameter);
    i->at = clock_ms() + due, i->period = period, i->once = flags & kOnce;
    return *out = i, start_watch(i), 1;
}
int ChangeTimerQueueTimer(Group*, Item* i, uint32_t due, uint32_t period) {
    if (!i) return answer(false, kErrBadHandle);
    return i->at = clock_ms() + due, i->period = period, start_watch(i), 1;
}
int DeleteTimerQueueTimer(Group*, Item* i, void* event) { return let_go(i, event); }
int DeleteTimerQueueEx(Group* queue, void* event) {
    if (!queue) return answer(false, kErrBadHandle);
    while (queue->first) { Item* const i = queue->first; leave_group(i), let_go(i, reinterpret_cast<void*>(reinterpret_cast<uint64_t>(event) == kAtOnce ? kAtOnce : 0)); }
    if (reinterpret_cast<uint64_t>(event) != kAtOnce) set_event(event);
    return free(queue), 1;
}
int DeleteTimerQueue(Group* queue) { return DeleteTimerQueueEx(queue, nullptr); }

const Row kRows[] = {
    VP_ROW_AS("CreateThreadpoolWork", make_plain), VP_ROW_AS("SubmitThreadpoolWork", submit), VP_ROW_AS("CloseThreadpoolWork", close), VP_ROW_AS("WaitForThreadpoolWorkCallbacks", wait_for), VP_ROW_AS("TrySubmitThreadpoolCallback", submit_simple),
    VP_ROW_AS("CreateThreadpoolTimer", make_plain), VP_ROW(SetThreadpoolTimer), VP_ROW(SetThreadpoolTimerEx), VP_ROW(IsThreadpoolTimerSet), VP_ROW_AS("CloseThreadpoolTimer", close), VP_ROW_AS("WaitForThreadpoolTimerCallbacks", wait_for),
    VP_ROW_AS("CreateThreadpoolWait", make_plain), VP_ROW(SetThreadpoolWait), VP_ROW(SetThreadpoolWaitEx), VP_ROW_AS("CloseThreadpoolWait", close), VP_ROW_AS("WaitForThreadpoolWaitCallbacks", wait_for),
    VP_ROW(CallbackMayRunLong), VP_ROW(DisassociateCurrentThreadFromCallback), VP_ROW(SetEventWhenCallbackReturns), VP_ROW(ReleaseSemaphoreWhenCallbackReturns), VP_ROW(ReleaseMutexWhenCallbackReturns),
    VP_ROW(LeaveCriticalSectionWhenCallbackReturns), VP_ROW(FreeLibraryWhenCallbackReturns), VP_ROW_AS("CreateThreadpoolCleanupGroup", new_group), VP_ROW_AS("CloseThreadpoolCleanupGroupMembers", close_members), VP_ROW_AS("CloseThreadpoolCleanupGroup", free_group),
    VP_ROW_AS("CreateThreadpool", new_pool), VP_ROW_AS("CloseThreadpool", nothing), VP_ROW_AS("SetThreadpoolThreadMaximum", nothing), VP_ROW_AS("SetThreadpoolThreadMinimum", one), VP_ROW_AS("SetThreadpoolStackInformation", one),
    VP_ROW(QueueUserWorkItem), VP_ROW(RegisterWaitForSingleObject), VP_ROW(UnregisterWait), VP_ROW_AS("UnregisterWaitEx", let_go), VP_ROW_AS("CreateTimerQueue", new_group), VP_ROW(CreateTimerQueueTimer), VP_ROW(ChangeTimerQueueTimer),
    VP_ROW(DeleteTimerQueueTimer), VP_ROW(DeleteTimerQueue), VP_ROW(DeleteTimerQueueEx),
};
const Table kTable = table_of(kRows);

}

const Table* pool_table() { return &kTable; }

}
}
