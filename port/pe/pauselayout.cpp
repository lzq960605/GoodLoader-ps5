#include "pauselayout.h"

#include <stdlib.h>
#include <string.h>

namespace vp {
namespace {

constexpr char kSettingsName[] = "PREFAB_List_Item_Settings", kSettingsText[] = "PM_INDX_SET", kHashName[] = "HashParameter", kChannelName[] = "EventChannel";
constexpr uint32_t kMagic = 'R' | 'B' << 8 | 'F' << 16 | '0' << 24;
constexpr uint32_t kClose = 0xFFFF, kData = 0xFFFD, kVersion = 0xFFFB;
enum Kind : uint8_t { kStruct, kInt, kTrue, kFalse, kFloat, kVec3, kString, kKinds };
constexpr int kNames = 1024, kDeep = 64;

// The file is a stream: 0xFFFF closes an element, 0xFFFD brings bytes, anything else is a kind (high 4 bits) and the number of a name, whose letters follow where it is used first.
struct Token { uint32_t at, value, end, tag; bool first; };
struct Reader {
    const uint8_t* d;
    uint32_t size, at, names;
    uint32_t u16(uint32_t p) const { return d[p] | static_cast<uint32_t>(d[p + 1]) << 8; }
    bool next(Token* t) {
        const uint32_t left = size - at;
        if (left < 2) return false;
        *t = {at, at + 2, at + 2, u16(at), false};
        uint32_t n = 0;
        if (t->tag == kClose) return at = t->end, true;
        if (t->tag == kData) {
            if (left < 6) return false;
            t->value += 4, n = u16(at + 2) | u16(at + 4) << 16;
        } else if (t->tag == kVersion) {
            n = 2;
        } else {
            static constexpr uint8_t kSizes[kKinds] = {6, 8, 0, 0, 8, 24, 0};
            if (t->tag >> 12 >= kKinds || (t->tag & 0xFFF) > names) return false;
            if ((t->tag & 0xFFF) == names) {
                if (left < 4 || left - 4 < u16(t->value)) return false;
                t->first = true, names++, t->value += 2 + u16(t->value);
            }
            if (t->tag >> 12 == kString && size - t->value < 2) return false;
            n = t->tag >> 12 == kString ? 2 + u16(t->value) : kSizes[t->tag >> 12];
        }
        if (n > size - t->value) return false;
        return t->end = at = t->value + n, true;
    }
};
struct Name { uint32_t at, size; };
struct Level { uint32_t start, name, names; };
struct Found { uint32_t row, end, names, hash_name, channel_name; int rows; bool text; };

bool is(const uint8_t* d, uint32_t at, uint32_t size, const char* what, uint32_t letters) { return size == letters && !memcmp(d + at, what, letters); }
bool named(const uint8_t* d, const Name* names, uint32_t i, const char* what) { return is(d, names[i].at, names[i].size, what, static_cast<uint32_t>(strlen(what))); }

const char* look(const uint8_t* d, uint32_t size, const PauseRow* rows, int count, Name* names, Found* f) {
    Reader r = {d, size, 4, 0};
    Level level[kDeep];
    int deep = 0, row_level = -1;
    *f = {}, f->hash_name = f->channel_name = kNames;
    for (Token t; r.at < size;) {
        const uint32_t before = r.names;
        if (!r.next(&t) || r.names > kNames) return "it does not read as a layout file";
        if (t.first) {
            const uint32_t letters = r.u16(t.at + 2);
            names[before] = {t.at + 4, letters};
            if (named(d, names, before, kHashName)) f->hash_name = before;
            if (named(d, names, before, kChannelName)) f->channel_name = before;
        }
        if (t.tag == kClose) {
            if (--deep < 0) return "it closes more than it opens";
            if (deep == row_level) f->end = t.end, row_level = -1;
        } else if (t.tag == kData) {
            const uint32_t n = t.end - t.value;
            for (int i = 0; i < count; i++)
                if (is(d, t.value, n, rows[i].name, static_cast<uint32_t>(strlen(rows[i].name)) + 1)) return "it has our rows already";
            if (row_level >= 0 && is(d, t.value, n, kSettingsText, sizeof kSettingsText)) f->text = true;
            if (deep < 3 || !is(d, t.value, n, kSettingsName, sizeof kSettingsName) || !named(d, names, level[deep - 1].name, "Name") || !named(d, names, level[deep - 3].name, "Children")) continue;
            f->rows++, row_level = deep - 2, f->row = level[row_level].start, f->names = level[row_level].names;
        } else if (t.tag >> 12 == kStruct) {
            if (deep == kDeep) return "it is deeper than expected";
            level[deep++] = {t.at, t.tag & 0xFFF, before};
        }
    }
    if (deep) return "it does not end where it should";
    if (f->rows != 1 || !f->end) return "the Settings row is not in it once";
    // the text stands behind the name, so it was seen while the row was open
    return !f->text ? "the Settings row has another text" : f->hash_name == kNames || f->channel_name == kNames ? "no event with a name is in it" : nullptr;
}

struct Writer {
    uint8_t* to;
    uint32_t n;
    void bytes(const void* from, uint32_t size) { memcpy(to + n, from, size), n += size; }
    void u16(uint32_t v) { const uint8_t b[2] = {static_cast<uint8_t>(v), static_cast<uint8_t>(v >> 8)}; bytes(b, 2); }
    void data(const char* s) { const uint32_t size = static_cast<uint32_t>(strlen(s)) + 1; u16(kData), u16(size), u16(0), bytes(s, size); }
    void open(uint32_t name) { u16(name), bytes("\0\0\0\0\0\0", 6); }
    void word(uint32_t name, const char* s) { open(name), data(s), u16(kClose); }
};
// The row once more, every name by its number: all of them have been used before.
void copy(const uint8_t* d, uint32_t size, const Name* names, const Found& f, const PauseRow& row, Writer* w) {
    Reader r = {d, size, f.row, f.names};
    int deep = 0, left_out = -1; // the level of an element that is left out
    bool name = false, sends = false, links = false;
    for (Token t; r.at < f.end && r.next(&t);) {
        const bool opens = t.tag >> 12 == kStruct;
        const uint32_t n = t.end - t.value;
        const auto called = [&](const char* what) { return opens && named(d, names, t.tag & 0xFFF, what); };
        deep -= t.tag == kClose;
        if (left_out >= 0) {
            if (t.tag == kClose && deep == left_out) left_out = -1;
            deep += opens;
            continue;
        }
        // the first ones of the row are what a pick does
        if (!sends && called("ScriptEventOp")) {
            sends = true, left_out = deep++;
            w->open(t.tag), w->word(f.channel_name, "PAUSE_MENU"), w->word(f.hash_name, row.name), w->u16(kClose);
            continue;
        }
        if (!links && !row.settings && called("FlowOp")) {
            links = true, left_out = deep++;
            continue;
        }
        if (t.tag == kData && is(d, t.value, n, kSettingsText, sizeof kSettingsText)) {
            w->data(row.label);
            continue;
        }
        if (t.tag == kData && !name && is(d, t.value, n, kSettingsName, sizeof kSettingsName)) {
            name = true, w->data(row.name);
            continue;
        }
        deep += opens;
        w->bytes(d + t.at, t.tag == kData ? 6 : 2), w->bytes(d + t.value, n);
    }
}

}

uint32_t label_hash(const char* s) { return label_hash_of(s); }

uint32_t pause_layout(const uint8_t* in, uint32_t size, const PauseRow* rows, int count, uint8_t* out, const char** why) {
    uint32_t magic = 0;
    if (size > sizeof magic) memcpy(&magic, in, sizeof magic);
    Name* const names = magic == kMagic ? static_cast<Name*>(malloc((kNames + 1) * sizeof(Name))) : nullptr;
    if (!names) return *why = "it is no layout file", 0;
    Found f;
    *why = look(in, size, rows, count, names, &f);
    Writer w = {out, 0};
    if (!*why) {
        w.bytes(in, f.end);
        for (int i = 0; i < count; i++) copy(in, size, names, f, rows[i], &w);
        w.bytes(in + f.end, size - f.end);
    }
    return free(names), w.n;
}

}
