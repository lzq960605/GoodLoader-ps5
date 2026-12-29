#include "labels.h"

#include "outside.h"
#include <string.h>

namespace vp {
namespace {

// The game's side, read in its lookup (0x236B340 on 01.002.001, 0x2219C40 on 01.003.001) and in the search in one table (0x8FE9B30, 0x8F54B50): the same offsets in both.
constexpr uint32_t kFirst = 0x08, kSlots = 0x38, kStride = 0x40, kSlotCount = 0x44, kUsed = 0x58, kPacks = 0xF8, kListed = 0x114, kList = 0x118, kLock = 0x130, kNoSlot = 0x3FFFFF;
constexpr uint32_t kMostGroups = 1u << 20, kSane = 1u << 16;
constexpr uint8_t kEmpty = 0x80, kGone = 0xFE; // the marks of a free cell: the game's search ends at the first, and goes on past the second
struct Pack { uint32_t id, count; uint64_t refs; };
struct Cell { uint32_t label, unused; uint64_t entry; };
struct Group { uint8_t mark[16]; Cell cell[16]; };
struct Map { uint32_t groups, unused; Group* group; };
static_assert(sizeof(Group) == 0x110 && sizeof(Pack) == 16, "the game's tables of texts");

// What the game gets for a label. It asks function 2 for the text: that goes to +0x18 of a record. 3 and 4 answer small numbers, 0 is the usual one; 0 and 1 are never called for it.
constexpr int kFunctions = 16, kGive = 2, kTexts = 3, kPlaces = 8, kEachFrame = 16;
struct Entry { const void* const* table; const char* text; };
uint64_t nothing() { return 0; }
bool give(const Entry* self, int, uint8_t* record) {
    const char* const text = __atomic_load_n(&self->text, __ATOMIC_ACQUIRE);
    return memcpy(record + 0x18, &text, sizeof text), true;
}
#define NOTHING reinterpret_cast<const void*>(&nothing)
const void* const kTable[kFunctions] = {NOTHING, NOTHING, reinterpret_cast<const void*>(&give), NOTHING, NOTHING, NOTHING, NOTHING, NOTHING, NOTHING, NOTHING, NOTHING, NOTHING, NOTHING, NOTHING, NOTHING, NOTHING};
#undef NOTHING

struct Place { uint64_t* where; uint64_t was; }; // was 0: a cell that was free
struct Label {
    Entry entry;
    uint32_t label, cleared; // label 0: free since `cleared`
    bool ours;
    int shown, places;
    Place place[kPlaces];
    char text[kTexts][kLabelText]; // in turn: the game keeps the pointer while the label shows
};

LabelGame g_game;
bool (*g_writable)(uint64_t, uint64_t);
Label* g_labels[kLabels];
int g_made, g_theirs, g_next, g_left; // left: so many are still to be looked for in what is loaded now
uint32_t g_clears, g_quiet;
uint64_t g_loaded;

template <class T> T at(uint64_t p) { T v; return memcpy(&v, reinterpret_cast<const void*>(p), sizeof v), v; }
bool pointer(uint64_t p) { return p >= 0x10000 && !(p >> 47) && p % 8 == 0; }
struct Locked {
    Locked() { reinterpret_cast<void (*)(uint64_t)>(g_game.take)(g_game.store + kLock); }
    ~Locked() { reinterpret_cast<void (*)(uint64_t)>(g_game.release)(g_game.store + kLock); }
};

template <class Each> void each_object(Each each) { // every table that is loaded, by its place and its object
    const uint64_t s = g_game.store, list = at<uint64_t>(s + kList), packs = at<uint64_t>(s + kPacks), slots = at<uint64_t>(s + kSlots), used = at<uint64_t>(s + kUsed);
    const uint32_t listed = at<uint32_t>(s + kListed), first = at<uint32_t>(s + kFirst), stride = at<uint32_t>(s + kStride), count = at<uint32_t>(s + kSlotCount);
    if (!pointer(list) || !pointer(packs) || !pointer(slots) || !pointer(used) || listed > kSane) return;
    for (uint32_t i = 0; i < listed; i++) {
        const uint64_t where = at<uint64_t>(packs + 8 * (at<uint64_t>(list + 8 * uint64_t{i}) >> 32));
        const Pack pack = pointer(where) ? at<Pack>(where) : Pack{};
        for (uint32_t r = 0; r < pack.count && pack.count <= kSane && pointer(pack.refs); r++) {
            const uint32_t slot = (at<uint32_t>(pack.refs + 8 * uint64_t{r} + 4) - first) & kNoSlot;
            if (slot == kNoSlot || slot >= count || !(at<uint8_t>(used + slot / 8) >> slot % 8 & 1)) continue;
            each(slot, at<uint64_t>(slots + uint64_t{slot} * stride));
        }
    }
}
template <class Each> void each_map(Each each) {
    each_object([&](uint32_t, uint64_t object) {
        const uint64_t table = pointer(object) ? at<uint64_t>(object) : 0;
        const Map map = pointer(table) ? at<Map>(table) : Map{};
        if (map.groups && map.groups <= kMostGroups && !(map.groups & (map.groups - 1)) && pointer(reinterpret_cast<uint64_t>(map.group))) each(map);
    });
}
int free_cells(const Group& g) {
    int n = 0;
    for (const uint8_t m : g.mark) n += m == kEmpty;
    return n;
}
// The groups of one table in the order in which the game looks for this label; `each` says when it is enough.
template <class Each> void search(const Map& m, uint32_t label, Each each) {
    for (uint32_t i = 0; i < m.groups; i++)
        if (Group& g = m.group[((label >> 7) + i) & (m.groups - 1)]; each(g) || free_cells(g)) return;
}
Cell* find(const Map& m, uint32_t label, Group** in = nullptr) {
    Cell* found = nullptr;
    search(m, label, [&](Group& g) {
        for (int i = 0; i < 16; i++)
            if (g.mark[i] == (label & 0x7F) && g.cell[i].label == label) return found = &g.cell[i], in ? *in = &g : nullptr, true;
        return false;
    });
    return found;
}
// The game's search for a text that is nowhere ends only at an empty cell: one has to stay in every table.
bool has_spare(const Map& m) {
    int n = 0;
    for (uint32_t i = 0; i < m.groups && n < 2; i++) n += free_cells(m.group[i]);
    return n >= 2;
}
uint64_t* insert(const Map& m, uint32_t label, uint64_t entry) {
    uint64_t* where = nullptr;
    if (!has_spare(m)) return nullptr;
    search(m, label, [&](Group& g) {
        for (int i = 0; i < 16; i++) {
            if ((g.mark[i] != kEmpty && g.mark[i] != kGone) || !g_writable(reinterpret_cast<uint64_t>(&g), sizeof g)) continue;
            g.cell[i] = {label, 0, entry};
            __atomic_store_n(&g.mark[i], static_cast<uint8_t>(label & 0x7F), __ATOMIC_RELEASE);
            return where = &g.cell[i].entry, true;
        }
        return false;
    });
    return where;
}

uint64_t was_there(const Label& l, const uint64_t* where) {
    for (int i = 0; i < l.places; i++)
        if (l.place[i].where == where) return l.place[i].was;
    return 0;
}
// Under the lock. False: there are tables, but none with room for a new label.
bool put(Label& l) {
    const uint64_t mine = reinterpret_cast<uint64_t>(&l.entry);
    Place now[kPlaces];
    Map largest{};
    int n = 0;
    each_map([&](const Map& m) {
        if (m.groups > largest.groups) largest = m;
        Cell* const c = find(m, l.label);
        if (!c || n == kPlaces) return;
        const bool there = c->entry == mine;
        if (!there && !g_writable(reinterpret_cast<uint64_t>(c), sizeof *c)) return;
        now[n++] = {&c->entry, there ? was_there(l, &c->entry) : c->entry};
        __atomic_store_n(&c->entry, mine, __ATOMIC_RELEASE);
    });
    if (!n && largest.groups) { // the largest one stays loaded, the others come and go
        uint64_t* where = insert(largest, l.label, mine);
        if (!where) each_map([&](const Map& m) { if (!where) where = insert(m, l.label, mine); });
        if (where) now[n++] = {where, 0};
    }
    memcpy(l.place, now, sizeof now), l.places = n;
    return n || !largest.groups;
}
void take_out(Label& l) { // under the lock
    const uint64_t mine = reinterpret_cast<uint64_t>(&l.entry);
    each_map([&](const Map& m) {
        Group* g = nullptr;
        Cell* const c = find(m, l.label, &g);
        if (!c || c->entry != mine) return;
        if (const uint64_t was = was_there(l, &c->entry)) return __atomic_store_n(&c->entry, was, __ATOMIC_RELEASE);
        // a group that was full has sent others of ours on to the next one: the way there must stay open
        __atomic_store_n(&g->mark[c - g->cell], free_cells(*g) ? kEmpty : kGone, __ATOMIC_RELEASE);
    });
    l.places = 0;
}

Label* label_of(uint32_t label) {
    for (int i = 0; i < g_made; i++)
        if (g_labels[i]->label == label) return g_labels[i];
    return nullptr;
}
Label* free_label() {
    if (g_made < kLabels)
        if (Label* const fresh = static_cast<Label*>(malloc(sizeof(Label)))) return memset(fresh, 0, sizeof *fresh), fresh->entry.table = kTable, g_labels[g_made++] = fresh;
    Label* oldest = nullptr;
    for (int i = 0; i < g_made; i++)
        if (!g_labels[i]->label && (!oldest || g_labels[i]->cleared < oldest->cleared)) oldest = g_labels[i];
    return oldest;
}

}

void labels_install(const LabelGame& game, bool (*writable)(uint64_t, uint64_t)) { g_game = game, g_writable = writable; }

bool label_set(uint32_t label, const char* text, bool ours) {
    const size_t n = text ? strlen(text) : kLabelText;
    if (!g_game.store || !label || n >= kLabelText) return false;
    Label* l = label_of(label);
    if (!ours && (!l || l->ours) && g_theirs >= kLabels - kLabelsKept) return false;
    if (!l && !(l = free_label())) return false;
    if (l->label) g_theirs -= !l->ours;
    g_theirs += !ours, l->ours = ours;
    if (!l->label || strcmp(l->text[l->shown], text)) {
        l->shown = (l->shown + 1) % kTexts;
        memcpy(l->text[l->shown], text, n + 1);
        __atomic_store_n(&l->entry.text, l->text[l->shown], __ATOMIC_RELEASE);
    }
    l->label = label;
    bool room;
    { const Locked hold; room = put(*l); }
    if (!room) label_clear(label);
    return room;
}
void label_clear(uint32_t label) {
    Label* const l = label ? label_of(label) : nullptr;
    if (!l) return;
    { const Locked hold; take_out(*l); }
    g_theirs -= !l->ours, l->label = 0, l->cleared = ++g_clears;
}
void labels_frame() {
    constexpr uint32_t kSure = 30; // frames
    if (!g_made) return;
    const Locked hold;
    uint64_t loaded = 0;
    each_object([&](uint32_t slot, uint64_t object) { loaded = (loaded ^ object ^ slot) * 0x100000001B3ull; });
    if (loaded != g_loaded) g_loaded = loaded, g_left = g_made; // text files came or went. To look for a label goes through hundreds of tables
    else if (!g_left && ++g_quiet % kSure == 0) g_left = 1;     // and one now and then, for a file that took the very place of another
    for (int most = kEachFrame; g_left && most; g_left--) {
        Label& l = *g_labels[g_next = (g_next + 1) % g_made];
        if (l.label) put(l), most--;
    }
}

}
