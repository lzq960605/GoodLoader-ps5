#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

namespace vp {
namespace pe {

struct Bytes {
    char* p = nullptr;
    size_t n = 0, room = 0;
    bool ok = true;
    Bytes() = default;
    Bytes(const Bytes&) = delete;
    Bytes& operator=(const Bytes&) = delete;
    ~Bytes() { free(p); }
    void add(const void* from, size_t size) {
        if (n + size > room) {
            const size_t want = (n + size) * 2 + 256;
            char* const more = static_cast<char*>(malloc(want));
            if (!more) return void(ok = false);
            if (n) memcpy(more, p, n);
            free(p), p = more, room = want;
        }
        if (size) memcpy(p + n, from, size), n += size;
    }
    void text(const char* s) { add(s, strlen(s)); }
    void u16(uint32_t v) { const uint8_t b[2] = {static_cast<uint8_t>(v), static_cast<uint8_t>(v >> 8)}; add(b, 2); }
    void u32(uint32_t v) { u16(v), u16(v >> 16); }
};

inline uint32_t zip_crc(const void* data, size_t n) {
    uint32_t c = ~0u;
    for (const uint8_t* p = static_cast<const uint8_t*>(data); n--; p++) {
        c ^= *p;
        for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1)));
    }
    return ~c;
}

// A zip of files as they are, nothing is packed. WHEN: the date and time of a DOS file, the date in the high half.
class Zip {
public:
    explicit Zip(uint32_t when) : when_(when) {}
    void add(const char* name, const void* data, size_t n) {
        const uint32_t crc = zip_crc(data, n), at = static_cast<uint32_t>(files_.n), size = static_cast<uint32_t>(n);
        const auto facts = [&](Bytes& to) { to.u16(20), to.u16(kUtf8), to.u16(0), to.u32(when_), to.u32(crc), to.u32(size), to.u32(size), to.u16(static_cast<uint32_t>(strlen(name))), to.u16(0); };
        files_.u32(0x04034B50), facts(files_), files_.text(name), files_.add(data, n);
        list_.u32(0x02014B50), list_.u16(20), facts(list_), list_.u16(0), list_.u16(0), list_.u16(0), list_.u32(0), list_.u32(at), list_.text(name);
        count_++;
    }
    // The whole file, null when the memory ran out.
    const Bytes* finish() {
        const uint32_t at = static_cast<uint32_t>(files_.n), size = static_cast<uint32_t>(list_.n);
        files_.add(list_.p, list_.n);
        files_.u32(0x06054B50), files_.u16(0), files_.u16(0), files_.u16(count_), files_.u16(count_), files_.u32(size), files_.u32(at), files_.u16(0);
        return files_.ok && list_.ok ? &files_ : nullptr;
    }
    uint32_t count() const { return count_; }

private:
    static constexpr uint32_t kUtf8 = 0x0800;
    const uint32_t when_;
    uint32_t count_ = 0;
    Bytes files_, list_;
};

}
}
