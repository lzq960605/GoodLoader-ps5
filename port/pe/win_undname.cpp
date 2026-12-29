// The names Microsoft's compiler gives to types and functions, as they were written in the source: what type_info::name and __unDName answer.
// ".?AV?$vector@HV?$allocator@H@std@@@std@@" is "class std::vector<int,class std::allocator<int> >".
#include "win_undname.h"

#include <stdlib.h>
#include <string.h>

namespace vp {
namespace pe {
namespace {

using Text = const char*;
struct Type { Text before, after; }; // what stands left and right of a name: "int (*" and ")[5]"

class Reader {
public:
    Reader(const char* s, char* room, size_t size, uint32_t how) : p(s), at(room), end(room + size), flags(how) {}
    Text whole() { // of a function or an object
        if (*p != '?') return nullptr;
        p++;
        const Text t = symbol();
        return bad ? nullptr : t;
    }
    Text only_type() {
        const Type t = type(true);
        return bad || *p ? nullptr : join_type(t);
    }

private:
    const char* p;
    char *at, *const end;
    const uint32_t flags;
    bool bad = false;
    Text names[10];
    Type types[10];
    int name_count = 0, type_count = 0, depth = 0;
    static constexpr int kDeep = 200;

    // ---- texts in one piece of memory
    template <class... A> Text join(A... parts) {
        char* const from = at;
        const auto add = [&](Text s) {
            const size_t n = strlen(s);
            if (static_cast<size_t>(end - at) <= n + 1) return void(bad = true);
            memcpy(at, s, n), at += n;
        };
        (add(parts), ...);
        if (bad) return "";
        return *at++ = 0, from;
    }
    Text cut(const char* from, size_t n) {
        if (static_cast<size_t>(end - at) <= n + 1) return bad = true, "";
        char* const to = at;
        return memcpy(to, from, n), to[n] = 0, at += n + 1, to;
    }
    Text fail() { return bad = true, ""; }
    bool take(char c) { return *p == c && (p++, true); }
    bool take(Text s) { const size_t n = strlen(s); return !strncmp(p, s, n) && (p += n, true); }
    static bool letter_ends(Text s) { const size_t n = strlen(s); const char c = n ? s[n - 1] : ' '; return c != ' ' && c != '(' && c != '<'; }
    Text spaced(Text s) { return letter_ends(s) ? join(s, " ") : s; }

    // ---- numbers: 0 to 9 are 1 to 10, else A to P for each four bits up to an @
    uint64_t number(bool* minus = nullptr) {
        const bool negative = take('?');
        if (minus) *minus = negative;
        if (*p >= '0' && *p <= '9') return static_cast<uint64_t>(*p++ - '0') + 1;
        uint64_t v = 0;
        for (; *p >= 'A' && *p <= 'P'; p++) v = v << 4 | static_cast<uint64_t>(*p - 'A');
        return take('@') ? v : (bad = true, 0);
    }
    Text number_text() {
        bool minus;
        char s[24], *q = s + sizeof s;
        uint64_t v = number(&minus);
        *--q = 0;
        do *--q = static_cast<char>('0' + v % 10); while (v /= 10);
        if (minus) *--q = '-';
        return join(q);
    }

    // ---- names
    void remember(Text n) {
        for (int i = 0; i < name_count; i++) if (!strcmp(names[i], n)) return;
        if (name_count < 10) names[name_count++] = n;
    }
    Text plain_name(bool kept) {
        const char* const from = p;
        while (*p && *p != '@') p++;
        if (*p != '@' || p == from) return fail();
        const Text n = cut(from, static_cast<size_t>(p++ - from));
        if (kept) remember(n);
        return n;
    }
    Text template_name(bool kept) { // behind ?$
        Text old_names[10];
        Type old_types[10];
        const int n = name_count, t = type_count; // inside, everything is counted anew
        memcpy(old_names, names, sizeof names), memcpy(old_types, types, sizeof types), name_count = type_count = 0;
        const Text name = *p == '?' ? (p++, operator_name(nullptr)) : plain_name(true), arguments = template_arguments();
        memcpy(names, old_names, sizeof names), memcpy(types, old_types, sizeof types), name_count = n, type_count = t;
        const size_t k = strlen(arguments);
        const Text all = join(name, "<", arguments, k && arguments[k - 1] == '>' ? " >" : ">");
        if (kept) remember(all);
        return all;
    }
    Text one_name() { // a part of a::b::c
        if (*p >= '0' && *p <= '9') { const int i = *p++ - '0'; return i < name_count ? names[i] : fail(); }
        if (take("?$")) return template_name(true);
        if (take("?A")) {
            while (*p && *p != '@') p++;
            const Text n = "`anonymous namespace'";
            return take('@') ? remember(n), n : fail();
        }
        if (*p == '?' && p[1] == '?') { // inside a function: `void f(void)'
            p += 2;
            return join("`", symbol(), "'");
        }
        if (take('?')) return join("`", number_text(), "'");
        return plain_name(true);
    }
    Text around(Text inner) { // the namespaces and classes that follow, outermost last
        if (++depth > kDeep) return fail();
        while (!bad && !take('@')) inner = *p ? join(one_name(), "::", inner) : fail();
        return depth--, inner;
    }
    Text full_name() { return around(one_name()); }
    Text last_part(Text scope) { // Foo<int> of a::Foo<int>
        int open = 0;
        Text from = scope;
        for (Text s = scope; *s; s++) {
            if (*s == '<') open++;
            else if (*s == '>') open--;
            else if (*s == ':' && s[1] == ':' && !open) from = s + 2, s++;
        }
        return from;
    }

    enum Kind { Usual, Constructor, Destructor, Conversion };
    Text operator_name(Kind* kind) { // behind the second ?
        static const struct { char code; Text name; } kPlain[] = {{'2', "operator new"}, {'3', "operator delete"}, {'4', "operator="}, {'5', "operator>>"}, {'6', "operator<<"}, {'7', "operator!"}, {'8', "operator=="}, {'9', "operator!="}, {'A', "operator[]"},
            {'C', "operator->"}, {'D', "operator*"}, {'E', "operator++"}, {'F', "operator--"}, {'G', "operator-"}, {'H', "operator+"}, {'I', "operator&"}, {'J', "operator->*"}, {'K', "operator/"}, {'L', "operator%"}, {'M', "operator<"}, {'N', "operator<="},
            {'O', "operator>"}, {'P', "operator>="}, {'Q', "operator,"}, {'R', "operator()"}, {'S', "operator~"}, {'T', "operator^"}, {'U', "operator|"}, {'V', "operator&&"}, {'W', "operator||"}, {'X', "operator*="}, {'Y', "operator+="}, {'Z', "operator-="}};
        static const struct { char code; Text name; } kLow[] = {{'0', "operator/="}, {'1', "operator%="}, {'2', "operator>>="}, {'3', "operator<<="}, {'4', "operator&="}, {'5', "operator|="}, {'6', "operator^="}, {'7', "`vftable'"}, {'8', "`vbtable'"}, {'9', "`vcall'"},
            {'A', "`typeof'"}, {'B', "`local static guard'"}, {'C', "`string'"}, {'D', "`vbase dtor'"}, {'E', "`vector deleting dtor'"}, {'F', "`default ctor closure'"}, {'G', "`scalar deleting dtor'"}, {'H', "`vector ctor iterator'"}, {'I', "`vector dtor iterator'"},
            {'J', "`vector vbase ctor iterator'"}, {'K', "`virtual displacement map'"}, {'L', "`eh vector ctor iterator'"}, {'M', "`eh vector dtor iterator'"}, {'N', "`eh vector vbase ctor iterator'"}, {'O', "`copy ctor closure'"}, {'S', "`local vftable'"},
            {'T', "`local vftable ctor closure'"}, {'U', "operator new[]"}, {'V', "operator delete[]"}, {'X', "`placement delete closure'"}, {'Y', "`placement delete[] closure'"}};
        if (kind && (*p == '0' || *p == '1' || *p == 'B')) return *kind = *p == '0' ? Constructor : *p == '1' ? Destructor : Conversion, p++, "";
        for (const auto& o : kPlain) if (take(o.code)) return o.name;
        if (take("__")) {
            if (take('L')) return "operator co_await";
            if (take('M')) return "operator<=>";
            if (take('K')) return join("operator \"\"", plain_name(false));
            return fail();
        }
        if (!take('_')) return fail();
        for (const auto& o : kLow) if (take(o.code)) return o.name;
        return fail();
    }

    // ---- types
    struct Marks { bool is_const, is_volatile, member; };
    Marks marks() { // of what is pointed to
        const char c = *p;
        if (c >= 'A' && c <= 'D') return p++, Marks{c == 'B' || c == 'D', c == 'C' || c == 'D', false};
        if (c >= 'Q' && c <= 'T') return p++, Marks{c == 'R' || c == 'T', c == 'S' || c == 'T', true};
        return bad = true, Marks{};
    }
    Text marks_text(const Marks& m) { return m.is_const ? m.is_volatile ? " const volatile" : " const" : m.is_volatile ? " volatile" : ""; }
    Text marked(Text t, const Marks& m) { // a const pointer says so itself
        const size_t n = strlen(t);
        return m.is_const && !m.is_volatile && n > 6 && !strcmp(t + n - 6, " const") ? t : join(t, marks_text(m));
    }
    // E: 64 bits, F: not aligned, I: __restrict, behind a pointer sign
    Text extras() {
        Text s = "";
        for (;;) {
            if (take('E')) s = flags & kNoMsKeywords ? s : join(s, " __ptr64");
            else if (take('F')) s = join("__unaligned ", s);
            else if (take('I')) s = flags & kNoMsKeywords ? s : join(s, " __restrict");
            else return s;
        }
    }
    static Text call_name(char c) {
        switch (c) {
        case 'A': case 'B': return "__cdecl";
        case 'C': case 'D': return "__pascal";
        case 'E': case 'F': return "__thiscall";
        case 'G': case 'H': return "__stdcall";
        case 'I': case 'J': return "__fastcall";
        case 'M': case 'N': return "__clrcall";
        case 'O': case 'P': return "__eabi";
        case 'Q': return "__vectorcall";
        case 'S': return "__attribute__((__swiftcall__)) ";
        case 'W': return "__attribute__((__swiftasynccall__)) ";
        default: return nullptr;
        }
    }
    Text calling() {
        const Text s = call_name(*p);
        return s ? p++, flags & kNoMsKeywords ? "" : s : fail();
    }
    Text parameters() {
        if (take('X')) return "void";
        Text all = "";
        while (!bad && *p && *p != '@' && *p != 'Z') {
            const Text one = join_type(argument());
            all = *all ? join(all, ",", one) : one;
        }
        if (take('Z')) return *all ? join(all, ",...") : "...";
        return take('@') ? all : fail();
    }
    Type argument() { // a parameter: a digit stands for one that came before
        if (*p >= '0' && *p <= '9') { const int i = *p++ - '0'; return i < type_count ? types[i] : (fail(), Type{"", ""}); }
        const char* const from = p;
        const Type t = type(false);
        if (p - from > 1 && type_count < 10) types[type_count++] = t;
        return t;
    }
    Text join_type(const Type& t) { return *t.after ? join(t.before, *t.after == '[' ? " " : "", t.after) : t.before; } // int [5]
    Text thrown() { return take("_E") ? " noexcept" : take('Z') ? "" : fail(); } // behind the parameters
    // the rest of a function type, from the calling convention on; inner: what stands where its name would
    Type function(Text inner, Text behind) {
        const Text call = calling();
        const Type result = take('@') ? Type{"", ""} : (take('?') ? void(result_marks = marks()) : void(), type(true));
        const Text list = parameters(), no_throw = thrown();
        return {join(spaced(result.before), "(", call, *call && *inner ? (*inner == '*' || *inner == '&') ? "" : " " : "", inner), join(")(", list, ")", behind, no_throw, result.after)};
    }
    Marks result_marks{};
    Type function_type() { // int __cdecl(int)
        const Text call = calling();
        const Type result = take('@') ? Type{"", ""} : (take('?') ? void(marks()) : void(), type(true));
        const Text list = parameters(), no_throw = thrown();
        return {join(spaced(result.before), call), join("(", list, ")", no_throw, result.after)};
    }
    Type pointer(Text sign, Text own) { // own: " const" of the pointer itself
        if (*p == '6' || *p == '8') { // to a function, to a member function
            const bool member = *p++ == '8';
            Text scope = "", behind = "";
            if (member) {
                scope = join(full_name(), "::");
                const Text more = extras();
                behind = join(marks_text(marks()), more);
            }
            return function(join(scope, sign, own), behind);
        }
        const Text more = extras();
        const Marks m = marks();
        const Text scope = m.member ? join(full_name(), "::") : "";
        const bool array = *p == 'Y';
        const Type to = type(false);
        const Text what = marked(to.before, m);
        if (array || *to.after == '[' || (*to.after == '(' && to.before)) return {join(spaced(what), "(", scope, sign, more, own), join(")", to.after)};
        return {join(spaced(what), scope, sign, more, own), to.after};
    }
    Type array() { // behind Y
        const uint64_t dimensions = number();
        Text all = "";
        for (uint64_t i = 0; i < dimensions && !bad; i++) all = join(all, "[", number_text(), "]");
        Text own = "";
        if (take("$$C")) own = marks_text(marks());
        const Type of = type(false);
        return {join(of.before, own), join(all, of.after)};
    }
    Type plain(Text s) { return {s, ""}; }
    Type type(bool result) { // result: ?A may stand in front of a class
        if (++depth > kDeep) return fail(), Type{"", ""};
        const Type t = one_type(result);
        return depth--, t;
    }
    Type one_type(bool result) {
        if (result && *p == '?') {
            p++;
            const Marks m = marks();
            const Type t = type(false);
            return {join(t.before, marks_text(m)), t.after};
        }
        const char c = *p;
        if (c) p++;
        switch (c) {
        case 'X': return plain("void");
        case 'C': return plain("signed char");
        case 'D': return plain("char");
        case 'E': return plain("unsigned char");
        case 'F': return plain("short");
        case 'G': return plain("unsigned short");
        case 'H': return plain("int");
        case 'I': return plain("unsigned int");
        case 'J': return plain("long");
        case 'K': return plain("unsigned long");
        case 'M': return plain("float");
        case 'N': return plain("double");
        case 'O': return plain("long double");
        case '_': {
            static const struct { char code; Text name; } kWide[] = {{'D', "__int8"}, {'E', "unsigned __int8"}, {'F', "__int16"}, {'G', "unsigned __int16"}, {'H', "__int32"}, {'I', "unsigned __int32"}, {'J', "__int64"}, {'K', "unsigned __int64"}, {'L', "__int128"},
                {'M', "unsigned __int128"}, {'N', "bool"}, {'P', "auto"}, {'Q', "char8_t"}, {'S', "char16_t"}, {'T', "decltype(auto)"}, {'U', "char32_t"}, {'W', "wchar_t"}};
            for (const auto& w : kWide) if (take(w.code)) return plain(w.name);
            break;
        }
        case 'T': return plain(join("union ", full_name()));
        case 'U': return plain(join("struct ", full_name()));
        case 'V': return plain(join("class ", full_name()));
        case 'W': return *p >= '0' && *p <= '7' ? p++, plain(join("enum ", full_name())) : (fail(), plain(""));
        case 'P': return pointer("*", "");
        case 'Q': return pointer("*", " const");
        case 'R': return pointer("*", " volatile");
        case 'S': return pointer("*", " const volatile");
        case 'A': return pointer("&", "");
        case 'B': return pointer("&", " volatile");
        case 'Y': return array();
        case '$':
            if (take("$Q")) return pointer("&&", "");
            if (take("$R")) return pointer("&&", " volatile");
            if (take("$T")) return plain("std::nullptr_t");
            if (take("$BY")) return array();
            if (take("$B")) return type(false);
            if (take("$C")) { const Marks m = marks(); const Type t = type(false); return {join(t.before, marks_text(m)), t.after}; }
            if (take("$A6")) return function_type();
            if (take("$A8@@")) { const Text more = extras(); const Text own = join(marks_text(marks()), more); const Type t = function_type(); return {t.before, join(t.after, own)}; }
            break;
        default: break;
        }
        return fail(), Type{"", ""};
    }
    Text template_arguments() {
        Text all = "";
        while (!bad && *p != '@') {
            Text one = "";
            if (!*p) return fail();
            if (take("$S") || take("$$V") || take("$$$V") || take("$$Z")) continue; // a list without anything in it
            if (take("$0")) one = number_text();
            else if (take("$1?") || take("$E?")) { const bool address = p[-2] == '1'; one = join(address ? "&" : "", symbol()); }
            else if (take("$1@") ) one = "nullptr";
            else if (take("$D")) one = join("`template-parameter-", number_text(), "'");
            else if (take("$Q")) one = join("`non-type-template-parameter-", number_text(), "'");
            else if (take("$M")) { type(false); continue; } // the type of an auto parameter; its value follows
            else if (take("$$Y")) one = full_name();
            else if (*p == '$' && strchr("FGHIJ", p[1]) && p[1]) { // a pointer to a member
                const char kind = p[1];
                p += 2;
                Text name = "";
                if (kind >= 'H' && take('?')) name = symbol();
                one = join("{", name);
                for (int i = kind == 'F' ? 2 : kind == 'G' ? 3 : kind - 'G'; i > 0; i--) one = join(one, *name || one[1] ? "," : "", number_text());
                one = join(one, "}");
            } else {
                const Type t = argument_of_template();
                one = join_type(t);
            }
            all = *all ? join(all, ",", one) : one;
        }
        return take('@') ? all : fail();
    }
    Type argument_of_template() {
        if (*p >= '0' && *p <= '9') { const int i = *p++ - '0'; return i < type_count ? types[i] : (fail(), Type{"", ""}); }
        const char* const from = p;
        const Type t = type(false);
        if (p - from > 1 && type_count < 10) types[type_count++] = t;
        return t;
    }

    // ---- a whole symbol, behind its first ?
    Text symbol() {
        if (++depth > kDeep) return fail();
        Kind kind = Usual;
        Text name;
        bool of_table = false;
        if (take("?_C@_")) { while (*p) p++; return depth--, "`string'"; }
        if (take("?_R")) name = type_description(), of_table = true;
        else if (take("?__E") || take("?__F")) {
            const bool begins = p[-1] == 'E';
            const Text of = take('?') ? symbol() : full_name();
            if (*p == '@') p += p[1] == '@' ? 2 : 1;
            name = join(begins ? "`dynamic initializer for '" : "`dynamic atexit destructor for '", of, "''");
            const Text t = encoded(name, "", Usual);
            return depth--, t;
        } else if (take("?$")) name = template_name(false);
        else if (take('?')) name = operator_name(&kind);
        else name = *p >= '0' && *p <= '9' ? one_name() : plain_name(true);
        Text scope = "";
        if (!take('@')) scope = full_name();
        if (kind == Constructor) name = last_part(scope);
        if (kind == Destructor) name = join("~", last_part(scope));
        const Text t = of_table && !*p ? join(scope, *scope ? "::" : "", name) : encoded(name, scope, kind);
        return depth--, t;
    }
    Text type_description() {
        if (take('0')) { const Type t = type(true); return join(join_type(t), " `RTTI Type Descriptor'"); }
        if (take('1')) {
            Text n[4];
            for (Text& s : n) s = number_text();
            return join("`RTTI Base Class Descriptor at (", n[0], ",", n[1], ",", n[2], ",", n[3], ")'");
        }
        if (take('2')) return "`RTTI Base Class Array'";
        if (take('3')) return "`RTTI Class Hierarchy Descriptor'";
        return take('4') ? "`RTTI Complete Object Locator'" : fail();
    }
    Text encoded(Text name, Text scope, Kind kind) {
        Text full = *scope ? join(scope, "::", name) : name;
        const char c = *p;
        if (!c || flags & kNameOnly) { while (*p && depth == 1) p++; if (flags & kNameOnly && depth > 1) goto rest; return full; }
    rest:
        if (c >= '0' && c <= '5') { // an object
            static const Text kReach[] = {"private: static ", "protected: static ", "public: static ", "", "", ""};
            p++;
            const Type t = type(true);
            extras(); // the type has said it
            const Marks m = marks();
            if (m.member) full_name();
            return join(flags & kNoReach ? "" : kReach[c - '0'], spaced(marked(t.before, m)), full, t.after);
        }
        if (c == '6' || c == '7') { // the table of virtual functions, of virtual bases
            p++;
            const Marks m = marks();
            const Text text = marks_text(m);
            Text for_whom = "";
            while (!bad && *p && *p != '@') for_whom = join(for_whom, *for_whom ? "s " : "", "`", full_name(), "'");
            take('@');
            return join(*text ? join(text + 1, " ") : "", full, *for_whom ? join("{for ", for_whom, "}") : "");
        }
        if (c == '8') return p++, full;
        if (c == '9') return p++, join("extern \"C\" ", full);
        return function_symbol(full, kind);
    }
    Text function_symbol(Text full, Kind kind) {
        Text reach = "", behind = "", moved = "";
        const char c = *p;
        bool own = false;
        if (!c) return fail();
        p++;
        if (c >= 'A' && c <= 'X') {
            static const Text kReach[] = {"private: ", "protected: ", "public: "};
            const int what = (c - 'A') % 8;
            reach = join(flags & kNoReach ? "" : kReach[(c - 'A') / 8], flags & kNoMember ? "" : what == 2 || what == 3 ? "static " : what >= 4 ? "virtual " : "");
            own = what != 2 && what != 3;
            if (what >= 6) reach = join("[thunk]: ", reach), moved = join("`adjustor{", number_text(), "}'");
        } else if (c == '$') { // a thunk of a virtual base
            const bool long_form = take('R');
            const char k = *p ? *p++ : 0;
            if (k == 'B') { // `vcall'
                const Text n = number_text();
                take('A');
                return join("[thunk]: ", call_name(*p) ? spaced(call_name(*p++)) : "", full, "{", n, "}'");
            }
            if (k < '0' || k > '5') return fail();
            static const Text kReach[] = {"private: ", "protected: ", "public: "};
            Text n[4];
            for (int i = 0; i < (long_form ? 4 : 2); i++) n[i] = number_text();
            reach = join("[thunk]: ", kReach[(k - '0') / 2], "virtual "), own = true;
            moved = long_form ? join("`vtordispex{", n[0], ",", n[1], ",", n[2], ",", n[3], "}'") : join("`vtordisp{", n[0], ",", n[1], "}'");
        } else if (c != 'Y' && c != 'Z') return fail();
        if (own) {
            const Text more = extras();
            const Text side = take('G') ? " &" : take('H') ? " &&" : "";
            const Text own_marks = marks_text(marks()); // f(void)const
            behind = join(*own_marks ? own_marks + 1 : "", flags & kNoThis ? "" : more, side);
        }
        const Text call = calling();
        Type result = {"", ""};
        if (!take('@')) result = type(true);
        const Text list = parameters(), no_throw = thrown();
        if (kind == Conversion) full = join(full, "operator ", join_type(result)), result = {"", ""};
        if (flags & kNoReturns) result = {"", ""};
        const Text head = join(reach, spaced(result.before), call, *call ? " " : "", full, moved);
        return flags & kNoArguments ? head : join(head, "(", list, ")", behind, no_throw, result.after);
    }
};

}

size_t undecorate(const char* name, char* out, size_t cap, uint32_t flags) {
    constexpr size_t kRoom = 48 << 10;
    if (!name || !out || !cap) return 0;
    char* const room = static_cast<char*>(malloc(kRoom));
    if (!room) return 0;
    Reader r(*name == '.' ? name + 1 : name, room, kRoom, flags);
    const char* const s = *name == '.' || flags & kTypeOnly ? r.only_type() : r.whole();
    const char* const from = s ? s : name; // what is not such a name stays as it is
    const size_t n = strlen(from), k = n < cap ? n : cap - 1;
    memcpy(out, from, k), out[k] = 0;
    return free(room), k;
}

}
}
