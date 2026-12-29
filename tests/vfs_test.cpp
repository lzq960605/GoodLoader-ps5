// The mods' files in memory: a file of the last session is emptied, overwritten, made longer (28 Dec 2026: the emptied one ran over its new block and closed the game). From the project's folder:
//   xcrun clang++ -std=c++17 -Iport/rt -Ihost/core -o /tmp/vfs_test tests/vfs_test.cpp port/rt/folders.cpp && /tmp/vfs_test
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
static std::set<char*> g_blocks; // every block with 64 marked bytes behind it (the compiler's own memory checker hangs on macOS 27)
static void intact(char* b) { size_t n; memcpy(&n, b, sizeof n); for (int i = 0; i < 64; i++) if (b[16 + n + i] != 0x5a) { printf("vfs: WROTE BEHIND a block of %zu bytes\n", n); exit(1); } }
static void* marked(size_t n) { char* b = static_cast<char*>(malloc(16 + n + 4096)); memcpy(b, &n, sizeof n); memset(b + 16 + n, 0x5a, 4096); g_blocks.insert(b); return b + 16; }
static void let_go(void* p) { if (!p) return; char* b = static_cast<char*>(p) - 16; if (!g_blocks.erase(b)) { puts("vfs: FREED what is no block"); exit(1); } intact(b); free(b); }
#define malloc marked
#define free let_go
#include "../port/rt/vfs.cpp"
#undef malloc
#undef free
namespace vp { // no disk here
VpDiskFile* disk_at(int) { return nullptr; } int disk_find(const char*) { return -1; } int64_t disk_read(int, uint64_t, void*, size_t) { return -1; }
const char* disk_name(int) { return ""; } void disk_under(const char*, int* a, int* b) { *a = *b = 0; }
}
namespace vp { void host_log(const char*) {} }
static void pack(std::string* s, const char* name, const std::string& text) { const uint32_t n = strlen(name), m = text.size(); s->append((const char*)&n, 4).append((const char*)&m, 4).append(name).append(text); }
static std::string in(const char* folder) { std::string all; vp::FolderItem i; for (int at = 0; vp::folder_item(folder, &at, &i);) all += std::string(i.name) + (i.folder ? "/ " : " "); return all; }
static std::string is(const char* name) { const vp::VfsFile* f = vp::vfs_find(name); return f ? std::string(f->data, f->size) : "(none)"; }
int main() {
    const std::string old(511, 'a'), more(5000, 'b'); std::string bundle;
    for (const char* n : {"mods/emptied.txt", "mods/shorter.txt", "mods/longer.txt", "mods/same.txt"}) pack(&bundle, n, old);
    std::string keep = bundle; vp::vfs_mount(bundle.data(), bundle.size()); assert(is("mods/emptied.txt") == old);
    assert(vp::vfs_write("mods/emptied.txt", "", 0) && is("mods/emptied.txt").empty());
    assert(vp::vfs_write("mods/emptied.txt", more.data(), 24) && is("mods/emptied.txt") == more.substr(0, 24));
    assert(vp::vfs_write("mods/shorter.txt", more.data(), 100) && is("mods/shorter.txt") == more.substr(0, 100));
    assert(vp::vfs_write("mods/longer.txt", more.data(), more.size()) && is("mods/longer.txt") == more);
    assert(vp::vfs_write("mods/longer.txt", "", 0) && is("mods/longer.txt").empty());
    assert(is("mods/same.txt") == old && bundle == keep); for (char* b : g_blocks) intact(b);
    // a stored file that is let go: gone for the mods, but its name stays and says nothing new to the loader, which would delete the file of a name that is gone
    for (const char* n : {"mods/longer.txt", "mods/same.txt"}) {
        assert(vp::vfs_write("mods/longer.txt", more.data(), more.size())), vp::vfs_let_go(n), vp::vfs_let_go(n);
        assert(is(n) == "(none)"); int there = 0; for (int i = 0; i < vp::kVfsFiles; i++) { const vp::VfsFile& f = vp::vfs_table()[i]; if (!strcmp(f.name, n)) there++, assert(!f.version && f.removed && !f.data && !f.size && !f.changing); } assert(there == 1);
        assert(vp::vfs_write(n, "new", 3) && is(n) == "new");
    }
    // folders: one is there when a mod made it or when something lies in it, and stays when its last file goes
    assert(!vp::folder_exists("f") && vp::vfs_write("f/a/one.txt", "1", 1) && vp::folder_exists("f/a") && in("f") == "a/ " && in("f/a") == "one.txt ");
    assert(vp::vfs_remove("f/a/one.txt") && vp::folder_exists("f/a") && vp::folder_exists("f") && in("f") == "a/ " && in("f/a").empty());
    assert(vp::folder_add("f/b/c") && vp::folder_exists("f/b") && in("f") == "a/ b/ " && in("f/b") == "c/ " && vp::vfs_write("f/b/two.txt", "2", 1) && in("f/b") == "two.txt c/ " && vp::folder_remove("f/a") && in("f") == "b/ " && !vp::folder_exists("f/a"));
    assert(vp::vfs_rename("f/b/two.txt", "f/d/two.txt") && vp::folder_exists("f/b") && in("f") == "d/ b/ ");
    puts("vfs: ok");
}
