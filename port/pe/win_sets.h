#pragma once
#include <string.h>
#include <strings.h>

namespace vp {
namespace pe {
// Windows names its functions by sets as well ("api-ms-win-core-string-l1-1-0"); such a name gives the library that holds them. The C runtime inside a program asks for them first.
inline const char* home_of_set(const char* name) {
    static const struct { const char *set, *home; } kSets[] = {{"crt-", "ucrtbase"}, {"core-com-", "ole32"}, {"core-winrt-", "combase"}, {"core-", "kernelbase"}, {"security-", "advapi32"},
        {"rtcore-ntuser-", "user32"}, {"ntuser-", "user32"}, {"gdi-", "gdi32"}, {"shell-", "shell32"}, {"mm-", "winmm"}};
    constexpr size_t kBefore = 11; // both "api-ms-win-" and "ext-ms-win-"
    if (strncasecmp(name, "api-ms-win-", kBefore) && strncasecmp(name, "ext-ms-win-", kBefore)) return name;
    for (const auto& s : kSets)
        if (!strncasecmp(name + kBefore, s.set, strlen(s.set))) return s.home;
    return name;
}
}
}
