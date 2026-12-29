// Plain C++ cases, built twice: by GCC (its own unwinder on top of RtlUnwindEx) and by clang with the MSVC tables (__CxxFrameHandler3).
#include "cases.h"

struct D { char c; explicit D(char v) : c(v) { say(c); } ~D() { say(static_cast<char>(c - 32)); } };
struct Base { int v; explicit Base(int n) : v(n) {} virtual ~Base() {} };
struct Other { int w; explicit Other(int n) : w(n) {} virtual ~Other() {} };
struct Derived : Other, Base { explicit Derived(int n) : Other(n + 1), Base(n) {} };
struct Hidden : virtual Base { int pad; explicit Hidden(int n) : Base(n), pad(1) {} };
struct Counted {
    int v;
    explicit Counted(int n) : v(n) { say('('); }
    Counted(const Counted& o) : v(o.v) { say('+'); }
    ~Counted() { say(')'); }
};
#define COLD __attribute__((noinline))
static volatile int g_sink;

template <class T> COLD static void toss(int depth, const T& what) {
    D d(static_cast<char>('a' + depth));
    if (depth == 0) throw what;
    toss(depth - 1, what);
    g_sink = g_sink + 1;
}

static void simple() { try { toss(2, 7); say('x'); } catch (int v) { say(v == 7 ? '7' : '?'); } say('.'); }
static void by_value() { try { throw Counted(3); } catch (Counted c) { say(c.v == 3 ? '3' : '?'); } say('.'); }
static void by_reference() { try { throw Counted(4); } catch (Counted& c) { say(c.v == 4 ? '4' : '?'); } say('.'); }
static void pointer() {
    static const char kText[] = "t";
    try { const char* p = kText; throw p; }
    catch (char*) { say('!'); }
    catch (const char* p) { say(*p); }
    say('.');
}
static void second_base() { try { throw Derived(5); } catch (Base& b) { say(b.v == 5 ? '5' : '?'); } try { throw Derived(6); } catch (const Other& o) { say(o.w == 7 ? '7' : '?'); } say('.'); }
static void base_pointer() { static Derived d(5); try { throw &d; } catch (Base* b) { say(b->v == 5 ? '5' : '?'); } say('.'); }
static void virtual_base() { try { throw Hidden(8); } catch (Base& b) { say(b.v == 8 ? '8' : '?'); } say('.'); }
static void again() {
    try {
        D k('k');
        try { D m('m'); throw Counted(1); }
        catch (...) { D n('n'); throw; }
    } catch (const Counted& c) { say(c.v == 1 ? '1' : '?'); }
    say('.');
}
static void another_from_catch() {
    try { try { throw Counted(1); } catch (Counted&) { D n('n'); throw 'z'; } }
    catch (char c) { say(c); }
    say('.');
}
static void try_in_catch() {
    try { throw 1; }
    catch (int) {
        D p('p');
        try { D q('q'); throw 'r'; }
        catch (char c) { say(c); }
        say('s');
    }
    say('.');
}
static void inner_then_again() {
    try {
        try { throw 9; }
        catch (int) { try { throw 'r'; } catch (char c) { say(c); } throw; }
    } catch (char) { say('?'); } catch (int v) { say(v == 9 ? '9' : '?'); }
    say('.');
}
struct Fighter { ~Fighter() { try { D i('i'); throw 'f'; } catch (char c) { say(c); } } };
static void throws_while_unwinding() { try { Fighter f; D j('j'); throw 2; } catch (int v) { say(v == 2 ? '2' : '?'); } say('.'); }
static void scope_before() {
    try {
        { D a('a'); g_sink = g_sink + 1; }
        try { throw 1; } catch (int) { say('c'); throw; }
    } catch (int) { say('o'); }
    say('.');
}
struct Half { D a; D b; explicit Half(int n) : a('a'), b('b') { D c('c'); if (n) throw n; } };
static void half_built() { try { Half h(1); say('x'); } catch (int) { say('1'); } say('.'); }
static void loop() {
    int caught = 0;
    for (int i = 0; i < 2000; i++) try { if (i % 2) throw i; throw 'c'; } catch (int v) { caught += v == i; } catch (char) { caught++; }
    say(caught == 2000 ? 'k' : '?'), say('.');
}
struct Tally { int* n; ~Tally() { ++*n; } };
COLD static void deep(int left, int* n) { Tally t{n}; if (!left) throw 1; deep(left - 1, n); g_sink = g_sink + 1; }
static void deep_stack() { int n = 0; try { deep(3000, &n); } catch (int) { say(n == 3001 ? 'k' : '?'); } say('.'); }
COLD static double maybe(int n) { if (n < 0) throw n; return n * 0.5; }
static void registers() {
    long a = g_sink + 11, b = g_sink + 22, c = g_sink + 33, d = g_sink + 44, e = g_sink + 55, base = g_sink;
    double x = static_cast<double>(g_sink) + 1.5, y = static_cast<double>(g_sink) + 2.5, z = static_cast<double>(g_sink) + 3.5, w = 0;
    for (int i = 0; i < 4; i++) {
        try { w += maybe(i & 1 ? -i : i); toss(1, 1); } catch (int) { w += x * y; a++; }
        w += z, b += a, c ^= b, d += c, e += d, x += 1, y += x;
    }
    const long after = (a - base) + (b - base);
    say(after > 0 && w > 0 && e != 0 ? 'k' : '?');
    long check = 0;
    { long p = 3, q = 5, r = 7, s = 9, t = 11; for (int i = 0; i < 3; i++) { try { throw i; } catch (int v) { check += v; } check += p * q + r * s + t; } }
    say(check == 3 * (15 + 63 + 11) + 3 ? 'k' : '?'), say('.');
}
static void caught_in_callee() {
    struct In { COLD static void work() { try { toss(1, 'w'); } catch (char c) { say(c); } } };
    try { throw 1; } catch (int) { In::work(); In::work(); say('m'); }
    say('.');
}
static void three_deep() {
    try {
        try {
            try { throw Counted(1); }
            catch (Counted&) { D a('a'); throw Counted(2); }
        } catch (Counted& c) { D b('b'); say(c.v == 2 ? '2' : '?'); throw Counted(3); }
    } catch (Counted& c) { say(c.v == 3 ? '3' : '?'); }
    say('.');
}

extern "C" const Case kCxxCases[] = {
    {"simple", "cbaABC7.", simple}, {"by value", "(+3)).", by_value}, {"by reference", "(4).", by_reference}, {"pointer", "t.", pointer},
    {"second base", "57.", second_base}, {"base pointer", "5.", base_pointer}, {"virtual base", "8.", virtual_base}, {"again", "km(MnNK1).", again},
    {"another from catch", "(nN)z.", another_from_catch}, {"try in catch", "pqQrsP.", try_in_catch}, {"inner, then again", "r9.", inner_then_again},
    {"throws while unwinding", "jJiIf2.", throws_while_unwinding}, {"scope before", "aAco.", scope_before}, {"half built", "abcCBA1.", half_built},
    {"loop", "k.", loop}, {"deep stack", "k.", deep_stack}, {"registers", "baABbaABkk.", registers}, {"caught in callee", "baABwbaABwm.", caught_in_callee},
    {"three deep", "(a(A)b2(B)3).", three_deep},
};
extern "C" const int kCxxCount = sizeof kCxxCases / sizeof *kCxxCases;
