#include "png_write.h"

#include <string.h>

#include <algorithm>
#include <memory>

namespace vp {
namespace pe {
namespace {

using Bytes = std::vector<uint8_t>;

struct Bits {
    Bytes& out;
    uint64_t held = 0;
    int n = 0;
    void put(uint32_t v, int count) {
        held |= uint64_t{v} << n, n += count;
        while (n >= 8) out.push_back(static_cast<uint8_t>(held)), held >>= 8, n -= 8;
    }
    void close() {
        if (n) out.push_back(static_cast<uint8_t>(held));
        held = 0, n = 0;
    }
};

constexpr int kLetters = 286, kFar = 30, kLengths = 19, kEnd = 256, kLongest = 258, kShortest = 4, kWindow = 32768, kHashBits = 15;
constexpr size_t kBlockSymbols = 60000;
constexpr uint16_t kLenFrom[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr uint8_t kLenMore[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr uint16_t kFarFrom[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr uint8_t kFarMore[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
template <size_t N> int step_of(const uint16_t (&from)[N], int v) { return static_cast<int>(std::upper_bound(from, from + N, v) - from) - 1; }

// Huffman codes for N letters by how often they come, none longer than MOST bits
template <int N> struct Code {
    uint32_t often[N] = {};
    uint8_t bits[N] = {};
    uint16_t code[N] = {};
    void make(int most) {
        struct Node { uint64_t often; int left, right; };
        std::vector<Node> nodes;
        std::vector<std::pair<uint64_t, int>> heap;
        const auto later = [](const std::pair<uint64_t, int>& a, const std::pair<uint64_t, int>& b) { return a > b; };
        for (int i = 0; i < N; i++) {
            bits[i] = 0;
            if (often[i]) heap.push_back({often[i], static_cast<int>(nodes.size())}), nodes.push_back({often[i], -1, i});
        }
        if (heap.empty()) return;
        if (heap.size() == 1) { bits[nodes[0].right] = 1; return codes(); }
        std::make_heap(heap.begin(), heap.end(), later);
        const auto least = [&] {
            std::pop_heap(heap.begin(), heap.end(), later);
            const int n = heap.back().second;
            return heap.pop_back(), n;
        };
        while (heap.size() > 1) {
            const int a = least(), b = least();
            nodes.push_back({nodes[static_cast<size_t>(a)].often + nodes[static_cast<size_t>(b)].often, a, b});
            heap.push_back({nodes.back().often, static_cast<int>(nodes.size()) - 1}), std::push_heap(heap.begin(), heap.end(), later);
        }
        std::vector<uint8_t> deep(nodes.size());
        std::vector<int> count(static_cast<size_t>(most) + 1);
        for (size_t i = nodes.size(); i-- > 0;) {
            const Node& n = nodes[i];
            if (n.left >= 0) deep[static_cast<size_t>(n.left)] = deep[static_cast<size_t>(n.right)] = static_cast<uint8_t>(deep[i] + 1);
            else count[static_cast<size_t>(std::min<int>(deep[i], most))]++;
        }
        uint64_t used = 0;
        for (int b = 1; b <= most; b++) used += static_cast<uint64_t>(count[static_cast<size_t>(b)]) << (most - b);
        for (; used > 1ull << most; used--) {  // some would have been longer: a shorter one gives way each time
            count[static_cast<size_t>(most)]--;
            int b = most - 1;
            while (!count[static_cast<size_t>(b)]) b--;
            count[static_cast<size_t>(b)]--, count[static_cast<size_t>(b) + 1] += 2;
        }
        std::vector<std::pair<uint32_t, int>> order;
        for (int i = 0; i < N; i++)
            if (often[i]) order.push_back({often[i], i});
        std::sort(order.begin(), order.end());
        size_t next = 0;
        for (int b = most; b > 0; b--)
            for (int k = 0; k < count[static_cast<size_t>(b)]; k++) bits[order[next++].second] = static_cast<uint8_t>(b);
        codes();
    }
    void codes() {
        uint32_t next = 0;
        for (int b = 1; b <= 15; b++, next <<= 1)
            for (int i = 0; i < N; i++) {
                if (bits[i] != b) continue;
                uint32_t turned = 0;
                for (int k = 0; k < b; k++) turned |= (next >> k & 1) << (b - 1 - k);
                code[i] = static_cast<uint16_t>(turned), next++;
            }
    }
};

struct Symbols {  // a letter, or length << 16 | how far back
    std::vector<uint32_t> list;
    Code<kLetters> letters;
    Code<kFar> far;
};

void write_block(Bits* out, Symbols* s, bool last) {
    for (const uint32_t v : s->list) {
        if (v < 256) { s->letters.often[v]++; continue; }
        s->letters.often[257 + step_of(kLenFrom, static_cast<int>(v >> 16))]++, s->far.often[step_of(kFarFrom, static_cast<int>(v & 0xffff))]++;
    }
    s->letters.often[kEnd] = 1;
    s->letters.make(15), s->far.make(15);
    int letters = kLetters, far = kFar;
    while (letters > 257 && !s->letters.bits[letters - 1]) letters--;
    while (far > 1 && !s->far.bits[far - 1]) far--;
    Bytes all(s->letters.bits, s->letters.bits + letters);
    all.insert(all.end(), s->far.bits, s->far.bits + far);
    struct Run { uint8_t what, more, n; };
    std::vector<Run> runs;
    Code<kLengths> lengths;
    for (size_t i = 0; i < all.size();) {
        size_t n = 1;
        while (i + n < all.size() && all[i + n] == all[i]) n++;
        const uint8_t v = all[i];
        i += n;
        if (v) runs.push_back({v, 0, 0}), n--;
        while (n) {
            const size_t some = v ? std::min<size_t>(n, 6) : std::min<size_t>(n, 138);
            if (some < 3) runs.push_back({v, 0, 0}), n--;
            else if (v) runs.push_back({16, static_cast<uint8_t>(some - 3), 2}), n -= some;
            else if (some < 11) runs.push_back({17, static_cast<uint8_t>(some - 3), 3}), n -= some;
            else runs.push_back({18, static_cast<uint8_t>(some - 11), 7}), n -= some;
        }
    }
    for (const Run& r : runs) lengths.often[r.what]++;
    lengths.make(7);
    static constexpr uint8_t kOrder[kLengths] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    int told = kLengths;
    while (told > 4 && !lengths.bits[kOrder[told - 1]]) told--;
    out->put(last, 1), out->put(2, 2), out->put(static_cast<uint32_t>(letters - 257), 5), out->put(static_cast<uint32_t>(far - 1), 5), out->put(static_cast<uint32_t>(told - 4), 4);
    for (int i = 0; i < told; i++) out->put(lengths.bits[kOrder[i]], 3);
    for (const Run& r : runs) out->put(lengths.code[r.what], lengths.bits[r.what]), out->put(r.more, r.n);
    for (const uint32_t v : s->list) {
        if (v < 256) { out->put(s->letters.code[v], s->letters.bits[v]); continue; }
        const int length = static_cast<int>(v >> 16), back = static_cast<int>(v & 0xffff), l = step_of(kLenFrom, length), f = step_of(kFarFrom, back);
        out->put(s->letters.code[257 + l], s->letters.bits[257 + l]), out->put(static_cast<uint32_t>(length - kLenFrom[l]), kLenMore[l]);
        out->put(s->far.code[f], s->far.bits[f]), out->put(static_cast<uint32_t>(back - kFarFrom[f]), kFarMore[f]);
    }
    out->put(s->letters.code[kEnd], s->letters.bits[kEnd]);
}

uint32_t big(uint32_t v) { return __builtin_bswap32(v); }
void add(Bytes* out, const void* p, size_t n) { out->insert(out->end(), static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + n); }
void chunk(Bytes* out, const char* name, const uint8_t* body, size_t n) {
    uint32_t table[256];
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++) c = c & 1 ? 0xedb88320u ^ c >> 1 : c >> 1;
        table[i] = c;
    }
    const uint32_t size = big(static_cast<uint32_t>(n));
    add(out, &size, 4);
    const size_t from = out->size();
    add(out, name, 4), add(out, body, n);
    uint32_t sum = ~0u;
    for (size_t i = from; i < out->size(); i++) sum = table[(sum ^ (*out)[i]) & 255] ^ sum >> 8;
    sum = big(~sum);
    add(out, &sum, 4);
}
int paeth(int a, int b, int c) {
    const int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

}

std::vector<uint8_t> deflate(const uint8_t* from, size_t n) {
    Bytes out = {0x78, 0x5e};
    out.reserve(n / 2 + 64);
    Bits bits{out};
    std::vector<int32_t> last(size_t{1} << kHashBits, -kWindow - 1);
    size_t at = 0;
    do {
        const auto s = std::make_unique<Symbols>();
        s->list.reserve(kBlockSymbols);
        while (at < n && s->list.size() < kBlockSymbols) {
            uint32_t four = 0;
            int length = 0;
            if (at + kShortest <= n) {
                memcpy(&four, from + at, 4);
                int32_t& was = last[four * 2654435761u >> (32 - kHashBits)];
                const int64_t back = static_cast<int64_t>(at) - was;
                if (was >= 0 && back <= kWindow) {
                    const size_t most = std::min<size_t>(n - at, kLongest);
                    while (static_cast<size_t>(length) < most && from[at + static_cast<size_t>(length)] == from[static_cast<size_t>(was + length)]) length++;
                }
                was = static_cast<int32_t>(at);
                if (length >= kShortest) s->list.push_back(static_cast<uint32_t>(length) << 16 | static_cast<uint32_t>(back));
            }
            if (length < kShortest) s->list.push_back(from[at]), length = 1;
            at += static_cast<size_t>(length);
        }
        write_block(&bits, s.get(), at >= n);
    } while (at < n);
    bits.close();
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < n;) {
        for (size_t end = std::min(n, i + 5552); i < end; i++) a += from[i], b += a;
        a %= 65521, b %= 65521;
    }
    const uint32_t sum = big(b << 16 | a);
    return add(&out, &sum, 4), out;
}

std::vector<uint8_t> png_write(const uint8_t* rgb, int w, int h) {
    const size_t row = static_cast<size_t>(w) * 3;
    Bytes lines((row + 1) * static_cast<size_t>(h)), tries(row * 4), zero(row);
    for (int y = 0; y < h; y++) {
        const uint8_t *now = rgb + static_cast<size_t>(y) * row, *up = y ? now - row : zero.data();
        uint64_t off[4] = {};
        for (size_t i = 0; i < row; i++) {
            const int a = i >= 3 ? now[i - 3] : 0, b = up[i], c = i >= 3 ? up[i - 3] : 0, v = now[i];
            const uint8_t is[4] = {static_cast<uint8_t>(v - a), static_cast<uint8_t>(v - b), static_cast<uint8_t>(v - (a + b) / 2), static_cast<uint8_t>(v - paeth(a, b, c))};
            for (size_t k = 0; k < 4; k++) tries[k * row + i] = is[k], off[k] += static_cast<uint64_t>(abs(static_cast<int8_t>(is[k])));
        }
        const size_t best = static_cast<size_t>(std::min_element(off, off + 4) - off);
        uint8_t* const to = &lines[static_cast<size_t>(y) * (row + 1)];
        *to = static_cast<uint8_t>(best + 1), memcpy(to + 1, &tries[best * row], row);
    }
    const Bytes body = deflate(lines.data(), lines.size());
    lines = {};
    Bytes out = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    out.reserve(body.size() + 64);
    uint8_t head[13] = {};
    const uint32_t size[2] = {big(static_cast<uint32_t>(w)), big(static_cast<uint32_t>(h))};
    memcpy(head, size, sizeof size), head[8] = 8, head[9] = 2;
    chunk(&out, "IHDR", head, sizeof head), chunk(&out, "IDAT", body.data(), body.size()), chunk(&out, "IEND", nullptr, 0);
    return out;
}

}
}
