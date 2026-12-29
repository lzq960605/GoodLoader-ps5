#pragma once
#include <stdint.h>

#include "world.h"

namespace vp {

struct CarGame {
    uint64_t columns, places, stores;
    uint64_t body;
    uint64_t chassis, drive;
    uint64_t drawn_of, input;
    uint64_t lock, lock_take, lock_release;
};
void cars_install(const CarGame& game);

// The parts the game makes a vehicle of, by their number in its own table.
constexpr uint32_t kCarInputs = 0x0C, kCarDrive = 0x10, kCarPicture = 0x16, kCarHandling = 0x17, kCarWheels = 0x32;
uint64_t car_part(uint32_t car, uint32_t kind);
uint64_t car_object(const WorldRef& who, uint32_t* car);

uint64_t car_chassis(uint32_t car, bool own);
uint64_t car_drive(uint32_t car);
uint64_t car_drive_place(uint32_t car);
uint64_t car_drawn(uint32_t car);

constexpr int kMostWheels = 8;
int car_wheels(const WorldRef& who, uint64_t out[kMostWheels]);
uint64_t car_weights(uint64_t object);

uint64_t car_weight_hold(uint64_t object, float mass);
void car_weight_let_go(uint64_t body, bool still_there);

bool car_input(uint32_t car, uint32_t name, float value, uint32_t ms);

constexpr int kPlateSize = 8;
struct CarPlate { uint64_t object, shader, drawing; uint8_t first_digit, first_letter, space; };
bool car_plate(uint32_t car, CarPlate* out);
void car_plate_read(const CarPlate& plate, char text[kPlateSize]);
void car_plate_write(const CarPlate& plate, const char text[kPlateSize], uint64_t glyphs);

}
