// The console window of a program. There is no window here: what a mod prints is a line of the log ("says: .."), and nobody ever presses a key. A game has no console until AllocConsole.
#include "../../host/core/who.h"
#include "win_crt.h"

namespace vp {
namespace pe {
namespace {

constexpr int kIn = 0, kStreams = 3; // then stdout and stderr
struct Console : Object { int which; };
struct { bool open; void* handles[kStreams]; bool given[kStreams]; uint32_t input_mode, output_mode, input_page, output_page; uint16_t color; int16_t at[2]; wchar_t title[128]; } g; // given: by SetStdHandle

struct Line { char text[400]; size_t n; uint32_t mod; } g_lines[kStreams];
void end_line(Line& l) {
    l.text[l.n] = '\0';
    if (l.n) logf("says: %s", l.text);
    l.n = 0;
}

const Console* console_at(void* h) {
    const Console* const c = handle_as<Console>(h, Kind::Console);
    if (!c) set_error(kErrBadHandle);
    return c;
}
int stream_of(uint32_t id) { return static_cast<int32_t>(id) <= -10 && static_cast<int32_t>(id) >= -12 ? -10 - static_cast<int32_t>(id) : -1; }
void* GetStdHandle(uint32_t id) {
    const int i = stream_of(id);
    if (i < 0) return set_error(kErrBadHandle), reinterpret_cast<void*>(kBadHandle);
    if (!g.given[i] && g.open && !handle_get(g.handles[i])) g.handles[i] = console_open(i);
    return g.handles[i];
}
int SetStdHandle(uint32_t id, void* h) {
    const int i = stream_of(id);
    if (i < 0) return answer(false, kErrBadHandle);
    return g.handles[i] = h, g.given[i] = true, 1;
}
int AllocConsole() {
    if (g.open) return answer(false, kErrAccess);
    g.open = true, g.input_mode = 0x1f7, g.output_mode = 3, g.input_page = g.output_page = CP_UTF8, g.color = 7;
    for (bool& b : g.given) b = false;
    return 1;
}
int FreeConsole() { return answer(g.open, kErrBadParameter) && (g.open = false, true); }
int AttachConsole(uint32_t) { return answer(false, g.open ? kErrAccess : kErrBadHandle); } // whoever started the game has none either
void* GetConsoleWindow() { return nullptr; }
int AllocConsoleWithOptions(void*, int32_t* result) { return result ? *result = AllocConsole() ? 1 : 2 : 0, 0; }

int GetConsoleMode(void* h, uint32_t* out) {
    const Console* const c = console_at(h);
    return c ? *out = c->which == kIn ? g.input_mode : g.output_mode, 1 : 0;
}
int SetConsoleMode(void* h, uint32_t mode) {
    const Console* const c = console_at(h);
    return c ? (c->which == kIn ? g.input_mode : g.output_mode) = mode, 1 : 0;
}
uint32_t GetConsoleCP() { return g.open ? g.input_page : CP_UTF8; }
uint32_t GetConsoleOutputCP() { return g.open ? g.output_page : CP_UTF8; }
int set_page(uint32_t* page, uint32_t to) { return answer(g.open, kErrBadHandle) && (*page = to, true); }
int SetConsoleCP(uint32_t page) { return set_page(&g.input_page, page); }
int SetConsoleOutputCP(uint32_t page) { return set_page(&g.output_page, page); }

template <class C> int write(void* h, const C* s, uint32_t n, uint32_t* done, void*) {
    const Console* const c = console_at(h);
    if (!c || c->which == kIn) return answer(false, kErrBadHandle);
    char text[256];
    for (uint32_t i = 0; i < n;) {
        const uint32_t units = n - i < 64 ? n - i : 63 + (sizeof(C) == 1 || (static_cast<uint32_t>(s[i + 63]) & 0xfc00) != 0xd800); // no pair is torn
        if constexpr (sizeof(C) == 1) console_say(c->which, s + i, units);
        else console_say(c->which, text, recode(s + i, units, text, sizeof text));
        i += units;
    }
    return done ? void(*done = n) : void(), 1;
}
template <class C> int read(void* h, C*, uint32_t, uint32_t* done, void*) {
    const Console* const c = console_at(h);
    if (!c || c->which != kIn) return answer(false, kErrBadHandle);
    return console_wait(kForever), done ? void(*done = 0) : void(), 1;
}
int no_events(void* h, uint32_t* n) { return console_at(h) ? *n = 0, 1 : 0; }
int peek(void* h, void*, uint32_t, uint32_t* n) { return no_events(h, n); }
int wait_event(void* h, void*, uint32_t, uint32_t* n) { return console_at(h) ? console_wait(kForever), *n = 0, 1 : 0; }
int known(void* h) { return console_at(h) != nullptr; } // done, and nobody sees it
int fill(void* h, uint32_t, uint32_t n, uint32_t, uint32_t* done) { return console_at(h) ? done ? void(*done = n) : void(), 1 : 0; }

template <class C> uint32_t title_to(C* out, uint32_t cap) { const size_t n = recode(g.title, length(g.title), out, cap); return static_cast<uint32_t>(n); }
template <class C> int set_title(const C* s) {
    if (!s || !g.open) return answer(false, s ? kErrBadHandle : kErrBadParameter);
    return recode(s, length(s), g.title, sizeof g.title / sizeof *g.title), 1;
}
struct Buffer { int16_t size[2], at[2]; uint16_t color; int16_t window[4], most[2]; };
static_assert(sizeof(Buffer) == 22, "CONSOLE_SCREEN_BUFFER_INFO");
constexpr int16_t kWide = 120, kHigh = 30;
int GetConsoleScreenBufferInfo(void* h, Buffer* out) { return console_at(h) ? *out = {{kWide, kHigh}, {g.at[0], g.at[1]}, g.color, {0, 0, kWide - 1, kHigh - 1}, {kWide, kHigh}}, 1 : 0; }
int SetConsoleTextAttribute(void* h, uint16_t color) { return console_at(h) ? g.color = color, 1 : 0; }
int SetConsoleCursorPosition(void* h, uint32_t at) { return console_at(h) ? memcpy(g.at, &at, 4), 1 : 0; }
int GetConsoleCursorInfo(void* h, uint32_t* out) { return console_at(h) ? out[0] = 25, out[1] = 1, 1 : 0; }
struct Font { uint32_t size, index; int16_t cell[2]; uint32_t family, weight; wchar_t face[32]; };
static_assert(sizeof(Font) == 84, "CONSOLE_FONT_INFOEX");
int GetCurrentConsoleFontEx(void* h, int, Font* out) { return console_at(h) ? *out = {sizeof *out, 0, {8, 16}, 54, 400, L"Consolas"}, 1 : 0; }
int SetConsoleCtrlHandler(void*, int) { return 1; } // nobody presses Ctrl+C
int Beep(uint32_t, uint32_t ms) { return windows<void, uint32_t>("Sleep")(ms), 1; }

const Row kRows[] = {
    VP_ROW(AllocConsole), VP_ROW(FreeConsole), VP_ROW(AttachConsole), VP_ROW(AllocConsoleWithOptions), VP_ROW(GetConsoleWindow), VP_ROW(GetStdHandle), VP_ROW(SetStdHandle), VP_ROW(GetConsoleMode), VP_ROW(SetConsoleMode),
    VP_ROW(GetConsoleCP), VP_ROW(GetConsoleOutputCP), VP_ROW(SetConsoleCP), VP_ROW(SetConsoleOutputCP), VP_ROW_AS("WriteConsoleA", write<char>), VP_ROW_AS("WriteConsoleW", write<wchar_t>), VP_ROW_AS("ReadConsoleA", read<char>), VP_ROW_AS("ReadConsoleW", read<wchar_t>),
    VP_ROW_AS("GetNumberOfConsoleInputEvents", no_events), VP_ROW_AS("PeekConsoleInputA", peek), VP_ROW_AS("PeekConsoleInputW", peek), VP_ROW_AS("ReadConsoleInputA", wait_event), VP_ROW_AS("ReadConsoleInputW", wait_event), VP_ROW_AS("FlushConsoleInputBuffer", known),
    VP_ROW_AS("GetConsoleTitleA", title_to<char>), VP_ROW_AS("GetConsoleTitleW", title_to<wchar_t>), VP_ROW_AS("SetConsoleTitleA", set_title<char>), VP_ROW_AS("SetConsoleTitleW", set_title<wchar_t>),
    VP_ROW(GetConsoleScreenBufferInfo), VP_ROW(SetConsoleTextAttribute), VP_ROW(SetConsoleCursorPosition), VP_ROW(GetConsoleCursorInfo), VP_ROW_AS("SetConsoleCursorInfo", known), VP_ROW_AS("SetConsoleScreenBufferSize", known), VP_ROW_AS("SetConsoleWindowInfo", known),
    VP_ROW_AS("SetConsoleActiveScreenBuffer", known), VP_ROW_AS("SetCurrentConsoleFontEx", known), VP_ROW(GetCurrentConsoleFontEx), VP_ROW_AS("FillConsoleOutputCharacterA", fill), VP_ROW_AS("FillConsoleOutputCharacterW", fill), VP_ROW_AS("FillConsoleOutputAttribute", fill),
    VP_ROW(SetConsoleCtrlHandler), VP_ROW(Beep),
};
const Table kTable = table_of(kRows);

}

void console_flush(int which) { end_line(g_lines[which]); }
void console_say(int which, const char* s, size_t n) {
    Line& l = g_lines[which];
    const uint32_t mod = who() & 0xff;
    if (l.n && l.mod != mod) { // the unfinished line of another mod
        const uint32_t now = who();
        who_set(l.mod), end_line(l), who_set(now);
    }
    l.mod = mod;
    for (; n; n--, s++) {
        if (*s == '\n' || l.n + 1 == sizeof l.text) end_line(l);
        if (*s != '\n' && *s != '\r') l.text[l.n++] = *s;
    }
}
void* console_open(int which) {
    Console* const c = g.open ? make_object<Console>(Kind::Console) : nullptr;
    return c ? c->which = which, handle_of(c) : (set_error(kErrFileNotFound), nullptr);
}
bool console_wait(uint32_t ms) { return thread_wait([](void*) { return false; }, nullptr, ms); }
const Table* console_table() { return &kTable; }

}
}
