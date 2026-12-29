// Based on ViceHook (MIT). See THIRD-PARTY.md. Where the game's scripts keep the phone's messages, contacts and calls is
// its finding; here the types are known by their identity, which is the same in every version, and each is looked for in
// the script memory of the console.
#include "phonebook.h"

#include <string.h>

#include "game_clock.h"
#include "scripts.h"

namespace vp {
namespace {

constexpr uint32_t kShared = 0x08D17348, kNative = 0x48391B87, kCollections = 0xB6CB0CEB, kSystem = 0xE435BF6C, kStory = 0x17CA1D94;
enum { kThreads, kStates, kContacts, kSims, kOrder, kLeads, kSimLists, kArrays };
constexpr int kAlike = kOrder;  // from here on the scripts use the type for other things too
constexpr struct { ScriptType type; uint32_t size; const char* missing; } kArrayOf[kArrays] = {
    {{kShared, 16262, 0x8E2D84BF0488A6DEull}, 24, "the message threads aren't in the scripts' memory"},
    {{kNative, 3715, 0xE9D21738E920CF31ull}, 8, "the messages' read state isn't in the scripts' memory"},
    {{kNative, 3384, 0xD6060C0FBD7BC5BDull}, 44, "the contacts aren't in the scripts' memory"},
    {{kNative, 141, 0x083E10FC9E44E1B4ull}, 28, "the SIMs aren't in the scripts' memory"},
    {{kNative, 1625, 0x6692B2969DBE7167ull}, 4, "the order of the threads isn't in the scripts' memory"},
    {{kCollections, 9685, 0xE11117B05E38B959ull}, 16, "the SIMs' owners aren't in the scripts' memory"},
    {{kCollections, 602, 0x0D8AA753B3D22566ull}, 24, "the SIMs' threads aren't in the scripts' memory"},
};
enum { kMessageList, kThreadList, kManager, kCalls, kCall, kListener, kObjects };
constexpr struct { ScriptType type; uint32_t size; } kObjectOf[kObjects] = {
    {{kShared, 6358, 0x37FBC8516B7EF210ull}, 0x18}, {{kSystem, 533, 0x3BCBB4E9342CDD57ull}, 0x18}, {{kStory, 2388, 0x60ECDD69FF648E68ull}, 0x60},
    {{kStory, 2020, 0x5167F6374724E97Bull}, 0x50},  {{kStory, 2014, 0x5121B159BF036169ull}, 0x60}, {{kStory, 3505, 0x90F2B37CD337AA56ull}, 0x30},
};
constexpr ScriptType kPhoneList = {kNative, 3972, 0xFB9ED3D410EDB0D9ull};

struct Slot { int32_t hash, next; uint32_t key, value; };              // a dictionary's
struct ListSlot { int32_t hash, next; uint32_t key, pad; uint64_t list; };
struct List { uint64_t type, items; uint32_t count, version; };
struct State { uint32_t message, flags; };
struct Contact { uint32_t contact, sims[8], count, flag; };
struct Sim { uint32_t sim, unknown[5], newest; };
static_assert(sizeof(Slot) == 16 && sizeof(ListSlot) == 24 && sizeof(Contact) == 44 && sizeof(Sim) == 28, "the scripts' own shapes");

constexpr uint32_t kStaleMs = 30000, kAgainMs = 10000;
constexpr uint64_t kNursery = 2u << 20;  // where new things are made; what lives on is moved out of it
constexpr uint32_t kMostMessages = 4096;
constexpr int kTries = 3, kManagers = 8, kListeners = 32, kMostAlike = 64;

struct Found {
    uint64_t element[kArrays], object[kObjects], phone_list;
    uint64_t at[kArrays];
    uint32_t used[kArrays];
    uint64_t manager, listener;
    int calls;  // how many call managers fit: only one can be trusted
};
Found g_found;
bool g_looked;
uint32_t g_looked_at;
const char *g_why = "", *g_lacks = "";  // why there is no answer, and what an answer had to do without

template <class T> T at(uint64_t p) { T v; memcpy(&v, reinterpret_cast<const void*>(p), sizeof v); return v; }
template <class T> T item(const ScriptArray& a, uint32_t i) { T v; memcpy(&v, a.items + size_t{i} * sizeof v, sizeof v); return v; }
const char* no(const char* why) { return g_why = why; }

bool list_at(const ScriptHeap& heap, uint64_t p, uint64_t type, uint64_t element, ScriptArray* out) {
    if (!scripts_object(heap, p, type, sizeof(List) - 8)) return false;
    const List l = at<List>(p);
    if (!l.items && !l.count) return *out = {nullptr, 0}, true;
    if (!scripts_array(heap, l.items, element, 4, out) || l.count > out->length || l.count > kMostMessages) return false;
    return out->length = l.count, true;
}

// How much of an array is in use: of two that fit, the fuller one is the one the game goes on with.
uint32_t used(const ScriptHeap& heap, const Found& f, int kind, const ScriptArray& a) {
    uint32_t n = 0;
    ScriptArray unused;
    for (uint32_t i = 0; i < a.length; i++) switch (kind) {
        case kThreads: {
            const ListSlot s = item<ListSlot>(a, i);
            n += s.hash >= 0 && s.list && list_at(heap, s.list, f.object[kMessageList], 0, &unused);
            break;
        }
        case kStates: n += item<State>(a, i).message != 0; break;
        case kContacts: n += item<Contact>(a, i).contact != 0; break;
        default: n += item<Sim>(a, i).sim != 0;
    }
    return n;
}
// Of the arrays that look alike the right one speaks of the phone: how many of its lines do. The order holds threads of the phone and nothing else.
uint32_t speaks_of(const ScriptHeap& heap, const Found& f, int kind, const ScriptArray& a) {
    const int by = kind == kOrder ? kThreads : kSims;
    ScriptArray known, unused;
    if (!f.at[by] || !scripts_array(heap, f.at[by], f.element[by], kArrayOf[by].size, &known)) return 0;
    const auto is_known = [&](uint32_t key) {
        for (uint32_t i = 0; key && i < known.length; i++)
            if (by == kSims ? item<Sim>(known, i).sim == key : item<ListSlot>(known, i).hash >= 0 && item<ListSlot>(known, i).key == key) return true;
        return false;
    };
    uint32_t n = 0;
    for (uint32_t i = 0; i < a.length; i++) {
        if (kind == kOrder) {
            const uint32_t thread = item<uint32_t>(a, i);
            if (thread && !is_known(thread)) return 0;
            n += thread != 0;
        } else if (kind == kLeads) {
            const Slot s = item<Slot>(a, i);
            n += s.hash >= 0 && is_known(s.value);
        } else {
            const ListSlot s = item<ListSlot>(a, i);
            n += s.hash >= 0 && is_known(s.key) && list_at(heap, s.list, f.object[kThreadList], f.phone_list, &unused);
        }
    }
    return n;
}

struct CallNow { int32_t handle; uint32_t conversation, set, contact, flags; int direction, state, phase; };
bool call_at(const ScriptHeap& heap, const Found& f, uint64_t p, CallNow* c) {
    if (!scripts_object(heap, p, f.object[kCall], kObjectOf[kCall].size)) return false;
    *c = {at<int32_t>(p + 8), at<uint32_t>(p + 20), at<uint32_t>(p + 24), at<uint32_t>(p + 40), at<uint16_t>(p + 64), at<uint8_t>(p + 48), at<int8_t>(p + 96), at<int8_t>(p + 97)};
    return c->direction <= 2 && c->state >= 0 && c->state <= 2 && c->phase >= -1 && c->phase <= 7;
}
// The call manager at P: the call that is on (0: none) and the contact being dialled. False when it isn't one.
bool manager_at(const ScriptHeap& heap, const Found& f, uint64_t p, uint64_t* call, uint32_t* dialled) {
    CallNow c;
    const uint64_t calls = scripts_object(heap, p, f.object[kManager], kObjectOf[kManager].size) ? at<uint64_t>(p + 8) : 0;
    if (!scripts_object(heap, calls, f.object[kCalls], kObjectOf[kCalls].size)) return false;
    *dialled = at<uint32_t>(p + 44), *call = at<uint64_t>(calls + 24);
    return !*call || call_at(heap, f, *call, &c);
}

struct Finds { uint64_t managers[kManagers], listeners[kListeners], alike[kArrays - kAlike][kMostAlike]; int manager_count, listener_count, alike_count[kArrays - kAlike]; };
void walk(const ScriptHeap& heap, uint64_t from, uint64_t to, Found* f, Finds* finds) {
    const uint64_t array_type = scripts_array_type();
    for (uint64_t p = from; p < to; p += 8) {
        const uint64_t type = at<uint64_t>(p) & kScriptHeader;
        if (type == array_type && to - p > kArrayItems) {
            const uint64_t element = at<uint64_t>(p + kArrayElement);
            for (int k = 0; k < kArrays; k++) {
                ScriptArray a;
                if (element != f->element[k] || !scripts_array(heap, p, f->element[k], kArrayOf[k].size, &a)) continue;
                if (k >= kAlike) {
                    if (int& count = finds->alike_count[k - kAlike]; count < kMostAlike) finds->alike[k - kAlike][count++] = p;
                    continue;
                }
                const uint32_t n = used(heap, *f, k, a);
                if (n > f->used[k]) f->used[k] = n, f->at[k] = p;
            }
        } else if (type && type == f->object[kManager]) {
            uint64_t call;
            uint32_t dialled;
            if (finds->manager_count < kManagers && manager_at(heap, *f, p, &call, &dialled)) finds->managers[finds->manager_count++] = p;
        } else if (type && type == f->object[kListener]) {
            if (finds->listener_count < kListeners) finds->listeners[finds->listener_count++] = p;
        }
    }
}
int pairs(const ScriptHeap& heap, const Finds& finds, Found* f) {
    int n = 0;
    for (int m = 0; m < finds.manager_count; m++)
        for (int l = 0; l < finds.listener_count; l++)
            if (scripts_object(heap, finds.listeners[l], f->object[kListener], kObjectOf[kListener].size) && at<uint64_t>(finds.listeners[l] + 8) == finds.managers[m]) {
                f->manager = finds.managers[m], f->listener = finds.listeners[l], n++;
                break;
            }
    return n;
}
// One walk through the scripts' memory, about 13 MB, a few ms: only when a mod asks and what was found before is gone or old.
void look(const ScriptHeap& heap) {
    Found f = {};
    static Finds finds;
    finds = {};
    for (int k = 0; k < kArrays; k++) f.element[k] = scripts_type(kArrayOf[k].type);
    for (int k = 0; k < kObjects; k++) f.object[k] = scripts_type(kObjectOf[k].type);
    f.phone_list = scripts_type(kPhoneList);
    g_looked = f.element[kThreads] && f.object[kMessageList], g_looked_at = clock_ms();
    if (!g_looked) return void(g_found = {});  // no story runs
    const uint64_t lived = heap.end - heap.begin > kNursery ? heap.begin + kNursery : heap.end;
    walk(heap, lived, heap.end, &f, &finds);
    f.calls = pairs(heap, finds, &f);
    for (int k = 0; k < kArrays; k++)  // what lives on counts more than any copy left in the nursery
        if (f.at[k]) f.used[k] = ~0u;
    walk(heap, heap.begin, lived, &f, &finds);
    if (!f.calls) f.calls = pairs(heap, finds, &f);
    for (int k = kAlike; k < kArrays; k++)
        for (int i = 0; i < finds.alike_count[k - kAlike]; i++) {  // those that live on come first
            ScriptArray a;
            const uint64_t p = finds.alike[k - kAlike][i];
            const uint32_t n = scripts_array(heap, p, f.element[k], kArrayOf[k].size, &a) ? speaks_of(heap, f, k, a) : 0;
            if (n > f.used[k]) f.used[k] = n, f.at[k] = p;
        }
    g_found = f;
}

bool there(const ScriptHeap& heap, int kind, ScriptArray* out) { return g_found.at[kind] && scripts_array(heap, g_found.at[kind], g_found.element[kind], kArrayOf[kind].size, out); }
bool call_there(const ScriptHeap& heap) {
    return g_found.calls == 1 && scripts_object(heap, g_found.listener, g_found.object[kListener], kObjectOf[kListener].size) && at<uint64_t>(g_found.listener + 8) == g_found.manager;
}
// Asks QUESTION of a memory that stands still. It gives false when what it needs isn't where it was: then that is looked for.
template <class F> int read(F question, const char* missing) {
    ScriptHeap heap;
    for (int i = 0; i < kTries; i++) {
        if (!scripts_heap(&heap)) return no("the scripts' memory isn't there, or is being tidied up"), -1;
        const uint32_t age = clock_ms() - g_looked_at;
        int n = -1;
        g_lacks = "";
        bool found = g_looked && age < kStaleMs && question(heap, &n);
        if (!found && (!g_looked || age >= kAgainMs)) look(heap), found = question(heap, &n);
        if (scripts_still(heap)) return no(found ? g_lacks : g_looked ? missing : "the story's scripts aren't running"), found ? n : -1;
        g_looked = false;
    }
    return no("the game keeps tidying up the scripts' memory"), -1;
}

uint32_t place_in(const ScriptArray& order, uint32_t thread) {
    for (uint32_t i = 0; i < order.length; i++)
        if (item<uint32_t>(order, i) == thread) return i;
    return ~0u;
}
template <class F> int each_thread(const ScriptHeap& heap, const ScriptArray& threads, F f) {
    int n = 0;
    for (uint32_t i = 0; i < threads.length; i++) {
        const ListSlot s = item<ListSlot>(threads, i);
        ScriptArray keys;
        if (s.hash >= 0 && s.list && list_at(heap, s.list, g_found.object[kMessageList], 0, &keys)) f(n++, s.key, keys);
    }
    return n;
}

constexpr uint32_t kReadBits = 0xFF000, kUnread = 0x1000;
constexpr int kMostThreads = 256;
struct Row { uint32_t thread, place; ScriptArray keys; int32_t unread; };
Row g_rows[kMostThreads];

}

const char* phonebook_why() { return g_why; }

int phonebook_threads(PhoneThread* out, int cap) {
    return read([&](const ScriptHeap& heap, int* n) {
        ScriptArray threads, states, order;
        if (!there(heap, kThreads, &threads)) return false;
        const bool known = cap && there(heap, kStates, &states), sorted = cap && there(heap, kOrder, &order);
        *n = each_thread(heap, threads, [&](int i, uint32_t thread, const ScriptArray& keys) {
            if (i < kMostThreads) g_rows[i] = {thread, sorted ? place_in(order, thread) : 0, keys, known ? 0 : -1};
        });
        if (!cap || !*n) return true;
        g_lacks = !known ? kArrayOf[kStates].missing : !sorted ? kArrayOf[kOrder].missing : "";
        const int rows = *n < kMostThreads ? *n : kMostThreads;
        for (uint32_t i = 0; known && i < states.length; i++) {
            const State s = item<State>(states, i);
            if (!s.message || (s.flags & kReadBits) != kUnread) continue;
            for (int r = 0; r < rows; r++)
                if (place_in(g_rows[r].keys, s.message) != ~0u) { g_rows[r].unread++; break; }
        }
        for (int i = 1; i < rows; i++) {  // the newest first; one the order doesn't hold yet goes after the others
            const Row row = g_rows[i];
            int to = i;
            for (; to > 0 && g_rows[to - 1].place > row.place; to--) g_rows[to] = g_rows[to - 1];
            g_rows[to] = row;
        }
        for (int i = 0; i < rows && i < cap; i++) {
            const Row& r = g_rows[i];
            out[i] = {r.thread, static_cast<int32_t>(r.keys.length), r.keys.length ? item<uint32_t>(r.keys, r.keys.length - 1) : 0, r.unread};
        }
        return true;
    }, kArrayOf[kThreads].missing);
}

int phonebook_messages(uint32_t thread, uint32_t* out, int cap) {
    return read([&](const ScriptHeap& heap, int* n) {
        ScriptArray threads;
        if (!there(heap, kThreads, &threads)) return false;
        each_thread(heap, threads, [&](int, uint32_t key, const ScriptArray& keys) {
            if (key != thread) return;
            *n = static_cast<int>(keys.length);
            for (int i = 0; i < *n && i < cap; i++) out[i] = item<uint32_t>(keys, static_cast<uint32_t>(i));
        });
        return true;
    }, kArrayOf[kThreads].missing);
}

int phonebook_message_state(uint32_t message) {
    return read([&](const ScriptHeap& heap, int* n) {
        ScriptArray states;
        if (!there(heap, kStates, &states)) return false;
        for (uint32_t i = 0; message && i < states.length; i++)
            if (const State s = item<State>(states, i); s.message == message) return *n = static_cast<int>(s.flags & 0x7FFFFFFF), true;
        return true;
    }, kArrayOf[kStates].missing);
}

int phonebook_contacts(PhoneContact* out, int cap) {
    return read([&](const ScriptHeap& heap, int* n) {
        ScriptArray contacts;
        if (!there(heap, kContacts, &contacts)) return false;
        *n = 0;
        for (uint32_t i = 0; i < contacts.length; i++) {
            const Contact c = item<Contact>(contacts, i);
            if (!c.contact || c.count > 8) continue;
            if (*n < cap) {
                out[*n] = {c.contact, static_cast<int32_t>(c.count), {}};
                for (uint32_t s = 0; s < c.count && s < 4; s++) out[*n].sims[s] = c.sims[s];
            }
            ++*n;
        }
        return true;
    }, kArrayOf[kContacts].missing);
}

int phonebook_sims(PhoneSim* out, int cap) {
    return read([&](const ScriptHeap& heap, int* n) {
        ScriptArray sims, leads;
        if (!there(heap, kSims, &sims)) return false;
        const bool owners = there(heap, kLeads, &leads);
        g_lacks = owners ? "" : kArrayOf[kLeads].missing;
        *n = 0;
        for (uint32_t i = 0; i < sims.length; i++) {
            const Sim s = item<Sim>(sims, i);
            uint32_t lead = 0;
            for (uint32_t k = 0; owners && s.sim && k < leads.length; k++)
                if (const Slot l = item<Slot>(leads, k); l.hash >= 0 && l.value == s.sim) lead = l.key;
            if (s.sim && *n < cap) out[*n] = {s.sim, lead, s.newest};
            *n += s.sim != 0;
        }
        return true;
    }, kArrayOf[kSims].missing);
}

int phonebook_sim_threads(uint32_t sim, uint32_t* out, int cap) {
    return read([&](const ScriptHeap& heap, int* n) {
        ScriptArray lists, threads;
        if (!there(heap, kSimLists, &lists)) return false;
        for (uint32_t i = 0; sim && i < lists.length; i++) {
            const ListSlot s = item<ListSlot>(lists, i);
            if (s.hash < 0 || s.key != sim || !list_at(heap, s.list, g_found.object[kThreadList], g_found.phone_list, &threads)) continue;
            *n = static_cast<int>(threads.length);
            for (int k = 0; k < *n && k < cap; k++) out[k] = item<uint32_t>(threads, static_cast<uint32_t>(k));
            break;
        }
        return true;
    }, kArrayOf[kSimLists].missing);
}

// ---- the call that is on

namespace {

constexpr uint32_t kAnswered = 2, kStopped = 4, kDeclined = 8, kTalk = 64, kMainDone = 128, kToTheEnd = 256;
struct Watch {
    PhoneCall now;
    bool talked;
    bool gone;         // the game dropped the call: the next one is new, even with the same handle
    uint32_t dialled;  // the dialled contact already told of
    uint64_t call;     // the call last read
};
Watch g_watch;
bool g_watching;

constexpr PhoneCall kNoCall = {kCallNone, 0, 0, 0, 0, 0, 0, -1, 0, {}};
bool is_on(const PhoneCall& c) { return c.state >= kCallRinging && c.state <= kCallTalking; }
void ended(Watch& w) {
    const uint32_t f = w.now.flags;
    w.now.state = kCallEnded;
    const bool heard = (f & kToTheEnd) || ((f & kMainDone) && !(f & (kStopped | kDeclined)));
    w.now.end = heard ? kCallHeard : w.talked || (f & (kAnswered | kTalk)) ? kCallHungUp : kCallNotAnswered;
}
// One turn: NOW is the call that is on, null for none, DIALLED the contact being dialled. A call that another one takes
// the place of is ended first, and the new one is told of a turn later.
void step(Watch& w, const CallNow* now, uint32_t dialled) {
    if (!now) {
        const bool only_dialled = is_on(w.now) && !w.now.handle;
        if (!dialled) w.dialled = 0;
        if (only_dialled && dialled == w.now.contact) return;
        w.gone = true;
        if (is_on(w.now)) return ended(w);
        if (!dialled || dialled == w.dialled) return;
        w.now = kNoCall, w.talked = false, w.gone = false;
        w.now.state = kCallDialing, w.now.contact = w.dialled = dialled, w.now.direction = kCallOutgoing;
        return;
    }
    const bool same = !w.gone && w.now.handle == now->handle;
    const bool only_dialled = is_on(w.now) && !w.now.handle && w.now.contact == now->contact && now->direction;
    if (!same && !only_dialled && is_on(w.now)) return w.gone = true, ended(w);
    if (now->phase < 0) return;  // queued: it hasn't begun
    w.dialled = dialled;
    if (!same && !only_dialled) w.now = kNoCall, w.talked = false;
    w.gone = false;
    const bool over = w.now.state == kCallEnded || now->phase == 7 || now->state == 2;
    w.talked |= now->phase >= 4 && now->phase <= 6;
    w.now.contact = now->contact, w.now.direction = now->direction ? kCallOutgoing : kCallIncoming;
    w.now.set = now->set, w.now.conversation = now->conversation, w.now.handle = now->handle, w.now.phase = now->phase, w.now.flags = now->flags;
    if (over) ended(w);
    else w.now.state = now->phase <= 1 ? kCallDialing : now->phase <= 3 ? kCallRinging : kCallTalking;
}
bool sample(const ScriptHeap& heap, Watch* w) {
    uint64_t call;
    uint32_t dialled;
    CallNow now = {};
    if (!call_there(heap) || !manager_at(heap, g_found, g_found.manager, &call, &dialled)) return false;
    // the call the game just let go of is still there for a moment, with the flags that tell how it ended
    if (w->call && call != w->call && !w->gone && call_at(heap, g_found, w->call, &now) && now.handle == w->now.handle)
        w->now.flags = now.flags, w->talked |= now.phase >= 4 && now.phase <= 6;
    if (call && !call_at(heap, g_found, call, &now)) return false;
    return step(*w, call ? &now : nullptr, dialled), w->call = call, true;
}

}

int phonebook_call(PhoneCall* out) {
    Watch w = {};
    const int n = read([&](const ScriptHeap& heap, int* got) {
        w = g_watching ? g_watch : Watch{kNoCall, false, true, 0, 0};
        return sample(heap, &w) && (*got = is_on(w.now), true);
    }, "the call manager isn't in the scripts' memory");
    if (n < 0) return g_found.calls > 1 && no("more than one call manager is in the scripts' memory"), n;
    g_watch = w, g_watching = true;
    if (out) *out = w.now;
    return n;
}

void phonebook_frame() {
    ScriptHeap heap;
    if (!g_watching || !scripts_heap(&heap)) return;
    Watch w = g_watch;
    if (sample(heap, &w) && scripts_still(heap)) g_watch = w;
}

}
