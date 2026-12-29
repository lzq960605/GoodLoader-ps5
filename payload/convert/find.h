#pragma once
#include <string>
#include <vector>

#include "convert.h"

namespace convert {

struct File { std::string path, top; uint64_t size; int64_t time; };

/* a streamed file of the PC that its graphics chip reads itself: the PS5 wants it different. version: the one this converter and the game know */
struct PcKind { const char* name; uint32_t version; bool trees; };
const PcKind* pc_kind(const std::string& path); /* null for every other file */
std::string ps5_name(const std::string& pc);    /* x.zdr -> x.pdr */

struct Source {
    std::string name;
    std::string index;
    std::vector<std::vector<std::string>> tails;
    std::vector<File> tail_files, loose;
    std::string zip;
    std::string pc; /* the folder of a mod whose files of the PC are in loose; "" = another source */
};

std::vector<File> look(const std::vector<std::string>& roots, int (*off)(const char* entry));
uint64_t stamp_of(const std::vector<File>& files);
std::vector<Source> sources_of(const std::vector<File>& files);
uint64_t print_of(const Source& s, uint32_t rules);
uint64_t sign_of(const File& f); /* another one as soon as the file changes, or what is made of it */
bool ends_with(const std::string& s, const char* end);
std::string base_name(const std::string& path);

}
