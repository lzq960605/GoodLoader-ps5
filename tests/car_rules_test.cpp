// clang++ -std=c++17 -Wall -Wextra tests/car_rules_test.cpp -o /tmp/car_rules_test && /tmp/car_rules_test
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../port/pe/car_rules.h"

using namespace vp::pe;

static bool plate(const char* in, const char* want) {
    char out[kPlateLetters + 1] = {};
    const bool ok = plate_text(in, out);
    return want ? ok && !strcmp(out, want) : !ok;
}

int main() {
    uint16_t at = 0;
    assert(car_number(0xB52D7A76, &at) == CarNumber::Drive && at == 0x9C);  // top speed
    assert(car_number(0x138D6563, &at) == CarNumber::Drive && at == 0x5C);  // upshift
    assert(car_number(kSteeringLock, &at) == CarNumber::Chassis && at == 8);
    assert(car_number(kFirstRatio, &at) == CarNumber::Ratio && at == 0);
    assert(car_number(kFirstRatio + 15, &at) == CarNumber::Ratio && at == 15);
    assert(car_number(kFirstRatio + 16, &at) == CarNumber::None && car_number(kFirstRatio - 1, &at) == CarNumber::None);
    assert(car_number(kMass, &at) == CarNumber::Body && car_number(kGrip, &at) == CarNumber::Grip && car_number(kGearCount, &at) == CarNumber::GearCount);
    assert(car_number(0, &at) == CarNumber::None);

    const float none = __builtin_nanf(""), endless = __builtin_inff();
    assert(!car_number_ok(kMass, none) && !car_number_ok(0xB52D7A76, endless) && car_number_ok(0xB52D7A76, 74.35f));
    assert(!car_number_ok(kMass, 1.f) && car_number_ok(kMass, 1565.f) && !car_number_ok(kSpeedCap, 0.f) && car_number_ok(kSpeedCap, 8.f));
    assert(!car_number_ok(kGearCount, 5.f) && !car_number_ok(kFirstRatio, 0.f) && car_number_ok(kFirstRatio, -3.06f) && !car_number_ok(kFirstRatio + 1, 100.f));
    assert(car_number_ok(kBrakeBias, 0.f) && car_number_ok(kBrakeBias, 1.f) && !car_number_ok(kBrakeBias, 1.01f) && !car_number_ok(kSteeringLock, 1.6f));
    assert(!car_number_ok(kGrip, 0.f) && !car_number_ok(kGrip, 10.f) && car_number_ok(kWheelMass, 190.f) && !car_number_ok(kWheelMass, 1000.f));

    assert(plate("AH3  76Y", "AH3  76Y") && plate("abc", "ABC     ") && plate(" ", "        "));
    assert(plate("", nullptr) && plate(nullptr, nullptr) && plate("123456789", nullptr) && plate("AB-12", nullptr));
    // digits from 10, letters from 20, the space is 99: four letters in each half, the first one highest
    assert(plate_glyphs("A1 B    ", 10, 20, 99) == ((uint64_t{0x63636363} << 32) | (20u << 24 | 11u << 16 | 99u << 8 | 21u)));
    assert(plate_glyphs("0000Z9ZZ", 10, 20, 99) == ((uint64_t{45u << 24 | 19u << 16 | 45u << 8 | 45u} << 32) | 0x0A0A0A0A));
    puts("car rules: ok");
}
