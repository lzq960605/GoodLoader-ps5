// Rows of ours in the layout file of the pause menu. From the project folder, with O a folder for the result (give it the game's own file, pause_menu_main, to test that too; it is written back to $O/pause.rbf):
// S=$(xcrun --show-sdk-path); /opt/homebrew/opt/llvm@18/bin/clang++ -arch x86_64 -isysroot $S --sysroot=$S -std=c++17 -O1 -g -fsanitize=undefined -fsanitize-trap=undefined -Wall -Wextra -o $O/pauselayout tests/pauselayout.cpp && $O/pauselayout $PAUSE_RBF
#include <stdio.h>

#include <map>
#include <string>
#include <vector>

#include "../port/pe/pauselayout.cpp"

static int g_bad;
#define CHECK(...) ((__VA_ARGS__) ? void() : void((g_bad++, printf("%d: %s\n", __LINE__, #__VA_ARGS__))))
using namespace vp;
using Bytes = std::vector<uint8_t>;

// Writes a layout file the way the game's tools do: a name's letters where it is used first.
struct Maker {
    Bytes out{'R', 'B', 'F', '0'};
    std::map<std::string, uint32_t> names;
    void u16(uint32_t v) { out.push_back(static_cast<uint8_t>(v)), out.push_back(static_cast<uint8_t>(v >> 8)); }
    void tag(uint32_t kind, const std::string& name) {
        const auto [it, first] = names.emplace(name, names.size());
        u16(it->second | kind << 12);
        if (first) u16(static_cast<uint32_t>(name.size())), out.insert(out.end(), name.begin(), name.end());
    }
    Maker& open(const char* name) { return tag(0, name), out.insert(out.end(), 6, 0), *this; }
    Maker& close() { return u16(0xFFFF), *this; }
    Maker& data(const char* s) { const std::string v(s, strlen(s) + 1); return u16(0xFFFD), u16(static_cast<uint32_t>(v.size())), u16(0), out.insert(out.end(), v.begin(), v.end()), *this; }
    Maker& word(const char* name, const char* s) { return open(name).data(s).close(); }
    Maker& type(const char* s) { return tag(6, "type"), u16(static_cast<uint32_t>(strlen(s))), out.insert(out.end(), s, s + strlen(s)), *this; }
    Maker& number(const char* name, double v) { uint8_t b[8]; memcpy(b, &v, 8); return tag(4, name), out.insert(out.end(), b, b + 8), *this; }
};
// The file as text, one line for each piece, with the names spelled out: two files are the same when these are.
static std::vector<std::string> read(const Bytes& b) {
    std::vector<std::string> out, names;
    Reader r = {b.data(), static_cast<uint32_t>(b.size()), 4, 0};
    int deep = 0;
    for (Token t; r.at < r.size;) {
        if (!r.next(&t)) return {"broken"};
        if (t.first) names.emplace_back(reinterpret_cast<const char*>(b.data() + t.at + 4), r.u16(t.at + 2));
        const std::string value(reinterpret_cast<const char*>(b.data() + t.value), t.end - t.value);
        if (t.tag == kClose) { deep--; continue; }
        out.push_back(std::string(static_cast<size_t>(deep), ' ') + (t.tag == kData ? "= " + std::string(value.c_str()) : t.tag == kVersion ? "version" : std::to_string(t.tag >> 12) + " " + names[t.tag & 0xFFF] + (t.tag >> 12 == kStruct ? "" : " " + value)));
        deep += t.tag != kData && t.tag != kVersion && t.tag >> 12 == kStruct;
    }
    return deep ? std::vector<std::string>{"open"} : out;
}
static void row(Maker& m, const char* name, const char* text, const char* link) {
    m.open("Item").type("rage__fwuiGrid").open("BehaviorSet").open("Behaviors").open("Item").type("uiScreenSelectableBehavior").word("Name", "selectable");
    m.open("ScriptEventOp").word("EventChannel", "0").close().open("FlowOp").word("Link", link).close().word("HintText", "IB_SELECT").close();
    m.open("Item").word("Name", "exit_subscreen").open("ScriptEventOp").word("EventChannel", "0").close().close().close().close();
    m.word("Name", name).number("only_here_" /* a name that is used first in this row */, 96).open("Children").open("Item").word("Name", "TXT_Label").word("Text", text).close().close().close();
}
static Bytes sample(const char* settings, const char* text, bool twice = false) {
    Maker m;
    m.open("UIScreen").open("GenericOp").word("HashParameter", "Else").close().open("Children");
    row(m, "PREFAB_List_Item_Map", "PM_INDX_MAP", "to_map"), row(m, settings, text, "to_settings");
    if (twice) row(m, settings, text, "to_settings");
    m.open("Item").word("AfterIt", "names go on being counted").close().close().close();
    return m.out;
}
static Bytes edit(const Bytes& in, const std::vector<PauseRow>& rows, const char** why) {
    Bytes out(in.size() + rows.size() * kPauseRowRoom);
    out.resize(pause_layout(in.data(), static_cast<uint32_t>(in.size()), rows.data(), static_cast<int>(rows.size()), out.data(), why));
    return out;
}
static size_t find_line(const std::vector<std::string>& all, const std::string& what, size_t from = 0) {
    while (from < all.size() && all[from].find(what) == std::string::npos) from++;
    return from;
}

static void both(const Bytes& in, const char* place) {
    const char* why;
    const Bytes out = edit(in, {{"GL_Row_1", "GL_ROW_TEXT_1", false}, {"GL_Row_2", "GL_ROW_TEXT_2", true}}, &why);
    if (why) return void((g_bad++, printf("%s: %s\n", place, why)));
    const auto was = read(in), now = read(out);
    // Taking the new rows out again gives the file as it was
    const size_t name = find_line(was, "= PREFAB_List_Item_Settings");
    size_t start = name, end = name;
    const auto depth = [](const std::string& s) { return s.find_first_not_of(' '); };
    const size_t level = depth(was[name]) - 2;
    while (depth(was[start]) != level) start--;
    for (end = start + 1; depth(was[end]) > level;) end++;
    const std::vector<std::string> settings(was.begin() + static_cast<long>(start), was.begin() + static_cast<long>(end));
    const size_t first = end, more = now.size() - was.size();
    std::vector<std::string> rest(now.begin(), now.begin() + static_cast<long>(first));
    rest.insert(rest.end(), now.begin() + static_cast<long>(first + more), now.end());
    CHECK(rest == was);
    const std::vector<std::string> added(now.begin() + static_cast<long>(first), now.begin() + static_cast<long>(first + more));
    const size_t second = find_line(added, added[0], 1) == added.size() ? 0 : [&] { size_t i = 1; while (depth(added[i]) != level) i++; return i; }();
    const std::vector<std::string> one(added.begin(), added.begin() + static_cast<long>(second)), two(added.begin() + static_cast<long>(second), added.end());
    CHECK(second && find_line(one, "= GL_Row_1") < one.size() && find_line(one, "= GL_ROW_TEXT_1") < one.size() && find_line(one, "to_settings") == one.size() && find_line(one, "PM_INDX_SET") == one.size());
    CHECK(find_line(two, "= GL_ROW_TEXT_2") < two.size() && find_line(two, "to_settings") < two.size() && find_line(two, "GL_Row_1") == two.size());
    const size_t channel = find_line(one, "0 EventChannel");
    CHECK(one[channel + 1].find("= PAUSE_MENU") != std::string::npos && one[channel + 2].find("0 HashParameter") != std::string::npos && one[channel + 3].find("= GL_Row_1") != std::string::npos);
    CHECK(find_line(one, "= PAUSE_MENU", channel + 2) == one.size() && one.size() == settings.size() + 2 - 3 && two.size() == settings.size() + 2); // the event's name more, the link less
    CHECK(edit(out, {{"GL_Row_1", "x", false}}, &why).empty() && why);
}

int main(int argc, char** argv) {
    CHECK(label_hash("PM_INDX_SET") == 0x2226FB22 && label_hash("PAUSE_MENU") == kPauseChannel && label_hash("ITEM_SELECTED") == kItemSelected);
    const Bytes good = sample("PREFAB_List_Item_Settings", "PM_INDX_SET");
    both(good, "sample");
    const char* why = nullptr;
    const auto refused = [&](const Bytes& b) { return edit(b, {{"GL_Row_1", "GL_ROW_TEXT_1", false}}, &why).empty() && why; };
    CHECK(refused(sample("PREFAB_List_Item_Other", "PM_INDX_SET")) && refused(sample("PREFAB_List_Item_Settings", "PM_INDX_ELSE")) && refused(sample("PREFAB_List_Item_Settings", "PM_INDX_SET", true)));
    CHECK(refused({}) && refused({'R', 'B', 'F', '0'}) && refused({'R', 'S', 'C', '8', 1, 2, 3, 4}));
    // A file that is cut off or damaged anywhere is left alone, or still reads as a whole; nothing is read or written outside
    for (size_t n = 0; n < good.size(); n++) CHECK(refused(Bytes(good.begin(), good.begin() + static_cast<long>(n))));
    for (size_t i = 4; i < good.size(); i++)
        for (const int change : {0x01, 0x10, 0x80, 0xFF}) {
            Bytes b = good;
            b[i] = static_cast<uint8_t>(b[i] ^ change);
            const Bytes out = edit(b, {{"GL_Row_1", "GL_ROW_TEXT_1", false}}, &why);
            CHECK(out.empty() || read(out).size() > 1);
        }
    if (argc > 1)
        if (FILE* const f = fopen(argv[1], "rb")) {
            Bytes b(1 << 20);
            b.resize(fread(b.data(), 1, b.size(), f)), fclose(f);
            both(b, argv[1]);
            const Bytes out = edit(b, {{"GL_Row_1", "GL_ROW_TEXT_1", false}, {"GL_Row_2", "GL_ROW_TEXT_2", true}}, &why);
            if (argc > 2) if (FILE* const g = fopen(argv[2], "wb")) fwrite(out.data(), 1, out.size(), g), fclose(g);
            printf("the game's file: %zu bytes, with two rows %zu\n", b.size(), out.size());
        }
    printf(g_bad ? "%d wrong\n" : "pauselayout: all good\n", g_bad);
    return g_bad != 0;
}
