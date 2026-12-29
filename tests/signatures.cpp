// Every function of ViceHook that this layer has takes what the public header says, and gives the same kind of answer. Built and run by tests/signatures.sh.
#include <stdio.h>
#include <string.h>

#include <map>
#include <sstream>
#include <vector>

#include "../ref/vicehook/sdk/inc/main.h"

static std::vector<std::string> parts(const std::string& s) {
    std::vector<std::string> out;
    std::istringstream in(s);
    for (std::string p; in >> p;) out.push_back(p);
    return out;
}
static bool open(const std::string& p) { return p == "p" || p == "pi1"; } // a pointer to anything, or to bytes
static bool fits(const std::string& own, const std::string& pub) {
    if (own == pub) return true;
    if (own[0] == 'p' && pub[0] == 'p') return open(own) || open(pub) || (own[1] != 's' && pub[1] != 's' && own.back() == pub.back() && (own[1] == 'f') == (pub[1] == 'f'));
    return (own == "i8" && pub[0] == 'p') || (own[0] == 'p' && pub == "i8");
}

int main(int argc, char**) {
    static const std::pair<const char*, sig::Text> kPublic[] = {
#define P(f) {#f, &sig::Fn<decltype(&::f)>::text},
#include "public.inc"
    };
    std::map<std::string, std::string> own;
    const vp::pe::Table* const t = vp::pe::vicehook_table();
    for (size_t i = 0; i < t->count; i++) own.emplace(t->rows[i].name, reinterpret_cast<sig::Text>(t->rows[i].fn)());
    int wrong = 0, seen = 0, absent = 0;
    for (const auto& [name, text] : kPublic) {
        const auto mine = own.find(name);
        if (mine == own.end()) { absent++, printf("%s is missing\n", name); continue; }
        const std::vector<std::string> a = parts(mine->second), b = parts(text());
        bool good = a.size() <= b.size() && (b[0] == "v" || fits(a[0], b[0]) || (a[0] == "i8" && b[0][0] == 'i')); // a refusal may leave arguments alone
        for (size_t i = 1; good && i < a.size(); i++) good = fits(a[i], b[i]);
        if (!good) wrong++, printf("%-28s has  %s\n%-28s want %s\n", name, mine->second.c_str(), "", text().c_str());
        else if (argc > 1 && a.size() < b.size()) printf("%-28s leaves arguments alone: %s, public: %s\n", name, mine->second.c_str(), text().c_str());
        seen++;
    }
    if (wrong || absent) return printf("%d wrong, %d missing of %d\n", wrong, absent, seen + absent), 1;
    printf("signatures: all good, %d functions\n", seen);
}
