#pragma once
// Draws one room of the flat with the heroes, props and little emotes.

#include <cstdint>
#include "home_life.h"

namespace home {

const uint8_t *room_pixels(Room room);
const char *room_title(Room room);

// t: milliseconds, for blinking, breathing and emote motion.
constexpr int frame_photo_w = 12, frame_photo_h = 14;
void spin_room(const Frame &source, Frame &destination, uint32_t elapsed);
Bubble react_to_shake(World &world, Room room, uint32_t elapsed);
const char *shake_line(int who);
class ApartmentLights {
public:
    static bool hit(Room room, int x, int y);
    int toggle(Room room, const World &world, uint32_t now);
    Bubble apply(Room room, World &world, uint32_t now) const;
    void draw(Frame &frame, Room room) const;
    int setting(Room room) const { return switches[room].setting; }

private:
    struct Switch {
        int setting = 0;  // 0 follows the routine, 1 on, -1 off
        uint32_t switched_at = 0;
        unsigned occupants = 0;
    };
    Switch switches[room_count];
};

bool bathroom_fixture_hit(Room room, bool shower, int x, int y);
bool bed_hit(Room room, int x, int y);
bool wall_photo_hit(Room room, int x, int y);
bool fridge_note_hit(Room room, int x, int y);
void draw_wall_photo(Frame &frame, const uint8_t *photo);
void draw_fridge_note(Frame &frame, bool heart);
uint8_t photo_palette_index(uint16_t rgb565);
void render_room(Frame &f, const World &w, Room room, uint32_t t);

// Screen bounds of a hero (world pixels), for taps. False if not in the room.
bool hero_bounds(const World &w, int who, Room room, Rect &out);

// The Igor pillow on the sofa, for the «Вообще-то наш» tap.
bool pillow_hit(Room room, int wx, int wy);

}  // namespace home
