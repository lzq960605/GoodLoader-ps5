// The GCC side of the DLL: libstdc++ on top, plus setjmp and longjmp.
#include <exception>
#include <setjmp.h>
#include <stdexcept>
#include <string>

#include "cases.h"

static void library() {
    try { std::string s = "abc"; (void)s.at(9); } catch (const std::out_of_range& e) { say(*e.what() ? 'r' : '?'); }
    try { throw std::runtime_error("hello"); } catch (const std::exception& e) { say(e.what()[0]); }
    say('.');
}
static void kept() {
    std::exception_ptr p;
    try { throw 5; } catch (...) { p = std::current_exception(); say('k'); }
    try { std::rethrow_exception(p); } catch (int v) { say(v == 5 ? '5' : '?'); }
    say('.');
}
static jmp_buf g_there;
__attribute__((noinline)) static void jumper(int n) { if (n) jumper(n - 1); else longjmp(g_there, 3); say('?'); }
static void jump() { const int v = setjmp(g_there); if (!v) say('s'), jumper(3); else say(static_cast<char>('0' + v)); say('.'); }

extern "C" const Case kOwnCases[] = {{"library", "rh.", library}, {"exception_ptr", "k5.", kept}, {"longjmp", "s3.", jump}};
extern "C" const int kOwnCount = sizeof kOwnCases / sizeof *kOwnCases;
