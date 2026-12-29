// C streams (FILE), file numbers and the rest of the C runtime that names files, on top of the file functions of kernel32. Nothing written waits in a
// buffer: the game is never closed in good order, so it would be lost. What goes to stdout and stderr is said in the log.
#include "win_crt.h"

namespace vp {
namespace pe {

struct Stream;
struct ReadAhead {
    ReadAhead* next; // of all that are open
    Stream* of;
    bool temporary;
    uint32_t at, filled, given_back;
    char back[16];    // from ungetc, when something else stood there
    uint16_t low;     // the second half of a letter fgetwc has begun to hand out
    bool ended, failed;
    char room[4096];
};
// The FILE of msvcrt.dll. `left` stays 0, so that every byte comes through a call.
struct Stream {
    char* next;
    int32_t left, gap;
    char* base;
    int32_t flags, number, letter, size;
    ReadAhead* file; // null: the console
};
static_assert(sizeof(Stream) == 48, "_iobuf");

namespace {

constexpr int kConsole = 3, kNumbers = 128, kNowhere = 0;
constexpr uint32_t kFromStart = 0, kFromHere = 1;
constexpr uint32_t kReadAccess = 0x80000000u, kWriteAccess = 0x40000000u, kAppendAccess = 4;
constexpr int kText = 0x4000, kBinary = 0x8000;

struct Number { void* handle; bool text, wide; }; // wide: the file holds UTF-16, the program sees UTF-8
Number g_numbers[kNumbers]; // the first three are the console, until _dup2 puts a file there
ReadAhead* g_open;
bool g_waits_for_keys; // stdin was opened again as CONIN$
Stream g_standard[kConsole] = {{nullptr, 0, 0, nullptr, 1, 0, 0, 0, nullptr}, {nullptr, 0, 0, nullptr, 2, 1, 0, 0, nullptr}, {nullptr, 0, 0, nullptr, 2, 2, 0, 0, nullptr}};
int g_usual_mode; // _fmode

Number* number_at(int n) { return n >= 0 && n < kNumbers && g_numbers[n].handle ? &g_numbers[n] : (crt_fail(kBadNumber), nullptr); }
int number_for(void* handle, bool text) {
    for (int i = kConsole; i < kNumbers; i++)
        if (!g_numbers[i].handle) return g_numbers[i] = {handle, text, false}, i;
    return crt_fail(kTooMany), -1;
}
int64_t read_raw(void* h, void* out, uint64_t n) {
    static const auto read = windows<int, void*, void*, uint32_t, uint32_t*, void*>("ReadFile");
    uint32_t got = 0;
    return read(h, out, static_cast<uint32_t>(n < INT32_MAX ? n : INT32_MAX), &got, nullptr) ? int64_t{got} : crt_fail_windows();
}
bool write_raw(void* h, const void* in, uint64_t n) {
    static const auto write = windows<int, void*, const void*, uint32_t, uint32_t*, void*>("WriteFile");
    uint32_t done;
    return !n || (n <= INT32_MAX && write(h, in, static_cast<uint32_t>(n), &done, nullptr)) || (crt_fail_windows(), false);
}
int64_t move(void* h, int64_t by, uint32_t from) {
    static const auto set = windows<int, void*, int64_t, int64_t*, uint32_t>("SetFilePointerEx");
    int64_t now;
    return set(h, by, &now, from) ? now : crt_fail_windows();
}
void close_handle(void* h) { static const auto close = windows<int, void*>("CloseHandle"); close(h); }

bool write_number(int number, const char* s, size_t n) {
    if (number >= 0 && number < kConsole && !g_numbers[number].handle) return number == kNowhere || (console_say(number, s, n), true);
    const Number* const to = number_at(number);
    if (!to) return false;
    if (to->wide) {
        wchar_t w[260];
        for (size_t i = 0; i < n;) {
            Out<wchar_t> o{w, 260, 0};
            while (i < n && o.n < 256) { const uint32_t c = next_code(s, n, &i); c == '\n' && to->text ? (o.put('\r'), o.put(c)) : o.code(c); }
            if (!write_raw(to->handle, w, o.n * sizeof *w)) return false;
        }
        return true;
    }
    if (!to->text) return write_raw(to->handle, s, n);
    char part[512];
    size_t k = 0;
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '\n') part[k++] = '\r';
        part[k++] = s[i];
        if (k + 2 <= sizeof part && i + 1 < n) continue;
        if (!write_raw(to->handle, part, k)) return false;
        k = 0;
    }
    return true;
}

int64_t tell(const Stream* s) {
    const int64_t at = s->file ? move(g_numbers[s->number].handle, 0, kFromHere) : -1;
    const ReadAhead* const f = s->file;
    if (at >= 0 && g_numbers[s->number].wide) return at - static_cast<int64_t>(2 * (recode(f->room + f->at, f->filled - f->at, static_cast<wchar_t*>(nullptr), 0) + f->given_back));
    return at < 0 ? -1 : at - (f->filled - f->at) - f->given_back;
}
// The place in the file becomes the place in the stream again.
void settle(Stream* s) {
    ReadAhead* const f = s->file;
    if (f->filled != f->at || f->given_back) move(g_numbers[s->number].handle, tell(s), kFromStart);
    f->at = f->filled = f->given_back = 0, f->low = 0;
}
int seek(Stream* s, int64_t to, int from) {
    if (!s || !s->file) return crt_fail(kInvalid), -1;
    settle(s);
    if (move(g_numbers[s->number].handle, to, static_cast<uint32_t>(from)) < 0) return -1;
    return s->file->ended = false, 0;
}
bool more(ReadAhead* f, const Number& from) {
    wchar_t w[sizeof f->room / 4];
    int64_t read = from.wide ? read_raw(from.handle, w, sizeof w) : read_raw(from.handle, f->room, sizeof f->room);
    if (from.wide && read > 1) {
        size_t units = static_cast<size_t>(read) / 2;
        if (units > 1 && (static_cast<uint32_t>(w[units - 1]) & 0xfc00) == 0xd800) units--, move(from.handle, -2, kFromHere); // its second half comes with the next part
        read = static_cast<int64_t>(recode(w, units, f->room, sizeof f->room));
    }
    f->at = 0, f->filled = read > 0 ? static_cast<uint32_t>(read) : 0;
    if (read < 0) f->failed = true;
    return read > 0;
}
constexpr char kEndOfText = 26; // Ctrl+Z
size_t read_stream(Stream* s, void* to, size_t n) { // in text \r\n is one letter
    ReadAhead* const f = s ? s->file : nullptr;
    if (!f) return s == &g_standard[0] && g_waits_for_keys && console_wait(kForever), 0;
    const Number& from = g_numbers[s->number];
    char* const out = static_cast<char*>(to);
    size_t got = 0;
    while (f->given_back && got < n) out[got++] = f->back[--f->given_back];
    while (got < n) {
        if (f->at == f->filled && !from.text && !from.wide && n - got >= sizeof f->room) {
            const int64_t read = read_raw(from.handle, out + got, n - got);
            if (read <= 0) { (read < 0 ? f->failed : f->ended) = true; break; }
            got += static_cast<size_t>(read);
        } else if (f->at == f->filled && !more(f, from)) {
            f->ended = !f->failed;
            break;
        } else if (from.text) {
            const char c = f->room[f->at];
            if (c == kEndOfText) { f->ended = true; break; }
            f->at++;
            if (c != '\r' || (f->at == f->filled && !more(f, from)) || f->room[f->at] != '\n') out[got++] = c;
        } else {
            const size_t here = f->filled - f->at, take = here < n - got ? here : n - got;
            memcpy(out + got, f->room + f->at, take), got += take, f->at += static_cast<uint32_t>(take);
        }
    }
    return got;
}
bool write_stream(Stream* s, const char* text, size_t n) {
    if (!s) return crt_fail(kInvalid), false;
    if (s->file) settle(s);
    const bool ok = write_number(s->number, text, n);
    if (!ok && s->file) s->file->failed = true;
    return ok;
}
bool write_stream(Stream* s, const wchar_t* text, size_t n) {
    char small[512];
    const size_t need = recode(text, n, small, sizeof small);
    if (need < sizeof small) return write_stream(s, small, need);
    char* const large = static_cast<char*>(crt_alloc(need + 1));
    if (!large) return false;
    recode(text, n, large, need + 1);
    const bool ok = write_stream(s, large, need);
    return crt_free(large), ok;
}

struct Path {
    wchar_t text[2 * kPathMax];
    template <class C> explicit Path(const C* s) { // cut off when too long, and then not found
        text[0] = 0;
        if (s) recode(s, length(s), text, sizeof text / sizeof *text);
    }
    bool is(const char* name) const {
        size_t i = 0;
        while (name[i] && (text[i] == name[i] || (text[i] >= 'a' && text[i] - 32 == name[i]))) i++;
        return !name[i] && !text[i];
    }
};
int console_of(const Path& p) { return p.is("CONIN$") || p.is("NUL") ? kNowhere : p.is("CONOUT$") ? 1 : p.is("CONERR$") ? 2 : -1; }
void* open_handle(const Path& p, uint32_t access, uint32_t how, bool temporary = false) {
    static const auto create = windows<void*, const wchar_t*, uint32_t, uint32_t, void*, uint32_t, uint32_t, void*>("CreateFileW");
    void* const h = create(p.text, access, 3, nullptr, how, FILE_ATTRIBUTE_NORMAL | (temporary ? 0x04000000 : 0), nullptr); // FILE_FLAG_DELETE_ON_CLOSE
    return reinterpret_cast<uint64_t>(h) == kBadHandle ? (crt_fail_windows(), nullptr) : h;
}
// r, w, a, then + and b or t, x, D (gone when it is closed), in any order; "ccs=" and an encoding behind a comma
void find_code(Number* n, bool utf8, bool utf16, bool writes);
bool open_number(const Path& path, const char* whole, int* number) {
    char mode[16] = "";
    strncpy(mode, whole, strcspn(whole, ",") < sizeof mode - 1 ? strcspn(whole, ",") : sizeof mode - 1);
    const char* const code = strstr(whole, "ccs=");
    const bool plus = strchr(mode, '+'), only_new = strchr(mode, 'x'), text = strchr(mode, 'b') ? false : code || strchr(mode, 't') || !(g_usual_mode & kBinary);
    constexpr uint32_t kCreateNew = 1, kCreateAlways = 2, kOpenExisting = 3, kOpenAlways = 4;
    uint32_t access, how;
    if (*mode == 'r') access = kReadAccess | (plus ? kWriteAccess : 0), how = kOpenExisting;
    else if (*mode == 'w') access = kWriteAccess | (plus ? kReadAccess : 0), how = only_new ? kCreateNew : kCreateAlways;
    else if (*mode == 'a') access = kAppendAccess | (plus ? kReadAccess : 0), how = kOpenAlways;
    else return crt_fail(kInvalid), false;
    void* const h = open_handle(path, code && *mode == 'a' ? access | kReadAccess : access, how, strchr(mode, 'D'));
    if (!h) return false;
    if ((*number = number_for(h, text)) < 0) return close_handle(h), false;
    if (code) find_code(&g_numbers[*number], strstr(code, "UTF-8") || strstr(code, "utf-8"), strstr(code, "UTF-16") || strstr(code, "utf-16"), *mode != 'r');
    return true;
}
// The mark at the beginning of a file says how its text is written; a file that is new gets one.
void find_code(Number* n, bool utf8, bool utf16, bool writes) {
    static constexpr uint8_t kMarks[] = {0xef, 0xbb, 0xbf, 0xff, 0xfe};
    uint8_t head[3] = {};
    move(n->handle, 0, kFromStart);
    const int64_t got = read_raw(n->handle, head, 3);
    const bool eight = got == 3 && !memcmp(head, kMarks, 3), sixteen = got >= 2 && !memcmp(head, kMarks + 3, 2);
    crt_now().error = 0;
    n->wide = got > 0 ? sixteen || (utf16 && !eight) : utf16 || (writes && !utf8);
    move(n->handle, eight ? 3 : sixteen ? 2 : 0, kFromStart);
    if (writes && got <= 0) write_raw(n->handle, n->wide ? kMarks + 3 : kMarks, n->wide ? 2 : 3);
}
bool attach(Stream* s, int number) {
    ReadAhead* const f = static_cast<ReadAhead*>(crt_alloc(sizeof *f));
    if (!f) return false;
    memset(f, 0, offsetof(ReadAhead, room));
    f->of = s, f->next = g_open, g_open = f;
    return s->number = number, s->file = f, true;
}
int close_number(int n) {
    Number* const at = n >= 0 && n < kConsole && !g_numbers[n].handle ? nullptr : number_at(n);
    if (!at) return n >= 0 && n < kConsole ? 0 : -1;
    return close_handle(at->handle), *at = {}, 0;
}
void detach(Stream* s) {
    if (!s->file) return;
    settle(s), close_number(s->number);
    for (ReadAhead** p = &g_open; *p; p = &(*p)->next) if (*p == s->file) { *p = s->file->next; break; }
    crt_free(s->file);
    s->file = nullptr;
}
Stream* stream_for(int number) {
    Stream* const s = static_cast<Stream*>(crt_alloc(sizeof *s));
    if (s) memset(s, 0, sizeof *s);
    if (s && !attach(s, number)) return crt_free(s), nullptr;
    return s;
}
bool is_standard(const Stream* s) { return s >= g_standard && s < g_standard + kConsole; }
struct Mode {
    char text[32];
    template <class C> explicit Mode(const C* m) { text[0] = '\0'; if (m) recode(m, length(m), text, sizeof text); while (text[0] == ' ') memmove(text, text + 1, sizeof text - 1); }
};
template <class C> Stream* open_stream(const C* path, const C* mode) {
    const Path p(path);
    const Mode m(mode);
    if (const int console = console_of(p); console >= 0) return &g_standard[console];
    int number;
    if (!open_number(p, m.text, &number)) return nullptr;
    Stream* const s = stream_for(number);
    if (!s) return close_number(number), nullptr;
    return s;
}
template <class C> Stream* open_shared(const C* path, const C* mode, int) { return open_stream(path, mode); }
template <class C> int open_checked(Stream** out, const C* path, const C* mode) {
    if (!out || !path || !mode) return crt_fail(kInvalid);
    *out = open_stream(path, mode);
    return *out ? 0 : crt_now().error;
}
int close_stream(Stream* s) {
    if (!s) return crt_fail(kInvalid), -1;
    detach(s);
    if (!is_standard(s)) crt_free(s);
    return 0;
}
// freopen("CONOUT$", "w", stdout) after AllocConsole is the usual use: that stream speaks to the log again.
template <class C> Stream* open_again(const C* path, const C* mode, Stream* s) {
    const Path p(path);
    if (!s) return crt_fail(kInvalid), nullptr;
    detach(s);
    const int console = console_of(p);
    if (is_standard(s)) s->number = p.is("NUL") ? kNowhere : static_cast<int>(s - g_standard);
    if (s == g_standard) g_waits_for_keys = p.is("CONIN$");
    int number;
    if (console >= 0 || (open_number(p, Mode(mode).text, &number) && attach(s, number))) return s;
    return nullptr;
}
template <class C> int open_again_checked(Stream** out, const C* path, const C* mode, Stream* s) {
    if (!out) return crt_fail(kInvalid);
    *out = open_again(path, mode, s);
    return *out ? 0 : crt_now().error;
}
template <class C> Stream* stream_of_number(int number, const C* mode) {
    if (number >= 0 && number < kConsole) return &g_standard[number];
    Number* const n = number_at(number);
    if (n && strchr(Mode(mode).text, 'b')) n->text = false;
    return n ? stream_for(number) : nullptr;
}

uint64_t read_items(void* out, uint64_t size, uint64_t n, Stream* s) { return size && n ? read_stream(s, out, size * n) / size : 0; }
uint64_t read_items_checked(void* out, uint64_t room, uint64_t size, uint64_t n, Stream* s) { return size && n > room / size ? (crt_fail(kOutOfRange), 0) : read_items(out, size, n, s); }
uint64_t write_items(const void* in, uint64_t size, uint64_t n, Stream* s) { return size && n && write_stream(s, static_cast<const char*>(in), size * n) ? n : 0; }
int get_byte(Stream* s) { uint8_t c; return read_stream(s, &c, 1) ? c : -1; }
int unget_byte(int c, Stream* s) {
    ReadAhead* const f = c < 0 || !s ? nullptr : s->file;
    if (!f || f->given_back == sizeof f->back) return -1;
    if (!f->given_back && f->at && f->room[f->at - 1] == static_cast<char>(c)) f->at -= 1 + (c == '\n' && g_numbers[s->number].text && f->at > 1 && f->room[f->at - 2] == '\r');
    else f->back[f->given_back++] = static_cast<char>(c);
    return f->ended = false, static_cast<uint8_t>(c);
}
int put_byte(int c, Stream* s) { const char b = static_cast<char>(c); return write_stream(s, &b, 1) ? static_cast<uint8_t>(b) : -1; }
constexpr uint16_t kNoWide = 0xffff;
uint16_t get_wide(Stream* s) {
    char b[4];
    if (s && s->file && s->file->low) { const uint16_t low = s->file->low; return s->file->low = 0, low; }
    const int first = get_byte(s);
    if (first < 0) return kNoWide;
    b[0] = static_cast<char>(first);
    const size_t all = first >= 0xf0 ? 4 : first >= 0xe0 ? 3 : first >= 0xc2 ? 2 : 1;
    size_t n = 1, at = 0;
    n += read_stream(s, b + 1, all - 1);
    const uint32_t c = next_code(b, n, &at);
    if (c < 0x10000) return static_cast<uint16_t>(c);
    return s->file->low = static_cast<uint16_t>(0xdc00 + (c & 0x3ff)), static_cast<uint16_t>(0xd7c0 + (c >> 10));
}
uint16_t put_wide(uint16_t c, Stream* s) { // the first half of a pair waits for the second
    if (!s) return crt_fail(kInvalid), kNoWide;
    const wchar_t w[2] = {static_cast<wchar_t>(s->letter), static_cast<wchar_t>(c)};
    const bool high = c >= 0xd800 && c < 0xdc00, second = s->letter && c >= 0xdc00 && c < 0xe000;
    s->letter = high ? c : 0;
    return high || write_stream(s, w + !second, 1 + second) ? c : kNoWide;
}
uint16_t unget_wide(uint16_t c, Stream* s) {
    if (c == kNoWide || !s || !s->file) return kNoWide;
    if (c >= 0xdc00 && c < 0xe000) return s->file->low = c;
    wchar_t w[2] = {static_cast<wchar_t>(c), static_cast<wchar_t>(s->file->low)};
    const bool pair = c >= 0xd800 && c < 0xdc00 && s->file->low;
    char b[5];
    s->file->low = 0;
    for (size_t n = recode(w, 1 + pair, b, sizeof b); n; n--) if (unget_byte(static_cast<uint8_t>(b[n - 1]), s) < 0) return kNoWide;
    return c;
}
char* get_line(char* out, int room, Stream* s) {
    int n = 0;
    for (int c = 0; n + 1 < room && c != '\n' && (c = get_byte(s)) >= 0;) out[n++] = static_cast<char>(c);
    if (n == 0) return nullptr;
    return out[n] = '\0', out;
}
wchar_t* get_wide_line(wchar_t* out, int room, Stream* s) {
    int n = 0;
    for (uint32_t c = 0; n + 1 < room && c != '\n' && (c = get_wide(s)) != 0xffff;) out[n++] = static_cast<wchar_t>(c);
    if (n == 0) return nullptr;
    return out[n] = 0, out;
}
template <class C> int put_line(const C* text, Stream* s) { return write_stream(s, text, length(text)) ? 0 : -1; }
template <class C> int say_line(const C* text) { const C end = '\n'; return write_stream(&g_standard[1], text, length(text)) && write_stream(&g_standard[1], &end, 1) ? 0 : -1; }
int say_byte(int c) { return put_byte(c, &g_standard[1]); }
int flush(Stream* s) {
    for (int i = 1; i < kConsole; i++)
        if (!s || s == &g_standard[i]) console_flush(i);
    return 0;
}
int seek_near(Stream* s, int32_t to, int from) { return seek(s, to, from); }
int64_t tell64(Stream* s) { return s ? tell(s) : -1; }
int32_t tell32(Stream* s) { const int64_t at = tell64(s); return at > INT32_MAX ? -1 : static_cast<int32_t>(at); }
int get_place(Stream* s, int64_t* out) { return (*out = tell64(s)) < 0 ? -1 : 0; }
int set_place(Stream* s, const int64_t* at) { return seek(s, *at, kFromStart); }
void clear_error(Stream* s) { if (s && s->file) s->file->failed = s->file->ended = false; }
int clear_error_checked(Stream* s) { return s ? clear_error(s), 0 : crt_fail(kInvalid); }
void rewind_stream(Stream* s) { seek(s, 0, kFromStart), clear_error(s); }
int at_end(Stream* s) { return s && (s->file ? s->file->ended : s->number == kNowhere); }
int has_failed(Stream* s) { return s && s->file && s->file->failed; }
int number_of(Stream* s) { return s ? s->number : -1; }
int buffer_pointers(Stream* s, char*** base, char*** next, int32_t** left) { // std::filebuf reads and writes there: it finds an empty buffer
    if (!s) return crt_fail(kInvalid);
    if (base) *base = &s->base;
    if (next) *next = &s->next;
    if (left) *left = &s->left;
    return 0;
}
int zero() { return 0; }

template <class C> int common_scan(uint64_t options, Stream* s, const C* f, void*, const uint64_t* args) { return scan_stream(options, s, f, args); }
template <class C> int common_print(uint64_t options, Stream* s, const C* f, void*, const uint64_t* args) { return print_stream(options, s, f, args); }

// Files by their number.
template <class C> int open_file(const C* path, int flags, int) {
    enum { kWrites = 3, kAppends = 8, kCreates = 0x100, kEmpties = 0x200, kOnlyNew = 0x400 };
    const Path p(path);
    if (const int console = console_of(p); console >= 0) return console;
    const uint32_t how = flags & kCreates ? (flags & kOnlyNew ? 1 : flags & kEmpties ? 2 : 4) : flags & kEmpties ? 5 : 3;
    const uint32_t writes = flags & kAppends ? kAppendAccess : kWriteAccess;
    void* const h = open_handle(p, (flags & kWrites) == 1 ? writes : (flags & kWrites) == 2 ? kReadAccess | writes : kReadAccess, how);
    const int number = h ? number_for(h, flags & kText || !((flags | g_usual_mode) & kBinary)) : -1;
    if (h && number < 0) close_handle(h);
    return number;
}
template <class C> int open_file_shared(const C* path, int flags, int, int mode) { return open_file(path, flags, mode); }
template <class C> int open_file_checked(int* out, const C* path, int flags, int, int mode) { return (*out = open_file(path, flags, mode)) < 0 ? crt_now().error : 0; }
int read_number(int number, void* to, uint32_t n) { // in text \r\n is one letter, and Ctrl+Z the end
    if (number == kNowhere && !g_numbers[0].handle) return 0;
    const Number* const from = number_at(number);
    if (!from) return -1;
    char* const out = static_cast<char*>(to);
    const int64_t got = read_raw(from->handle, out, n);
    if (!from->text || got <= 0) return static_cast<int>(got);
    int64_t kept = 0;
    for (int64_t i = 0; i < got && out[i] != kEndOfText; i++) {
        char next = i + 1 < got ? out[i + 1] : 0;
        if (out[i] == '\r' && i + 1 == got && read_raw(from->handle, &next, 1) == 1) {
            if (next == '\n') { out[kept++] = '\n'; break; }
            move(from->handle, -1, kFromHere);
        }
        if (out[i] != '\r' || next != '\n') out[kept++] = out[i];
    }
    return static_cast<int>(kept);
}
int write_to_number(int number, const void* in, uint32_t n) { return write_number(number, static_cast<const char*>(in), n) ? static_cast<int>(n) : -1; }
int64_t move_number(int number, int64_t by, int from) { const Number* const n = number_at(number); return n ? move(n->handle, by, static_cast<uint32_t>(from)) : -1; }
int32_t move_number_near(int number, int32_t by, int from) { return static_cast<int32_t>(move_number(number, by, from)); }
int64_t place_of_number(int number) { return move_number(number, 0, kFromHere); }
int32_t near_place_of_number(int number) { return static_cast<int32_t>(place_of_number(number)); }
int64_t length_of_number(int number) {
    static const auto size = windows<int, void*, int64_t*>("GetFileSizeEx");
    const Number* const n = number_at(number);
    int64_t out;
    return n && size(n->handle, &out) ? out : -1;
}
int32_t near_length_of_number(int number) { return static_cast<int32_t>(length_of_number(number)); }
int number_at_end(int number) { return place_of_number(number) >= length_of_number(number); }
int resize_number(int number, int64_t size) {
    static const auto end = windows<int, void*>("SetEndOfFile");
    const int64_t was = place_of_number(number);
    if (was < 0 || move_number(number, size, kFromStart) < 0) return crt_now().error;
    const bool ok = end(g_numbers[number].handle);
    if (!ok) crt_fail_windows();
    move_number(number, was, kFromStart);
    return ok ? 0 : crt_now().error;
}
int resize_number_near(int number, int32_t size) { return resize_number(number, size) ? -1 : 0; }
int set_mode(int number, int mode) { // text, binary, and the texts for wide letters
    constexpr int kWideText = 0x10000, kUtf16 = 0x20000, kUtf8 = 0x40000;
    if (!(mode & (kText | kBinary | kWideText | kUtf16 | kUtf8))) return crt_fail(kInvalid), -1;
    Number* const n = number >= 0 && number < kConsole && !g_numbers[number].handle ? nullptr : number_at(number);
    if (!n) return number >= 0 && number < kConsole ? kText : -1;
    const int was = n->wide ? kUtf16 : n->text ? kText : kBinary;
    return n->text = !(mode & kBinary), n->wide = mode & (kWideText | kUtf16), was;
}
int set_usual_mode(int mode) { return g_usual_mode = mode, 0; }
int get_usual_mode(int* out) { return *out = g_usual_mode, 0; }
int* usual_mode() { return &g_usual_mode; }
Stream* console() { return g_standard; }
void* console_handle(int number) { static const auto get = windows<void*, uint32_t>("GetStdHandle"); return get(static_cast<uint32_t>(-10 - number)); }
uint64_t handle_of_number(int number) {
    if (number >= 0 && number < kConsole && !g_numbers[number].handle) { void* const h = console_handle(number); return h ? reinterpret_cast<uint64_t>(h) : ~uint64_t{1}; } // _NO_CONSOLE_FILENO
    const Number* const n = number_at(number);
    return n ? reinterpret_cast<uint64_t>(n->handle) : kBadHandle;
}
int is_terminal(int number) {
    static const auto type = windows<uint32_t, void*>("GetFileType");
    const uint64_t h = handle_of_number(number);
    return h < ~uint64_t{1} && type(reinterpret_cast<void*>(h)) == 2 ? 0x40 : 0;
}
int commit(int number) {
    static const auto flush = windows<int, void*>("FlushFileBuffers");
    const Number* const n = number_at(number);
    return n && flush(n->handle) ? 0 : -1;
}
int number_of_handle(void* h, int flags) { return number_for(h, flags & kText); }
int second_number(int number) {
    static const auto twice = windows<int, void*, void*, void*, void**, uint32_t, int, uint32_t>("DuplicateHandle");
    if (number >= 0 && number < kConsole) return number;
    const Number* const n = number_at(number);
    void* h;
    return n && twice(nullptr, n->handle, nullptr, &h, 0, 0, 2) ? number_for(h, n->text) : -1;
}
int same_number(int from, int to) { // _dup2: `to` becomes what `from` is
    static const auto twice = windows<int, void*, void*, void*, void**, uint32_t, int, uint32_t>("DuplicateHandle");
    if (to < 0 || to >= kNumbers) return crt_fail(kBadNumber), -1;
    if (from == to) return 0;
    if (from >= 0 && from < kConsole && !g_numbers[from].handle) return close_number(to), 0;
    const Number* const n = number_at(from);
    void* h;
    if (!n || !twice(nullptr, n->handle, nullptr, &h, 0, 0, 2)) return -1;
    const Number fresh = {h, n->text, n->wide};
    return g_numbers[to].handle ? void(close_number(to)) : void(), g_numbers[to] = fresh, 0;
}
int lock_number(int number, int how, int32_t n) { // from where the file stands
    static const auto take = windows<int, void*, uint32_t, uint32_t, uint32_t, uint32_t>("LockFile"), give = windows<int, void*, uint32_t, uint32_t, uint32_t, uint32_t>("UnlockFile");
    const int64_t at = place_of_number(number);
    if (at < 0) return -1;
    const uint32_t low = static_cast<uint32_t>(at), high = static_cast<uint32_t>(at >> 32), bytes = static_cast<uint32_t>(n);
    if ((how ? take : give)(g_numbers[number].handle, low, high, bytes, 0)) return 0;
    return crt_fail(how == 1 || how == 3 ? 36 : kNoAccess), -1;
}
int make_pipe(int* out, uint32_t size, int mode) {
    static const auto make = windows<int, void**, void**, void*, uint32_t>("CreatePipe");
    void* ends[2];
    if (!out || !make(&ends[0], &ends[1], nullptr, size)) return out ? crt_fail_windows() : (crt_fail(kInvalid), -1);
    for (int i = 0; i < 2; i++) out[i] = number_for(ends[i], !(mode & kBinary));
    return 0;
}
template <class C> int create_file(const C* path, int rights) { return open_file(path, 0x302 | (g_usual_mode & kBinary ? kBinary : kText), rights); } // read and write, made, emptied
template <class C> int open_file_other(const C* path, int flags, int share, int rights, int* out, int) { return open_file_checked(out, path, flags, share, rights); }
int32_t get_word(Stream* s) { int32_t v; return read_stream(s, &v, 4) == 4 ? v : -1; }
int32_t put_word(int32_t v, Stream* s) { return write_stream(s, reinterpret_cast<const char*>(&v), 4) ? v : -1; }

// stdin, and files for a while
int get_char() { return get_byte(&g_standard[0]); }
uint16_t get_wide_char() { return get_wide(&g_standard[0]); }
uint16_t put_wide_char(uint16_t c) { return put_wide(c, &g_standard[1]); }
template <class C> C* get_whole_line(C* out, uint64_t room) { // without its end
    if (!out || !room) return crt_fail(kInvalid), nullptr;
    uint64_t n = 0;
    bool any = false;
    for (;;) {
        int32_t c = sizeof(C) == 1 ? get_char() : get_wide_char();
        if (sizeof(C) > 1 && c == kNoWide) c = -1;
        if (c < 0 && !any) return *out = 0, nullptr;
        if (c < 0 || c == '\n') return out[n] = 0, out;
        any = true;
        if (n + 1 >= room) return *out = 0, crt_fail(kOutOfRange), nullptr;
        out[n++] = static_cast<C>(c);
    }
}
template <class C> C* get_any_line(C* out) { return get_whole_line(out, INT32_MAX); }
bool fresh_name(wchar_t* out) {
    static const auto folder = windows<uint32_t, uint32_t, wchar_t*>("GetTempPathW");
    static const auto name = windows<uint32_t, const wchar_t*, const wchar_t*, uint32_t, wchar_t*>("GetTempFileNameW");
    wchar_t where[kPathMax];
    return folder(kPathMax, where) && name(where, L"s", 0, out);
}
Stream* temporary_file() {
    wchar_t name[kPathMax];
    Stream* const s = fresh_name(name) ? open_stream(name, L"w+bD") : nullptr;
    return s ? s->file->temporary = true, s : nullptr;
}
int temporary_file_checked(Stream** out) { return out ? *out = temporary_file(), *out ? 0 : crt_now().error : crt_fail(kInvalid); }
int close_where(bool temporary) {
    int n = 0;
    for (ReadAhead *f = g_open, *next; f; f = next) {
        next = f->next;
        if (!is_standard(f->of) && (!temporary || f->temporary)) close_stream(f->of), n++;
    }
    return n;
}
int close_all() { return close_where(false); }
int remove_temporary() { return close_where(true); }
int flush_all() { int n = kConsole; for (const ReadAhead* f = g_open; f; f = f->next) n += !is_standard(f->of); return flush(nullptr), n; }
template <class C> int free_name_to(C* out, uint64_t room) { // tmpnam: a name nobody has yet
    static const auto drop = windows<int, const wchar_t*>("DeleteFileW");
    wchar_t w[kPathMax];
    if (!out || !room) return crt_fail(kInvalid);
    if (!fresh_name(w)) return *out = 0, crt_fail(kNoEntry);
    return drop(w), recode(w, length(w), out, room) < room ? 0 : (*out = 0, crt_fail(kOutOfRange));
}
template <class C> C* free_name(C* out) { static C text[kPathMax]; return free_name_to(out ? out : text, kPathMax) ? nullptr : out ? out : text; }
template <class C> C* free_name_in(const C* folder, const C* prefix) { // _tempnam: in TMP, then in the folder that was given
    static const auto temp = windows<uint32_t, uint32_t, wchar_t*>("GetTempPathW");
    static const auto ask = windows<uint32_t, const wchar_t*>("GetFileAttributesW");
    static uint32_t last;
    wchar_t w[2 * kPathMax];
    if (!temp(kPathMax, w)) { const Path p(folder); memcpy(w, p.text, sizeof p.text); }
    size_t n = length(w);
    if (n && w[n - 1] != '\\') w[n++] = '\\';
    n += recode(prefix ? prefix : reinterpret_cast<const C*>(L""), prefix ? length(prefix) : 0, w + n, 32);
    for (int tries = 0; tries < 10000; tries++) {
        char number[16];
        recode(number, static_cast<size_t>(snprintf(number, sizeof number, "%u", ++last)), w + n, 16);
        if (ask(w) != ~0u) continue;
        const size_t need = recode(w, length(w), static_cast<C*>(nullptr), 0) + 1;
        C* const out = static_cast<C*>(crt_alloc(need * sizeof *out));
        return out ? recode(w, length(w), out, need), out : nullptr;
    }
    return nullptr;
}
template <class C> int name_from_pattern(C* s, uint64_t room) { // "logXXXXXX": a letter and five digits
    static const auto ask = windows<uint32_t, const wchar_t*>("GetFileAttributesW");
    const size_t n = s ? length(s, room) : room;
    if (n >= room || n < 6) return crt_fail(kInvalid);
    for (size_t i = n - 6; i < n; i++) if (s[i] != 'X') return *s = 0, crt_fail(kInvalid);
    uint32_t id = windows<uint32_t>("GetCurrentThreadId")();
    for (size_t i = n; i-- > n - 5; id /= 10) s[i] = static_cast<C>('0' + id % 10);
    for (char c = 'a'; c <= 'z'; c++) if (s[n - 6] = static_cast<C>(c); ask(Path(s).text) == ~0u) return 0;
    return *s = 0, crt_fail(kThere);
}
template <class C> C* plain_name_from_pattern(C* s) { return name_from_pattern(s, kPathMax) ? nullptr : s; }

// drives: there is C
int go_to_drive(int d) { return d == 0 || d == 3 ? 0 : (crt_fail(kNoAccess), -1); }
struct DiskSpace { uint32_t all, left, sectors, bytes; };
int most_streams(int n) { return n >= 3 && n <= 8192 ? n : (crt_fail(kInvalid), -1); }
int disk_space(uint32_t d, DiskSpace* out) {
    static const auto ask = windows<int, const wchar_t*, uint32_t*, uint32_t*, uint32_t*, uint32_t*>("GetDiskFreeSpaceW");
    if (!out) return crt_fail(kInvalid);
    return d == 0 || d == 3 ? ask(L"C:\\", &out->sectors, &out->bytes, &out->left, &out->all), 0 : 15; // ERROR_INVALID_DRIVE
}

// Files by their name.
constexpr uint64_t kTicks = 10000000;
int g_umask;
int set_umask(int mask) { const int was = g_umask; return g_umask = mask, was; }
int set_umask_checked(int mask, int* was) { return was ? *was = set_umask(mask), 0 : crt_fail(kInvalid); }
template <class C> int change_rights(const C* path, int) { // shortcut: a file is not made read-only, there is no place to keep that
    static const auto ask = windows<uint32_t, const wchar_t*>("GetFileAttributesW");
    return ask(Path(path).text) == ~0u ? crt_fail_windows() : 0;
}
template <class T> struct Times { T read, written; };
template <class T> int time_number(int number, const Times<T>* t) {
    static const auto set = windows<int, void*, const uint64_t*, const uint64_t*, const uint64_t*>("SetFileTime");
    const Number* const n = number_at(number);
    const uint64_t at = static_cast<uint64_t>((t ? static_cast<int64_t>(t->written) : crt_time_us() / 1000000) + 11644473600) * kTicks;
    return !n ? -1 : set(n->handle, nullptr, &at, &at) ? 0 : crt_fail_windows();
}
template <class C, class T> int time_file(const C* path, const Times<T>* t) {
    const int number = open_file(path, 2, 0);
    if (number < 0) return -1;
    const int answer = time_number(number, t);
    return close_number(number), answer;
}
int64_t unix_time(const uint32_t* t) { return static_cast<int64_t>((uint64_t{t[1]} << 32 | t[0]) / kTicks) - 11644473600; }
struct Facts { uint32_t attributes, made[2], read[2], written[2], size_high, size_low; };
struct FactsOfHandle { uint32_t attributes, made[2], read[2], written[2], volume, size_high, size_low, links, index[2]; };
template <class S, class T> struct Stat { uint32_t device; uint16_t node, mode; int16_t links, user, group; uint32_t real_device; S size; T read, written, made; };
static_assert(sizeof(Stat<int64_t, int64_t>) == 56 && sizeof(Stat<int32_t, int64_t>) == 48 && sizeof(Stat<int32_t, int32_t>) == 36, "struct _stat64, _stat64i32, _stat32");
template <class F, class S, class T> int give_facts(const F& f, Stat<S, T>* out) {
    constexpr uint16_t kFolder = 0x41ff, kFile = 0x81b6;
    memset(static_cast<void*>(out), 0, sizeof *out);
    out->mode = f.attributes & FILE_ATTRIBUTE_DIRECTORY ? kFolder : kFile, out->links = 1, out->device = out->real_device = 2;
    out->size = static_cast<S>(uint64_t{f.size_high} << 32 | f.size_low);
    out->read = static_cast<T>(unix_time(f.read)), out->written = static_cast<T>(unix_time(f.written)), out->made = static_cast<T>(unix_time(f.made));
    return 0;
}
template <class C, class S, class T> int stat_file(const C* path, Stat<S, T>* out) {
    static const auto ask = windows<int, const wchar_t*, int, Facts*>("GetFileAttributesExW");
    Facts f;
    return ask(Path(path).text, 0, &f) ? give_facts(f, out) : crt_fail_windows();
}
template <class S, class T> int stat_number(int number, Stat<S, T>* out) {
    static const auto ask = windows<int, void*, FactsOfHandle*>("GetFileInformationByHandle");
    const Number* const n = number_at(number);
    FactsOfHandle f;
    return !n ? -1 : ask(n->handle, &f) ? give_facts(f, out) : crt_fail_windows();
}
template <class C> int access_file(const C* path, int) {
    static const auto ask = windows<uint32_t, const wchar_t*>("GetFileAttributesW");
    return ask(Path(path).text) == ~0u ? crt_fail_windows() : 0;
}
template <class C> int access_checked(const C* path, int mode) { return access_file(path, mode) ? crt_now().error : 0; }
template <class C> int remove_file(const C* path) { static const auto f = windows<int, const wchar_t*>("DeleteFileW"); return f(Path(path).text) ? 0 : crt_fail_windows(); }
template <class C> int make_folder(const C* path) { static const auto f = windows<int, const wchar_t*, void*>("CreateDirectoryW"); return f(Path(path).text, nullptr) ? 0 : crt_fail_windows(); }
template <class C> int remove_folder(const C* path) { static const auto f = windows<int, const wchar_t*>("RemoveDirectoryW"); return f(Path(path).text) ? 0 : crt_fail_windows(); }
template <class C> int rename_file(const C* from, const C* to) {
    static const auto f = windows<int, const wchar_t*, const wchar_t*, uint32_t>("MoveFileExW");
    return f(Path(from).text, Path(to).text, 2) ? 0 : crt_fail_windows();
}
template <class C> C* given(const wchar_t* w, size_t n, C* out, size_t room) {
    const size_t need = recode(w, n, static_cast<C*>(nullptr), 0) + 1;
    if (out && need > room) return crt_fail(kOutOfRange), nullptr;
    if (!out) out = static_cast<C*>(crt_alloc((need > room ? need : room) * sizeof(C)));
    return out ? recode(w, n, out, need), out : nullptr;
}
template <class C> C* current_folder(C* out, int room) {
    static const auto ask = windows<uint32_t, uint32_t, wchar_t*>("GetCurrentDirectoryW");
    wchar_t w[kPathMax];
    return given(w, ask(kPathMax, w), out, static_cast<size_t>(room > 0 ? room : 0));
}
template <class C> C* folder_of_drive(int d, C* out, int room) { return go_to_drive(d) ? nullptr : current_folder(out, room); }
template <class C> int change_folder(const C* path) {
    static const auto set = windows<int, const wchar_t*>("SetCurrentDirectoryW");
    return set(Path(path).text) ? 0 : crt_fail_windows();
}
template <class C> C* full_path(C* out, const C* path, uint64_t room) {
    static const auto ask = windows<uint32_t, const wchar_t*, uint32_t, wchar_t*, wchar_t**>("GetFullPathNameW");
    wchar_t w[2 * kPathMax];
    const uint32_t n = ask(Path(path).text, 2 * kPathMax, w, nullptr);
    return n ? given(w, n, out, room) : (crt_fail_windows(), nullptr);
}

struct FoundW { uint32_t attributes, made[2], read[2], written[2], size_high, size_low, reserved[2]; wchar_t name[kPathMax], short_name[14]; };
template <class C, class S, class T> struct Found { uint32_t attributes; T made, read, written; S size; C name[kPathMax]; };
static_assert(sizeof(Found<char, uint32_t, int64_t>) == 296 && sizeof(Found<char, int64_t, int64_t>) == 304, "struct _finddata64i32_t, __finddata64_t");
template <class C, class S, class T> void give_found(const FoundW& w, Found<C, S, T>* out) {
    out->attributes = w.attributes, out->size = static_cast<S>(uint64_t{w.size_high} << 32 | w.size_low);
    out->made = static_cast<T>(unix_time(w.made)), out->read = static_cast<T>(unix_time(w.read)), out->written = static_cast<T>(unix_time(w.written));
    recode(w.name, length(w.name), out->name, kPathMax);
}
template <class C, class S, class T> int64_t find_first(const C* pattern, Found<C, S, T>* out) {
    static const auto find = windows<void*, const wchar_t*, FoundW*>("FindFirstFileW");
    FoundW w;
    void* const h = find(Path(pattern).text, &w);
    return reinterpret_cast<uint64_t>(h) == kBadHandle ? crt_fail_windows() : (give_found(w, out), static_cast<int64_t>(reinterpret_cast<uint64_t>(h)));
}
template <class C, class S, class T> int find_next(void* h, Found<C, S, T>* out) {
    static const auto next = windows<int, void*, FoundW*>("FindNextFileW");
    FoundW w;
    return next(h, &w) ? give_found(w, out), 0 : crt_fail_windows();
}
int find_close(void* h) { static const auto close = windows<int, void*>("FindClose"); return close(h) ? 0 : crt_fail_windows(); }

using N = char;
using W = wchar_t;
using I = int32_t;
using L = int64_t;
#define BOTH(n, w, f) VP_ROW_AS(n, f<N>), VP_ROW_AS(w, f<W>)
#define ALIKE(n, w, f, ...) VP_ROW_AS(n, (f<N, __VA_ARGS__>)), VP_ROW_AS(w, (f<W, __VA_ARGS__>))
const Row kRows[] = {
    VP_ROW_AS("__acrt_iob_func", standard_stream), BOTH("fopen", "_wfopen", open_stream), BOTH("_fsopen", "_wfsopen", open_shared), BOTH("fopen_s", "_wfopen_s", open_checked),
    BOTH("freopen", "_wfreopen", open_again), BOTH("freopen_s", "_wfreopen_s", open_again_checked), BOTH("_fdopen", "_wfdopen", stream_of_number), VP_ROW_AS("fclose", close_stream), VP_ROW_AS("_fcloseall", close_all),
    VP_ROW_AS("fread", read_items), VP_ROW_AS("fread_s", read_items_checked), VP_ROW_AS("_fread_nolock_s", read_items_checked), VP_ROW_AS("fwrite", write_items),
    VP_ROW_AS("fgetc", get_byte), VP_ROW_AS("getc", get_byte), VP_ROW_AS("ungetc", unget_byte),
    VP_ROW_AS("fputc", put_byte), VP_ROW_AS("_filbuf", get_byte), VP_ROW_AS("_flsbuf", put_byte), VP_ROW_AS("putc", put_byte), VP_ROW_AS("putchar", say_byte), VP_ROW_AS("getchar", get_char), VP_ROW_AS("_fgetchar", get_char), VP_ROW_AS("_fputchar", say_byte), VP_ROW_AS("getwchar", get_wide_char), VP_ROW_AS("_fgetwchar", get_wide_char), VP_ROW_AS("putwchar", put_wide_char), VP_ROW_AS("_fputwchar", put_wide_char),
    BOTH("gets", "_getws", get_any_line), BOTH("gets_s", "_getws_s", get_whole_line), VP_ROW_AS("_getw", get_word), VP_ROW_AS("_putw", put_word),
    VP_ROW_AS("fgetwc", get_wide), VP_ROW_AS("getwc", get_wide), VP_ROW_AS("ungetwc", unget_wide), VP_ROW_AS("fputwc", put_wide), VP_ROW_AS("putwc", put_wide),
    VP_ROW_AS("fgets", get_line), VP_ROW_AS("fgetws", get_wide_line), BOTH("fputs", "fputws", put_line), BOTH("puts", "_putws", say_line),
    VP_ROW_AS("fflush", flush), VP_ROW_AS("_flushall", flush_all), VP_ROW_AS("fseek", seek_near), VP_ROW_AS("_fseeki64", seek),
    VP_ROW_AS("ftell", tell32), VP_ROW_AS("_ftelli64", tell64), VP_ROW_AS("fgetpos", get_place), VP_ROW_AS("fsetpos", set_place),
    VP_ROW_AS("rewind", rewind_stream), VP_ROW_AS("feof", at_end), VP_ROW_AS("ferror", has_failed), VP_ROW_AS("clearerr", clear_error), VP_ROW_AS("clearerr_s", clear_error_checked), VP_ROW_AS("setvbuf", zero), VP_ROW_AS("setbuf", zero), VP_ROW_AS("_fileno", number_of),
    VP_ROW_AS("_get_stream_buffer_pointers", buffer_pointers), VP_ROW_AS("_lock_file", zero), VP_ROW_AS("_unlock_file", zero), VP_ROW_AS("tmpfile", temporary_file), VP_ROW_AS("tmpfile_s", temporary_file_checked), VP_ROW_AS("_rmtmp", remove_temporary), BOTH("tmpnam", "_wtmpnam", free_name), BOTH("tmpnam_s", "_wtmpnam_s", free_name_to), BOTH("_tempnam", "_wtempnam", free_name_in),
    BOTH("_mktemp", "_wmktemp", plain_name_from_pattern), BOTH("_mktemp_s", "_wmktemp_s", name_from_pattern), VP_ROW_AS("_getmaxstdio", always<512>), VP_ROW_AS("_setmaxstdio", most_streams),
    BOTH("__stdio_common_vfprintf", "__stdio_common_vfwprintf", common_print), BOTH("__stdio_common_vfprintf_s", "__stdio_common_vfwprintf_s", common_print), BOTH("__stdio_common_vfprintf_p", "__stdio_common_vfwprintf_p", common_print),
    BOTH("__stdio_common_vfscanf", "__stdio_common_vfwscanf", common_scan),
    BOTH("_open", "_wopen", open_file), BOTH("_sopen", "_wsopen", open_file_shared), BOTH("_sopen_s", "_wsopen_s", open_file_checked), VP_ROW_AS("_close", close_number), VP_ROW_AS("_read", read_number), VP_ROW_AS("_write", write_to_number),
    VP_ROW_AS("_lseek", move_number_near), VP_ROW_AS("_lseeki64", move_number), VP_ROW_AS("_tell", near_place_of_number), VP_ROW_AS("_telli64", place_of_number), VP_ROW_AS("_eof", number_at_end),
    VP_ROW_AS("_filelength", near_length_of_number), VP_ROW_AS("_filelengthi64", length_of_number), VP_ROW_AS("_chsize", resize_number_near), VP_ROW_AS("_chsize_s", resize_number), VP_ROW_AS("_commit", commit), VP_ROW_AS("_isatty", is_terminal), VP_ROW_AS("_locking", lock_number), VP_ROW_AS("_pipe", make_pipe), BOTH("_creat", "_wcreat", create_file), BOTH("_sopen_dispatch", "_wsopen_dispatch", open_file_other),
    VP_ROW_AS("_setmode", set_mode), VP_ROW_AS("_set_fmode", set_usual_mode), VP_ROW_AS("_get_fmode", get_usual_mode), VP_ROW_AS("__p__fmode", usual_mode),
    VP_ROW_AS("_get_osfhandle", handle_of_number), VP_ROW_AS("_open_osfhandle", number_of_handle), VP_ROW_AS("_dup", second_number), VP_ROW_AS("_dup2", same_number),
    ALIKE("_stat64", "_wstat64", stat_file, L, L), ALIKE("_stat64i32", "_wstat64i32", stat_file, I, L), ALIKE("_stat32", "_wstat32", stat_file, I, I), ALIKE("_stat32i64", "_wstat32i64", stat_file, L, I),
    VP_ROW_AS("_fstat64", (stat_number<L, L>)), VP_ROW_AS("_fstat64i32", (stat_number<I, L>)), VP_ROW_AS("_fstat32", (stat_number<I, I>)), VP_ROW_AS("_fstat32i64", (stat_number<L, I>)),
    BOTH("_access", "_waccess", access_file), BOTH("_access_s", "_waccess_s", access_checked), BOTH("remove", "_wremove", remove_file), BOTH("_unlink", "_wunlink", remove_file), BOTH("rename", "_wrename", rename_file),
    BOTH("_mkdir", "_wmkdir", make_folder), BOTH("_rmdir", "_wrmdir", remove_folder), BOTH("_getcwd", "_wgetcwd", current_folder), BOTH("_chdir", "_wchdir", change_folder), BOTH("_fullpath", "_wfullpath", full_path),
    ALIKE("_findfirst64", "_wfindfirst64", find_first, L, L), ALIKE("_findfirst64i32", "_wfindfirst64i32", find_first, uint32_t, L), ALIKE("_findfirst32", "_wfindfirst32", find_first, uint32_t, I), ALIKE("_findfirst32i64", "_wfindfirst32i64", find_first, L, I),
    ALIKE("_findnext64", "_wfindnext64", find_next, L, L), ALIKE("_findnext64i32", "_wfindnext64i32", find_next, uint32_t, L), ALIKE("_findnext32", "_wfindnext32", find_next, uint32_t, I), ALIKE("_findnext32i64", "_wfindnext32i64", find_next, L, I),
    ALIKE("_stat", "_wstat", stat_file, I, L), ALIKE("_stati64", "_wstati64", stat_file, L, L), VP_ROW_AS("_fstat", (stat_number<I, L>)), VP_ROW_AS("_fstati64", (stat_number<L, L>)), // these names, and the variables, are msvcrt.dll's
    ALIKE("_findfirst", "_wfindfirst", find_first, uint32_t, L), ALIKE("_findfirsti64", "_wfindfirsti64", find_first, L, L), ALIKE("_findnext", "_wfindnext", find_next, uint32_t, L), ALIKE("_findnexti64", "_wfindnexti64", find_next, L, L),
    VP_ROW_AS("__iob_func", console), {"_iob", g_standard}, {"_fmode", &g_usual_mode},
    VP_ROW_AS("_findclose", find_close), ALIKE("_utime64", "_wutime64", time_file, L), ALIKE("_utime32", "_wutime32", time_file, I), ALIKE("_utime", "_wutime", time_file, L), VP_ROW_AS("_futime", time_number<L>), VP_ROW_AS("_futime64", time_number<L>), VP_ROW_AS("_futime32", time_number<I>),
    BOTH("_chmod", "_wchmod", change_rights), VP_ROW_AS("_umask", set_umask), VP_ROW_AS("_umask_s", set_umask_checked), VP_ROW_AS("_chdrive", go_to_drive), VP_ROW_AS("_getdrive", always<3>), VP_ROW_AS("_getdrives", always<4>), VP_ROW_AS("_getdiskfree", disk_space),
    BOTH("_getdcwd", "_wgetdcwd", folder_of_drive),
};
const Table kTable = table_of(kRows);

}

Stream* standard_stream(uint32_t i) { return i < kConsole ? &g_standard[i] : nullptr; }
template <class C> int print_stream(uint64_t options, Stream* to, const C* f, const uint64_t* args) {
    if (!to || !f) return crt_fail(kInvalid), -1;
    C small[512];
    Out<C> o{small, sizeof small / sizeof *small, 0};
    print(o, f, args, options);
    if (o.n <= o.cap) return write_stream(to, small, o.n) ? static_cast<int>(o.n) : -1;
    C* const large = static_cast<C*>(crt_alloc(o.n * sizeof *large));
    if (!large) return -1;
    o = {large, o.n, 0};
    print(o, f, args, options);
    const bool ok = write_stream(to, large, o.n);
    return crt_free(large), ok ? static_cast<int>(o.n) : -1;
}
template int print_stream(uint64_t, Stream*, const char*, const uint64_t*);
template int print_stream(uint64_t, Stream*, const wchar_t*, const uint64_t*);

template <class C> int scan_stream(uint64_t options, Stream* s, const C* f, const uint64_t* args) {
    if (!s || !s->file) return s ? (read_stream(s, nullptr, 0), -1) : (crt_fail(kInvalid), -1);
    const int64_t from = tell(s);
    constexpr size_t kNear = 64; // a number may go on this far behind what was taken of it
    for (size_t ahead = 4096;; ahead *= 4) { // as much of the file as one scan sees; when it came near the end of that it is done again with more
        char* const text = static_cast<char*>(crt_alloc(ahead * (1 + sizeof(wchar_t)) + sizeof(wchar_t)));
        if (!text) return -1;
        const size_t bytes = read_stream(s, text, ahead);
        size_t n = bytes, used = 0;
        const C* given = reinterpret_cast<const C*>(text);
        if constexpr (sizeof(C) > 1) {
            wchar_t* const wide = reinterpret_cast<wchar_t*>(text + ahead);
            n = recode(text, n, wide, ahead + 1), given = wide;
        }
        const int got = scan(options, given, n, f, args, &used);
        const bool again = bytes == ahead && used + kNear > n;
        if constexpr (sizeof(C) > 1) used = recode(given, used, static_cast<char*>(nullptr), 0);
        seek(s, from, kFromStart);
        if (!again)
            for (size_t part; used && (part = read_stream(s, text, used < ahead ? used : ahead)); used -= part) {}
        crt_free(text);
        if (!again) return got;
    }
}
template int scan_stream(uint64_t, Stream*, const char*, const uint64_t*);
template int scan_stream(uint64_t, Stream*, const wchar_t*, const uint64_t*);

const Table* stream_table() { return &kTable; }

}
}
