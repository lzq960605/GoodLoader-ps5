// The C runtime of the Windows layer without a console: printf, scanf, numbers, text, letters, sorting, mathematics, time, the heap, streams and files. Where the Mac has the same
// function, many values are compared with it. tests/run.sh builds and runs it.
#include "console.h"

#include <math.h>
#include <time.h>

#include <algorithm>
#include <complex>
#include <random>

#include "folders.h"
#include "vfs.h"
#include "win_crt.h"

#define HOME "C:\\" APP_NAME

extern "C" int getPadState(void*) { return 0; }
using namespace vp;
using namespace vp::pe;

namespace vp {
namespace pe {
void refused(const char*, const void*) {}
void* find_windows(const char* name) {
    for (const Table* const t : {crt_table(), crt_text_table(), crt_math_table(), crt_bytes_table(), crt_complex_table(), conio_table(), stdio_table(), stream_table(), vcruntime_table(), msvcrt_table(), misc_table(), small_table(), async_table(), sync_table(), env_table(), message_table(), console_table(), file_table(), path_table(), kernel_table(), shell_table(), absent_table()})
        if (void* const f = find_row(*t, name)) return f;
    return crt_twin(name);
}
}
}

template <class R, class... A> MsFn<R, A...> win(const char* name) {
    void* const f = find_windows(name);
    if (!f) printf("not served: %s\n", name), exit(1);
    return reinterpret_cast<MsFn<R, A...>>(f);
}
#define ERRNO (*win<int32_t*>("_errno")())
static std::mt19937_64 g_random(28);

template <class T> static uint64_t slot(T v) {
    if constexpr (std::is_same_v<T, double>) { uint64_t b; memcpy(&b, &v, 8); return b; }
    else if constexpr (std::is_pointer_v<T>) return reinterpret_cast<uint64_t>(v);
    else return static_cast<uint64_t>(static_cast<int64_t>(v));
}
constexpr uint64_t kUsual = kStandard | kWideMeansWide; // the headers of today pass kUsual: standard snprintf, and %s is wide in wide formats
template <class C> static const char* printer() { return sizeof(C) == 1 ? "__stdio_common_vsprintf" : "__stdio_common_vswprintf"; }
template <class C, class... A> static auto printed(uint64_t options, const C* f, A... a) {
    using Text = std::conditional_t<sizeof(C) == 1, std::string, std::u16string>; // the Mac's own wide strings have letters of four bytes
    const uint64_t args[] = {slot(a)..., 0};
    C out[600];
    const int n = win<int, uint64_t, C*, uint64_t, const C*, void*, const uint64_t*>(printer<C>())(options, out, 600, f, nullptr, args);
    return n < 0 ? Text() : Text(reinterpret_cast<const typename Text::value_type*>(out), static_cast<size_t>(n));
}
#define SAYS(want, ...) do { const std::string got_ = printed(kUsual, __VA_ARGS__); if (got_ != want) failures()++, printf("%d: got \"%s\", wanted \"%s\"\n", __LINE__, got_.c_str(), want); } while (0)

static void printing() {
    SAYS("42|   42|42   |00042|+42| 42", "%d|%5d|%-5d|%05d|%+d|% d", 42, 42, 42, 42, 42, 42);
    SAYS("-7 -2147483648 1 4294967295", "%d %i %ld %lu", -7, 0x80000000u, int64_t{0x100000001}, int64_t{-1}); // a long has 32 bits
    SAYS("-1 -5 18446744073709551615 ffffffffff 3 -1", "%I64d %lld %I64u %llx %zu %I32d", -1, -5, -1, int64_t{0xffffffffff}, 3, int64_t{0xffffffff});
    SAYS("-1 255 65535", "%hd %hhu %hu", 0xffff, 0x1ff, 0xfffff);
    SAYS("ff FF 0xff 0XFF 17 017 0", "%x %X %#x %#X %o %#o %#x", 255, 255, 255, 255, 15, 15, 0);
    SAYS("007|     007|007     ||0", "%.3d|%8.3d|%-8.3d|%.0d|%d", 7, 7, 7, 0, 0);
    SAYS("000000000012ABCD", "%p", 0x12abcd);
    SAYS("[abc][abc][   abc][abc   ][(null)]", "[%s][%.3s][%6s][%-6s][%s]", "abc", "abcdef", "abc", "abc", static_cast<const char*>(nullptr));
    SAYS("wide|wide|wide|nar", "%S|%ls|%ws|%hs", L"wide", L"wide", L"wide", "nar");
    SAYS("za\xc5\xbc| za\xc5\xbc|za|\xf0\x9f\x9a\x97", "%S|%5ls|%.3ls|%ls", L"za\u017c", L"za\u017c", L"za\u017c", L"\U0001F697"); // a precision counts bytes and cuts no letter
    SAYS("abcd|  x|x  |", "%c%C%lc%hc|%3c|%-3c|", 'a', 'b', 'c', 'd', 'x', 'x');
    SAYS("100%  done %y 3", "100%% %n done %y %d", &g_random, 3);
    SAYS("1.500000 3.14 1.000000e+03 0.0001 1E+20", "%f %.2f %e %g %G", 1.5, 3.14159, 1000., 0.0001, 1e20);
    SAYS("   12|12   |1.23|12   |     2.500|-1.0    |+1.2e+00", "%*d|%-*d|%.*f|%*d|%10.3f|%-8.1f|%+.1e", 5, 12, 5, 12, 2, 1.234, -5, 12, 2.5, -1., 1.25);
    CHECK(printed(kStandard | kThreeDigits, "%e|%12.2E|%g|%-10.1e|%5.1e", 1.5, -2., 1e-10, 3., 1e100) == "1.500000e+000|  -2.00E+000|1e-010|3.0e+000  |1.0e+100");
    CHECK(printed(kUsual, L"%s-%S-%hs-%d", L"w", "n", "h", 5) == u"w-n-h-5" && printed(kStandard, L"%s|%ls", "n", L"w") == u"n|w" && printed(kUsual, L"%S", "\xc5\xbc") == u"\u017c");
    const struct { uint16_t bytes, room; const void* text; } counted = {6, 8, L"abcd"}, narrow = {2, 8, "abcd"};
    SAYS("abc ab", "%wZ %Z", &counted, &narrow);

    char b[8];
    const auto vs = win<int, uint64_t, char*, uint64_t, const char*, void*, const uint64_t*>("__stdio_common_vsprintf");
    const auto safe = win<int, uint64_t, char*, uint64_t, const char*, void*, const uint64_t*>("__stdio_common_vsprintf_s");
    const auto most = win<int, uint64_t, char*, uint64_t, uint64_t, const char*, void*, const uint64_t*>("__stdio_common_vsnprintf_s");
    const uint64_t six[] = {slot("abcdef")}, three[] = {slot("abc")};
    CHECK(vs(2, b, 4, "%s", nullptr, six) == 6 && !strcmp(b, "abc"));
    memset(b, 'x', sizeof b), CHECK(vs(1, b, 3, "%s", nullptr, three) == 3 && !memcmp(b, "abcx", 4)); // exactly full: no end, as _snprintf
    CHECK(vs(1, b, 2, "%s", nullptr, three) == -1 && vs(1, nullptr, 0, "%s", nullptr, six) == 6 && vs(1, nullptr, 5, "%s", nullptr, six) == -1 && ERRNO == 22);
    CHECK(safe(0, b, 6, "%s", nullptr, six) == -1 && !b[0] && ERRNO == 34 && safe(0, b, 7, "%s", nullptr, six) == 6 && !strcmp(b, "abcdef"));
    CHECK(most(0, b, 4, ~0ull, "%s", nullptr, six) == -1 && !strcmp(b, "abc") && most(0, b, 8, 2, "%s", nullptr, six) == -1 && !strcmp(b, "ab"));
    CHECK(most(0, b, 8, 6, "%s", nullptr, three) == 3 && !strcmp(b, "abc") && most(0, b, 4, 10, "%s", nullptr, six) == -1 && !b[0]);
    for (int i = 0; i < 4000; i++) { // against the Mac's own
        static const char* const kReal[] = {"%f", "%.3e", "%g", "%+.10g", "%#.0f", "%015.4f", "%-20.7e|", "% .1f"};
        static const char* const kWhole[] = {"%d", "%+08d", "%-12x|", "%#o", "%.5u", "% 7d", "%#10X", "%012.4d"};
        const double v = ldexp(static_cast<double>(static_cast<int64_t>(g_random())), static_cast<int>(g_random() % 160) - 140);
        const int n = static_cast<int>(g_random()) >> g_random() % 32;
        char want[400];
        snprintf(want, sizeof want, kReal[i % 8], v);
        SAYS(want, kReal[i % 8], v);
        snprintf(want, sizeof want, kWhole[i % 8], n);
        SAYS(want, kWhole[i % 8], n);
    }
}

template <class C, class... A> static int scanned(uint64_t options, const C* s, const C* f, A*... a) {
    const uint64_t args[] = {reinterpret_cast<uint64_t>(a)..., 0};
    return win<int, uint64_t, const C*, uint64_t, const C*, void*, const uint64_t*>(sizeof(C) == 1 ? "__stdio_common_vsscanf" : "__stdio_common_vswscanf")(options, s, ~0ull, f, nullptr, args);
}
static void scanning() {
    int a = 0, b = 0, n = 0;
    int64_t big = 0;
    float f = 0;
    double d = 0;
    char s[16], set[16], c = 0;
    wchar_t w[16];
    CHECK(scanned(0, "  12 hello ff 1.5 2.25 abcz9 77 Q", "%d %s %x %f %lf %[a-z]%*d %n%c", &a, s, &b, &f, &d, set, &n, &c) == 7);
    CHECK(a == 12 && !strcmp(s, "hello") && b == 0xff && f == 1.5f && d == 2.25 && !strcmp(set, "abcz") && c == '7' && n == 29);
    CHECK(scanned(0, "0x10 -077 123456789012", "%i %i %I64d", &a, &b, &big) == 3 && a == 16 && b == -63 && big == 123456789012);
    CHECK(scanned(0, "", "%d", &a) == -1 && scanned(0, "x1", "%d", &a) == 0 && scanned(0, "7", "%d %d", &a, &b) == 1);
    CHECK(scanned(0, "key = value", "%7[^ =] = %7s", s, set) == 2 && !strcmp(s, "key") && !strcmp(set, "value"));
    CHECK(scanned(0, "#a1B2c3", "#%2x%2x%2x", &a, &b, &n) == 3 && a == 0xa1 && b == 0xb2 && n == 0xc3 && scanned(0, "50%", "%d%%", &a) == 1);
    CHECK(scanned(2, L"42 wide 1.5", L"%d %s %lf", &a, w, &d) == 3 && a == 42 && !memcmp(w, L"wide", 10) && d == 1.5);
    const uint64_t args[] = {slot(s), 4, slot(&a)};
    const auto safe = win<int, uint64_t, const char*, uint64_t, const char*, void*, const uint64_t*>("__stdio_common_vsscanf");
    CHECK(safe(1, "toolong 5", ~0ull, "%s %d", nullptr, args) == 0 && !s[0] && safe(1, "abc 5", ~0ull, "%s %d", nullptr, args) == 2 && !strcmp(s, "abc") && a == 5);
    CHECK(safe(0, "123456", 3, "%d", nullptr, args + 2) == 1 && a == 123); // no further than the length given
}

static void numbers() {
    char *e, t[80];
    const auto l = win<int32_t, const char*, char**, int>("strtol");
    const auto ul = win<uint32_t, const char*, char**, int>("strtoul");
    const auto ll = win<int64_t, const char*, char**, int>("strtoll");
    const auto ull = win<uint64_t, const char*, char**, int>("_strtoui64");
    CHECK(l("  -123xyz", &e, 10) == -123 && *e == 'x' && l("0x1G", &e, 16) == 1 && *e == 'G' && l("0xZ", &e, 0) == 0 && *e == 'x' && l("abc", &e, 10) == 0 && !strcmp(e, "abc"));
    ERRNO = 0, CHECK(l("99999999999", &e, 10) == INT32_MAX && !*e && ERRNO == 34 && l("-99999999999", &e, 10) == INT32_MIN && l("-2147483648", &e, 10) == INT32_MIN && ul("-1", &e, 10) == ~0u);
    CHECK(win<int32_t, const wchar_t*, wchar_t**, int>("wcstol")(L" 0x7f", nullptr, 0) == 127 && win<int, const char*>("atoi")(" 42abc") == 42 && win<int64_t, const wchar_t*>("_wtoi64")(L"-9000000000") == -9000000000);
    for (int i = 0; i < 4000; i++) {
        const int base = i % 5 == 0 ? 0 : 2 + static_cast<int>(g_random() % 35);
        const uint64_t v = g_random() >> g_random() % 64;
        char *a, *b;
        win<char*, uint64_t, char*, int>("_ui64toa")(v, t, base ? base : 10), strcat(t, i % 3 ? "" : "?!");
        if (i % 7 == 0) memmove(t + 1, t, strlen(t) + 1), t[0] = '-';
        CHECK(ll(t, &a, base) == strtoll(t, &b, base) && a == b && ull(t, &a, base) == strtoull(t, &b, base) && a == b);
        const long wide = strtol(t, nullptr, base);
        CHECK(l(t, nullptr, base) == (wide > INT32_MAX ? INT32_MAX : wide < INT32_MIN ? INT32_MIN : wide));
    }
    CHECK(!strcmp(win<char*, int, char*, int>("_itoa")(-42, t, 10), "-42") && !strcmp(win<char*, int, char*, int>("_itoa")(-1, t, 16), "ffffffff") && !strcmp(win<char*, int64_t, char*, int>("_i64toa")(INT64_MIN, t, 10), "-9223372036854775808"));
    const auto itoa_s = win<int, int, char*, uint64_t, int>("_itoa_s");
    CHECK(itoa_s(-1234, t, 5, 10) == 34 && !t[0] && itoa_s(-1234, t, 6, 10) == 0 && !strcmp(t, "-1234"));
    wchar_t* we;
    CHECK(win<double, const wchar_t*, wchar_t**>("wcstod")(L"2.5e3x", &we) == 2500 && *we == 'x' && win<float, const char*, char**>("strtof")("0.1", nullptr) == 0.1f && win<double, const char*>("atof")("-.5") == -.5);
}

static void text() {
    char b[16], t[] = "a,b,,c", *next;
    const auto copy = win<int, char*, uint64_t, const char*>("strcpy_s"), join = win<int, char*, uint64_t, const char*>("strcat_s");
    const auto copy_n = win<int, char*, uint64_t, const char*, uint64_t>("strncpy_s");
    CHECK(copy(b, 4, "abcd") == 34 && !b[0] && copy(b, 5, "abcd") == 0 && !strcmp(b, "abcd") && copy(nullptr, 5, "x") == 22 && copy(b, 5, nullptr) == 22 && !b[0]);
    CHECK(copy_n(b, 4, "abcdef", ~0ull) == 80 && !strcmp(b, "abc") && copy_n(b, 8, "abcdef", 2) == 0 && !strcmp(b, "ab") && copy_n(b, 4, "abcdef", 4) == 34 && !b[0]);
    copy(b, 16, "ab"), CHECK(join(b, 8, "cde") == 0 && !strcmp(b, "abcde") && join(b, 8, "fgh") == 34 && !b[0]);
    CHECK(!win<int, const char*, const char*>("_stricmp")("HeLLo", "hello") && !win<int, const char*, const char*, uint64_t>("_strnicmp")("abcX", "ABCy", 3) && win<int, const char*, const char*>("_stricmp")("a", "B") < 0);
    const auto token = win<char*, char*, const char*, char**>("strtok_s");
    CHECK(!strcmp(token(t, ",", &next), "a") && !strcmp(token(nullptr, ",", &next), "b") && !strcmp(token(nullptr, ",", &next), "c") && !token(nullptr, ",", &next));
    char u[] = "  x y", v[] = "a:b";
    const auto here = win<char*, char*, const char*>("strtok");
    CHECK(!strcmp(here(u, " "), "x") && !strcmp(here(nullptr, " "), "y") && !here(nullptr, " ") && !strcmp(here(v, ":"), "a") && !strcmp(here(nullptr, ":"), "b"));
    const wchar_t* const path = L"a/b/c";
    CHECK(win<uint64_t, const wchar_t*>("wcslen")(path) == 5 && win<const wchar_t*, const wchar_t*, wchar_t>("wcsrchr")(path, '/') == path + 3 && win<const wchar_t*, const wchar_t*, wchar_t>("wcschr")(path, 0) == path + 5);
    CHECK(win<const wchar_t*, const wchar_t*, const wchar_t*>("wcsstr")(path, L"b/") == path + 2 && !win<const wchar_t*, const wchar_t*, const wchar_t*>("wcsstr")(path, L"x") && !win<int, const wchar_t*, const wchar_t*>("_wcsicmp")(L"\u00c4B", L"\u00e4b"));
    CHECK(win<uint64_t, const char*, const char*>("strspn")("aabbc", "ab") == 4 && win<uint64_t, const char*, const char*>("strcspn")("key=1", "=;") == 3 && !strcmp(win<const char*, const char*, const char*>("strpbrk")("key=1", "=;"), "=1"));
    char big[] = "Mods 1";
    CHECK(!strcmp(win<char*, char*>("_strupr")(big), "MODS 1") && !strcmp(win<char*, char*>("_strrev")(big), "1 SDOM") && !win<int, char*, uint64_t>("_strlwr_s")(big, 7) && !strcmp(big, "1 sdom") && win<int, char*, uint64_t>("_strlwr_s")(big, 6) == 22);
    CHECK(win<int, const void*, const void*, uint64_t>("memcmp")("abc", "abd", 3) < 0 && win<int, void*, uint64_t, const void*, uint64_t>("memcpy_s")(b, 2, "abc", 3) == 34 && !b[0] && !win<int, void*, uint64_t, const void*, uint64_t>("memmove_s")(b, 3, "abc", 3) && !memcmp(b, "abc", 3));
    static const struct { const char* name; int (*mine)(int); } kLetters[] = {{"isalpha", isalpha}, {"isupper", isupper}, {"islower", islower}, {"isdigit", isdigit}, {"isxdigit", isxdigit}, {"isspace", isspace}, {"ispunct", ispunct},
        {"isalnum", isalnum}, {"isprint", isprint}, {"isgraph", isgraph}, {"iscntrl", iscntrl}, {"isblank", isblank}};
    for (const auto& l : kLetters)
        for (int c = -1; c < 128; c++)
            if (!win<int, int>(l.name)(c) != !(c < 0 ? 0 : l.mine(c)) || (c >= 0 && strcmp(l.name, "isgraph") && !win<int, uint16_t>((std::string("isw") + (l.name + 2)).c_str())(static_cast<uint16_t>(c)) != !l.mine(c))) failures()++, printf("%s(%d)\n", l.name, c);
    const uint16_t* const classes = win<const uint16_t*>("__pctype_func")();
    CHECK(classes['a'] == 0x182 && classes['Z'] == 0x101 && classes['7'] == 0x84 && classes[' '] == 0x48 && classes['\t'] == 0x68 && classes['!'] == 0x10 && classes[-1] == 0 && win<int, uint16_t>("iswalpha")(0x17c) && win<uint16_t, uint16_t>("towupper")(0xe4) == 0xc4);

    wchar_t w[16];
    uint64_t n;
    const auto widen = win<uint64_t, wchar_t*, const char*, uint64_t>("mbstowcs");
    const auto widen_s = win<int, uint64_t*, wchar_t*, uint64_t, const char*, uint64_t>("mbstowcs_s");
    const auto narrow_s = win<int, uint64_t*, char*, uint64_t, const wchar_t*, uint64_t>("wcstombs_s");
    CHECK(widen(w, "za\xc5\xbc", 16) == 3 && w[2] == 0x17c && !w[3] && widen(nullptr, "\xff" "a", 0) == 2 && win<uint64_t, char*, const wchar_t*, uint64_t>("wcstombs")(b, w, 16) == 4 && !strcmp(b, "za\xc5\xbc"));
    CHECK(widen_s(&n, w, 16, "abc", ~0ull) == 0 && n == 4 && widen_s(&n, w, 3, "abc", 16) == 34 && !w[0] && widen_s(&n, w, 3, "abc", ~0ull) == 80 && n == 3 && w[1] == 'b' && !w[2] && widen_s(&n, nullptr, 0, "abc", 0) == 0);
    CHECK(narrow_s(&n, b, 16, L"za\u017c", ~0ull) == 0 && n == 5 && narrow_s(&n, nullptr, 0, L"za\u017c", 0) == 0 && narrow_s(&n, b, 4, L"za\u017c", 16) == 34 && !b[0]);
    memset(b, 'x', 4), CHECK(win<int, char*, wchar_t>("wctomb")(b, 'A') == 1 && b[1] == 'x' && win<uint64_t, char*, wchar_t, uint64_t*>("wcrtomb")(b, 0xe9, nullptr) == 2 && b[2] == 'x');

    char drive[4], folder[64], name[32], end[8], whole[260];
    const auto split = win<int, const char*, char*, uint64_t, char*, uint64_t, char*, uint64_t, char*, uint64_t>("_splitpath_s");
    CHECK(!split("C:\\a.b\\c/mod.v2.asi", drive, 4, folder, 64, name, 32, end, 8) && !strcmp(drive, "C:") && !strcmp(folder, "\\a.b\\c/") && !strcmp(name, "mod.v2") && !strcmp(end, ".asi"));
    CHECK(split("file.longend", nullptr, 0, nullptr, 0, name, 32, end, 8) == 34 && !end[0] && !split("dir.x\\file", drive, 4, folder, 64, name, 32, end, 8) && !drive[0] && !strcmp(name, "file") && !end[0]);
    CHECK(!win<int, char*, uint64_t, const char*, const char*, const char*, const char*>("_makepath_s")(whole, 260, "C", "\\mods", "x", "ini") && !strcmp(whole, "C:\\mods\\x.ini"));
}

VP_MS int by_value(const void* a, const void* b) { return *static_cast<const int*>(a) - *static_cast<const int*>(b); }
VP_MS int counted(void* calls, const void* a, const void* b) { return ++*static_cast<int*>(calls), by_value(a, b); }
static void sorting() {
    for (int round = 0; round < 60; round++) {
        std::vector<int> v(g_random() % 200);
        for (int& i : v) i = static_cast<int>(g_random() % 100);
        std::vector<int> want = v;
        std::sort(want.begin(), want.end());
        win<void, void*, uint64_t, uint64_t, void*>("qsort")(v.data(), v.size(), sizeof(int), reinterpret_cast<void*>(&by_value));
        CHECK(v == want);
        for (int key = -1; key < 101; key += 7) {
            int calls = 0;
            const int* const at = win<int*, const void*, const void*, uint64_t, uint64_t, void*, void*>("bsearch_s")(&key, v.data(), v.size(), sizeof(int), reinterpret_cast<void*>(&counted), &calls);
            CHECK(std::binary_search(want.begin(), want.end(), key) ? at && *at == key : !at);
        }
    }
}

static bool near(double a, double b, double by) { return (isnan(a) && isnan(b)) || a == b || fabs(a - b) <= by * fabs(b); }
static void mathematics() {
    static const struct { const char* name; double (*mine)(double); double from, to, by; } kOne[] = {
        {"exp2", exp2, -20, 20, 1e-14}, {"erf", erf, -7, 7, 1e-14}, {"erfc", erfc, -3, 20, 1e-12}, {"tgamma", tgamma, -20, 170, 1e-12}, {"lgamma", lgamma, .1, 1e5, 1e-12}, {"rint", rint, -9, 9, 0}, {"nearbyint", rint, -9, 9, 0}, {"round", round, -9, 9, 0},
        {"floor", floor, -9, 9, 0}, {"ceil", ceil, -9, 9, 0}, {"trunc", trunc, -9, 9, 0}, {"logb", logb, -1e9, 1e9, 0}, {"sqrt", sqrt, 0, 1e9, 0}, {"cbrt", cbrt, -99, 99, 1e-14}, {"sinh", sinh, -9, 9, 1e-14}, {"log1p", log1p, -.9, 9, 1e-14}, {"tan", tan, -9, 9, 0}};
    for (const auto& f : kOne)
        for (int i = 0; i < 3000; i++) {
            const double v = f.from + (f.to - f.from) * (static_cast<double>(g_random() >> 12) / 0x1p52), got = win<double, double>(f.name)(v);
            if (!near(got, f.mine(v), f.by)) failures()++, printf("%s(%.17g) = %.17g, wanted %.17g\n", f.name, v, got, f.mine(v)), i = 3000;
        }
    for (int i = 0; i < 3000; i++) {
        const double a = ldexp(static_cast<double>(static_cast<int64_t>(g_random())), static_cast<int>(g_random() % 90) - 70), b = ldexp(static_cast<double>(static_cast<int64_t>(g_random())), static_cast<int>(g_random() % 40) - 60);
        const float x = static_cast<float>(a), y = static_cast<float>(b);
        int q = 0, p = 0, e = 0, k = 0;
        const double small = b / 2048; // fits 32 bits
        CHECK(win<double, double, double>("remainder")(a, b) == remainder(a, b) && win<double, double, double, int*>("remquo")(a, b, &q) == remquo(a, b, &p) && (q & 7) == (p & 7) && win<float, float, float>("remainderf")(x, y) == remainderf(x, y));
        CHECK(win<double, double, double>("nextafter")(a, b) == nextafter(a, b) && win<float, float, float>("nextafterf")(x, y) == nextafterf(x, y) && win<double, double, double>("fmax")(a, b) == fmax(a, b) && win<float, float, float>("fminf")(x, y) == fminf(x, y));
        CHECK(win<double, double, int*>("frexp")(a, &e) == frexp(a, &k) && e == k && win<double, double, int>("ldexp")(a, 3) == a * 8 && win<int, double>("ilogb")(a) == ilogb(a) && win<int64_t, double>("llround")(b) == llround(b) && win<int64_t, float>("llrintf")(y) == llrintf(y));
        CHECK(win<int32_t, double>("lround")(small) == lround(small) && win<double, double, double>("fmod")(a, b) == fmod(a, b) && win<float, float, float>("powf")(fabsf(y), 1.5f) == powf(fabsf(y), 1.5f) && win<float, float, float>("fdimf")(x, y) == fdimf(x, y));
    }
    const double inf = INFINITY;
    CHECK(win<int16_t, double>("_dclass")(inf) == 1 && win<int16_t, double>("_dclass")(0) == 0 && win<int16_t, double>("_dclass")(1) == -1 && win<int16_t, double>("_dclass")(1e-310) == -2 && win<int16_t, float>("_fdclass")(NAN) == 2 && win<int16_t, float>("_fdclass")(1e-40f) == -2);
    CHECK(win<int, double>("_fpclass")(-0.) == 0x20 && win<int, double, double>("_dpcomp")(1, 2) == 1 && win<int, double>("_dsign")(-1) && !win<int, double>("_dsign")(1) && win<int, double>("_finite")(1) && !win<int, double>("_finite")(inf) && win<int, double>("_isnan")(NAN));
    double whole;
    float whole_f;
    CHECK(win<double, double, double*>("modf")(-3.25, &whole) == -.25 && whole == -3 && win<float, float, float*>("modff")(3.5f, &whole_f) == .5f && whole_f == 3 && win<double, double>("tgamma")(5) == 24 && win<float, float>("sinf")(1) == sinf(1));
    struct Two { int32_t q, r; };
    struct Big { int64_t q, r; };
    const Two d = win<Two, int32_t, int32_t>("div")(-7, 2);
    const Big g = win<Big, int64_t, int64_t>("lldiv")(70000000000, 9);
    CHECK(d.q == -3 && d.r == -1 && g.q == 70000000000 / 9 && g.r == 70000000000 % 9 && win<uint32_t, uint32_t, int>("_rotl")(0x80000001, 4) == 0x18 && win<uint64_t, uint64_t, int>("_rotr64")(1, 1) == 1ull << 63 && win<uint32_t, uint32_t>("_byteswap_ulong")(0x11223344) == 0x44332211);
}

static void times() {
    struct T { int32_t f[9]; };
    const auto split = win<int, T*, const int64_t*>("_gmtime64_s");
    const auto join = win<int64_t, T*>("_mktime64");
    const auto put = win<uint64_t, char*, uint64_t, const char*, const T*>("strftime");
    constexpr char kAll[] = "%a %A %b %B %c|%C %d %D %e %F %g %G %h %H %I %j %m %M %p %r %R %S %T %u %U %V %w %W|%x %X %y %Y %%";
    for (int i = 0; i < 4000; i++) {
        const int64_t t = static_cast<int64_t>(g_random() % 12000000000ull) - 2000000000; // 1906 to 2286
        const time_t m = t;
        tm want;
        T got;
        gmtime_r(&m, &want), split(&got, &t);
        const int32_t fields[9] = {want.tm_sec, want.tm_min, want.tm_hour, want.tm_mday, want.tm_mon, want.tm_year, want.tm_wday, want.tm_yday, 0};
        CHECK(!memcmp(got.f, fields, sizeof fields));
        char a[400], b[400];
        CHECK(put(a, sizeof a, kAll, &got) == strftime(b, sizeof b, kAll, &want) && !strcmp(a, b));
        got.f[3] += static_cast<int>(g_random() % 90) - 45, got.f[4] += static_cast<int>(g_random() % 30) - 15, got.f[1] -= 500; // fields out of order are put right
        want.tm_mday = got.f[3], want.tm_mon = got.f[4], want.tm_min = got.f[1];
        CHECK(join(&got) == timegm(&want) && got.f[3] == want.tm_mday && got.f[4] == want.tm_mon && got.f[1] == want.tm_min && got.f[7] == want.tm_yday);
    }
    T day = {{9, 5, 17, 28, 11, 126, 1, 361, 0}};
    char out[64];
    CHECK(put(out, sizeof out, "%#d.%#m. %#H:%M", &day) == 12 && !strcmp(out, "28.12. 17:05"));
    CHECK(put(out, sizeof out, "%#I:%M %p", &day) == 7 && !strcmp(out, "5:05 PM") && put(out, 5, "%H:%M", &day) == 0 && !out[0] && ERRNO == 34);
    day.f[4] = 12, CHECK(put(out, sizeof out, "%b", &day) == 0 && !out[0]), day.f[4] = 11;
    CHECK(!strcmp(win<const char*, const T*>("asctime")(&day), "Mon Dec 28 17:05:09 2026\n") && !win<int, char*, uint64_t, const T*>("asctime_s")(out, 26, &day) && win<int, char*, uint64_t, const T*>("asctime_s")(out, 25, &day) == 34);
    wchar_t w[64];
    CHECK(win<uint64_t, wchar_t*, uint64_t, const wchar_t*, const T*>("wcsftime")(w, 64, L"[%H:%M:%S]", &day) == 10 && !memcmp(w, L"[17:05:09]", 22));
    const int64_t now = win<int64_t, int64_t*>("_time64")(nullptr);
    CHECK(now - time(nullptr) <= 1 && win<const T*, const int64_t*>("_localtime64")(&now)->f[5] == static_cast<int>((now / 31556952) + 70) && win<int32_t>("clock")() >= 0);
}

static int g_begun;
VP_MS uint32_t with_end(void* p) { return *static_cast<int*>(p) = 7, 0; }
static void heap_and_start() {
    const auto take = win<void*, uint64_t>("malloc");
    const auto give = win<void, void*>("free");
    const auto aligned = win<void*, uint64_t, uint64_t>("_aligned_malloc");
    const auto again = win<void*, void*, uint64_t, uint64_t>("_aligned_realloc");
    uint8_t* p = static_cast<uint8_t*>(aligned(100, 64));
    CHECK(p && reinterpret_cast<uint64_t>(p) % 64 == 0 && win<uint64_t, void*, uint64_t, uint64_t>("_aligned_msize")(p, 64, 0) == 100 && !aligned(8, 3));
    memset(p, 7, 100), p = static_cast<uint8_t*>(again(p, 300, 64)), CHECK(p && reinterpret_cast<uint64_t>(p) % 64 == 0 && p[99] == 7), win<void, void*>("_aligned_free")(p);
    uint8_t* const z = static_cast<uint8_t*>(win<void*, void*, uint64_t, uint64_t>("_recalloc")(take(4), 4, 8));
    CHECK(z && !z[4] && !z[31] && win<uint64_t, void*>("_msize")(z) == 32), give(z);
    CHECK(!win<void*, uint64_t, uint64_t>("calloc")(1ull << 62, 8) && ERRNO == 12 && !take(~0ull));
    // one heap: either side frees the other's blocks
    const auto theirs = win<void*, void*, uint32_t, uint64_t>("HeapAlloc");
    void* const h = theirs(nullptr, 8, 40);
    CHECK(win<uint64_t, void*>("_msize")(h) == 40), give(h), win<int, void*, uint32_t, void*>("HeapFree")(nullptr, 0, take(40)), give(nullptr);
    char* const twin = win<char*, const char*>("_strdup")("abc");
    CHECK(!strcmp(twin, "abc")), give(twin);
    uint32_t r[2];
    CHECK(!win<int, uint32_t*>("rand_s")(&r[0]) && !win<int, uint32_t*>("rand_s")(&r[1]) && r[0] != r[1] && (win<void, uint32_t>("srand")(1), win<int>("rand")()) == 41 && win<int>("rand")() == 18467);
    CHECK(!strcmp(win<char***>("__p___argv")()[0][0], "game.exe") && *win<int*>("__p___argc")() == 1 && *win<char**>("_get_initial_narrow_environment")() && !win<char*, const char*>("getenv")("NONE"));
    char* copy = twin;
    uint64_t n = 5;
    CHECK(!win<int, char**, uint64_t*, const char*>("_dupenv_s")(&copy, &n, "NONE") && !copy && !n && !strcmp(win<const char*, int>("strerror")(2), "No such file or directory") && !strcmp(*win<const char**>("localeconv")(), "."));
    CHECK(win<uint64_t, void*, uint32_t, MsFn<uint32_t, void*>, void*, uint32_t, uint32_t*>("_beginthreadex")(nullptr, 0, &with_end, &g_begun, 0, nullptr) == 0 && ERRNO == 11); // the test has no threads
}

static void streams() {
    const auto open = win<Stream*, const char*, const char*>("fopen");
    const auto close = win<int, Stream*>("fclose");
    const auto print = win<int, uint64_t, Stream*, const char*, void*, const uint64_t*>("__stdio_common_vfprintf");
    const auto line = win<char*, char*, int, Stream*>("fgets");
    const auto read = win<uint64_t, void*, uint64_t, uint64_t, Stream*>("fread");
    const auto write = win<uint64_t, const void*, uint64_t, uint64_t, Stream*>("fwrite");
    const auto seek = win<int, Stream*, int64_t, int>("_fseeki64");
    const auto tell = win<int64_t, Stream*>("_ftelli64");
    const auto get = win<int, Stream*>("fgetc");
    const auto unget = win<int, int, Stream*>("ungetc");
    const auto content = [](const char* path) { const VfsFile* const f = vfs_find(path); return f ? std::string(f->data, f->size) : std::string("(none)"); };
    char b[64];
    const uint64_t args[] = {slot("log"), slot(5)};
    // text mode: \r\n in the file, \n in the program; everything is in the file at once
    Stream* f = open(HOME "\\mods\\a.log", "w");
    CHECK(f && print(4, f, "%s %d\nsecond\n", nullptr, args) == 13 && content("mods/a.log") == "log 5\r\nsecond\r\n" && !close(f));
    f = open("mods/a.log", "a+"), CHECK(f && win<int, const char*, Stream*>("fputs")("third", f) == 0 && content("mods/a.log") == "log 5\r\nsecond\r\nthird");
    CHECK(!seek(f, 0, 0) && !strcmp(line(b, 64, f), "log 5\n") && tell(f) == 7 && get(f) == 's' && unget('S', f) == 'S' && tell(f) == 7 && !strcmp(line(b, 4, f), "Sec") && !strcmp(line(b, 64, f), "ond\n"));
    CHECK(win<int, int, Stream*>("fputc")('!', f) == '!' && content("mods/a.log") == "log 5\r\nsecond\r\nthird!" && !seek(f, -6, 2) && !strcmp(line(b, 64, f), "third!") && !win<int, Stream*>("feof")(f) == false && !line(b, 64, f) && get(f) == -1);
    win<void, Stream*>("rewind")(f), CHECK(!win<int, Stream*>("feof")(f) && get(f) == 'l'), close(f);
    // binary mode, larger than the read ahead, with writes between the reads
    std::string big(10000, '\0');
    for (size_t i = 0; i < big.size(); i++) big[i] = static_cast<char>(i * 7);
    f = open("mods\\b.bin", "wb+"), CHECK(f && write(big.data(), 10, 1000, f) == 1000 && !seek(f, 5, 0) && read(b, 1, 3, f) == 3 && !memcmp(b, big.data() + 5, 3) && write("XY", 1, 2, f) == 2 && read(b, 1, 1, f) == 1 && b[0] == big[10]);
    big[8] = 'X', big[9] = 'Y';
    std::string back(10001, '\0');
    CHECK(!seek(f, 0, 0) && read(&back[0], 1, 10001, f) == 10000 && !back.compare(0, 10000, big) && win<int, Stream*>("feof")(f) && content("mods/b.bin") == big);
    char ***base, ***next;
    int32_t* left;
    CHECK(!win<int, Stream*, char****, char****, int32_t**>("_get_stream_buffer_pointers")(f, &base, &next, &left) && !*next && !*left && !close(f));
    CHECK(!open("mods\\none.txt", "r") && ERRNO == 2 && !open("C:\\Windows\\x", "w") && !open("mods/a.log", "q") && ERRNO == 22 && !open("mods/a.log", "wx"));
    Stream* s = nullptr;
    CHECK(win<int, Stream**, const char*, const char*>("fopen_s")(&s, "mods\\none.txt", "r") == 2 && !s && win<int, Stream**, const char*, const char*>("fopen_s")(&s, "mods\\a.log", "r") == 0 && s);
    int a = 0;
    const uint64_t into[] = {slot(b), slot(&a)};
    CHECK(win<int, uint64_t, Stream*, const char*, void*, const uint64_t*>("__stdio_common_vfscanf")(0, s, "%s %d", nullptr, into) == 2 && !strcmp(b, "log") && a == 5 && tell(s) == 5 && !close(s));
    // wide text is UTF-8 in the file; a byte order mark is passed over when asked for
    const auto wide_open = win<Stream*, const wchar_t*, const wchar_t*>("_wfopen");
    wchar_t w[32];
    f = wide_open(L"mods\\w.txt", L"wb"), CHECK(write("\xef\xbb\xbf", 1, 3, f) == 3 && win<int, const wchar_t*, Stream*>("fputws")(L"za\u017c\n", f) == 0 && win<uint16_t, uint16_t, Stream*>("fputwc")(0xe9, f) == 0xe9), close(f);
    CHECK(content("mods/w.txt") == "\xef\xbb\xbfza\xc5\xbc\n\xc3\xa9");
    f = wide_open(L"mods\\w.txt", L"rt, ccs=UTF-8"), CHECK(win<wchar_t*, wchar_t*, int, Stream*>("fgetws")(w, 32, f) && !memcmp(w, L"za\u017c\n", 10) && win<uint16_t, Stream*>("fgetwc")(f) == 0xe9 && win<uint16_t, Stream*>("fgetwc")(f) == 0xffff), close(f);

    // the console is the log, line by line
    Stream* const out = win<Stream*, uint32_t>("__acrt_iob_func")(1);
    said().clear();
    print(4, out, "%s %d", nullptr, args), CHECK(said().empty()), print(4, out, " more\r\nnext\n", nullptr, args);
    CHECK(said().size() == 2 && said()[0] == "says: log 5 more" && said()[1] == "says: next");
    win<int, const char*>("puts")("put"), win<int, const wchar_t*>("_putws")(L"wide \u017c"), CHECK(was_said("says: put") && was_said("says: wide \xc5\xbc"));
    win<int, int>("putchar")('.'), CHECK(!was_said("says: .")), win<int, Stream*>("fflush")(nullptr), CHECK(was_said("says: ."));
    CHECK(win<Stream*, const char*, const char*, Stream*>("freopen")("CONOUT$", "w", out) == out && win<int, Stream*>("_fileno")(out) == 1 && open("CONOUT$", "w") == out);
    CHECK(win<int, Stream**, const char*, const char*, Stream*>("freopen_s")(&s, "mods\\out.txt", "w", out) == 0 && s == out && print(4, out, "to the file\n", nullptr, args) == 12 && content("mods/out.txt") == "to the file\r\n");
    said().clear(), win<Stream*, const char*, const char*, Stream*>("freopen")("CONOUT$", "w", out), print(4, out, "to the log\n", nullptr, args), CHECK(was_said("says: to the log"));
    said().clear(), win<Stream*, const char*, const char*, Stream*>("freopen")("NUL", "w", out), print(4, out, "nowhere\n", nullptr, args), CHECK(said().empty() && get(out) == -1);
    win<Stream*, const char*, const char*, Stream*>("freopen")("CONOUT$", "w", out);
}

static void files() {
    int fd = -1;
    char b[32];
    CHECK(!win<int, int*, const char*, int, int, int>("_sopen_s")(&fd, "mods\\n.txt", 0x100 | 0x200 | 2 | 0x8000, 0x40, 0x180) && fd > 2 && win<int, int, const void*, uint32_t>("_write")(fd, "one\ntwo", 7) == 7);
    CHECK(win<int64_t, int, int64_t, int>("_lseeki64")(fd, 4, 0) == 4 && win<int, int, void*, uint32_t>("_read")(fd, b, 32) == 3 && !memcmp(b, "two", 3) && win<int64_t, int>("_filelengthi64")(fd) == 7 && win<int64_t, int>("_telli64")(fd) == 7);
    CHECK(!win<int, int, int64_t>("_chsize_s")(fd, 3) && vfs_find("mods/n.txt")->size == 3 && win<int, int, int>("_setmode")(fd, 0x4000) == 0x8000 && !win<int, int>("_close")(fd) && win<int, int>("_close")(fd) == -1 && ERRNO == 9);
    struct { uint32_t device; uint16_t node, mode; int16_t links, user, group, pad; uint32_t real; int32_t pad2; int64_t size, read, written, made; } s;
    static_assert(sizeof s == 56, "struct _stat64");
    CHECK(!win<int, const char*, void*>("_stat64")("mods\\n.txt", &s) && s.size == 3 && s.mode == 0x81b6 && s.written - time(nullptr) <= 1 && time(nullptr) - s.written <= 2 && !win<int, const wchar_t*, void*>("_wstat64")(L"mods", &s) && s.mode == 0x41ff);
    CHECK(win<int, const char*, void*>("_stat64")("mods\\none", &s) == -1 && ERRNO == 2 && !win<int, const char*, int>("_access")("mods\\n.txt", 0) && win<int, const char*, int>("_access_s")("mods\\none", 4) == 2);
    CHECK(!win<int, const char*>("_mkdir")("mods\\sub") && win<int, const char*>("_mkdir")("mods\\sub") == -1 && ERRNO == 17 && !win<int, const char*, const char*>("rename")("mods\\n.txt", "mods\\sub\\m.txt") && win<int, const char*>("_rmdir")("mods\\sub") == -1 && ERRNO == 41);
    struct { uint32_t attributes; int64_t made, read, written, size; char name[260]; } f;
    static_assert(sizeof f == 304, "struct __finddata64_t");
    const int64_t h = win<int64_t, const char*, void*>("_findfirst64")("mods\\sub\\*", &f);
    CHECK(h != -1 && !strcmp(f.name, ".") && f.attributes == 0x10 && !win<int, int64_t, void*>("_findnext64")(h, &f) && !strcmp(f.name, "..") && !win<int, int64_t, void*>("_findnext64")(h, &f));
    CHECK(!strcmp(f.name, "m.txt") && f.size == 3 && win<int, int64_t, void*>("_findnext64")(h, &f) == -1 && ERRNO == 2 && !win<int, int64_t>("_findclose")(h) && win<int64_t, const char*, void*>("_findfirst64")("mods\\sub\\*.ini", &f) == -1);
    CHECK(!win<int, const char*>("remove")("mods\\sub\\m.txt") && win<int, const char*>("remove")("mods\\sub\\m.txt") == -1 && ERRNO == 2 && !win<int, const char*>("_rmdir")("mods\\sub"));
    char full[64], *own = win<char*, char*, int>("_getcwd")(nullptr, 0);
    CHECK(!strcmp(own, HOME) && !strcmp(win<char*, char*, const char*, uint64_t>("_fullpath")(full, "mods\\..\\x.ini", 64), HOME "\\x.ini") && !win<char*, char*, const char*, uint64_t>("_fullpath")(full, "mods\\x.ini", 5) && ERRNO == 34);
    win<void, void*>("free")(own);
    CHECK(!win<int, const char*>("_chdir")(HOME) && win<int, const char*>("_chdir")("mods") == -1);
}

static void vcruntime() {
    struct Type { char* shown; char name[40]; };
    static Type types[] = {{nullptr, ".?AVFoo@@"}, {nullptr, ".?AUBar@inner@outer@@"}, {nullptr, ".?AW4Kind@menu@@"}, {nullptr, ".H"}, {nullptr, "._N"}, {nullptr, ".?AV?$vector@H@std@@"}, {nullptr, ".PEAD"}};
    static const char* const kShown[] = {"class Foo", "struct outer::inner::Bar", "enum menu::Kind", "int", "bool", "class std::vector<int>", "char * __ptr64"};
    const auto name = win<const char*, Type*, void*>("__std_type_info_name");
    for (size_t i = 0; i < sizeof types / sizeof *types; i++) CHECK(!strcmp(name(&types[i], nullptr), kShown[i]) && name(&types[i], nullptr) == types[i].shown);
    Type twin = {nullptr, ".?AVFoo@@"};
    const auto compare = win<int, const Type*, const Type*>("__std_type_info_compare");
    const auto hash = win<uint64_t, const Type*>("__std_type_info_hash");
    CHECK(!compare(&types[0], &twin) && compare(&types[0], &types[1]) && hash(&twin) == hash(&types[0]) && hash(&twin) != hash(&types[1]));
    struct Text { const char* what; bool owned; } a = {"why", true}, b = {}, c = {"fixed", false};
    const auto copy = win<void, const Text*, Text*>("__std_exception_copy");
    const auto end = win<void, Text*>("__std_exception_destroy");
    copy(&a, &b), CHECK(b.owned && b.what != a.what && !strcmp(b.what, "why")), end(&b), CHECK(!b.what && !b.owned), copy(&c, &b), CHECK(b.what == c.what && !b.owned), end(&b);
    CHECK(!*win<int*>("__processing_throw")() && !win<int>("__uncaught_exceptions")());
    const struct { const char *raw, *shown; } kNames[] = { // as undname.exe writes them
        {".?AV?$map@V?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@PEAHU?$less@V?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@@2@@std@@",
         "class std::map<class std::basic_string<char,struct std::char_traits<char>,class std::allocator<char> >,int * __ptr64,struct std::less<class std::basic_string<char,struct std::char_traits<char>,class std::allocator<char> > > >"},
        {".$$A6AHHPEBD@Z", "int __cdecl(int,char const * __ptr64)"}, {".P6AHN@Z", "int (__cdecl*)(double)"}, {".$$BY04H", "int [5]"}, {".PEQFoo@@H", "int Foo::* __ptr64"}, {".?AV<lambda_1>@?1??run@app@@YAXXZ@", "class `void __cdecl app::run(void)'::`2'::<lambda_1>"}, {".?AU?$N@$0A@$0?4@ns@@", "struct ns::N<0,-5>"}, {".nonsense", ".nonsense"},
        {"?what@exception@std@@UEBAPEBDXZ", "public: virtual char const * __ptr64 __cdecl std::exception::what(void)const __ptr64"}, {"??0Foo@@QEAA@AEBV0@@Z", "public: __cdecl Foo::Foo(class Foo const & __ptr64) __ptr64"}, {"??_7Foo@@6B@", "const Foo::`vftable'"},
        {"?g_all@menu@@3PEAV?$vector@H@std@@EA", "class std::vector<int> * __ptr64 menu::g_all"}, {"??BFoo@@QEBA_NXZ", "public: __cdecl Foo::operator bool(void)const __ptr64"}, {"not a name", "not a name"}};
    char out[400];
    for (const auto& k : kNames) {
        Type* const t = static_cast<Type*>(calloc(1, 600));
        strcpy(t->name, k.raw);
        const char* const got = k.raw[0] == '.' ? name(t, nullptr) : win<char*, char*, const char*, int, void*, void*, uint16_t>("__unDName")(out, k.raw, 400, nullptr, nullptr, 0);
        if (strcmp(got, k.shown)) failures()++, printf("%s\n  is    %s\n  wanted %s\n", k.raw, got, k.shown);
    }
    CHECK(win<uint32_t, const char*, char*, uint32_t, uint32_t>("UnDecorateSymbolName")("?what@exception@std@@UEBAPEBDXZ", out, 400, 0x1000) == 20 && !strcmp(out, "std::exception::what"));
    CHECK(!win<void*, void*>("_set_se_translator")(&out) && win<void*, void*>("?_set_se_translator@@YAP6AXIPEAU_EXCEPTION_POINTERS@@@ZP6AXI0@Z@Z")(nullptr) == &out);
}
static void msvcrt() {
    char b[64];
    wchar_t w[64];
    int n = 0;
    double d = 0;
    const auto print = reinterpret_cast<int(VP_MS*)(char*, const char*, ...)>(find_windows("sprintf"));
    const auto print_n = reinterpret_cast<int(VP_MS*)(char*, uint64_t, const char*, ...)>(find_windows("_snprintf"));
    const auto print_wide = reinterpret_cast<int(VP_MS*)(wchar_t*, uint64_t, const wchar_t*, ...)>(find_windows("_snwprintf"));
    const auto scan = reinterpret_cast<int(VP_MS*)(const char*, const char*, ...)>(find_windows("sscanf"));
    CHECK(print(b, "%d %s %.2f %e %I64d %c", -5, "five", 5.5, 5e7, 1ll << 40, 'x') == 42 && !strcmp(b, "-5 five 5.50 5.000000e+007 1099511627776 x"));
    CHECK(print_n(b, 3, "%s", "abcd") == -1 && !memcmp(b, "abcfi", 3) && print_n(b, 64, "%s", "abcd") == 4 && print_wide(w, 64, L"%s=%S", L"key", "v") == 5 && !memcmp(w, L"key=v", 12));
    CHECK(scan("7 2.5 word", "%d %lf %s", &n, &d, b) == 3 && n == 7 && d == 2.5 && !strcmp(b, "word") && reinterpret_cast<int(VP_MS*)(const char*, ...)>(find_windows("_scprintf"))("%05d", 1) == 5);
    const uint64_t args[] = {slot(3), slot("x")};
    CHECK(win<int, char*, uint64_t, const char*, const uint64_t*>("_vsnprintf")(b, 64, "%d%s", args) == 2 && !strcmp(b, "3x") && win<int, const char*, const uint64_t*>("_vscprintf")("%d%s", args) == 2);
    char* const out = static_cast<char*>(find_windows("_iob")) + 48; // stdout, as the old headers find it
    said().clear(), reinterpret_cast<int(VP_MS*)(void*, const char*, ...)>(find_windows("fprintf"))(out, "%s %d\n", "old", 1), reinterpret_cast<int(VP_MS*)(const char*, ...)>(find_windows("printf"))("new\n");
    CHECK(was_said("says: old 1") && was_said("says: new") && *static_cast<int*>(find_windows("__argc")) == 1 && !strcmp(**static_cast<char***>(find_windows("__argv")), "game.exe") && (*static_cast<const uint16_t**>(find_windows("_pctype")))['a'] == 0x182);
    int count = 0;
    char **list = nullptr, **vars = nullptr;
    CHECK(!win<int, int*, char***, char***, int, void*>("__getmainargs")(&count, &list, &vars, 0, nullptr) && count == 1 && !strcmp(list[0], "game.exe") && *vars);
    // the forms with a locale, for the console, cut to fit, with a count
    void* const none = nullptr;
    CHECK(reinterpret_cast<int(VP_MS*)(char*, const char*, void*, ...)>(find_windows("_sprintf_l"))(b, "%d-%s", none, 5, "x") == 3 && !strcmp(b, "5-x") && reinterpret_cast<int(VP_MS*)(char*, uint64_t, const char*, void*, ...)>(find_windows("_snprintf_c_l"))(b, 4, "%d", none, 12345) == -1 && !strcmp(b, "123"));
    CHECK(win<int, wchar_t*, uint64_t, const wchar_t*, void*, const uint64_t*>("_vswprintf_s_l")(w, 64, L"%d%S", nullptr, args) == 2 && w[1] == 'x' && reinterpret_cast<int(VP_MS*)(const char*, uint64_t, const char*, ...)>(find_windows("_snscanf"))("12345", 3, "%d", &n) == 1 && n == 123);
    CHECK(reinterpret_cast<int(VP_MS*)(const char*, ...)>(find_windows("_cprintf"))("con %d\n", 7) == 6 && was_said("says: con 7") && !win<uint32_t, uint32_t>("_set_output_format")(1) && print(b, "%e", 5e7) == 12 && win<uint32_t, uint32_t>("_set_output_format")(0) == 1);
    int build = 0;
    CHECK(!win<int, int*>("_get_osver")(&build) && build > 10000 && *static_cast<int*>(find_windows("_winmajor")) == 10 && !strcmp(static_cast<const char**>(find_windows("_sys_errlist"))[13], "Permission denied") && find_windows("?terminate@@YAXXZ") == find_windows("terminate"));
}

// The one way in from Windows code keeps what that code counts on, and brings fourteen arguments across.
static int64_t sum(int64_t a, int b, uint32_t c, void* d, int64_t e, int64_t f, int64_t g, int64_t h, int64_t i, int64_t j, int64_t k, int64_t l, int64_t m, int64_t n) {
    __asm__("pxor %%xmm6, %%xmm6\n\tpxor %%xmm7, %%xmm7\n\tpxor %%xmm8, %%xmm8\n\tpxor %%xmm9, %%xmm9\n\tpxor %%xmm10, %%xmm10\n\tpxor %%xmm11, %%xmm11\n\tpxor %%xmm12, %%xmm12\n\tpxor %%xmm13, %%xmm13\n\tpxor %%xmm14, %%xmm14\n\tpxor %%xmm15, %%xmm15" ::: "xmm6", "xmm7", "xmm8", "xmm9", "xmm10", "xmm11", "xmm12", "xmm13", "xmm14", "xmm15");
    int64_t v = a;
    for (const int64_t x : {int64_t{b}, int64_t{c}, reinterpret_cast<int64_t>(d), e, f, g, h, i, j, k, l, m, n}) v = v * 3 + x;
    return v;
}
static int64_t few(int64_t a, int64_t b, int64_t c, int64_t d, int64_t e, int64_t f) { return sum(a, static_cast<int>(b), static_cast<uint32_t>(c), reinterpret_cast<void*>(d), e, f, 0, 0, 0, 0, 0, 0, 0, 0); }
static double reals(double a, double b, double c, double d) { return a + 2 * b + 4 * c + 8 * d + static_cast<double>(sum(0, 0, 0, nullptr, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)); }
static void way_in() {
    void* volatile const rows[] = {reinterpret_cast<void*>(&Ms<&sum>::call), reinterpret_cast<void*>(&Ms<&few>::call), reinterpret_cast<void*>(&Ms<&reals>::call)}; // as from a table: the compiler must not look through
    const auto many = reinterpret_cast<MsFn<int64_t, int64_t, int, uint32_t, void*, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t>>(rows[0]);
    const auto six = reinterpret_cast<MsFn<int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t>>(rows[1]);
    const auto four = reinterpret_cast<MsFn<double, double, double, double, double>>(rows[2]);
    void* const p = reinterpret_cast<void*>(4ull);
    alignas(16) uint64_t in[20], out[20];
    for (int i = 0; i < 20; i++) in[i] = g_random();
    uint64_t di = 0x1111, si = 0x2222, answer;
    __asm__("movaps (%[in]), %%xmm6\n\tmovaps 16(%[in]), %%xmm7\n\tmovaps 32(%[in]), %%xmm8\n\tmovaps 48(%[in]), %%xmm9\n\tmovaps 64(%[in]), %%xmm10\n\tmovaps 80(%[in]), %%xmm11\n\tmovaps 96(%[in]), %%xmm12\n\tmovaps 112(%[in]), %%xmm13\n\tmovaps 128(%[in]), %%xmm14\n\tmovaps 144(%[in]), %%xmm15\n\t"
            "movq %%rsp, %%r12\n\tsubq $0x100, %%rsp\n\tandq $-16, %%rsp\n\tmovq $5, 0x20(%%rsp)\n\tmovq $6, 0x28(%%rsp)\n\tmovl $1, %%ecx\n\tmovl $2, %%edx\n\tmovl $3, %%r8d\n\tmovl $4, %%r9d\n\tcallq *%[fn]\n\tmovq %%r12, %%rsp\n\t"
            "movaps %%xmm6, (%[out])\n\tmovaps %%xmm7, 16(%[out])\n\tmovaps %%xmm8, 32(%[out])\n\tmovaps %%xmm9, 48(%[out])\n\tmovaps %%xmm10, 64(%[out])\n\tmovaps %%xmm11, 80(%[out])\n\tmovaps %%xmm12, 96(%[out])\n\tmovaps %%xmm13, 112(%[out])\n\tmovaps %%xmm14, 128(%[out])\n\tmovaps %%xmm15, 144(%[out])"
            : "+D"(di), "+S"(si), "=a"(answer) : [in] "b"(in), [out] "r"(static_cast<uint64_t*>(out)), [fn] "r"(six)
            : "rcx", "rdx", "r8", "r9", "r10", "r11", "r12", "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7", "xmm8", "xmm9", "xmm10", "xmm11", "xmm12", "xmm13", "xmm14", "xmm15", "memory", "cc");
    CHECK(!memcmp(in, out, sizeof in) && di == 0x1111 && si == 0x2222 && answer == static_cast<uint64_t>(few(1, 2, 3, 4, 5, 6)));
    CHECK(many(1, 2, 3, p, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14) == sum(1, 2, 3, p, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14) && four(1, 2, 3, 4) == 49);
}

// ---- the rarer half
static int g_ran;
template <int kDigit> VP_MS void at_end() { g_ran = g_ran * 10 + kDigit; }
static void ends_and_handlers() {
    using Fn = MsFn<void>;
    struct Table { Fn *first, *last, *end; } t = {};
    CHECK(!win<int, Table*>("_initialize_onexit_table")(&t) && !win<int, Table*, Fn>("_register_onexit_function")(&t, &at_end<1>) && !win<int, Table*, Fn>("_register_onexit_function")(&t, &at_end<2>) && !win<int, Table*>("_initialize_onexit_table")(&t));
    for (int i = 0; i < 40; i++) win<int, Table*, Fn>("_register_onexit_function")(&t, nullptr);
    CHECK(!win<int, Table*>("_execute_onexit_table")(&t) && g_ran == 21 && !t.first && !t.last);
    CHECK(!win<int, Fn>("_crt_atexit")(&at_end<3>) && win<Fn, Fn>("_onexit")(&at_end<4>) == &at_end<4> && (win<void>("_cexit")(), g_ran == 2143) && (win<void>("_cexit")(), g_ran == 2143));
    using Handler = MsFn<void, int>;
    static int s_signal;
    const Handler mine = [](int n) VP_MS { s_signal = n; };
    const auto set = win<Handler, int, Handler>("signal");
    CHECK(!set(15, mine) && set(15, mine) == mine && !win<int, int>("raise")(15) && s_signal == 15 && !set(15, reinterpret_cast<Handler>(1ull)) && !win<int, int>("raise")(15) && set(99, mine) == reinterpret_cast<Handler>(~0ull) && ERRNO == 22 && !set(22, mine) && set(6, nullptr) == mine);
    using Complain = MsFn<void, const wchar_t*, const wchar_t*, const wchar_t*, uint32_t, uint64_t>;
    static int s_complaints;
    const Complain says = [](const wchar_t*, const wchar_t*, const wchar_t*, uint32_t, uint64_t) VP_MS { s_complaints++; };
    CHECK(!win<Complain, Complain>("_set_invalid_parameter_handler")(says) && win<int, char*, uint64_t, const char*>("strcpy_s")(nullptr, 5, "x") == 22 && s_complaints == 1 && (win<void>("_invalid_parameter_noinfo")(), s_complaints == 2));
    CHECK(win<Complain, Complain>("_set_invalid_parameter_handler")(nullptr) == says);
    static int s_asked;
    const MsFn<int, uint64_t> more = [](uint64_t) VP_MS { return ++s_asked < 3 ? 1 : 0; };
    win<void*, MsFn<int, uint64_t>>("_set_new_handler")(more);
    CHECK(!win<int, int>("_set_new_mode")(1) && !win<void*, uint64_t>("malloc")(1ull << 62) && s_asked == 3 && win<int, int>("_set_new_mode")(0) == 1 && !win<int, uint64_t>("_callnewh")(1) && win<void*, MsFn<int, uint64_t>>("_set_new_handler")(nullptr) == reinterpret_cast<void*>(more));
}
static void locales() {
    const auto set = win<char*, int, const char*>("setlocale");
    struct Conv { char *point, *comma, *groups; } *conv;
    CHECK(!strcmp(set(0, nullptr), "C") && !set(0, "Klingon") && !strcmp(set(0, nullptr), "C") && !strcmp(set(0, ".UTF8"), "English_United States.utf8") && !strcmp(set(4, "C"), "C"));
    CHECK(!strcmp(set(0, nullptr), "LC_COLLATE=English_United States.utf8;LC_CTYPE=English_United States.utf8;LC_MONETARY=English_United States.utf8;LC_NUMERIC=C;LC_TIME=English_United States.utf8"));
    const std::string all = set(0, nullptr);
    conv = win<Conv*>("localeconv")();
    CHECK(!strcmp(conv->comma, "") && !strcmp(set(4, "en-US"), "en-US") && !strcmp(win<Conv*>("localeconv")()->comma, ",") && set(0, all.c_str()) == set(0, nullptr) && !strcmp(set(0, "C"), "C"));
    const wchar_t* const w = win<wchar_t*, int, const wchar_t*>("_wsetlocale")(1, L"en-US");
    CHECK(w && w[0] == 'e' && w[4] == 'S' && win<wchar_t**>("___lc_locale_name_func")()[1][1] == 'n' && set(0, "C") && !win<wchar_t**>("___lc_locale_name_func")()[1]);
    CHECK(win<void*, int, const char*>("_create_locale")(0, "C") && !win<void*, int, const char*>("_create_locale")(0, "xx") && win<int, const char*, void*>("_atoi_l")("42", nullptr) == 42 && win<double, const char*, char**, void*>("_strtod_l")("1.5", nullptr, nullptr) == 1.5);
}
static void pieces() {
    char16_t u;
    Pieces st = {};
    const auto read = win<size_t, char16_t*, const char*, size_t, void*>("mbrtowc");
    CHECK(read(&u, "\xc5\xbc", 1, &st) == ~size_t{1} && read(&u, "\xbc!", 2, &st) == 1 && u == 0x17c && read(&u, "a", 1, &st) == 1 && u == 'a' && !read(&u, "", 1, &st));
    CHECK(read(&u, "\U0001F697", 4, &st) == 4 && u == 0xd83d && read(&u, "x", 1, &st) == ~size_t{2} && u == 0xde97 && read(&u, "\xc5x", 2, &st) == ~size_t{0} && ERRNO == 42 && read(&u, "\xffx", 2, &st) == 1 && u == 0xff);
    char32_t c;
    CHECK(win<size_t, char32_t*, const char*, size_t, void*>("mbrtoc32")(&c, "\U0001F697", 4, &st) == 4 && c == 0x1f697 && win<size_t, const char*, size_t, void*>("mbrlen")("\xe2\x82\xac", 3, &st) == 3);
    char b[8] = {};
    const auto write = win<size_t, char*, char16_t, void*>("c16rtomb");
    CHECK(!write(b, 0xd83d, &st) && write(b, 0xde97, &st) == 4 && !memcmp(b, "\U0001F697", 4) && write(b, 0xde97, &st) == ~size_t{0} && win<size_t, char*, char32_t, void*>("c32rtomb")(b, 0x20ac, &st) == 3 && win<size_t, char*, char32_t, void*>("c32rtomb")(b, 0xd800, &st) == ~size_t{0});
    const char* s = "a\xc5\xbc\U0001F697";
    const char* from = s;
    wchar_t w[8];
    CHECK(win<size_t, wchar_t*, const char**, size_t, void*>("mbsrtowcs")(w, &from, 3, nullptr) == 3 && from == s + 7 && w[1] == 0x17c && w[2] == 0xd83d && win<size_t, wchar_t*, const char**, size_t, void*>("mbsrtowcs")(w, &from, 8, nullptr) == 1 && !from && w[0] == 0xde97);
    const wchar_t* wide = L"a\u017c\U0001F697";
    size_t n;
    CHECK(win<size_t, char*, const wchar_t**, size_t, void*>("wcsrtombs")(nullptr, &wide, 0, nullptr) == 7 && !win<int, size_t*, char*, size_t, const wchar_t**, size_t, void*>("wcsrtombs_s")(&n, b, 8, &wide, ~size_t{0} - 1, nullptr) && n == 8 && !strcmp(b, s) && !wide);

    // the _mbs functions, each byte a letter
    char t[16] = "Abc";
    CHECK(!strcmp(win<char*, char*, const char*, size_t>("_mbsnbcat")(t, "defg", 2), "Abcde") && win<int, const char*, const char*>("_mbsicmp")(t, "aBCDE") == 0 && win<int, const char*, const char*, size_t, void*>("_mbsnbicmp_l")(t, "ABx", 2, nullptr) == 0 && win<size_t, const char*>("_mbslen")(t) == 5);
    CHECK(win<const char*, const char*>("_mbsinc")(t) == t + 1 && !win<const char*, const char*, const char*>("_mbsdec")(t, t) && win<const char*, const char*, size_t>("_mbsninc")(t, 9) == t + 5 && win<int, uint32_t>("_ismbcalpha")('x') && !win<int, uint32_t>("_ismbbdigit")('x') && win<const char*, const char*, uint32_t>("_mbschr")(t, 'c') == t + 2);
    CHECK(win<uint16_t, const char*>("wctype")("alpha") && win<int, uint16_t, uint16_t>("iswctype")('x', win<uint16_t, const char*>("wctype")("alpha")) && win<uint16_t, uint16_t, uint16_t>("towctrans")('x', win<uint16_t, const char*>("wctrans")("toupper")) == 'X' && win<int, int>("__iscsym")('_') && !win<int, int>("__iscsymf")('5'));
    strcpy(t, "aaaa"), win<char*, char*, int, size_t>("_strnset")(t, 'b', 2), CHECK(!strcmp(t, "bbaa") && !win<int, wchar_t*, uint64_t, const wchar_t*, uint64_t>("wmemmove_s")(w, 8, L"xy", 2));
    win<void, const char*, char*, int>("_swab")("abcd", t, 4), CHECK(!memcmp(t, "badc", 4) && win<char*, void*, const void*, int, uint32_t>("_memccpy")(t, "ab.cd", '.', 5) == t + 3);
    int list[5] = {4, 2, 9}, key = 7;
    uint32_t count = 3;
    const MsFn<int, const void*, const void*> differ = [](const void* a, const void* c) VP_MS { return *static_cast<const int*>(a) - *static_cast<const int*>(c); };
    CHECK(!win<void*, const void*, void*, uint32_t*, uint32_t, void*>("_lfind")(&key, list, &count, 4, reinterpret_cast<void*>(differ)) && win<void*, const void*, void*, uint32_t*, uint32_t, void*>("_lsearch")(&key, list, &count, 4, reinterpret_cast<void*>(differ)) == &list[3] && count == 4 && list[3] == 7);
}
static void digits() {
    int point, minus, theirs, sign, bad = 0;
    const auto e = win<char*, double, int, int*, int*>("_ecvt"), f = win<char*, double, int, int*, int*>("_fcvt");
    for (int i = 0; i < 4000; i++) {
        const double v = std::ldexp(static_cast<double>(static_cast<int64_t>(g_random())), static_cast<int>(g_random() % 80) - 100);
        const int n = static_cast<int>(g_random() % 12) + 1;
        bad += strcmp(e(v, n, &point, &minus), ecvt(v, n, &theirs, &sign)) || point != theirs || (minus != 0) != (sign != 0);
        const std::string mine = f(v, n, &point, &minus);
        bad += mine != fcvt(v, n, &theirs, &sign) || (point != theirs && !mine.empty());
    }
    CHECK(!bad && !strcmp(e(3.14159, 4, &point, &minus), "3142") && point == 1 && !strcmp(f(0.05, 3, &point, &minus), "50") && point == -1);
    char b[40];
    CHECK(!strcmp(win<char*, double, int, char*>("_gcvt")(1234.5, 7, b), "1234.5") && !strcmp(win<char*, double, int, char*>("_gcvt")(3e10, 7, b), "3.e+010") && !strcmp(win<char*, double, int, char*>("_gcvt")(5, 7, b), "5.") && win<int, char*, size_t, double, int>("_gcvt_s")(b, 3, 1234.5, 7) == 34);
    double d;
    float small;
    CHECK(!win<int, double*, const char*>("_atodbl")(&d, "2.5") && d == 2.5 && win<int, double*, const char*>("_atodbl")(&d, "1e999") == 3 && win<int, double*, const char*>("_atodbl")(&d, "1e-999") == 4 && win<int, float*, const char*>("_atoflt")(&small, "1e99") == 3);
    ERRNO = 0, d = win<double, const char*, char**>("strtod")("1e999", nullptr), CHECK(std::isinf(d) && ERRNO == 34);
    ERRNO = 0, d = win<double, const char*, char**>("strtod")("0.000", nullptr), CHECK(d == 0 && !ERRNO && win<double, const wchar_t*, wchar_t**>("wcstod")(L"-1e-999", nullptr) == 0 && ERRNO == 34);
    const auto p = win<int, uint64_t, char*, uint64_t, const char*, void*, const uint64_t*>("__stdio_common_vsprintf_p");
    const uint64_t args[] = {slot("x"), slot(5), slot(3)};
    CHECK(p(2, b, 40, "%2$*3$d|%1$s|%2$d", nullptr, args) == 7 && !strcmp(b, "  5|x|5"));
}
static void complex_and_bessel() {
    using C = std::complex<double>;
    struct D { double re, im; };
    struct F { float re, im; };
    const struct { const char* name; C (*theirs)(const C&); } kOne[] = {{"cexp", std::exp}, {"clog", std::log}, {"csqrt", std::sqrt}, {"csin", std::sin}, {"ccos", std::cos}, {"ctan", std::tan}, {"csinh", std::sinh}, {"ccosh", std::cosh}, {"ctanh", std::tanh},
        {"casin", std::asin}, {"cacos", std::acos}, {"catan", std::atan}, {"casinh", std::asinh}, {"cacosh", std::acosh}, {"catanh", std::atanh}};
    double worst = 0;
    const char* where = "";
    for (const auto& o : kOne) {
        const auto mine = win<D, D>(o.name);
        const auto low = win<F, F>((std::string(o.name) + "f").c_str());
        for (int i = 0; i < 2000; i++) {
            const C z(std::ldexp(static_cast<double>(g_random() % 2000000) - 1000000, -18), std::ldexp(static_cast<double>(g_random() % 2000000) - 1000000, -18));
            const D got = mine({z.real(), z.imag()});
            const C want = o.theirs(z);
            const double off = std::abs(C(got.re, got.im) - want) / std::max(std::abs(want), 1e-3);
            if (off > worst) worst = off, where = o.name;
            const F few = low({static_cast<float>(z.real()), static_cast<float>(z.imag())});
            CHECK(std::abs(C(double(few.re), double(few.im)) - o.theirs(C(double(static_cast<float>(z.real())), double(static_cast<float>(z.imag()))))) <= 1e-6 * std::max(1., std::abs(want)));
        }
    }
    CHECK(worst < 2e-12) ;
    if (worst >= 2e-12) printf("complex: %g in %s\n", worst, where);
    const D q = win<D, D, D>("cpow")({1.5, -2}, {0.5, 1});
    const C want = std::pow(C(1.5, -2), C(0.5, 1));
    CHECK(std::abs(C(q.re, q.im) - want) < 1e-13 && win<double, D>("cabs")({3, 4}) == 5 && win<double, D>("cabsl")({3, 4}) == 5 && win<float, F>("cimagf")({1, 2}) == 2 && win<D, D, D>("_Cmulcc")({1, 2}, {3, 4}).im == 10);
    double off = 0;
    for (int i = 1; i < 3000; i++) {
        const double x = i * 0.037;
        for (int n : {0, 1, 2, 5, 11, 40}) {
            off = std::max(off, std::abs(win<double, int, double>("_jn")(n, x) - jn(n, x)));
            const double y = yn(n, x);
            off = std::max(off, std::abs(win<double, int, double>("_yn")(n, x) - y) / std::max(1., std::abs(y)));
        }
    }
    CHECK(off < 1e-12);
    if (off >= 1e-12) printf("bessel: %g\n", off);
    double v = 1, parts[] = {2, 3, 4};
    int16_t e;
    CHECK(win<int16_t, double*, double, int32_t>("_dexp")(&v, 2, 1) == -1 && std::abs(v - 4 * std::exp(1.)) < 1e-14 && win<double, double, const double*, int>("_dpoly")(2, parts, 2) == 18 && (v = 12, win<int16_t, int16_t*, double*>("_dunscale")(&e, &v)) == -1 && e == 4 && v == 0.75 && (v = 2.75, win<int16_t, double*, int16_t>("_d_int")(&v, 1)) == -1 && v == 2.5);
}
static void rounding() {
    const uint32_t before = __builtin_ia32_stmxcsr();
    uint32_t now;
    volatile double one = 1, three = 3, zero = 0, down;
    CHECK(win<uint32_t, uint32_t, uint32_t>("_controlfp")(0, 0) == 0x8001f && win<int>("fegetround")() == 0 && !win<int, int>("fesetround")(0x200) && win<int>("fegetround")() == 0x200);
    volatile double up = one / three;
    CHECK(!win<int, uint32_t*, uint32_t, uint32_t>("_controlfp_s")(&now, 0x100, 0x300) && now == 0x8011f), CHECK(up > (down = one / three) && !win<int, int>("fesetround")(0));
    win<uint32_t>("_clearfp")();
    volatile double sink = one / zero;
    (void)sink;
    CHECK(win<uint32_t>("_statusfp")() == 8 && win<int, int>("fetestexcept")(0x1f) == 8 && !win<int, int>("feclearexcept")(8) && !win<uint32_t>("_statusfp")());
    struct { uint32_t control, status; } env;
    CHECK(!win<int, void*>("feholdexcept")(&env) && env.control == 0x8001f && win<uint32_t, uint32_t, uint32_t>("_controlfp")(0x1000000, 0x3000000) == 0x108001f && __builtin_ia32_stmxcsr() >> 15 && !win<int, const void*>("fesetenv")(&env) && !(__builtin_ia32_stmxcsr() >> 15));
    __builtin_ia32_ldmxcsr(before);
}
static void more_files() {
    const auto open = win<Stream*, const char*, const char*>("fopen");
    const auto close = win<int, Stream*>("fclose");
    const auto content = [](const char* path) { const VfsFile* const f = vfs_find(path); return f ? std::string(f->data, f->size) : std::string("(none)"); };
    // UTF-16 in the file, whatever the program writes
    Stream* s = win<Stream*, const wchar_t*, const wchar_t*>("_wfopen")(L"mods\\u16.txt", L"w, ccs=UTF-16LE");
    CHECK(s && win<int, const wchar_t*, Stream*>("fputws")(L"za\u017c\n\U0001F697", s) >= 0 && win<int64_t, Stream*>("_ftelli64")(s) == 16 && !close(s) && content("mods/u16.txt") == std::string("\xff\xfez\0a\0\x7c\x01\r\0\n\0\x3d\xd8\x97\xde", 16));
    s = win<Stream*, const wchar_t*, const wchar_t*>("_wfopen")(L"mods\\u16.txt", L"rt, ccs=UTF-8");
    wchar_t w[20] = {};
    CHECK(s && win<wchar_t*, wchar_t*, int, Stream*>("fgetws")(w, 20, s) && w[2] == 0x17c && w[3] == '\n' && !w[4] && win<int64_t, Stream*>("_ftelli64")(s) == 12 && win<uint16_t, Stream*>("fgetwc")(s) == 0xd83d && win<uint16_t, Stream*>("fgetwc")(s) == 0xde97 && win<uint16_t, Stream*>("fgetwc")(s) == 0xffff && !close(s));
    s = open("mods\\u8.txt", "w, ccs=UTF-8"), close(s), CHECK(content("mods/u8.txt") == "\xef\xbb\xbf");
    vfs_write("mods/z.txt", "one\r\ntwo\rthree\x1a tail", 20);
    char line[40];
    s = open("mods\\z.txt", "r");
    CHECK(win<char*, char*, int, Stream*>("fgets")(line, 40, s) && !strcmp(line, "one\n") && win<int, int, Stream*>("ungetc")('\n', s) == '\n' && win<int32_t, Stream*>("ftell")(s) == 3 && win<char*, char*, int, Stream*>("fgets")(line, 40, s) && win<char*, char*, int, Stream*>("fgets")(line, 40, s) && !strcmp(line, "two\rthree") && win<int, Stream*>("fgetc")(s) == -1 && win<int, Stream*>("feof")(s) && !close(s));
    // a scan that sees further than one buffer
    std::string long_text(6000, ' ');
    long_text += "123 45";
    vfs_write("mods/long.txt", long_text.data(), long_text.size());
    int a = 0, b = 0;
    s = open("mods\\long.txt", "r");
    const uint64_t into[] = {slot(&a), slot(&b)};
    CHECK(win<int, uint64_t, Stream*, const char*, void*, const uint64_t*>("__stdio_common_vfscanf")(0, s, "%d %d", nullptr, into) == 2 && a == 123 && b == 45 && !close(s));
    wchar_t wide[8];
    const uint64_t one_wide[] = {slot(wide)};
    CHECK(win<int, uint64_t, const char*, uint64_t, const char*, void*, const uint64_t*>("__stdio_common_vsscanf")(0, "\xc5\xbc!", ~0ull, "%ls", nullptr, one_wide) == 1 && wide[0] == 0x17c && wide[1] == '!');
    // numbers of files
    const int fd = win<int, const char*, int>("_creat")("mods\\n.txt", 0x180), other = win<int, int>("_dup")(fd);
    CHECK(fd > 2 && other > 2 && win<int, int, const void*, uint32_t>("_write")(fd, "ab\n", 3) == 3 && !win<int, int, int>("_dup2")(fd, 1) && win<int, const char*>("puts")("into the file") >= 0 && content("mods/n.txt") == "ab\r\ninto the file\r\n" && !win<int, int>("_close")(1) && win<int, const char*>("puts")("into the log") >= 0 && was_said("says: into the log"));
    CHECK(!win<int, int>("_isatty")(fd) && !win<int, int>("_commit")(fd) && !win<int, int, int, int32_t>("_locking")(fd, 2, 5) && !win<int, int, int, int32_t>("_locking")(fd, 0, 5) && !win<int, int>("_close")(fd) && !win<int, int>("_close")(other));
    // files for a while
    Stream* const t = win<Stream*>("tmpfile")();
    char name[260], *own;
    CHECK(t && win<uint64_t, const void*, uint64_t, uint64_t, Stream*>("fwrite")("x", 1, 1, t) == 1 && win<int>("_rmtmp")() == 1 && win<char*, char*>("tmpnam")(name) && !strncmp(name, HOME "\\temp\\", sizeof HOME "\\temp\\" - 1) && (own = win<char*, const char*, const char*>("_tempnam")(nullptr, "vp")) && strstr(own, "\\vp") && (win<void, void*>("free")(own), true));
    char pattern[] = "mods\\logXXXXXX", bad[] = "mods\\log";
    CHECK(win<char*, char*>("_mktemp")(pattern) && pattern[8] == 'a' && !strchr(pattern, 'X') && !win<char*, char*>("_mktemp")(bad));
    vfs_write("mods/t.txt", "x", 1);
    const int64_t times[] = {1000000000, 1000000000};
    struct Stat { uint32_t device; uint16_t inode, mode; int16_t links, user, group; uint32_t special; int64_t size, read, written, made; } st;
    CHECK(!win<int, const char*, const int64_t*>("_utime64")("mods\\t.txt", times) && !win<int, const char*, Stat*>("_stat64")("mods\\t.txt", &st) && st.written == 1000000000 && !win<int, const char*, int>("_chmod")("mods\\t.txt", 0x100) && win<int, const char*, int>("_chmod")("mods\\none", 0x100) == -1 && ERRNO == 2);
    CHECK(win<int>("_getdrive")() == 3 && !win<int, int>("_chdrive")(3) && win<int, int>("_chdrive")(4) == -1 && win<char*, int, char*, int>("_getdcwd")(3, name, 260) && !strcmp(name, HOME) && win<int>("_getch")() == -1 && win<int, int>("_ungetch")('k') == 'k' && win<int>("_kbhit")() && win<int>("_getch")() == 'k');
    CHECK(!win<int, const char*>("_cputs")("by conio\n") && was_said("says: by conio") && win<int, uint64_t, const char*, void*, const uint64_t*>("__conio_common_vcprintf")(4, "n=%d\n", nullptr, reinterpret_cast<const uint64_t*>(times)) == 13 && was_said("says: n=1000000000"));
}
static void names() {
    char b[64];
    uint64_t n = 0;
    CHECK(!win<int, uint64_t*, char*, uint64_t, int>("_get_tzname")(&n, b, 64, 0) && !strcmp(b, "UTC") && n == 4);
    char* const days = win<char*>("_Getdays")();
    CHECK(!strncmp(days, ":Sun:Sunday:Mon", 15)), win<void, void*>("free")(days);
    char* path;
    CHECK(!win<int, char**>("_get_pgmptr")(&path) && !strcmp(path, HOME "\\game.exe") && !strcmp(win<char**>("__sys_errlist")()[2], "No such file or directory") && *win<int*>("__sys_nerr")() == 43);
    ERRNO = 2, CHECK(!strcmp(win<char*, const char*>("_strerror")("open"), "open: No such file or directory\n"));
    uint8_t* const p = static_cast<uint8_t*>(win<void*, uint64_t, uint64_t, uint64_t>("_aligned_offset_malloc")(100, 64, 20));
    CHECK(p && (reinterpret_cast<uint64_t>(p) + 20) % 64 == 0), memset(p, 1, 100), win<void, void*>("_aligned_free")(p);
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0); // what was found is told even when one of them stops the program
    way_in(), printing(), scanning(), numbers(), text(), sorting(), mathematics(), times(), heap_and_start(), streams(), files(), vcruntime(), msvcrt();
    ends_and_handlers(), locales(), pieces(), digits(), complex_and_bessel(), rounding(), more_files(), names();
    printf(failures() ? "crt: %d wrong\n" : "crt: all good\n", failures());
    return failures() != 0;
}
