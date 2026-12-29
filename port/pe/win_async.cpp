// Overlapped results, completion ports and directory watching. Our files answer at once, so an operation is complete when the call returns;
// what a program then asks, waits for or gets through its port must still be what Windows would give.
#include <stdlib.h>

#include <initializer_list>

#include "win_files.h"

namespace vp {
namespace pe {
namespace {

constexpr uint32_t kPending = 0x103, kStatusCancelled = 0xc0000120u, kStatusEnd = 0xc0000011u;
constexpr uint32_t kErrEnd = 38, kErrIncomplete = 996, kErrAborted = 995, kErrAbandoned = 735, kErrNothing = 1168;

struct Packet {
    Packet* next;
    uint64_t key;
    Overlapped* overlapped;
    uint64_t status;
    uint32_t bytes;
};
struct Port : Object {
    Packet *first, *last;
    bool gone;
};
void drain(Port* p) {
    while (Packet* const one = p->first) p->first = one->next, free(one);
    p->last = nullptr;
}
void close_port(Object* o) { drain(static_cast<Port*>(o)); }

bool post(Port* port, uint64_t key, Overlapped* o, uint64_t status, uint32_t bytes) {
    Packet* const p = static_cast<Packet*>(malloc(sizeof(Packet)));
    if (!p) return false;
    *p = {nullptr, key, o, status, bytes};
    (port->last ? port->last->next : port->first) = p;
    port->last = p;
    return true;
}
uint32_t error_of(uint64_t status) { return !status ? 0 : status == kStatusEnd ? kErrEnd : status == kStatusCancelled ? kErrAborted : kErrAccess; }

void* CreateIoCompletionPort(void* file, void* existing, uint64_t key, uint32_t) {
    const bool makes_tie = reinterpret_cast<uint64_t>(file) != kBadHandle;
    Tied* const tie = makes_tie ? file_tie(file) : nullptr;
    if (makes_tie && (!tie || tie->port)) return set_error(kErrBadParameter), nullptr;
    void* port = existing;
    if (existing) {
        if (!makes_tie || !handle_as<Port>(existing, Kind::Port)) return set_error(kErrBadParameter), nullptr;
    } else {
        Port* const p = make_object<Port>(Kind::Port);
        if (!p) return set_error(kErrNoMemory), nullptr;
        p->close = &close_port;
        port = handle_of(p);
    }
    if (tie) tie->port = port, tie->key = key;
    return set_error(kErrNone), port;
}
int PostQueuedCompletionStatus(void* h, uint32_t bytes, uint64_t key, Overlapped* o) {
    Port* const p = handle_as<Port>(h, Kind::Port);
    if (!p) return answer(false, kErrBadHandle);
    return answer(post(p, key, o, 0, bytes), kErrNoMemory);
}

struct Waiting { void* handle; Port* port; };
bool arrived(void* user) {
    const Waiting& w = *static_cast<Waiting*>(user);
    return w.port->first || handle_get(w.handle) != w.port;
}
// Waits for the port to hold a packet; nullptr with the error set.
Port* await(void* h, uint32_t ms) {
    Port* const p = handle_as<Port>(h, Kind::Port);
    if (!p) return set_error(kErrBadHandle), nullptr;
    Waiting w{h, p};
    p->refs++; // a CloseHandle meanwhile must not take it from under us
    const bool came = thread_wait(&arrived, &w, ms);
    const bool closed = handle_get(h) != p;
    if (--p->refs == 0) return close_port(p), free(p), set_error(kErrAbandoned), nullptr;
    if (closed) return set_error(kErrAbandoned), nullptr;
    return came && p->first ? p : (set_error(kWaitTimeout), nullptr);
}
Packet take(Port* p) {
    Packet* const one = p->first;
    const Packet got = *one;
    p->first = one->next;
    if (!p->first) p->last = nullptr;
    free(one);
    return got;
}
int GetQueuedCompletionStatus(void* h, uint32_t* bytes, uint64_t* key, Overlapped** o, uint32_t ms) {
    if (!bytes || !key || !o) return answer(false, kErrBadParameter);
    *o = nullptr;
    Port* const p = await(h, ms);
    if (!p) return 0;
    const Packet got = take(p);
    *bytes = got.bytes, *key = got.key, *o = got.overlapped;
    return answer(!got.status, error_of(got.status));
}
struct Entry { uint64_t key; Overlapped* overlapped; uint64_t status; uint32_t bytes, pad; };
int GetQueuedCompletionStatusEx(void* h, Entry* out, uint32_t count, uint32_t* removed, uint32_t ms, int) {
    if (!out || !count || !removed) return answer(false, kErrBadParameter);
    *removed = 0;
    Port* const p = await(h, ms);
    if (!p) return 0;
    for (; *removed < count && p->first; ++*removed) {
        const Packet got = take(p);
        out[*removed] = {got.key, got.overlapped, got.status, got.bytes, 0};
    }
    return answer(true, 0);
}

bool settled(void* at) { return static_cast<volatile Overlapped*>(at)->status != kPending; }
int overlapped_result(void* h, Overlapped* o, uint32_t* bytes, uint32_t ms) {
    if (!handle_get(h)) return answer(false, kErrBadHandle);
    if (!o || !bytes) return answer(false, kErrBadParameter);
    // What is still pending here (a directory watch) never ends, so no waiting for it.
    if (o->status == kPending && (!ms || !thread_wait(&settled, o, ms == kForever ? 100 : ms))) return answer(false, ms && ms != kForever ? kWaitTimeout : kErrIncomplete);
    *bytes = static_cast<uint32_t>(o->bytes);
    return answer(!o->status, error_of(o->status));
}
int GetOverlappedResult(void* h, Overlapped* o, uint32_t* bytes, int wait) { return overlapped_result(h, o, bytes, wait ? kForever : 0); }
int GetOverlappedResultEx(void* h, Overlapped* o, uint32_t* bytes, uint32_t ms, int) { return overlapped_result(h, o, bytes, ms); }

// The operations that never end: the directory watches.
constexpr int kWatches = 16;
struct Watch { void* handle; Overlapped* overlapped; };
Watch g_watches[kWatches];
int CancelIoEx(void* h, Overlapped* o) {
    if (!handle_get(h)) return answer(false, kErrBadHandle);
    bool any = false;
    for (Watch& w : g_watches) {
        if (w.handle != h || (o && w.overlapped != o)) continue;
        Overlapped* const done = w.overlapped;
        w = {};
        io_completed(h, done, kStatusCancelled, 0);
        any = true;
    }
    return answer(any, kErrNothing);
}
int CancelSynchronousIo(void* h) { return answer(false, handle_thread(h) ? kErrNothing : kErrBadHandle); }

bool never(void*) { return false; }
int ReadDirectoryChangesW(void* h, void* out, uint32_t size, int, uint32_t, uint32_t* got, Overlapped* o, void* routine) {
    if (got) *got = 0;
    if (!file_tie(h)) return answer(false, kErrBadHandle);
    if (!out || !size) return answer(false, kErrBadParameter);
    if (o || routine) { // nothing ever changes: the operation stays pending
        if (!o) return answer(true, 0);
        o->status = kPending, o->bytes = 0;
        for (Watch& w : g_watches)
            if (!w.handle || w.overlapped == o) { w = {h, o}; break; }
        return answer(true, 0);
    }
    // Windows would hold the caller until a change. Ours sleeps a while and reports none, so that nothing can stand still for good.
    thread_wait(&never, nullptr, 1000);
    return answer(true, 0);
}
int ReadDirectoryChangesExW(void* h, void* out, uint32_t size, int tree, uint32_t filter, uint32_t* got, Overlapped* o, void* routine, int) {
    return ReadDirectoryChangesW(h, out, size, tree, filter, got, o, routine);
}
int BindIoCompletionCallback(void*, void*, uint32_t) { return answer(false, kErrNotSupported); }
int PeekNamedPipe(void*, void*, uint32_t, uint32_t* read, uint32_t* there, uint32_t* left) {
    for (uint32_t* const n : {read, there, left})
        if (n) *n = 0;
    return answer(false, kErrBadHandle);
}
int GetNamedPipeInfo(void*, uint32_t*, uint32_t*, uint32_t*, uint32_t*) { return answer(false, kErrBadHandle); }
int QueueUserAPC(void*, void*, uint64_t) { return answer(false, kErrNotSupported); }

const Row kRows[] = {
    VP_ROW(CreateIoCompletionPort), VP_ROW(PostQueuedCompletionStatus), VP_ROW(GetQueuedCompletionStatus), VP_ROW(GetQueuedCompletionStatusEx),
    VP_ROW(GetOverlappedResult), VP_ROW(GetOverlappedResultEx), VP_ROW(CancelIoEx), VP_ROW(CancelSynchronousIo), VP_ROW(ReadDirectoryChangesW),
    VP_ROW(ReadDirectoryChangesExW), VP_ROW(BindIoCompletionCallback), VP_ROW(PeekNamedPipe), VP_ROW(GetNamedPipeInfo), VP_ROW(QueueUserAPC),
};
const Table kTable = table_of(kRows);

}

void io_completed(void* h, Overlapped* o, uint32_t status, uint32_t bytes) {
    o->status = status, o->bytes = bytes;
    const uint64_t event = reinterpret_cast<uint64_t>(o->event);
    if (event & ~uint64_t{1}) {
        static const auto set = reinterpret_cast<MsFn<int, void*>>(find_windows("SetEvent"));
        set(reinterpret_cast<void*>(event & ~uint64_t{1}));
    }
    const Tied* const tie = file_tie(h);
    if (!tie || !tie->port || (event & 1)) return; // the low bit of hEvent: keep this one out of the port
    if (Port* const p = handle_as<Port>(tie->port, Kind::Port)) post(p, tie->key, o, status, bytes);
}
const Table* async_table() { return &kTable; }

}
}
