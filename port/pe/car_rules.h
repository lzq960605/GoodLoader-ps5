// Based on ViceHook (MIT). See THIRD-PARTY.md.
#pragma once
#include <stdint.h>

namespace vp {
namespace pe {

// The handling numbers a mod may ask for, by the names of the game's own files (hashes), and where they lie in the two records of a car that hold them. The same places on 01.002.001 and 01.003.001.
struct CarField { uint32_t name; uint16_t at; };
constexpr CarField kDriveFields[] = {
    {0x6F4437AB, 0x14}, {0x50FEE6C4, 0x18}, {0x91EB9D8B, 0x1C}, {0x837AB9C8, 0x20}, {0xCDB4D0B9, 0x24}, {0x0D90486E, 0x28}, {0x90B105F5, 0x2C}, {0xDA10417C, 0x30},
    {0x3E403B3C, 0x34}, {0x33C2204F, 0x38}, {0x116E4545, 0x3C}, {0x94F73490, 0x40}, {0xA09AA589, 0x44}, {0xF4825837, 0x48}, {0xE3474432, 0x4C}, {0x630D3AB6, 0x50},
    {0xCD3A36A5, 0x54}, {0x45B3E19E, 0x58}, {0x138D6563, 0x5C}, {0x50A21068, 0x60}, {0xF3882348, 0x64}, {0xE04CCCD3, 0x68}, {0x8714A694, 0x6C}, {0x81F82D80, 0x70},
    {0x97489747, 0x74}, {0x7DA8B4B1, 0x78}, {0x5C8717D7, 0x7C}, {0xDFFF1519, 0x80}, {0x70AC2122, 0x84}, {0x2247B8D5, 0x88}, {0x9562EE7A, 0x8C}, {0xEFAB750C, 0x90},
    {0x6641AB8B, 0x94}, {0x3AEF1384, 0x98}, {0xB52D7A76, 0x9C}, {0x5C9AB192, 0xA0}, {0x156E7A10, 0xA4}, {0x589D4EDB, 0xA8}};
constexpr uint32_t kBrakeForce = 0x16AA4AD2, kTractionBias = 0x5AE5DD39, kLowSpeedLoss = 0x320358FF, kSteeringLock = 0x4E509B0D, kHandbrakeForce = 0x69876089,
                   kWheelMass = 0x80EFA1C7, kBrakeBias = 0xDE308644;
constexpr CarField kChassisFields[] = {{kBrakeForce, 0xB4}, {kTractionBias, 0x100}, {kLowSpeedLoss, 0x108}, {kSteeringLock, 0x08}, {kHandbrakeForce, 0xCC}, {kWheelMass, 0x188}, {kBrakeBias, 0xB8}};
constexpr uint32_t kMass = 0x4BC594CB, kSpeedCap = 0x03F0E258, kTurnCap = 0xA53EB712, kGearCount = 0xF74439D3, kFirstRatio = 0x1A356EF1, kGrip = 0x6FAD1258, kMostGears = 16;

enum class CarNumber { None, Drive, Chassis, Grip, GearCount, Ratio, Body };
constexpr CarNumber car_number(uint32_t field, uint16_t* at) {
    for (const CarField& f : kDriveFields)
        if (f.name == field) return *at = f.at, CarNumber::Drive;
    for (const CarField& f : kChassisFields)
        if (f.name == field) return *at = f.at, CarNumber::Chassis;
    if (field == kGrip) return CarNumber::Grip;
    if (field == kGearCount) return CarNumber::GearCount;
    if (field - kFirstRatio < kMostGears) return *at = static_cast<uint16_t>(field - kFirstRatio), CarNumber::Ratio;
    if (field == kMass || field == kSpeedCap || field == kTurnCap) return CarNumber::Body;
    return CarNumber::None;
}
// What such a number may be. A number outside is refused, and a record that holds one is not the record we think it is.
constexpr bool car_number_ok(uint32_t field, float v) {
    if (v - v != 0.f) return false;
    if (field == kTractionBias || field == kBrakeBias) return v >= 0.f && v <= 1.f;
    if (field == kSteeringLock) return v > 0.f && v < 1.571f;
    if (field == kWheelMass) return v > 0.f && v < 1000.f;
    if (field == kMass) return v > 1.f && v < 1e6f;
    if (field == kSpeedCap || field == kTurnCap) return v > 0.f && v < 1e4f;
    if (field - kFirstRatio < kMostGears) return v != 0.f && v > -100.f && v < 100.f;
    if (field == kGearCount) return false;
    if (field == kGrip || field == kBrakeForce || field == kLowSpeedLoss || field == kHandbrakeForce) return v > 0.f && v < 10.f;
    return true;
}

// A number plate: 1 to 8 of A to Z, 0 to 9 and space, made upper case and filled up with spaces on the right. False for anything else.
constexpr int kPlateLetters = 8;
constexpr bool plate_text(const char* text, char out[kPlateLetters]) {
    int n = 0;
    for (; text && text[n]; n++) {
        const char c = text[n] >= 'a' && text[n] <= 'z' ? static_cast<char>(text[n] - 32) : text[n];
        if (n == kPlateLetters || !((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ')) return false;
        out[n] = c;
    }
    for (int i = n; i < kPlateLetters; i++) out[i] = ' ';
    return n > 0;
}
// The same text as the picture numbers of the plate's own letters, packed as the plate's shader wants them: four in each half, the first one highest.
constexpr uint64_t plate_glyphs(const char text[kPlateLetters], uint8_t first_digit, uint8_t first_letter, uint8_t space) {
    uint64_t both = 0;
    for (int i = 0; i < kPlateLetters; i++) {
        const char c = text[i];
        const uint8_t glyph = static_cast<uint8_t>(c >= 'A' && c <= 'Z' ? first_letter + c - 'A' : c >= '0' && c <= '9' ? first_digit + c - '0' : space);
        both |= uint64_t{glyph} << (i / 4 * 32 + 24 - i % 4 * 8);
    }
    return both;
}

}
}
