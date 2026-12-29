#pragma once
#include <stddef.h>

#include "pc_request.h"

namespace vp {
namespace pe {
VpPcRequest* pc_request();
bool pc_code_install();
int pc_code_confirmed(); // how many places have them
void pc_code_confirm(const uint8_t* file, size_t size); // takes the first bytes of the PC game's functions out of a mod's file (before any mod runs)
enum class PcHook : uint8_t { Ok, Unknown, Different, Taken };
PcHook pc_hook(uint64_t rva, uint64_t detour, uint64_t* original, const uint8_t* expected, uint32_t n);
bool pc_unhook(uint64_t rva);
bool pc_hooked(uint64_t rva);
uint64_t pc_leads_to(uint64_t rva); // the address a call or jump of a mod at this place ends up at
}
}
