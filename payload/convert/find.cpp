#include "find.h"

#include <dirent.h>
#include <fcntl.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <map>
#include <set>

#include "zip.h"

namespace convert {
namespace {

constexpr char kIndex[] = "opensix-lite.txt", kTail[] = ".o6tail", kModelEnd[] = ".pft";
constexpr int kDeep = 8;
constexpr uint64_t kSamples = 64, kSample = 4096;
constexpr size_t kMostIndex = 64 << 20;
constexpr uint32_t kPcRules = 1; /* one more whenever the converter makes something else of a file of the PC */
constexpr PcKind kPcKinds[] = {{"dr", 0xB1, false}, {"dd", 0xB1, false}, {"ft", 0x62, false}, {"td", 0x03, false}, {"pt", 0x6A, false}, {"bdr", 0x06, true}, {"bdd", 0x07, true}, {"bft", 0x06, true}};

struct Hash {
    uint64_t now = 0xcbf29ce484222325ull;
    void add(const void* from, size_t n) { for (const uint8_t* p = static_cast<const uint8_t*>(from); n--;) now = (now ^ *p++) * 0x100000001b3ull; }
    void add(const std::string& s) { add(s.c_str(), s.size() + 1); }
    void add(uint64_t v) { add(&v, sizeof v); }
};

int tail_part(const std::string& path, std::string* whole) {
    const std::string name = base_name(path);
    const size_t dot = name.rfind(".part");
    const bool parted = dot != std::string::npos && dot + 5 < name.size() && name.size() - dot - 5 < 4 && name.find_first_not_of("0123456789", dot + 5) == std::string::npos;
    *whole = parted ? name.substr(0, dot) : name;
    if (!ends_with(*whole, kTail)) return -1;
    return parted ? atoi(name.c_str() + dot + 5) : 0;
}
bool of_interest(const std::string& path) {
    std::string whole;
    return ends_with(path, ".zip") || ends_with(path, kModelEnd) || !strcasecmp(base_name(path).c_str(), kIndex) || tail_part(path, &whole) >= 0 || pc_kind(path);
}
bool has_graphics(const File& f) {
    uint32_t head[4] = {};
    const int fd = open(f.path.c_str(), O_RDONLY);
    const bool good = fd >= 0 && read(fd, head, sizeof head) == static_cast<ssize_t>(sizeof head);
    if (fd >= 0) close(fd);
    return good && !memcmp(head, "RSC8", 4) && head[3] >> 4;
}
bool is_root_name(const char* s) { return !strcasecmp(s, "mods") || !strcasecmp(s, "plugins") || !strcasecmp(s, "scripts") || !strcasecmp(s, "packages"); }

void walk(const std::string& folder, const std::string& top, int depth, int (*off)(const char* entry), std::vector<File>* out) {
    DIR* const d = opendir(folder.c_str());
    if (!d) return;
    while (const dirent* const e = readdir(d)) {
        if (e->d_name[0] == '.' || (off && off(e->d_name))) continue;
        const std::string path = folder + "/" + e->d_name;
        struct stat st;
        if (stat(path.c_str(), &st)) continue;
        if (S_ISDIR(st.st_mode)) {
            const bool entries = !depth && is_root_name(e->d_name); // the mods lie in there
            if (depth < kDeep) walk(path, depth || entries ? top : path, depth + 1, entries ? off : nullptr, out);
        } else if (of_interest(path)) out->push_back({path, top, static_cast<uint64_t>(st.st_size), static_cast<int64_t>(st.st_mtime)});
    }
    closedir(d);
}

bool read_text(const File& f, std::string* out) {
    if (!f.size || f.size > kMostIndex) return false;
    const int fd = open(f.path.c_str(), O_RDONLY);
    size_t got = 0;
    out->resize(static_cast<size_t>(f.size));
    for (ssize_t n; fd >= 0 && got < out->size() && (n = read(fd, &(*out)[got], out->size() - got)) > 0;) got += static_cast<size_t>(n);
    if (fd >= 0) close(fd);
    return got == out->size();
}

void add_tails(const std::vector<const File*>& files, Source* s) {
    std::map<std::string, std::map<int, const File*>> tails;
    for (const File* const f : files) {
        std::string whole;
        const int part = tail_part(f->path, &whole);
        if (part >= 0) tails[whole].emplace(part, f);
    }
    for (const auto& [name, parts] : tails) {
        std::vector<std::string> paths;
        const bool entire = parts.count(0);
        if (!entire && parts.rbegin()->first != static_cast<int>(parts.size())) continue;
        for (const auto& [n, f] : parts) if (!entire || !n) paths.push_back(f->path), s->tail_files.push_back(*f);
        s->tails.push_back(std::move(paths));
    }
}
bool has_tail(const Source& s, const std::string& name) {
    for (const auto& one : s.tails) {
        std::string whole;
        if (tail_part(one[0], &whole) >= 0 && !strcasecmp(whole.c_str(), name.c_str())) return true;
    }
    return false;
}

void add_packs(const std::string& top, const std::vector<const File*>& files, std::vector<Source>* out) {
    std::set<std::string> texts;
    std::vector<std::pair<std::string, std::string>> zipped;
    for (const File* const f : files) {
        std::string text;
        if (!strcasecmp(base_name(f->path).c_str(), kIndex) && read_text(*f, &text)) texts.insert(std::move(text));
        if (!ends_with(f->path, ".zip")) continue;
        const std::vector<Zipped> inside = zip_list(f->path);
        const auto list = std::find_if(inside.begin(), inside.end(), [](const Zipped& z) { return !strcasecmp(base_name(z.name).c_str(), kIndex); });
        if (list == inside.end() || !zip_read(f->path, *list, &text)) continue;
        texts.insert(std::move(text));
        for (const Zipped& z : inside) if (ends_with(z.name, kTail)) zipped.emplace_back(base_name(z.name), base_name(f->path));
    }
    for (const std::string& text : texts) {
        Source s;
        s.name = base_name(top), s.index = text;
        add_tails(files, &s);
        for (const auto& z : zipped) if (!has_tail(s, z.first)) s.zip = z.second;
        out->push_back(std::move(s));
    }
}

}

bool ends_with(const std::string& s, const char* end) {
    const size_t n = strlen(end);
    return s.size() >= n && !strcasecmp(s.c_str() + s.size() - n, end);
}
std::string base_name(const std::string& path) { return path.substr(path.rfind('/') + 1); }

const PcKind* pc_kind(const std::string& path) {
    const size_t dot = path.rfind('.');
    if (dot == std::string::npos || dot + 2 >= path.size() || (path[dot + 1] | 32) != 'z') return nullptr;
    for (const PcKind& k : kPcKinds) if (!strcasecmp(path.c_str() + dot + 2, k.name)) return &k;
    return nullptr;
}
std::string ps5_name(const std::string& pc) {
    const std::string name = base_name(pc);
    return name.substr(0, name.rfind('.') + 1) + "p" + pc_kind(pc)->name;
}

std::vector<File> look(const std::vector<std::string>& roots, int (*off)(const char* entry)) {
    std::vector<File> out;
    for (const std::string& root : roots) walk(root, root, 0, off, &out);
    std::sort(out.begin(), out.end(), [](const File& a, const File& b) { return a.path < b.path; });
    return out;
}
uint64_t stamp_of(const std::vector<File>& files) {
    Hash h;
    for (const File& f : files) h.add(f.path), h.add(f.size), h.add(static_cast<uint64_t>(f.time));
    return h.now;
}

std::vector<Source> sources_of(const std::vector<File>& files) {
    std::map<std::string, std::vector<const File*>> mods;
    std::vector<Source> out;
    Source loose;
    for (const File& f : files) {
        mods[f.top].push_back(&f);
        if (ends_with(f.path, kModelEnd)) loose.loose.push_back(f);
    }
    for (const auto& one : mods) {
        add_packs(one.first, one.second, &out);
        std::map<std::string, File> names; /* the game knows a file by its name alone: of two the later one counts */
        for (const File* const f : one.second) if (pc_kind(f->path) && has_graphics(*f)) names[ps5_name(f->path)] = *f;
        if (names.empty()) continue;
        out.emplace_back();
        out.back().name = base_name(one.first), out.back().pc = one.first;
        for (const auto& f : names) out.back().loose.push_back(f.second);
    }
    if (!loose.loose.empty()) loose.name = "Loose models", out.push_back(std::move(loose));
    return out;
}

uint64_t sign_of(const File& f) {
    Hash h;
    return h.add(uint64_t{kPcRules}), h.add(f.path), h.add(f.size), h.add(static_cast<uint64_t>(f.time)), h.now;
}

uint64_t print_of(const Source& s, uint32_t rules) {
    Hash h;
    h.add(uint64_t{rules}), h.add(s.pc.empty() ? s.index : s.pc);
    if (!s.pc.empty()) return h.now ? h.now : 1;
    for (const File& f : s.loose) h.add(f.path), h.add(f.size), h.add(static_cast<uint64_t>(f.time));
    std::vector<uint8_t> room(kSample);
    for (const File& f : s.tail_files) {
        const int fd = open(f.path.c_str(), O_RDONLY);
        h.add(base_name(f.path)), h.add(f.size);
        bool good = fd >= 0;
        for (uint64_t i = 0; good && i < kSamples; i++) {
            const uint64_t span = f.size > kSample ? f.size - kSample : 0;
            const ssize_t got = pread(fd, room.data(), kSample, static_cast<off_t>(span / (kSamples - 1) * i));
            good = got >= 0;
            if (good) h.add(room.data(), static_cast<size_t>(got));
        }
        if (fd >= 0) close(fd);
        if (!good) return 0;
    }
    return h.now ? h.now : 1;
}

}
