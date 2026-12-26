#pragma once
// The room behind the pet: home, forest, park, beach, snow, space or cafe,
// with the sky of the time of day, the furniture bought in the shop and a
// little weather (rain, snow, butterflies, fireflies, stars).
//
// The room is painted once into a full-screen picture at the back, so the pet
// in front costs no more to draw than on black. Only the weather particles
// move. LVGL only, so the desktop preview paints the same rooms.

#include <cstdint>
#include "lvgl.h"

namespace room {

enum class Place : uint8_t { home, forest, park, beach, snow, space, cafe };
constexpr int place_count = 7;
enum class Furniture : uint8_t { bed, rug, plant, floor_lamp, picture, toys, fir_tree, bowl };
enum class Daytime : uint8_t { morning, day, evening, night };
enum class Weather : uint8_t { none, rain, snow, butterflies, fireflies, stars };

// Creates the room at the back of the screen, hidden.
void init(lv_obj_t *screen);
// Paints a room (when anything changed) and shows it. furniture: one bit per Furniture.
void show(Place place, Daytime daytime, uint8_t furniture);
void hide();
bool shown();
void set_weather(Weather weather);
// Moves the weather; call every 40 ms or so.
void tick(uint32_t now_ms);

// Daytime of an hour (0..23).
Daytime daytime_at(int hour);
// Outdoor places get rain and snow.
bool outdoor(Place place);

}  // namespace room
