#pragma once
#include <stdint.h>

#include "../../host/core/who.h"
#include "abi.h"
#include "image.h"

namespace vp {
namespace pe {

uint32_t guard_add(const char* file); // the number of this mod, 0 = no room
void guard_image(uint32_t mod, const Image& image); // from here on its addresses are known
void guard_loaded(uint32_t mod);
void guard_failed(uint32_t mod, const char* format, ...) __attribute__((format(printf, 2, 3))); // also logs the reason
uint32_t guard_at(uint64_t address); // the mod whose image holds it, 0 = none
struct Spot { const char* name; uint64_t offset; uint32_t mod; };
// Whose code an address is. A word from a stack counts in a mod only where a call can come back to.
bool guard_spot(uint64_t address, bool from_stack, Spot* out);
bool guard_layer(uint64_t address); // our own code
void guard_asked(); // the mod that runs closes the game on purpose: a crash only when it does so right after its start (payload/watchmods.h)
template <class R, class... A> uint32_t guard_at(MsFn<R, A...> fn) { return guard_at(reinterpret_cast<uint64_t>(fn)); }

// While one of these lives, that mod is the one that runs: the log names it and a crash is laid to its account. Around every call into a mod.
class Inside {
public:
    Inside(uint32_t mod, uint32_t does) : before_(who()) {
        if (mod) who_set(mod | does << 8);
    }
    ~Inside() { who_set(before_); }
    Inside(const Inside&) = delete;
    Inside& operator=(const Inside&) = delete;

private:
    const uint32_t before_;
};

}
}
