#pragma once
#include <stddef.h>
#include <stdint.h>

#include <vector>

namespace convert {

using Bytes = std::vector<uint8_t>;

using Why = const char*;

struct Changed {
    uint32_t sysinfo, gfxinfo;
    uint32_t meshes, vertices, textures;
};
Why model(Bytes& body, uint32_t sysinfo, uint32_t gfxinfo, Changed* out);

Why meshes(Bytes& body, uint32_t* sysinfo, uint32_t* gfxinfo, uint32_t* changed);
Why cages(Bytes& body, uint32_t sysinfo, uint32_t gfxinfo, uint32_t* moved);
Why textures(Bytes& body, uint32_t* sysinfo, uint32_t* gfxinfo, uint32_t* changed);

}
