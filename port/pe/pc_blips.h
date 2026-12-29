#pragma once
#include "pc_money.h"

namespace vp {
namespace pe {

constexpr uint32_t kPcBlipName = 0xC1B770, kPcStringFree = 0xC1B950, kPcBlipOf = 0x15446D0, kPcString = 0x375E010;
constexpr uint32_t kPcBlipsAsked = 0x4EC8B40; // kPcBlipOf calls this one first

uint64_t pc_blip_call(PcCall which);

}
}
