// What the host asks the test DLLs for.
#include "cases.h"
extern "C" {
extern const Case kCxxCases[], kOwnCases[];
extern const int kCxxCount, kOwnCount;
char g_trace[512];
static int g_length;
void say(char c) { if (g_length < 511) g_trace[g_length++] = c, g_trace[g_length] = 0; }
}
static const Case& at(int i) { return i < kCxxCount ? kCxxCases[i] : kOwnCases[i - kCxxCount]; }
EXPORT int eh_count() { return kCxxCount + kOwnCount; }
EXPORT const char* eh_name(int i) { return at(i).name; }
EXPORT const char* eh_want(int i) { return at(i).want; }
EXPORT const char* eh_run(int i) { g_length = 0, g_trace[0] = 0; at(i).run(); return g_trace; }
#ifdef EH_MAIN
#include <stdio.h>
int main() {
    int bad = 0;
    for (int i = 0; i < eh_count(); i++) {
        const char *want = eh_want(i), *got = eh_run(i);
        bool same = !want || (want[0] == got[0]);
        for (int k = 0; want && same && (want[k] || got[k]); k++) same = want[k] == got[k];
        if (!same) bad++;
        printf("%s %-24s %s%s%s\n", same ? "ok  " : "BAD ", eh_name(i), got, same ? "" : "   wanted ", same ? "" : want);
    }
    return bad;
}
#endif
