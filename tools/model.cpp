// tools/model.sh builds and runs this: a streamed file of a PC mod (.zdr .zdd .zft .ztd .zpt) goes through the loader's converter, both sides are printed, the PS5's rules are checked and whether it still is the
// same model. With -q one line a file; a file of the PS5 itself (.pdr .pft ..) is only looked at.
#include <stdio.h>
#include <string.h>

#include <chrono>

#include "model_rules.h"

using namespace convert;

static bool read_file(const char* path, uint32_t head[4], Bytes* body) {
    FILE* const f = fopen(path, "rb");
    if (!f) return false;
    bool good = fread(head, 4, 4, f) == 4 && !memcmp(head, "RSC8", 4);
    if (good) body->resize(size_t{head[2] & kSize} + (head[3] & kSize)), good = fread(body->data(), 1, body->size(), f) == body->size();
    return fclose(f), good;
}
static void print(const char* side, const rules::Seen& s) {
    printf("%s: system %x, graphics %x, %u drawable%s, %zu meshes, %zu textures with their pixels\n", side, s.system, s.graphics, s.drawables, s.drawables == 1 ? "" : "s", s.meshes.size(), s.textures.size());
    for (size_t i = 0; i < s.meshes.size() && i < 60; i++) {
        const rules::Mesh& m = s.meshes[i];
        printf("  mesh %zu: level %u, shader %u, %u vertices of %u bytes, %u triangles in %u pieces (at most %u and %u), %u corners, flags %x/%x, in order %s, farthest back %d\n", i, m.level, m.shader, m.vertices, m.stride,
               m.list.triangles, m.list.pieces, m.list.most_vertices, m.list.most_triangles, m.list.refs, m.list.flags, m.record_flags, m.list.ordered ? "yes" : "NO", m.list.reach);
    }
    for (size_t i = 0; i < s.textures.size() && i < 60; i++) {
        const rules::Texture& t = s.textures[i];
        printf("  texture %zu at %x: %ux%ux%u, format %u, tiles %u, %u levels, %u bytes, view at +%x\n", i, t.at, t.width, t.height, t.depth, t.format, t.tiles, t.levels, t.bytes, t.view);
    }
    for (const std::string& b : s.broken) printf("  not as on the PS5: %s\n", b.c_str());
}

int main(int argc, char** argv) {
    bool quiet = false;
    const char* out = nullptr;
    int files = 0, wrong = 0;
    double seconds = 0, bytes = 0, made = 0;
    size_t meshes = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-q")) { quiet = true; continue; }
        if (!strcmp(argv[i], "-o") && i + 1 < argc) { out = argv[++i]; continue; }
        const char *const slash = strrchr(argv[i], '/'), *const name = slash ? slash + 1 : argv[i], *const dot = strrchr(name, '.');
        uint32_t head[4];
        Bytes body;
        files++;
        if (!read_file(argv[i], head, &body)) { printf("%s: not a streamed file, or cut off\n", name), wrong++; continue; }
        const rules::Seen before = rules::look(body, head[2], head[3]);
        meshes += before.meshes.size(), bytes += static_cast<double>(body.size());
        if (!quiet) printf("%s, version %02x\n", name, version_of(head[2], head[3])), print("before", before);
        if (!dot || (dot[1] | 32) != 'z') {
            if (before.broken.empty()) continue;
            wrong++;
            if (quiet) printf("%s: %s\n", name, before.broken[0].c_str());
            continue;
        }
        const auto start = std::chrono::steady_clock::now();
        Changed done;
        const Why why = model(body, head[2], head[3], &done);
        seconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        if (why) { printf("%s: REFUSED: %s\n", name, why), wrong++; continue; }
        const rules::Seen after = rules::look(body, done.sysinfo, done.gfxinfo);
        const std::string other = rules::differs(before, after, done.vertices);
        made += static_cast<double>(body.size()), wrong += !after.broken.empty() || !other.empty();
        if (!quiet) print("after", after);
        if (!quiet || !after.broken.empty() || !other.empty())
            printf("%s: %u lists, %u textures and %u cage corners made fit, %zu -> %zu bytes, %s%s\n", name, done.meshes, done.textures, done.vertices, before.system + size_t{before.graphics}, body.size(),
                   other.empty() ? after.broken.empty() ? "the same model, as the PS5 wants it" : "NOT as the PS5 wants it: " : "NOT THE SAME: ", other.empty() ? after.broken.empty() ? "" : after.broken[0].c_str() : other.c_str());
        if (out) {
            head[2] = done.sysinfo, head[3] = done.gfxinfo;
            FILE* const f = fopen(out, "wb");
            if (!f || fwrite(head, 4, 4, f) != 4 || fwrite(body.data(), 1, body.size(), f) != body.size() || fclose(f)) printf("%s cannot be written\n", out);
        }
    }
    printf("%d files, %zu meshes, %d with something wrong; %.1f MB -> %.1f MB in %.3f s\n", files, meshes, wrong, bytes / 1e6, made / 1e6, seconds);
    return wrong != 0;
}
