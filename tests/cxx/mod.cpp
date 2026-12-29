// The test mod: what a small C++ mod does with streams, locales, errors, casts, threads and time. Every case leaves a text and says which one Windows leaves.
#include "headers.h"
#include "../eh/cases.h"

extern "C" {
FROM void __std_terminate();
API void* __RTDynamicCast(void*, long, void*, void*, int);
struct Mutex; struct Condition; struct Thread { void* handle; unsigned id; };
API int _Mtx_init(Mutex**, int);
API int _Mtx_lock(Mutex*);
API int _Mtx_trylock(Mutex*);
API int _Mtx_unlock(Mutex*);
API void _Mtx_destroy(Mutex*);
API int _Cnd_init(Condition**);
API int _Cnd_signal(Condition*);
API int _Cnd_timedwait(Condition*, Mutex*, const void*);
API int _Cnd_wait(Condition*, Mutex*);
API int _Cnd_broadcast(Condition*);
API void _Cnd_do_broadcast_at_thread_exit();
API void _Cnd_register_at_thread_exit(Condition*, Mutex*, int*);
API int _Thrd_join(Thread, int*);
API void _Thrd_yield();
API unsigned _Thrd_hardware_concurrency();
API int __std_atomic_wait_direct(const void*, void*, size_t, unsigned long);
API void __std_atomic_notify_all_direct(const void*);
FROM uintptr_t _beginthreadex(void*, unsigned, unsigned (*)(void*), void*, unsigned, unsigned*);
API int64_t _Xtime_get_ticks();
API unsigned _Thrd_id();
API int _Stat(const wchar_t*, int*);
API void* _Open_dir(wchar_t*, const wchar_t*, int&, int&);
API wchar_t* _Read_dir(wchar_t*, void*, int&);
API void _Close_dir(void*);
API double _Inf;
API short _Exp(double*, double, short);
API int _Strcoll(const char*, const char*, const char*, const char*, const _Collvec*);
API int _Wcrtomb(char*, wchar_t, _Mbstatet*, const _Cvtvec*);
FROM int remove(const char*);
}
API void __ExceptionPtrCreate(void*);
API void __ExceptionPtrDestroy(void*);
API void __ExceptionPtrCurrentException(void*);
API void __ExceptionPtrRethrow(const void*);
API bool __ExceptionPtrToBool(const void*);
API void __ExceptionPtrCopy(void*, const void*);
namespace std {
[[noreturn]] API void _Xlength_error(const char*);
[[noreturn]] API void _Xout_of_range(const char*);
[[noreturn]] API void _Xbad_alloc();
[[noreturn]] API void _Throw_Cpp_error(int);
API const char* _Syserror_map(int);
struct once_flag { void* _Opaque; };
API int _Execute_once(once_flag&, int (*)(void*, void*, void**), void*);
API uint64_t _MP_Get(uint64_t* const);
API void _MP_Mul(uint64_t* const, uint64_t, uint64_t);
API void _MP_Rem(uint64_t* const, uint64_t);
}
namespace Concurrency { namespace details { struct _Threadpool_chore { void* work; void (*callback)(void*); void* data; }; API int _Schedule_chore(_Threadpool_chore*); API void _Release_chore(_Threadpool_chore*); } }
using namespace std;

extern "C" char g_text[2048];
char g_text[2048];
static size_t g_length;
static void tell(const char* s) { while (*s && g_length < sizeof g_text - 1) g_text[g_length++] = *s++; g_text[g_length] = 0; }
static void tell(const wchar_t* s) { char c[2] = {}; for (; *s; s++) c[0] = *s < 128 ? static_cast<char>(*s) : '?', tell(c); }
static void tell(int64_t n) { char t[24]; const int64_t args[] = {n}; __stdio_common_vsprintf(2, t, sizeof t, "%lld", nullptr, args), tell(t); }
template <class C> static void tell(const basic_ostringstream<C>& s) { C t[600]; s.buffer().copy(t), tell(t); }
#define SAY(...) do { basic_ostringstream<char> s; s << __VA_ARGS__; tell(s), tell("|"); } while (0)

static void whole_numbers() {
    SAY(42 << "," << -7L << "," << 4000000000u << "," << 18446744073709551615ull << "," << short(-3));
    SAY(hex << 255 << "," << -1 << "," << 4096ull);
    { basic_ostringstream<char> s; s.setf(ios_base::showbase | ios_base::uppercase), s << hex << 255 << "," << setbase(8) << 8 << "," << setbase(10) << 9; s.setf(ios_base::showpos), s << "," << 5; tell(s), tell("|"); }
    { basic_ostringstream<char> s; s.fill('0'), s << setw(5) << 42 << "," << setw(6) << -42 << ","; s.setf(ios_base::internal, ios_base::adjustfield), s << setw(6) << -42 << ","; s.setf(ios_base::left, ios_base::adjustfield), s << setw(5) << 7; tell(s), tell("|"); }
    SAY(true << "," << boolalpha << false << "," << true << "," << reinterpret_cast<const void*>(0xabcull));
}
static void reals() {
    SAY(1.5 << "," << 0.1 << "," << 1e20 << "," << 1e-7 << "," << 100000.0 << "," << 1234567.0 << "," << 2.5f);
    SAY(fixed << setprecision(2) << 3.14159 << "," << -0.005 << "," << setprecision(0) << 2.5);
    { basic_ostringstream<char> s; s.setf(ios_base::scientific, ios_base::floatfield), s << setprecision(3) << 12345.678; s.setf(0, ios_base::floatfield), s.setf(ios_base::showpoint), s << "," << setprecision(6) << 1.0 << "," << setw(9) << 1.5; tell(s), tell("|"); }
}
struct Commas : numpunct<char> { char do_thousands_sep() const override { return '\''; } text do_grouping() const override { return text("\3", 1); } char do_decimal_point() const override { return ','; } };
static void own_facet() {
    static Commas mine;
    mine._Incref(); // it lies in the mod, nobody deletes it
    basic_ostringstream<char> s;
    const locale was = s.imbue(locale(s.getloc(), &mine));
    s << 1234567 << "," << fixed << setprecision(1) << -1234.5 << "," << 12;
    s.imbue(was), s << "," << 1234567 << "," << 1.5, tell(s), tell("|");
    basic_istringstream<char> i("1'234'567 2,5");
    int n = 0;
    double d = 0;
    i.imbue(locale(i.getloc(), &mine)), i >> n >> d, tell(n == 1234567 && d == 2.5 ? "read" : "?");
}
template <class T, class C> static void read(basic_istream<C>& s) { T v = 77; s >> v; tell(static_cast<int64_t>(v)), tell(s.good() ? "g" : ""), tell(s.eof() ? "e" : ""), tell(s.fail() ? "f" : ""), tell(","); }
static void reading() {
    { basic_istringstream<char> s("  12 -3 0x1f 077 99999999999 5"); read<int>(s), read<long>(s), read<int>(s), s.clear(), s.ignore(3, ' '), read<int>(s), read<int>(s), s.clear(), read<int>(s); }
    { basic_istringstream<char> s("ff"); s >> hex, read<unsigned>(s); }
    { basic_istringstream<char> s("70000 -1"); read<short>(s), s.clear(), read<unsigned>(s); }
    { basic_istringstream<char> s("2.5e2 .5 -1.25x"); double a = 0, b = 0; float c = 0; s >> a >> b >> c; tell(a == 250 && b == .5 && c == -1.25f && s.good() && s.peek() == 'x' ? "real," : "?,"); }
    { basic_istringstream<char> s("0x1.8p+3 -A.8P1 5"); double a = 0, b = 0, c = 0; s.setf(ios_base::floatfield, ios_base::floatfield), s >> a >> b >> c; tell(a == 12 && b == -21 && c == 5 && s.eof() && !s.fail() ? "hex," : "?,"); }
    { basic_istringstream<char> s("true false 1 x"); bool a = false, b = true, c = false, d = true; s >> boolalpha >> a >> b; s.setf(0, ios_base::boolalpha), s >> c, tell(a && !b && c && s.good() ? "bool," : "?,"), s >> d, tell(!d && s.fail() ? "no" : "?"); }
}
static void lines() {
    basic_istringstream<char> s("one\ntwo words\n\nlast");
    char t[16];
    while (s.getline(t, sizeof t)) tell(t), tell("/"), tell(s.gcount()), tell(",");
    tell(s.eof() ? "end|" : "?|");
    basic_istringstream<char> u("abcdef");
    u.getline(t, 4), tell(t), tell(u.fail() ? " cut," : "?"), u.clear(), tell(static_cast<int64_t>(u.get())), u.unget(), u.putback('c'), tell(u.good() ? "," : "bad,"), u.read(t, 3), t[u.gcount()] = 0, tell(t);
}
static void wide() {
    basic_ostringstream<wchar_t> s;
    s << L"w" << setw(4) << 12 << L"," << 1.25 << L"," << boolalpha << true, tell(s), tell("|");
    basic_istringstream<wchar_t> i(L"15 x");
    read<int>(i), tell(i.peek() == ' ' ? "space" : "?");
}
static void console() { cout << "to the log " << 5 << endl; cerr << "an error" << endl; wcout << L"wide " << 6 << endl; int v = 3; cin >> v; tell(cout.good() && cin.eof() ? "said" : "?"); }
static void files() {
    { basic_ofstream<char> f("mods\\cxx.txt"); f << "line " << 1 << endl << "2nd\n" << 3.5; tell(f.good() ? "w," : "?,"); }
    { basic_ifstream<char> f("mods\\cxx.txt"); char t[32]; int n = 0; f.getline(t, 32), tell(t), f >> n, tell(","), tell(static_cast<int64_t>(n)); double d; f.ignore(5, '\n'), f >> d, tell(d == 3.5 && f.eof() ? ",3.5," : ",?,"); f.clear(), f.seekg(5, ios_base::beg), f >> n, tell(static_cast<int64_t>(n)), tell(","), tell(static_cast<int64_t>(f.tellg())); }
    { basic_ofstream<char> f("mods\\cxx.txt", ios_base::app | ios_base::binary); f << "+"; tell(","), tell(static_cast<int64_t>(f.tellp())); }
    { basic_ifstream<char> f("mods\\none.txt"); tell(!f ? ",none," : ",?,"); }
    { basic_ofstream<wchar_t> f("mods\\wide.txt"); f << L"za\u017c\xd83d\xde97 " << 7; tell(f.good() ? "w," : "?,"); }
    { basic_ifstream<wchar_t> f("mods\\wide.txt"); wchar_t t[16]; int n = 0; f.getline(t, 16, L' '), f >> n, tell(!memcmp(t, L"za\u017c\xd83d\xde97", 12) && n == 7 ? "r" : "?"); }
    int type = 0, error = 0, count = 0;
    wchar_t name[260];
    void* const h = _Open_dir(name, L"mods", error, type);
    for (; name[0]; _Read_dir(name, h, type)) count += type == 1;
    _Close_dir(h), tell(","), tell(static_cast<int64_t>(count)), tell(static_cast<int64_t>(_Stat(L"mods", nullptr))), tell(static_cast<int64_t>(_Stat(L"mods\\cxx.txt", nullptr))), tell(static_cast<int64_t>(_Stat(L"nowhere", nullptr)));
}

static void thrown() {
    try { _Xlength_error("too long"); } catch (const length_error& e) { tell(e.what()), tell(","); }
    try { _Xout_of_range("where"); } catch (const exception& e) { tell(e.what()), tell(","); }
    try { _Xbad_alloc(); } catch (const length_error&) { tell("?"); } catch (const bad_alloc& e) { tell(e.what()), tell(","); }
    try { _Throw_Cpp_error(5); } catch (const system_error& e) { struct Code : system_error { using system_error::system_error; int code() const { return _Mycode._Myval; } const error_category* of() const { return _Mycode._Mycat; } }; const Code& c = static_cast<const Code&>(e);
        tell(e.what()), tell("/"), tell(static_cast<int64_t>(c.code())), tell("/"), tell(c.of()->name()), tell("/"), tell(c.of()->message(2).data()), tell(","); }
    basic_istringstream<char> s("x");
    s.exceptions(ios_base::failbit | ios_base::badbit);
    try { int v; s >> v; tell("?"); } catch (const ios_base::failure& e) { tell(e.what()); }
}
struct Broken : basic_streambuf<char> { int overflow(int) override { throw 5; } };
static void through() { // what a mod's own buffer throws goes through the library, or stops there as the stream wants it
    Broken b;
    { basic_ostream<char> s(&b); s << 5; tell(s.rdstate() == ios_base::badbit ? "kept," : "?,"); }
    { basic_ostream<char> s(&b); s.exceptions(ios_base::badbit); try { s << 5; tell("?"); } catch (int v) { tell(v == 5 ? "through" : "?"); } }
}
static void kept() {
    alignas(16) void *p[2], *q[2];
    __ExceptionPtrCreate(p);
    tell(__ExceptionPtrToBool(p) ? "?" : "empty,");
    try { throw out_of_range("kept text"); } catch (...) { __ExceptionPtrCurrentException(p); }
    __ExceptionPtrCopy(q, p), __ExceptionPtrDestroy(p);
    for (int i = 0; i < 2; i++) try { __ExceptionPtrRethrow(q); } catch (const logic_error& e) { tell(e.what()), tell(","); }
    __ExceptionPtrDestroy(q);
    __ExceptionPtrCreate(p), __ExceptionPtrCurrentException(p), tell(__ExceptionPtrToBool(p) ? "?" : "none now");
}
struct A { virtual ~A() {} int a = 1; };
struct B { virtual ~B() {} int b = 2; };
struct Left : virtual A { int l = 3; };
struct Right : virtual A { int r = 4; };
struct Both : Left, Right, B { int o = 5; };
struct Twice : A, B {};
struct Unclear : Left, Twice {};
struct Closed : private A, B {};
static void casts() {
    Both x;
    A* volatile a = &x;
    B* volatile b = &x;
    tell(dynamic_cast<Both*>(static_cast<A*>(a)) == &x ? "down," : "?,"), tell(dynamic_cast<B*>(static_cast<A*>(a)) == static_cast<B*>(&x) ? "across," : "?,"), tell(dynamic_cast<Right*>(static_cast<B*>(b)) && dynamic_cast<Right*>(static_cast<B*>(b))->r == 4 ? "right," : "?,");
    tell(dynamic_cast<void*>(static_cast<B*>(b)) == &x ? "whole," : "?,"), tell(dynamic_cast<Closed*>(static_cast<A*>(a)) ? "?," : "not,");
    Unclear u;
    B* volatile ub = &u;
    tell(dynamic_cast<A*>(static_cast<B*>(ub)) ? "?," : "unclear,");
    Closed c;
    B* volatile cb = &c;
    tell(dynamic_cast<A*>(static_cast<B*>(cb)) ? "?," : "closed,");
    try { (void)dynamic_cast<Twice&>(*static_cast<A*>(a)); tell("?"); } catch (const bad_cast& e) { tell(e.what()), tell(","); }
    basic_ostringstream<char> s;
    basic_ostream<char>* volatile o = &s;
    tell(dynamic_cast<basic_ostringstream<char>*>(static_cast<basic_ostream<char>*>(o)) == &s && !dynamic_cast<basic_ostringstream<char>*>(&cout) ? "streams" : "?");
}
static void threads() {
    Mutex *m, *r;
    Condition* c;
    tell(_Mtx_init(&m, 2) == 0 && _Mtx_lock(m) == 0 && _Mtx_trylock(m) == 3 && _Mtx_unlock(m) == 0 && _Mtx_trylock(m) == 0 && _Mtx_unlock(m) == 0 ? "mutex," : "?,");
    tell(_Mtx_init(&r, 0x102) == 0 && _Mtx_lock(r) == 0 && _Mtx_trylock(r) == 0 && _Mtx_unlock(r) == 0 && _Mtx_unlock(r) == 0 ? "again," : "?,");
    const int64_t now = _Xtime_get_ticks();
    const struct { int64_t s; long ns; } past = {now / 10000000 - 1, 0};
    tell(_Cnd_init(&c) == 0 && _Mtx_lock(m) == 0 && _Cnd_timedwait(c, m, &past) == 2 && _Mtx_unlock(m) == 0 && _Cnd_signal(c) == 0 ? "late," : "?,"), _Mtx_destroy(m), _Mtx_destroy(r);
    static once_flag once;
    static int ran;
    for (int i = 0; i < 3; i++) _Execute_once(once, [](void*, void* p, void**) { return ++*static_cast<int*>(p); }, &ran);
    tell(ran == 1 && now > 17000000000000000 ? "once" : "?");
}
static Mutex* g_mutex;
static Condition* g_condition;
static int g_done, g_sum, g_told;
static unsigned work(void* p) { // as std::thread starts it: the function, then who waits for the thread's end is told
    for (int i = 0; i < 5; i++) _Mtx_lock(g_mutex), g_sum += *static_cast<int*>(p), _Mtx_unlock(g_mutex), _Thrd_yield();
    _Mtx_lock(g_mutex), g_done++, _Cnd_signal(g_condition), _Mtx_unlock(g_mutex);
    return _Cnd_do_broadcast_at_thread_exit(), 7;
}
static unsigned last_words(void*) { return _Mtx_lock(g_mutex), _Cnd_register_at_thread_exit(g_condition, g_mutex, &g_told), _Cnd_do_broadcast_at_thread_exit(), 0; } // set_value_at_thread_exit: the mutex is given back when the thread ends
static void workers() {
    static int amounts[] = {1, 10, 100};
    Thread t[4];
    int answer = 0, sum = 0;
    _Mtx_init(&g_mutex, 2), _Cnd_init(&g_condition);
    for (int i = 0; i < 3; i++) t[i].handle = reinterpret_cast<void*>(_beginthreadex(nullptr, 0, &work, &amounts[i], 0, &t[i].id));
    _Mtx_lock(g_mutex);
    while (g_done < 3) _Cnd_wait(g_condition, g_mutex);
    _Mtx_unlock(g_mutex);
    for (int i = 0; i < 3; i++) sum += _Thrd_join(t[i], &answer) == 0 && answer == 7;
    tell(g_sum == 555 && sum == 3 && t[0].id != t[1].id ? "joined," : "?,");
    t[3].handle = reinterpret_cast<void*>(_beginthreadex(nullptr, 0, &last_words, nullptr, 0, &t[3].id));
    _Mtx_lock(g_mutex);
    while (!g_told) _Cnd_wait(g_condition, g_mutex);
    _Mtx_unlock(g_mutex), tell(_Thrd_join(t[3], nullptr) == 0 ? "at the end," : "?,");
    static int flag; // what std::async stands on, and atomic::wait
    int old = 0;
    Concurrency::details::_Threadpool_chore c = {nullptr, [](void* p) { *static_cast<int*>(p) = 5, __std_atomic_notify_all_direct(p); }, &flag};
    tell(Concurrency::details::_Schedule_chore(&c) == 0 && __std_atomic_wait_direct(&flag, &old, 4, ~0ul) && flag == 5 ? "chore," : "?,"), Concurrency::details::_Release_chore(&c);
    old = 5, tell(!__std_atomic_wait_direct(&flag, &old, 4, 2) && _Thrd_hardware_concurrency() == 1 ? "in vain" : "?");
}
static void codes() {
    const auto& c = use_facet<codecvt<wchar_t, char, _Mbstatet>>(locale());
    _Mbstatet st = {};
    const char in[] = "a\xc5\xbc\xf0\x9f\x9a\x97\xe2\x82";
    const char* mid;
    wchar_t out[8], *to;
    tell(c.in(st, in, in + 9, mid, out, out + 8, to) == codecvt_base::partial && mid == in + 7 && to == out + 4 && out[1] == 0x17c && out[3] == 0xde97 ? "in," : "?,");
    st = {};
    wchar_t two[2];
    tell(c.in(st, in + 3, in + 7, mid, two, two + 1, to) == codecvt_base::partial && mid == in + 6 && c.in(st, mid, in + 7, mid, two + 1, two + 2, to) == codecvt_base::ok && two[0] == 0xd83d && two[1] == 0xde97 ? "halves," : "?,");
    const wchar_t* from;
    char back[16], *end;
    tell(c.out(st, out, out + 4, from, back, back + 16, end) == codecvt_base::ok && end == back + 7 && !memcmp(back, in, 7) ? "out," : "?,");
    tell(c.length(st, in, in + 9, 2) == 3 && c.max_length() == 4 && c.encoding() == 0 ? "length," : "?,");
    const auto& l = use_facet<ctype<char>>(locale());
    tell(l.is(ctype_base::alpha, 'x') && !l.is(ctype_base::digit, 'x') && l.toupper('q') == 'Q' && use_facet<ctype<wchar_t>>(locale()).tolower(L'\u0104') ? "letters" : "?");
}
static void time() {
    tm t = {9, 5, 17, 28, 11, 126, 1, 361, 0};
    basic_ostringstream<char> s;
    const char f[] = "%Y-%m-%d %H:%M:%S %a";
    use_facet<time_put<char>>(s.getloc()).put(ostreambuf_iterator<char>(s.rdbuf()), s, ' ', &t, f, f + sizeof f - 1), tell(s), tell("|");
    basic_istringstream<char> i("28 Dec 2026 05:06 pm");
    tm r = {};
    int state = 0;
    const char g[] = "%d %b %Y %I:%M %p";
    use_facet<time_get<char>>(i.getloc()).get(istreambuf_iterator<char>(i.rdbuf()), istreambuf_iterator<char>(), i, state, &r, g, g + sizeof g - 1);
    tell(r.tm_mday == 28 && r.tm_mon == 11 && r.tm_year == 126 && r.tm_hour == 17 && r.tm_min == 6 && !(state & ios_base::failbit) ? "read" : "?");
}
static void rest() {
    double e = 1;
    uint64_t w[5];
    const char a[] = "abc", b[] = "abd";
    char t[8];
    tell(_Inf > 1e308 && _Exp(&e, 2, 1) == -1 && e > 10.87 && e < 10.88 ? "exp," : "?,");
    _MP_Mul(w, 0xfedcba9876543210ull, 0x123456789abcdefull), _MP_Rem(w, 1000000007), tell(static_cast<int64_t>(_MP_Get(w))), tell(","), tell(_Strcoll(a, a + 3, b, b + 3, nullptr) < 0 && _Wcrtomb(t, L'\u20ac', nullptr, nullptr) == 3 ? "coll," : "?,"), tell(_Syserror_map(13));
}

extern "C" const Case kCases[] = {
    {"whole numbers", "42,-7,4000000000,18446744073709551615,-3|ff,ffffffff,1000|0XFF,010,9,+5|00042,000-42,-00042,70000|1,false,true,0000000000000ABC|", whole_numbers},
    {"reals", "1.5,0.1,1e+20,1e-07,100000,1.23457e+06,2.5|3.14,-0.01,2|1.235e+04,1.00000,  1.50000|", reals},
    {"own facet", "1'234'567,-1'234,5,12,1234567,1.5|read", own_facet},
    {"reading", "12g,-3g,0g,77g,2147483647f,5e,255e,32767f,4294967295e,real,hex,bool,no", reading},
    {"lines", "one/4,two words/10,/1,last/4,end|abc cut,100,cde", lines},
    {"wide", "w  12,1.25,true|15g,space", wide}, {"console", "said", console}, {"files", "w,line 1,2,3.5,1,6,17,none,w,r,321-1", files},
    {"thrown", "too long,where,bad allocation,resource deadlock would occur/36/generic/no such file or directory,ios_base::failbit set", thrown}, {"through the library", "kept,through", through}, {"exception_ptr", "empty,kept text,kept text,none now", kept},
    {"casts", "down,across,right,whole,not,unclear,closed,Bad dynamic_cast!,streams", casts}, {"threads", "mutex,again,late,once", threads}, {"workers", "joined,at the end,chore,in vain", workers}, {"codes", "in,halves,out,length,letters", codes},
    {"time", "2026-12-28 17:05:09 Mon|read", time}, {"rest", "exp,433495241,coll,permission denied", rest},
};
EXPORT int cxx_count() { return sizeof kCases / sizeof *kCases; }
EXPORT const char* cxx_name(int i) { return kCases[i].name; }
EXPORT const char* cxx_want(int i) { return kCases[i].want; }
EXPORT const char* cxx_said() { return "to the log 5\nan error\nwide 6\n"; }
EXPORT const char* cxx_run(int i) { g_length = 0, g_text[0] = 0; kCases[i].run(); return g_text; }

void* operator new(size_t n) { return malloc(n); }
void operator delete(void* p) noexcept { free(p); }
void operator delete(void* p, size_t) noexcept { free(p); }
extern "C" int _fltused = 0;
extern "C" int atexit(void (*)()) { return 0; }
using Starter = void (*)();
#pragma section(".CRT$XCA", long, read)
#pragma section(".CRT$XCZ", long, read)
__declspec(allocate(".CRT$XCA")) static const Starter g_first = nullptr;
__declspec(allocate(".CRT$XCZ")) static const Starter g_last = nullptr;
extern "C" int DllMainCRTStartup(void*, unsigned, void*) { for (const Starter* f = &g_first; f != &g_last; f++) if (*f) (*f)(); return 1; }
