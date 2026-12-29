#pragma once
#include "except.h"

namespace vp {
namespace pe {

// A read has failed at r->rip where there should have been memory: the instruction is done again with zeros for what it could not read, and the code goes on
// behind it. False: it does more than read, or it is not one we know; then nothing has changed.
bool read_zeros(FaultRegs* r);

}
}
