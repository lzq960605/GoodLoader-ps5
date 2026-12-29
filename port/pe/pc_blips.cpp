// Four functions of the PC game around the name of a blip: the blip of an id, a string made of a text, the blip's name, and the string freed again.
// The PS5 game has the same four over the same record (id at +0x140, name at +0x130) and the same string, so each hands over to the game's own.
#include "pc_blips.h"

#include "host_blips.h"
#include "vicehook.h"

namespace vp {
namespace pe {
namespace {

struct String { char* text; uint32_t hash; };
static_assert(sizeof(String) == 16, "a caller has this much room for it");

// Only on the thread of the game's scripts: the string and the name take memory from what the game keeps for its own threads.
void blips_asked() { // the game then knows that somebody works on its blips
    if (tick_thread()) *reinterpret_cast<volatile uint8_t*>(VP_BLIPS_ASKED) = 1;
}
uint64_t blip_of(int id) { return tick_thread() ? marker_record(id) : 0; }
String* string_make(String* out, const char* text, uint8_t keep) {
    if (!out) return nullptr;
    *out = {};
    if (tick_thread()) reinterpret_cast<void (*)(String*, const char*, int)>(VP_STRING_MAKE_FN)(out, text, keep);
    return out;
}
void blip_name(uint64_t blip, const String* name) {
    if (blip && name && tick_thread()) reinterpret_cast<void (*)(uint64_t, const String*)>(VP_BLIP_NAME_FN)(blip, name);
}
void string_free(String* s) {
    if (s && tick_thread()) reinterpret_cast<void (*)(String*)>(VP_STRING_FREE_FN)(s);
}

}

uint64_t pc_blip_call(PcCall which) {
    switch (which) {
    case PcCall::BlipOf: return reinterpret_cast<uint64_t>(&Ms<&blip_of>::call);
    case PcCall::BlipsAsked: return reinterpret_cast<uint64_t>(&Ms<&blips_asked>::call);
    case PcCall::String: return reinterpret_cast<uint64_t>(&Ms<&string_make>::call);
    case PcCall::BlipName: return reinterpret_cast<uint64_t>(&Ms<&blip_name>::call);
    case PcCall::StringFree: return reinterpret_cast<uint64_t>(&Ms<&string_free>::call);
    default: return 0;
    }
}

}
}
