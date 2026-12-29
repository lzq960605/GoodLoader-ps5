// The PNG writer (port/pe/png_write): what it writes is read again by stb_image, and by zlib when AIRBOAT_LOOK names a file to keep.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../port/pe/png_write.h"

#define STB_IMAGE_IMPLEMENTATION
#include "../ref/stb/stb_image.h"

using namespace vp::pe;

static void there_and_back(const std::vector<uint8_t>& rgb, int w, int h, const char* what) {
    const std::vector<uint8_t> png = png_write(rgb.data(), w, h);
    int gw, gh, n;
    uint8_t* const got = stbi_load_from_memory(png.data(), static_cast<int>(png.size()), &gw, &gh, &n, 3);
    assert(got && gw == w && gh == h && !memcmp(got, rgb.data(), rgb.size()));
    free(got);
    printf("%s: %d x %d in %zu KB, %.0f %% of the pixels\n", what, w, h, png.size() >> 10, 100. * static_cast<double>(png.size()) / static_cast<double>(rgb.size()));
}

int main(int argc, char** argv) {
    srand(1);
    for (const size_t n : {size_t{0}, size_t{1}, size_t{3}, size_t{70000}, size_t{300000}}) {
        std::vector<uint8_t> v(n);
        for (size_t i = 0; i < n; i++) v[i] = static_cast<uint8_t>(n == 70000 ? 7 : rand() % 3 ? i / 100 : static_cast<size_t>(rand()));
        const std::vector<uint8_t> z = deflate(v.data(), n);
        int size;
        char* const got = stbi_zlib_decode_malloc_guesssize(reinterpret_cast<const char*>(z.data()), static_cast<int>(z.size()), 1024, &size);
        assert(got && size == static_cast<int>(n) && !memcmp(got, v.data(), n));
        free(got);
    }
    for (const int w : {1, 2, 5, 333}) {
        std::vector<uint8_t> noise(static_cast<size_t>(w) * 77 * 3), flat(noise.size(), 90);
        for (uint8_t& b : noise) b = static_cast<uint8_t>(rand());
        there_and_back(noise, w, 77, "noise"), there_and_back(flat, w, 77, "one colour");
    }
    std::vector<uint8_t> odd(640 * 360 * 3);  // few of some bytes, very many of others: codes that want to be longer than they may
    for (size_t i = 0; i < odd.size(); i++) {
        int k = 0;
        while (k < 40 && rand() % 2) k++;
        odd[i] = static_cast<uint8_t>(k * 6);
    }
    there_and_back(odd, 640, 360, "uneven");
    if (argc > 1) {
        int w, h, n;
        uint8_t* const px = stbi_load(argv[1], &w, &h, &n, 3);
        assert(px);
        there_and_back(std::vector<uint8_t>(px, px + static_cast<size_t>(w) * static_cast<size_t>(h) * 3), w, h, argv[1]);
    }
    puts("png: ok");
}
