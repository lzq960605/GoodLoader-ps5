// The zip maker (runs on any computer). Given a file name it writes the zip there: any unzip -t has to take it.
#include <assert.h>
#include <stdio.h>

#include "../port/pe/zip.h"

int main(int argc, char** argv) {
    assert(vp::pe::zip_crc("123456789", 9) == 0xCBF43926u);
    vp::pe::Zip zip((2026u - 1980) << 25 | 12u << 21 | 28u << 16 | 18u << 11);
    static char big[70000];
    for (size_t i = 0; i < sizeof big; i++) big[i] = static_cast<char>(i * 7);
    zip.add("info.txt", "hello\n", 6), zip.add("empty.log", nullptr, 0), zip.add("zażółć.ini", big, sizeof big);
    const vp::pe::Bytes* const all = zip.finish();
    assert(all && zip.count() == 3);
    if (argc > 1) {
        FILE* const f = fopen(argv[1], "wb");
        assert(f && fwrite(all->p, 1, all->n, f) == all->n && !fclose(f));
    }
    puts("zip: ok");
}
