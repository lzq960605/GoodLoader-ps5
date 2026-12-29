#include "bc7.h"

#include <string.h>

namespace vp {
namespace ui {
namespace {

constexpr int kWeight[16] = {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};

struct Bits {
    uint64_t v[2];
    int at;
    uint32_t get(int n) {
        uint32_t x = 0;
        for (int i = 0; i < n; i++, at++) x |= static_cast<uint32_t>(v[at >> 6] >> (at & 63) & 1) << i;
        return x;
    }
};

struct End { int c[4], low; };
int value(const End& e, int c) { return e.c[c] * 2 + e.low; }

using Row = float __attribute__((ext_vector_type(16)));
using Ints = int __attribute__((ext_vector_type(16)));
using Pixels = uint32_t __attribute__((ext_vector_type(16)));
using Color = float __attribute__((ext_vector_type(4)));
using Levels = int __attribute__((ext_vector_type(4)));

float total(Row v) {
    const auto half = v.lo + v.hi;
    const auto part = half.lo + half.hi;
    return part.x + part.y + part.z + part.w;
}
float total(Color v) { return v.x + v.y + v.z + v.w; }
float least_of(Row v) {
    const auto half = __builtin_elementwise_min(v.lo, v.hi);
    const auto part = __builtin_elementwise_min(half.lo, half.hi);
    const auto pair = __builtin_elementwise_min(part.lo, part.hi);
    return pair.x < pair.y ? pair.x : pair.y;
}
float most_of(Row v) { return -least_of(-v); }

End nearest(Color v) {
    End best{};
    float least = 1e30f;
    for (int low = 0; low < 2; low++) {
        if (v.w >= 254.5f && !low) continue;
        if (v.w <= 0.5f && low) continue;
        const float l = static_cast<float>(low);
        const Color most = 127, none = 0;
        const Levels c = __builtin_convertvector(__builtin_elementwise_max(__builtin_elementwise_min((v - l) * 0.5f + 0.5f, most), none), Levels);
        const Color d = v - (__builtin_convertvector(c, Color) * 2 + l);
        const float off = total(d * d);
        if (off < least) least = off, best = End{{c.x, c.y, c.z, c.w}, low};
    }
    return best;
}

void write(End a, End b, uint8_t index[16], uint8_t out[16]) {
    if (index[0] > 7) {
        const End t = a;
        a = b, b = t;
        for (int i = 0; i < 16; i++) index[i] = static_cast<uint8_t>(15 - index[i]);
    }
    uint64_t v[2] = {1u << 6, static_cast<uint64_t>(b.low) | static_cast<uint64_t>(index[0]) << 1};
    for (int c = 0; c < 4; c++) v[0] |= static_cast<uint64_t>(a.c[c] | b.c[c] << 7) << (7 + 14 * c);
    v[0] |= static_cast<uint64_t>(a.low) << 63;
    for (int i = 1; i < 16; i++) v[1] |= static_cast<uint64_t>(index[i]) << (4 * i);
    memcpy(out, v, 16);
}

void straight(Pixels px, Row v[4]) {
    v[3] = __builtin_convertvector(px >> 24, Row);
    for (int c = 0; c < 3; c++) v[c] = __builtin_convertvector(px >> static_cast<uint32_t>(16 - 8 * c) & 255u, Row);
    const float clearest = least_of(v[3]);
    if (clearest >= 255.f) return;
    const Row one = 1, most = 255, k = 255.f / __builtin_elementwise_max(v[3], one);
    for (int c = 0; c < 3; c++) v[c] = __builtin_elementwise_min(v[c] * k, most);
    const float weight = total(v[3]);
    if (clearest > 0 || weight <= 0) return;
    const Ints unseen = v[3] == 0.f;
    for (int c = 0; c < 3; c++) {
        const Row mean = total(v[c] * v[3]) / weight;
        v[c] = unseen ? mean : v[c];
    }
}

bool main_axis(const Row v[4], float axis[4]) {
    float wide = 0;
    int most = 0;
    for (int c = 0; c < 4; c++) {
        const float w = most_of(v[c]) - least_of(v[c]);
        if (w > wide) wide = w, most = c;
    }
    for (int c = 0; c < 4; c++) axis[c] = c == most ? 1.f : 0.f;
    if (wide < 1.f) return false;
    for (int turn = 0; turn < 2; turn++) {
        const Row along = v[0] * axis[0] + v[1] * axis[1] + v[2] * axis[2] + v[3] * axis[3];
        float next[4], size = 0;
        for (int c = 0; c < 4; c++) next[c] = total(along * v[c]), size += next[c] < 0 ? -next[c] : next[c];
        if (size < 1e-6f) return false;
        for (int c = 0; c < 4; c++) axis[c] = next[c] / size;
    }
    return true;
}

struct Tones {
    uint8_t of[65];
    constexpr Tones() : of() {
        for (int w = 0, k = 0; w <= 64; w++) {
            while (k < 15 && kWeight[k + 1] - w < w - kWeight[k]) k++;
            of[w] = static_cast<uint8_t>(k);
        }
    }
};
constexpr Tones kTones;

void flat(Color v, uint8_t out[16]) {
    uint8_t index[16] = {};
    const End e = nearest(v);
    write(e, e, index, out);
}

}

void bc7_encode(const uint32_t px[16], uint8_t out[16]) {
    Pixels p;
    memcpy(&p, px, sizeof p);
    uint32_t differ = 0;
    for (int i = 1; i < 16; i++) differ |= px[i] ^ px[0];
    Row v[4];
    straight(p, v);
    if (!differ) return flat(Color{v[0].s0, v[1].s0, v[2].s0, v[3].s0}, out);
    float mean[4], axis[4];
    for (int c = 0; c < 4; c++) mean[c] = total(v[c]) / 16, v[c] -= mean[c];
    const Color middle = {mean[0], mean[1], mean[2], mean[3]};
    if (!main_axis(v, axis)) return flat(middle, out);

    const Color way = {axis[0], axis[1], axis[2], axis[3]}, none = 0, full = 255;
    const Row along = (v[0] * axis[0] + v[1] * axis[1] + v[2] * axis[2] + v[3] * axis[3]) / total(way * way);
    const End a = nearest(__builtin_elementwise_max(__builtin_elementwise_min(middle + least_of(along) * way, full), none));
    const End b = nearest(__builtin_elementwise_max(__builtin_elementwise_min(middle + most_of(along) * way, full), none));
    float span = 0;
    Row t = 0;
    for (int c = 0; c < 4; c++) {
        const float start = static_cast<float>(value(a, c)), step = static_cast<float>(value(b, c)) - start;
        t += (v[c] + (mean[c] - start)) * step, span += step * step;
    }
    uint8_t index[16] = {};
    if (span > 0) {
        const Row last = 64, first = 0;
        const Ints w = __builtin_convertvector(__builtin_elementwise_max(__builtin_elementwise_min(t * (64 / span) + 0.5f, last), first), Ints);
        for (int i = 0; i < 16; i++) index[i] = kTones.of[w[i]];
    }
    write(a, b, index, out);
}

void bc7_white(const uint8_t alpha[16], uint8_t out[16]) {
    uint32_t low = 255, high = 0;
    for (int i = 0; i < 16; i++) low = alpha[i] < low ? alpha[i] : low, high = alpha[i] > high ? alpha[i] : high;
    const uint32_t span = high - low;
    uint32_t index[16] = {};
    for (int i = 0; span && i < 16; i++) index[i] = ((alpha[i] - low) * 15 + span / 2) / span;
    if (index[0] > 7) {  // the first pixel's index has one bit less
        const uint32_t was = low;
        low = high, high = was;
        for (uint32_t& i : index) i = 15 - i;
    }
    uint64_t half[2] = {0x40, high & 1};
    for (int i = 0; i < 6; i++) half[0] |= uint64_t{127} << (7 + 7 * i);
    half[0] |= uint64_t{low >> 1} << 49 | uint64_t{high >> 1} << 56 | uint64_t{low & 1} << 63;
    for (int i = 0; i < 16; i++) half[1] |= uint64_t{index[i]} << (i ? 4 * i : 1);
    memcpy(out, half, sizeof half);
}

void bc7_decode(const uint8_t in[16], uint32_t px[16]) {
    Bits r{};
    memcpy(r.v, in, 16);
    r.at = 7;
    End e[2];
    for (int c = 0; c < 4; c++) e[0].c[c] = static_cast<int>(r.get(7)), e[1].c[c] = static_cast<int>(r.get(7));
    e[0].low = static_cast<int>(r.get(1)), e[1].low = static_cast<int>(r.get(1));
    for (int i = 0; i < 16; i++) {
        const int w = kWeight[r.get(i ? 4 : 3)];
        uint32_t p = 0;
        for (int c = 0; c < 4; c++) {
            const uint32_t v = static_cast<uint32_t>((value(e[0], c) * (64 - w) + value(e[1], c) * w + 32) >> 6);
            p |= v << (c == 3 ? 24 : 16 - 8 * c);
        }
        px[i] = p;
    }
}

}
}
