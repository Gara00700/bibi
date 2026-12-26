#pragma once
// Draws one room of the flat with the heroes, props and little emotes.

#include <cstdint>
#include "home_life.h"

namespace home {

const uint8_t *room_pixels(Room room);
const char *room_title(Room room);

// t: milliseconds, for blinking, breathing and emote motion.
void render_room(Frame &f, const World &w, Room room, uint32_t t);

// Screen bounds of a hero (world pixels), for taps. False if not in the room.
bool hero_bounds(const World &w, int who, Room room, Rect &out);

// The Igor pillow on the sofa, for the «Вообще-то наш» tap.
bool pillow_hit(Room room, int wx, int wy);

}  // namespace home
