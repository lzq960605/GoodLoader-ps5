#include "cars.h"

#include <string.h>

namespace vp {
namespace {

CarGame g_game;

template <class T> T at(uint64_t p) { T v; memcpy(&v, reinterpret_cast<const void*>(p), sizeof v); return v; }
template <class T> void put(uint64_t p, const T& v) { memcpy(reinterpret_cast<void*>(p), &v, sizeof v); }
template <class F> F* fn(uint64_t p) { return reinterpret_cast<F*>(p); }
bool pointer(uint64_t p) { return p >= 0x10000 && !(p >> 47) && !(p & 3); }

constexpr uint32_t kKind = 0x3E0000, kVehicle = 0x40000, kNumber = 0x1FFFF, kVehicleClass = 0xF820AAA9;
constexpr uint64_t kEntityNumber = 0x9C;

// The handling records of a vehicle, and those of its model that every other one shares.
constexpr uint64_t kRecords = 0x28, kRecordCount = 0x24, kModelRecords = 0x58, kModelList = 0x18, kModelCount = 0x14, kDriveRecord = 0x18;
constexpr uint32_t kMostRecords = 64;
bool shared(uint64_t handling, uint64_t record) {
    const uint64_t model = at<uint64_t>(handling + kModelRecords), list = pointer(model) ? at<uint64_t>(model + kModelList) : 0;
    const uint32_t count = pointer(list) ? at<uint32_t>(model + kModelCount) : 0;
    for (uint32_t i = 0; i < count && i < kMostRecords; i++)
        if (at<uint64_t>(list + uint64_t{i} * 8) == record) return true;
    return false;
}
uint64_t record_of(uint32_t car, uint64_t table, bool own) {
    const uint64_t handling = car_part(car, kCarHandling), list = handling ? at<uint64_t>(handling + kRecords) : 0;
    const uint32_t count = pointer(list) ? at<uint32_t>(handling + kRecordCount) : 0;
    for (uint32_t i = 0; i < count && count <= kMostRecords; i++) {
        const uint64_t record = at<uint64_t>(list + uint64_t{i} * 8);
        if (pointer(record) && at<uint64_t>(record) == table) return own && shared(handling, record) ? 0 : record;
    }
    return 0;
}

// The body: the game weighs a vehicle anew in every step, part by part. A held weight goes in right after that, in a class table of the body's own.
constexpr uint64_t kBodyAt = 0x38, kWeightsAt = 8, kOwnWeights = 0x1D0, kMassAt = 0x4C, kInverseAt = 0x5C, kWeigh = 0x88;
constexpr int kBefore = 8, kSlots = 200, kMostHeld = 32;
struct Weight { uint64_t body; float mass; };
Weight g_weights[kMostHeld];
uint64_t g_table[kBefore + kSlots];
uint64_t own_table() { return reinterpret_cast<uint64_t>(&g_table[kBefore]); }

void weigh(uint64_t weights, float mass) { put(weights + kMassAt, mass), put(weights + kInverseAt, 1.f / mass); }
// Runs on the game's physics threads: nothing here may wait, call a native or write a line.
uint64_t weighed(uint64_t body) {
    const uint64_t answer = fn<uint64_t(uint64_t)>(at<uint64_t>(g_game.body + kWeigh))(body);
    for (const Weight& w : g_weights) {
        if (__atomic_load_n(&w.body, __ATOMIC_ACQUIRE) != body) continue;
        const uint64_t weights = at<uint64_t>(body + kWeightsAt);
        if (weights == body + kOwnWeights) weigh(weights, w.mass);
    }
    return answer;
}
}

void cars_install(const CarGame& game) { g_game = game; }

uint64_t car_part(uint32_t car, uint32_t kind) {
    if (!g_game.columns || (car & kKind) != kVehicle) return 0;
    const uint64_t places = at<uint64_t>(g_game.places), stores = at<uint64_t>(g_game.stores);
    if (!pointer(places) || !pointer(stores)) return 0;
    const uint16_t place = at<uint16_t>(places + uint64_t{(car & kNumber) * at<uint32_t>(g_game.columns) + kind} * 2);
    const uint64_t store = stores + kind * 16;
    return place == 0xFFFF ? 0 : at<uint64_t>(store) + place * at<uint64_t>(store + 8);
}
uint64_t car_object(const WorldRef& who, uint32_t* car) {
    const uint64_t object = world_object(who, kVehicleClass);
    *car = object ? at<uint32_t>(object + kEntityNumber) : kNobody;
    return object;
}

uint64_t car_chassis(uint32_t car, bool own) { return record_of(car, g_game.chassis, own); }
uint64_t car_drive(uint32_t car) { return record_of(car, g_game.drive, false); }
uint64_t car_drive_place(uint32_t car) {
    const uint64_t part = car_part(car, kCarDrive), record = part ? at<uint64_t>(part + kDriveRecord) : 0;
    return pointer(record) && at<uint64_t>(record) == g_game.drive ? part + kDriveRecord : 0;
}
uint64_t car_drawn(uint32_t car) { return g_game.drawn_of && (car & kKind) == kVehicle ? fn<uint64_t(uint32_t)>(g_game.drawn_of)(car) : 0; }

// The wheels in the game's own order, by the names the bones have (left front, right front, then the rest).
int car_wheels(const WorldRef& who, uint64_t out[kMostWheels]) {
    constexpr uint64_t kCount = 0x94, kList = 0x98, kByName = 0xC8, kCar = 0x1160;
    uint32_t car;
    const uint64_t object = car_object(who, &car), wheels = object ? car_part(car, kCarWheels) : 0, list = wheels ? at<uint64_t>(wheels + kList) : 0;
    const uint32_t count = pointer(list) ? at<uint32_t>(wheels + kCount) : 0;
    int n = 0;
    for (int name = 0; name < kMostWheels; name++) {
        const uint8_t place = count ? at<uint8_t>(wheels + kByName + name) : 0xFF;
        const uint64_t wheel = place < count ? at<uint64_t>(list + uint64_t{place} * 8) : 0;
        bool had = false;
        for (int i = 0; i < n; i++) had = had || out[i] == wheel;
        if (pointer(wheel) && !had && at<uint64_t>(wheel + kCar) == object) out[n++] = wheel;
    }
    return n;
}

uint64_t car_weights(uint64_t object) {
    const uint64_t body = object ? at<uint64_t>(object + kBodyAt) : 0, weights = pointer(body) ? at<uint64_t>(body + kWeightsAt) : 0;
    return weights && weights == body + kOwnWeights ? weights : 0;
}
uint64_t car_weight_hold(uint64_t object, float mass) {
    const uint64_t weights = car_weights(object), body = weights ? weights - kOwnWeights : 0;
    if (!body || (at<uint64_t>(body) != g_game.body && at<uint64_t>(body) != own_table())) return 0;
    Weight *mine = nullptr, *free = nullptr;
    for (Weight& w : g_weights) {
        if (w.body == body) mine = &w;
        else if (!w.body && !free) free = &w;
    }
    if (!mine && !(mine = free)) return 0;
    if (!g_table[kBefore + kWeigh / 8]) {
        memcpy(g_table, reinterpret_cast<const void*>(g_game.body - kBefore * 8), sizeof g_table);
        g_table[kBefore + kWeigh / 8] = reinterpret_cast<uint64_t>(&weighed);
    }
    __atomic_store(&mine->mass, &mass, __ATOMIC_RELAXED);
    __atomic_store_n(&mine->body, body, __ATOMIC_RELEASE);
    __atomic_store_n(reinterpret_cast<uint64_t*>(body), own_table(), __ATOMIC_RELEASE);
    weigh(weights, mass);
    return body;
}
void car_weight_let_go(uint64_t body, bool still_there) {
    if (body && still_there && at<uint64_t>(body) == own_table()) __atomic_store_n(reinterpret_cast<uint64_t*>(body), g_game.body, __ATOMIC_RELEASE);
    for (Weight& w : g_weights)
        if (body && w.body == body) __atomic_store_n(&w.body, uint64_t{0}, __ATOMIC_RELEASE);
}

bool car_input(uint32_t car, uint32_t name, float value, uint32_t ms) {
    constexpr uint32_t kOverTheDriver = 1;
    const uint64_t inputs = g_game.input ? car_part(car, kCarInputs) : 0;
    if (!inputs) return false;
    uint64_t bits = 0;
    double number;  // the game takes the value and its kind (0: a float) together in one register
    memcpy(&bits, &value, sizeof value), memcpy(&number, &bits, sizeof number);
    fn<void(uint64_t)>(g_game.lock_take)(g_game.lock);
    fn<void(uint64_t, uint64_t, uint32_t, uint32_t, double)>(g_game.input)(inputs, uint64_t{name} << 32, ms, kOverTheDriver, number);
    fn<void(uint64_t)>(g_game.lock_release)(g_game.lock);
    return true;
}

namespace {
constexpr uint64_t kPlateText = 0x508, kPlateChanged = 0x510, kOwner = 8, kDrawing = 0x28, kGroupCount = 0x844, kGroups = 0x848, kGroupKind = 0x9B, kShaderCount = 0x14, kShaders = 0x18,
                   kPlatePart = 0x148, kGlyphs = 0xA0, kGlyphColours = 0xA8, kLetters = 0x88, kOthersGlyphs = 0x1E8, kOthersColours = 0x1F0;
template <class F> void each_shader(uint64_t drawing, F f) {
    constexpr uint32_t kMost = 64;
    const uint64_t groups = at<uint64_t>(drawing + kGroups);
    for (uint32_t i = 0, n = pointer(groups) ? at<uint32_t>(drawing + kGroupCount) : 0; i < n && i < kMost; i++) {
        const uint64_t group = at<uint64_t>(groups + uint64_t{i} * 8);
        if (!pointer(group) || !(at<uint8_t>(group + kGroupKind) & 2)) continue;
        for (uint32_t k = 0, m = at<uint32_t>(group + kShaderCount); k < m && k < kMost; k++)
            if (const uint64_t shader = at<uint64_t>(group + kShaders + uint64_t{k} * 8); pointer(shader)) f(shader);
    }
}
}
bool car_plate(uint32_t car, CarPlate* out) {
    constexpr int32_t kPlateKind = 9;
    *out = {car_drawn(car), 0, 0, 0, 0, 0};
    if (!out->object) return false;
    const uint64_t picture = car_part(car, kCarPicture), owner = picture ? at<uint64_t>(picture + kOwner) & ~15ull : 0;
    const uint64_t drawing = pointer(owner) ? at<uint64_t>(owner + kDrawing) : 0;
    if (!pointer(drawing)) return true;
    each_shader(drawing, [&](uint64_t shader) {
        const uint64_t about = at<uint64_t>(shader), letters = at<uint64_t>(shader + kPlatePart + kLetters);
        if (out->shader || !pointer(about) || at<int32_t>(about - 0x14) != kPlateKind || !pointer(letters)) return;
        const uint64_t font = at<uint64_t>(letters + 0x10);
        if (!pointer(font) || !at<uint16_t>(font + 0x18)) return;
        *out = {out->object, shader, drawing, at<uint8_t>(font + 0x54), at<uint8_t>(font + 0x55), at<uint8_t>(font + 0x57)};
    });
    return true;
}
void car_plate_read(const CarPlate& plate, char text[kPlateSize]) { memcpy(text, reinterpret_cast<const void*>(plate.object + kPlateText), kPlateSize); }
// Without a shader the plate is not drawn yet: the game draws it from the text that stands there then.
void car_plate_write(const CarPlate& plate, const char text[kPlateSize], uint64_t glyphs) {
    memcpy(reinterpret_cast<void*>(plate.object + kPlateText), text, kPlateSize);
    put(plate.object + kPlateChanged, static_cast<uint8_t>(at<uint8_t>(plate.object + kPlateChanged) | 1));
    if (!plate.shader) return;
    const uint32_t colours = at<uint32_t>(plate.shader + kPlatePart + kGlyphColours);
    put(plate.shader + kPlatePart + kGlyphs, glyphs);
    each_shader(plate.drawing, [&](uint64_t shader) {
        if (shader != plate.shader) put(shader + kOthersGlyphs, glyphs), put(shader + kOthersColours, colours);
    });
}

}
