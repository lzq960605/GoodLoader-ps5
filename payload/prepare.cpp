#include "prepare.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <chrono>
#include <exception>
#include <list>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "name.h"
#include "convert/all.h"
#include "convert/find.h"
#include "convert/store.h"

#ifndef CONVERT_RULES
#define CONVERT_RULES 0
#endif
#ifndef PREPARE_QUIET /* seconds of work without a word on the screen */
#define PREPARE_QUIET 10
#endif

namespace {
using namespace convert;

constexpr int kThreads = 4;
#ifdef __PROSPERO__
constexpr char kHome[] = "/data/";
#else
constexpr char kHome[] = "";
#endif
constexpr uint64_t kSpare = uint64_t{1} << 30;
constexpr int kNotices = 4;
constexpr double kLong = 25e6 * PREPARE_QUIET; /* bytes that take longer than that for certain */
constexpr double kMostSeconds = 600;           /* for the files of the PC of one mod */
constexpr size_t kMostFiles = 4096;            /* of the PC, of one mod: more the game does not take either */
constexpr int kMostTold = 20;

struct Ready { std::string folder; bool over; };
struct State {
    PrepareHooks hooks = {};
    std::string store;
    uint64_t last = 0, done = 0;
    bool looked = false, finished = false, promised = false;
    std::vector<Ready> ready;
    std::set<std::string> refused, replaced;
} g;

__attribute__((format(printf, 2, 3))) void say(const std::string& mod, const char* format, ...) {
    char text[700];
    va_list args;
    va_start(args, format), vsnprintf(text, sizeof text, format, args), va_end(args);
    g.hooks.say(mod.c_str(), text);
}

struct Task {
    Source source;
    std::string folder;
    Pack pack;
    std::vector<Item> items;
    Note note;
    int broken = 0, left_out = 0;
    const char* why = nullptr;
    ~Task() { for (Tail& t : pack.tails) t.close(); }
};

struct Show {
    std::chrono::steady_clock::time_point began = std::chrono::steady_clock::now();
    unsigned done = 0, total = 0;
    int told = 0;
    double all = 0;
    bool shown = false;

    double seconds() const { return std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count(); }
    void say_so() {
        if (!shown) shown = true, g.hooks.notice("Preparing mods. Do not open the game yet.");
    }
    void step() {
        const int quarter = static_cast<int>(++done * kNotices / std::max(total, 1u));
        if (!shown && seconds() < PREPARE_QUIET) return void(told = quarter);
        say_so();
        if (quarter <= told || quarter == kNotices) return;
        char text[160];
        told = quarter, snprintf(text, sizeof text, "Preparing mods: %u of %u.\nDo not open the game yet.", done, total);
        g.hooks.notice(text);
    }
};
struct Teller { Task* task; Show* show; };

void told(void* who, const Item& item, const std::string& name, Did did, uint64_t bytes, Why why) {
    Teller& t = *static_cast<Teller*>(who);
    if (!t.task->source.pc.empty()) {
        if (did == Did::Written || did == Did::Failed) {
            const auto file = std::find_if(t.task->source.loose.begin(), t.task->source.loose.end(), [&](const File& f) { return f.path == item.path; });
            t.task->note.made.push_back({item.path, name, why ? why : "", sign_of(*file), bytes});
        } else t.task->broken++, t.task->why = why;
        if (why && t.task->left_out++ < kMostTold) say(t.task->source.name, "models: %s is left out: %s", base_name(item.path).c_str(), why);
        return t.show->step();
    }
    if (did == Did::Written) t.task->note.files.push_back({name, bytes});
    if (did == Did::Broken) t.task->broken++, t.task->why = why;
    if (did == Did::Failed) t.task->note.refused.push_back({item.pack ? name : item.path, why});
    if (why) say(t.task->source.name, "models: %s is left out: %s", name.empty() ? "a model" : name.c_str(), why);
    t.show->step();
}

std::string open_task(Task* t) {
    const Source& s = t->source;
    for (const File& f : s.loose) t->items.push_back({nullptr, nullptr, f.path, f.size});
    if (s.index.empty()) return {};
    const std::string hint = s.zip.empty() ? "Check that it was copied completely." : "Extract " + s.zip + " in that folder.";
    if (s.tails.empty()) return s.name + " is missing the file with the models (.o6tail). " + hint;
    if (Why why = open_pack(s.index, s.tails, &t->pack)) return "Could not read the mod " + s.name + ": " + why + ". " + hint;
    t->items = models_of(t->pack);
    const bool none = std::none_of(t->pack.entries.begin(), t->pack.entries.end(), [](const Entry& e) { return e.type == kModel && e.tail >= 0; });
    return none && !t->items.empty() ? s.name + " is missing its models. " + hint : std::string();
}

/* what is made of the files of a PC mod stays as long as each file is the same: only the others are made, and what is good is used */
std::string run_pc(Task* t, const Job& job) {
    const Outcome o = convert_all(t->items, job);
    say(t->source.name, "models: %zu file%s of the PC made fit for the PS5 in %.1f s (%.1f MB), %d left out", o.models - o.failed, o.models - o.failed == 1 ? "" : "s", o.seconds, o.bytes / 1e6, t->left_out);
    if (!note_write(t->folder, t->note)) return "Could not write to " + t->folder;
    return t->broken ? std::to_string(t->broken) + " models of " + t->source.name + " could not be prepared: " + t->why + ". Start " APP_NAME " again." : std::string();
}

std::string run_task(Task* t, Show* show) {
    Teller teller = {t, show};
    Job job;
    job.folder = t->folder, job.home = kHome, job.threads = kThreads, job.told = told, job.who = &teller;
    if (t->source.pc.empty() ? !folder_empty(t->folder) : !store_ready(t->folder)) return "Could not write to " + t->folder;
    if (!t->source.pc.empty()) return job.seconds = kMostSeconds, run_pc(t, job);
    const Outcome o = convert_all(t->items, job);
    say(t->source.name, "models: %s, %zu models in %.1f s, %zu left out, %.2f GB", t->source.name.c_str(), o.models, o.seconds, o.failed, o.bytes / 1e9);
    if (t->broken) return std::to_string(t->broken) + " models could not be prepared: " + t->why + ". Start " APP_NAME " again.";
    return note_write(t->folder, t->note) ? std::string() : "Could not write to " + t->folder;
}

void accept(const Source& s, const std::string& folder, const Note& note) {
    const bool loose = s.index.empty();
    size_t files = note.files.size();
    for (const Refused& r : note.refused) if (loose) g.refused.insert(r.name);
    for (const Made& m : note.made) (m.size ? g.replaced : g.refused).insert(m.path), files += m.size > 0;
    if (files) g.ready.push_back({folder, loose});
}
void refuse(const Source& s) { for (const File& f : s.loose) if (!g.replaced.count(f.path)) g.refused.insert(f.path); }

/* what was made of a file that is still the same stays, the rest of loose is to be made; files nobody wants any more go away. True: the note says something else now */
bool still_good(Source* s, const std::string& folder, Note* note) {
    std::map<std::string, Made> was;
    std::set<std::string> wanted;
    std::vector<File> fresh;
    for (Made& m : note->made) was[m.path] = std::move(m);
    note->made.clear();
    for (const File& f : s->loose) {
        const auto old = was.find(f.path);
        if (old == was.end() || old->second.sign != sign_of(f)) { fresh.push_back(f); continue; }
        wanted.insert(old->second.file), note->made.push_back(std::move(old->second)), was.erase(old);
    }
    s->loose.swap(fresh), folder_only(folder, wanted);
    return !was.empty();
}

bool work(std::list<Task>* tasks) {
    Show show;
    std::string trouble;
    for (auto t = tasks->begin(); t != tasks->end();) {
        const std::string why = open_task(&*t);
        for (const Item& i : t->items) show.all += static_cast<double>(i.size);
        if (why.empty()) { show.total += static_cast<unsigned>(t->items.size()), ++t; continue; }
        say(t->source.name, "models: %s", why.c_str());
        trouble = why, refuse(t->source), t = tasks->erase(t);
    }
    const uint64_t room = free_bytes(g.store), need = static_cast<uint64_t>(show.all) + kSpare;
    if (!tasks->empty() && room < need) {
        char text[200];
        snprintf(text, sizeof text, "Not enough space on the console: %.0f GB free are needed and there are %.0f. Free up some space and start " APP_NAME " again.", static_cast<double>(need) / 1e9, static_cast<double>(room) / 1e9);
        trouble = text;
        for (const Task& t : *tasks) accept(t.source, t.folder, t.note), refuse(t.source);
        tasks->clear();
    }
    if (g.promised || show.all > kLong) show.say_so();
    for (Task& t : *tasks) {
        const std::string why = run_task(&t, &show);
        if (why.empty() || !t.source.pc.empty()) accept(t.source, t.folder, t.note);
        if (!why.empty()) say(t.source.name, "models: %s", why.c_str()), trouble = why, refuse(t.source);
    }
    if (show.shown || !trouble.empty()) g.hooks.notice(trouble.empty() ? "Mods ready. You can open the game now." : trouble.c_str());
    g.promised = false;
    return trouble.empty();
}

PrepareState look_at(const std::vector<File>& files, bool may_work) {
    std::vector<uint64_t> prints;
    std::list<Task> tasks;
    g.ready.clear(), g.refused.clear(), g.replaced.clear();
    for (Source& s : sources_of(files)) {
        const uint64_t print = print_of(s, CONVERT_RULES);
        const std::string folder = store_folder(g.store, print);
        Note note;
        prints.push_back(print);
        const bool noted = note_read(folder, &note);
        if (s.pc.empty() && noted) { accept(s, folder, note); continue; }
        if (!s.pc.empty()) {
            if (!noted) note = {};
            const bool other = still_good(&s, folder, &note);
            if (s.loose.size() > kMostFiles) {
                say(s.name, "models: %zu files of the PC, %zu are left out: the game takes %zu", s.loose.size(), s.loose.size() - kMostFiles, kMostFiles);
                for (size_t i = kMostFiles; i < s.loose.size(); i++) g.refused.insert(s.loose[i].path);
                s.loose.resize(kMostFiles);
            }
            if (s.loose.empty()) {
                if (other) note_write(folder, note);
                const auto out = std::count_if(note.made.begin(), note.made.end(), [](const Made& m) { return !m.size; });
                say(s.name, "models: %zu files of the PC are ready for the PS5, %d left out", note.made.size() - static_cast<size_t>(out), static_cast<int>(out)), accept(s, folder, note);
                continue;
            }
        }
        tasks.emplace_back();
        tasks.back().source = std::move(s), tasks.back().folder = folder, tasks.back().note = std::move(note);
    }
    if (!may_work) {
        for (const Task& t : tasks) accept(t.source, t.folder, t.note), refuse(t.source);
        return g.promised = !tasks.empty(), tasks.empty() ? PREPARE_READY : PREPARE_MISSING;
    }
    if (std::find(prints.begin(), prints.end(), 0) == prints.end()) store_clean(g.store, prints);
    if (tasks.empty()) return PREPARE_READY;
    if (!store_ready(g.store)) return g.hooks.notice(("Could not write to " + g.store).c_str()), PREPARE_BAD;
    return work(&tasks) ? PREPARE_READY : PREPARE_BAD;
}

}

void prepare_begin(const PrepareHooks* hooks, const char* store) {
    g = {};
    g.hooks = *hooks, g.store = store;
}

PrepareState prepare_look(const char* const* roots, int count, int may_work) {
    try {
        const std::vector<File> files = look(std::vector<std::string>(roots, roots + count), g.hooks.off);
        const uint64_t stamp = stamp_of(files);
        if (g.finished && stamp == g.done) return PREPARE_SAME;
        const bool quiet = g.looked && stamp == g.last;
        g.looked = true, g.last = stamp;
        if (may_work && !quiet && !files.empty()) return PREPARE_WAIT;
        const PrepareState state = look_at(files, may_work);
        g.finished = state != PREPARE_MISSING, g.done = stamp;
        return state;
    } catch (const std::exception& e) {
        g.hooks.say("", e.what());
        return PREPARE_BAD;
    }
}

const char* prepare_folder(int i, int* over) {
    if (i < 0 || static_cast<size_t>(i) >= g.ready.size()) return nullptr;
    return *over = g.ready[static_cast<size_t>(i)].over, g.ready[static_cast<size_t>(i)].folder.c_str();
}
int prepare_refused(const char* path) { return g.refused.count(path) ? PREPARE_REFUSED : g.replaced.count(path) ? PREPARE_REPLACED : PREPARE_USE; }
