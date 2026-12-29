#pragma once
#include <atomic>

#include "pack.h"

namespace convert {

struct Item {
    const Pack* pack;
    const Entry* entry;
    std::string path;
    uint64_t size;
};
enum class Did { Written, Same, Failed, Broken, Late };

struct Job {
    std::string folder;
    std::string home;
    int threads = 4;
    size_t budget = size_t{256} << 20;
    double seconds = 0; /* what is not begun by then is left for another time; 0 = all of it */
    void (*told)(void* who, const Item& item, const std::string& name, Did did, uint64_t bytes, Why why) = nullptr;
    void* who = nullptr;
};
constexpr uint64_t kMostPc = uint64_t{256} << 20; /* a file of the PC */
struct Outcome { size_t models, failed; double bytes, seconds, inflating, mending, writing; };

size_t cost_of(const Item& item);
std::vector<Item> models_of(const Pack& pack);
Outcome convert_all(const std::vector<Item>& items, const Job& job);

}
