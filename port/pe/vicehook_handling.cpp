#include "../../host/core/cars.h"
#include "car_rules.h"
#include "vicehook.h"

namespace vp {
namespace pe {
namespace {

// One number of one vehicle: where it stands now. OWNER is the thing it is in; the game makes that anew when the vehicle gets other parts.
struct Place { uint64_t owner; float* at[kMostWheels]; int count; };

// The drive record belongs to the model, so a vehicle that gets a number of its own first gets a copy of it.
constexpr int kMostCopies = 64;
constexpr uint32_t kRecordSize = 0xF8, kStillReadMs = 1000;
struct Copy { WorldRef car; uint64_t mine; uint32_t left; };
Copy g_copies[kMostCopies];
bool ours(uint64_t record) {
    for (const Copy& c : g_copies)
        if (c.mine && c.mine == record) return true;
    return false;
}
uint64_t own_copy(const WorldRef& car, uint64_t place) {
    const uint64_t now = *reinterpret_cast<const uint64_t*>(place);
    if (ours(now)) return now;
    Copy* free_one = nullptr;
    for (Copy& c : g_copies) {
        if (same_entity(c.car, car)) { free_one = &c; break; }
        if (!free_one && !(c.car.a || c.car.b) && (!c.mine || host_ms() - c.left > kStillReadMs)) free_one = &c;
    }
    if (!free_one) return 0;
    if (!free_one->mine) free_one->mine = reinterpret_cast<uint64_t>(malloc(kRecordSize + 8));
    if (!free_one->mine) return 0;
    memcpy(reinterpret_cast<void*>(free_one->mine), reinterpret_cast<const void*>(now), kRecordSize);
    free_one->car = car;
    __atomic_store_n(reinterpret_cast<uint64_t*>(place), free_one->mine, __ATOMIC_RELEASE);
    return free_one->mine;
}

constexpr uint32_t kGripAt = 0xB08, kRatios = 0x38, kRatioCount = 0x40, kMassAt = 0x4C, kSpeedCapAt = 0x64, kTurnCapAt = 0x68;
bool chassis_ok(uint64_t record) {
    for (const CarField& f : kChassisFields)
        if (!car_number_ok(f.name, *reinterpret_cast<const float*>(record + f.at))) return false;
    const float* const lock = reinterpret_cast<const float*>(record + 8);
    const float one = lock[0] * lock[1];  // the lock and one through it stand side by side
    return one > 0.99f && one < 1.01f;
}
bool find(const WorldRef& who, uint32_t field, bool to_write, Place* out) {
    uint32_t car;
    uint16_t at = 0;
    const uint64_t object = car_object(who, &car);
    *out = {};
    if (!object) return false;
    const auto one = [&](uint64_t owner, uint64_t where) { return *out = {owner, {reinterpret_cast<float*>(where)}, 1}, true; };
    switch (car_number(field, &at)) {
    case CarNumber::Drive: {
        const uint64_t place = car_drive_place(car), record = !place ? 0 : to_write ? own_copy(who, place) : *reinterpret_cast<const uint64_t*>(place);
        return record && one(record, record + at);
    }
    case CarNumber::Chassis: {
        const uint64_t record = car_chassis(car, to_write);
        return record && chassis_ok(record) && one(record, record + at);
    }
    case CarNumber::Grip: {
        uint64_t wheels[kMostWheels];
        const int n = car_wheels(who, wheels);
        for (int i = 0; i < n; i++) {
            out->at[i] = reinterpret_cast<float*>(wheels[i] + kGripAt);
            if (!car_number_ok(kGrip, *out->at[i])) return false;
        }
        return out->owner = n ? wheels[0] : 0, out->count = n, n > 0;
    }
    case CarNumber::Ratio:
    case CarNumber::GearCount: {
        const uint64_t drive = car_part(car, kCarDrive), ratios = drive ? *reinterpret_cast<const uint64_t*>(drive + kRatios) : 0;
        const uint32_t count = ratios > 0xffff ? *reinterpret_cast<const uint32_t*>(drive + kRatioCount) : 0;
        const float* const r = reinterpret_cast<const float*>(ratios);
        if (count < 2 || count > kMostGears || !(r[0] < 0.f && r[0] > -100.f) || !(r[1] > 0.f && r[1] < 100.f)) return false;
        if (field == kGearCount) return out->owner = count, true;
        return at < count && one(ratios, ratios + at * 4u);
    }
    case CarNumber::Body: {
        const uint64_t weights = car_weights(object);
        const float* const mass = reinterpret_cast<const float*>(weights + kMassAt);
        if (!weights || !car_number_ok(kMass, mass[0]) || !(mass[4] > 0.f && mass[4] < 1.f)) return false;
        const uint64_t where = weights + (field == kMass ? kMassAt : field == kSpeedCap ? kSpeedCapAt : kTurnCapAt);
        return car_number_ok(field, *reinterpret_cast<const float*>(where)) && one(weights, where);
    }
    case CarNumber::None: break;
    }
    return false;
}

constexpr int kMostHeld = 256;
struct Held { WorldRef car; uint32_t field; float value; uint64_t owner, body; int count; float stock[kMostWheels]; };
Held g_held[kMostHeld];
int g_held_count;

void put(const WorldRef& car, Held& h, const Place& p, const float* values, bool same_for_all) {
    for (int i = 0; i < p.count; i++) {
        const float v = values[same_for_all ? 0 : i];
        *p.at[i] = v;
        if (h.field == kSteeringLock) p.at[i][1] = 1.f / v;
        if (h.field == kMass) p.at[i][4] = 1.f / v;
    }
    uint32_t number;
    if (h.field == kMass && same_for_all) h.body = car_weight_hold(car_object(car, &number), values[0]);
}
void keep_stock(Held& h, const Place& p) {
    h.owner = p.owner, h.count = p.count;
    for (int i = 0; i < p.count; i++) h.stock[i] = *p.at[i];
}
void forget(int i) { g_held[i] = g_held[--g_held_count]; }

int handling_get(WorldRef car, uint32_t field, float* out) {
    Place p;
    if (!out || !tick_thread() || !find(car, field, false, &p)) return 0;
    return *out = field == kGearCount ? static_cast<float>(p.owner) : *p.at[0], 1;
}
int handling_set(WorldRef car, uint32_t field, float value) {
    Place p;
    if (!car_number_ok(field, value) || !tick_thread() || !find(car, field, true, &p)) return 0;
    int i = 0;
    while (i < g_held_count && !(g_held[i].field == field && same_entity(g_held[i].car, car))) i++;
    if (i == kMostHeld) return 0;
    if (i == g_held_count) g_held[g_held_count++] = {car, field, value, 0, 0, 0, {}}, keep_stock(g_held[i], p);
    g_held[i].value = value;
    put(car, g_held[i], p, &value, true);
    if (field != kMass || g_held[i].body) return 1;
    put(car, g_held[i], p, g_held[i].stock, false);  // a body of another kind: the game would weigh it anew at once
    return forget(i), 0;
}
void handling_reset(WorldRef car) {
    const bool all = !(car.a || car.b);
    if (!tick_thread()) return;
    for (int i = g_held_count; i-- > 0;) {
        Held& h = g_held[i];
        Place p;
        if (!all && !same_entity(h.car, car)) continue;
        const bool there = entity_there(h.car);
        if (h.body) car_weight_let_go(h.body, there);
        if (there && find(h.car, h.field, false, &p) && p.owner == h.owner && p.count == h.count) put(h.car, h, p, h.stock, false);
        forget(i);
    }
    for (Copy& c : g_copies) {
        uint32_t number;
        if (!(c.car.a || c.car.b) || (!all && !same_entity(c.car, car))) continue;
        const uint64_t place = car_object(c.car, &number) ? car_drive_place(number) : 0, model = place ? car_drive(number) : 0;
        if (model && *reinterpret_cast<const uint64_t*>(place) == c.mine) __atomic_store_n(reinterpret_cast<uint64_t*>(place), model, __ATOMIC_RELEASE);
        if (!place || model) c.car = {}, c.left = host_ms();
    }
}
// The game puts its own numbers back now and then, and makes a record anew when a vehicle gets other parts.
void hold() {
    for (int i = g_held_count; i-- > 0;) {
        Held& h = g_held[i];
        Place p;
        if (!entity_there(h.car)) {
            if (h.body) car_weight_let_go(h.body, false);
            forget(i);
            continue;
        }
        if (!find(h.car, h.field, true, &p)) continue;  // far away: nothing of it is there to drive
        if (p.owner != h.owner) {
            if (h.body) car_weight_let_go(h.body, false), h.body = 0;
            keep_stock(h, p);
        }
        bool same = h.field != kMass || h.body;
        for (int k = 0; k < p.count; k++) same = same && *p.at[k] == h.value;
        if (!same) put(h.car, h, p, &h.value, true);
    }
    for (Copy& c : g_copies)
        if ((c.car.a || c.car.b) && !entity_there(c.car)) c.car = {}, c.left = host_ms();
}

struct Wheel { float radius, turning, load, drive; uint32_t driven; };
int wheels(WorldRef car, Wheel* out, int cap) {
    constexpr uint32_t kRadius = 0xA7C, kLoad = 0xBBC, kHub = 0x1188, kFlags = 0x1198, kDrive = 0x08, kTurning = 0x14;
    constexpr uint8_t kDriven = 0x10;
    if (cap < 0 || (cap && !out) || !tick_thread()) return -1;
    uint64_t all[kMostWheels];
    const int n = car_wheels(car, all);
    const auto number_at = [](uint64_t p) { return *reinterpret_cast<const float*>(p); };
    for (int i = 0; i < n && i < cap; i++) {
        const uint64_t hub = *reinterpret_cast<const uint64_t*>(all[i] + kHub);
        out[i] = {number_at(all[i] + kRadius), hub ? number_at(hub + kTurning) : 0.f, number_at(all[i] + kLoad), hub ? number_at(hub + kDrive) : 0.f,
                  (*reinterpret_cast<const uint8_t*>(all[i] + kFlags) & kDriven) != 0};
    }
    return n;
}

int pedal(WorldRef car, int which, float value, int ms) {
    constexpr uint32_t kPedals[] = {0xEA0151DC, 0x0E83633C};
    constexpr int kMostMs = 200;
    uint32_t number;
    if (which < 0 || which > 1 || !(value >= 0.f && value <= 1.f) || ms < 1 || ms > kMostMs || !tick_thread() || !car_object(car, &number)) return 0;
    return car_input(number, kPedals[which], value, static_cast<uint32_t>(ms));
}

int plate_get(WorldRef car, char* out, int cap) {
    uint32_t number;
    CarPlate p;
    if (out && cap > 0) *out = 0;
    if (!out || cap <= kPlateSize || !tick_thread() || !car_object(car, &number) || !car_plate(number, &p)) return 0;
    car_plate_read(p, out);
    for (int i = 0; i < kPlateSize; i++)
        if (!out[i]) out[i] = ' ';  // the game has given the car no number yet
    return out[kPlateSize] = 0, 1;
}
int plate_set(WorldRef car, const char* wanted) {
    constexpr uint32_t kPresetNumber = 0xA622A940;
    constexpr uint64_t kNewNumber = 0x627BE048D91DF1C7ull;
    constexpr int kFrames = 6;
    char text[kPlateSize];
    uint32_t number;
    CarPlate p;
    static_assert(kPlateSize == kPlateLetters, "one plate");
    if (!plate_text(wanted, text) || !tick_thread() || !car_object(car, &number) || !car_plate(number, &p)) return 0;
    if (p.shader && world_vehicle_part(number, kPresetNumber)) {  // a number bought as a part hides every other one until the game gives the plate a new one
        ask(kNewNumber, car.a, car.b);
        for (int i = 0; i < kFrames && thread_yield(0); i++) {}
        if (!car_object(car, &number) || !car_plate(number, &p)) return 0;
    }
    car_plate_write(p, text, p.shader ? plate_glyphs(text, p.first_digit, p.first_letter, p.space) : 0);
    return 1;
}

const Row kRows[] = {
    VP_ROW_AS("vehicleHandlingGet", handling_get), VP_ROW_AS("vehicleHandlingSet", handling_set), VP_ROW_AS("vehicleHandlingReset", handling_reset),
    VP_ROW_AS("vehicleWheels", wheels), VP_ROW_AS("vehiclePedal", pedal), VP_ROW_AS("vehiclePlateGet", plate_get), VP_ROW_AS("vehiclePlateSet", plate_set),
};
}

const Family kHandlingFamily = {table_of(kRows), nullptr, &hold};

}
}
