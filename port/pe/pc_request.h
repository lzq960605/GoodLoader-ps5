#pragma once
#include <stdint.h>

#define VP_PC_MAGIC 0x31474d4943505056ull
#define VP_PC_PIECES 160
#define VP_PC_PAGE 0x4000u
#define VP_ROWS_OFF "layer/rows_off.txt" /* offsets of PC functions that are not to be used, one per line: rows_off.txt in the loader's folder */

struct VpPcPiece { uint32_t rva, size; };
struct VpPcRequest {
    uint64_t magic;
    uint64_t base;
    uint32_t span, count;
    struct VpPcPiece pieces[VP_PC_PIECES];
};
