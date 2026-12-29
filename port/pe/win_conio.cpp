// <conio.h>: text and keys straight to and from the console. The text goes to the log; a key is never pressed, so whoever waits for one waits, and without a console gets nothing.
#include "win_crt.h"

namespace vp {
namespace pe {
namespace {

int32_t g_back = -1; // from _ungetch
int c_getch() {
    if (g_back >= 0) { const int c = g_back; return g_back = -1, c; }
    if (windows<void*, uint32_t>("GetStdHandle")(static_cast<uint32_t>(-10))) console_wait(kForever);
    return -1;
}
uint16_t c_getwch() { return static_cast<uint16_t>(c_getch()); }
int c_ungetch(int c) { return c < 0 || g_back >= 0 ? -1 : g_back = c & 0xff; }
uint16_t c_ungetwch(uint16_t c) { return c == 0xffff || g_back >= 0 ? 0xffff : static_cast<uint16_t>(g_back = c); }
int c_kbhit() { return g_back >= 0; }

void say(const char* s, size_t n) { console_say(1, s, n); }
void say(const wchar_t* s, size_t n) {
    char text[256];
    for (size_t i = 0; i < n;) {
        size_t units = n - i < 80 ? n - i : 80;
        if (units > 1 && (static_cast<uint32_t>(s[i + units - 1]) & 0xfc00) == 0xd800) units--; // a pair stays together
        say(text, recode(s + i, units, text, sizeof text)), i += units;
    }
}
template <class C> int put_text(const C* s) { return s ? say(s, length(s)), 0 : (crt_fail(kInvalid), -1); }
int c_putch(int c) { const char b = static_cast<char>(c); return say(&b, 1), c & 0xff; }
uint16_t c_putwch(uint16_t c) { const wchar_t w = static_cast<wchar_t>(c); return say(&w, 1), c; }
template <class C> int print_there(uint64_t options, const C* f, void*, const uint64_t* args) {
    if (!f) return crt_fail(kInvalid), -1;
    C small[256];
    Out<C> o{small, sizeof small / sizeof *small, 0};
    print(o, f, args, options);
    if (o.n <= o.cap) return say(small, o.n), static_cast<int>(o.n);
    C* const large = static_cast<C*>(crt_alloc(o.n * sizeof *large));
    if (!large) return -1;
    o = {large, o.n, 0};
    print(o, f, args, options), say(large, o.n), crt_free(large);
    return static_cast<int>(o.n);
}
int scan_there(uint64_t, const void*, void*, const uint64_t*) { return c_getch(); }
template <class C> int get_text_checked(C* out, uint64_t room, uint64_t* got) {
    if (!out || !room || !got) return crt_fail(kInvalid);
    return *out = 0, *got = 0, c_getch(), 0;
}
template <class C> C* get_text(C* out) { return !out || out[0] < 1 ? (crt_fail(kInvalid), nullptr) : (c_getch(), out[1] = 0, out[2] = 0, nullptr); }

const Row kRows[] = {
    VP_ROW_AS("_getch", c_getch), VP_ROW_AS("_getche", c_getch), VP_ROW_AS("_getwch", c_getwch), VP_ROW_AS("_getwche", c_getwch), VP_ROW_AS("_ungetch", c_ungetch), VP_ROW_AS("_ungetwch", c_ungetwch), VP_ROW_AS("_kbhit", c_kbhit),
    VP_ROW_AS("_putch", c_putch), VP_ROW_AS("_putwch", c_putwch), VP_ROW_AS("_cputs", put_text<char>), VP_ROW_AS("_cputws", put_text<wchar_t>), VP_ROW_AS("_cgets", get_text<char>), VP_ROW_AS("_cgetws", get_text<wchar_t>),
    VP_ROW_AS("_cgets_s", get_text_checked<char>), VP_ROW_AS("_cgetws_s", get_text_checked<wchar_t>), VP_ROW_AS("__conio_common_vcscanf", scan_there), VP_ROW_AS("__conio_common_vcwscanf", scan_there),
    VP_ROW_AS("__conio_common_vcprintf", print_there<char>), VP_ROW_AS("__conio_common_vcprintf_s", print_there<char>), VP_ROW_AS("__conio_common_vcprintf_p", print_there<char>),
    VP_ROW_AS("__conio_common_vcwprintf", print_there<wchar_t>), VP_ROW_AS("__conio_common_vcwprintf_s", print_there<wchar_t>), VP_ROW_AS("__conio_common_vcwprintf_p", print_there<wchar_t>),
};
const Table kTable = table_of(kRows);

}

const Table* conio_table() { return &kTable; }

}
}
