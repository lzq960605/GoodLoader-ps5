#pragma once
#include <stdint.h>
#include <string.h>

#include "../../payload/head.h"

namespace vp {

constexpr uint64_t kNoMapping = ~uint64_t{0};
struct Mapping { uint64_t begin, end; uint32_t protection; };

// The memory of the process: every mapping that is known, in order. What lies between two of them is not there.
class Mappings {
public:
    int count() const { return count_; }
    void take(const VpMapping* lines, uint32_t n) { memcpy(lines_, lines, (count_ = static_cast<int>(n < VP_MAP_ROOM ? n : VP_MAP_ROOM)) * sizeof *lines_); }
    // The mapping that holds AT or else the next one behind it, kNoMapping when there is none.
    Mapping at(uint64_t at) {
        const int i = last_ = behind(at);
        return i < count_ ? Mapping{begin(i), lines_[i].end, static_cast<uint32_t>(lines_[i].begin & VP_MAP_RIGHTS)} : Mapping{kNoMapping, kNoMapping, 0};
    }
    bool holds(uint64_t from, uint64_t to, uint32_t protection) {
        const Mapping m = at(from);
        return m.begin <= from && m.end >= to && (m.protection & protection) == protection;
    }
    // [from, to), whole pages, is mapped with these rights now or, without THERE, gone. What reaches beyond its ends stays as it was.
    void set(uint64_t from, uint64_t to, uint32_t protection, bool there) {
        const int first = behind(from);
        int last = first, n = 0;
        while (last < count_ && begin(last) < to) last++;
        VpMapping now[3];
        if (first < last && begin(first) < from) now[n++] = {lines_[first].begin, from};
        if (there) now[n++] = {from | (protection & VP_MAP_RIGHTS), to};
        if (first < last && lines_[last - 1].end > to) now[n++] = {to | (lines_[last - 1].begin & VP_MAP_RIGHTS), lines_[last - 1].end};
        if (count_ + n - (last - first) > static_cast<int>(VP_MAP_ROOM)) return;
        memmove(&lines_[first + n], &lines_[last], static_cast<size_t>(count_ - last) * sizeof *lines_);
        memcpy(&lines_[first], now, static_cast<size_t>(n) * sizeof *now), count_ += n - (last - first);
    }

private:
    uint64_t begin(int i) const { return lines_[i].begin & ~uint64_t{VP_MAP_RIGHTS}; }
    bool is_behind(int i, uint64_t at) const { return i >= 0 && i <= count_ && (!i || lines_[i - 1].end <= at) && (i == count_ || lines_[i].end > at); }
    int behind(uint64_t at) const { // the first one that ends behind AT
        if (is_behind(last_ + 1, at)) return last_ + 1; // the next step of a walk
        if (is_behind(last_, at)) return last_;
        int lo = 0, hi = count_;
        while (lo < hi) {
            const int mid = (lo + hi) / 2;
            if (lines_[mid].end <= at) lo = mid + 1;
            else hi = mid;
        }
        return lo;
    }
    VpMapping lines_[VP_MAP_ROOM];
    int count_ = 0, last_ = 0;
};

}
