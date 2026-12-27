#include "home_scene.h"

namespace home {
namespace {

struct Drawable {
    int depth;
    int kind;  // 0 hero, 1 occluder sprite
    int index;
};

void emote(Frame &f, Emote e, int x, int top, uint32_t age) {
    if (e == Emote::none) return;
    const int rise = static_cast<int>(age / 350);
    const int y = top - 9 - (rise > 4 ? 4 : rise);
    // Blink out at the end is handled by the caller's duration.
    switch (e) {
        case Emote::heart: f.blit(HS_HEART, x - 3, y); break;
        case Emote::hearts:
            f.blit(HS_HEART_S, x - 6, y + 2 - static_cast<int>((age / 250) % 2));
            f.blit(HS_HEART, x, y - 2);
            break;
        case Emote::zzz: {
            const int k = static_cast<int>((age / 600) % 3);
            f.blit(HS_ZZZ, x + 4 + k, y - k * 2);
            break;
        }
        case Emote::bang: f.blit(HS_BANG, x, y - 1); break;
        case Emote::question: f.blit(HS_QUESTION, x - 1, y - 1); break;
        case Emote::note: {
            const int k = static_cast<int>((age / 300) % 4);
            f.blit(HS_NOTE, x + 3 + (k == 1 ? 1 : k == 3 ? -1 : 0), y - k);
            break;
        }
        case Emote::steam: {
            const int k = static_cast<int>((age / 280) % 3);
            f.blit(HS_STEAM, x + 6, y + 6 - k);
            break;
        }
        case Emote::spark: f.blit(HS_SPARK, x + 5, y); break;
        case Emote::drop:
        case Emote::sweat: f.blit(HS_SWEAT, x + 7, y + 6 + static_cast<int>((age / 200) % 3)); break;
        default: break;
    }
}

void draw_hero(Frame &f, const World &w, int who, uint32_t t) {
    const Hero &h = w.hero[who];
    draw_actor(f, h.draw, t);
}

}  // namespace

const uint8_t *room_pixels(Room room) {
    switch (room) {
        case kitchen: return home_room_kitchen;
        case bath: return home_room_bath;
        default: return home_room_hall;
    }
}

const char *room_title(Room room) {
    switch (room) {
        case kitchen: return "Кухня";
        case bath: return "Ванная";
        default: return "Зал";
    }
}

bool pillow_hit(Room room, int wx, int wy) { return room == hall && wx >= 96 && wx <= 110 && wy >= 70 && wy <= 84; }

bool hero_bounds(const World &w, int who, Room room, Rect &out) {
    const Hero &h = w.hero[who];
    if (h.room != room || !h.visible) return false;
    const int top = actor_top(h.draw);
    out = {static_cast<int16_t>(h.draw.x - 11), static_cast<int16_t>(top), static_cast<int16_t>(h.draw.x + 11),
           static_cast<int16_t>(h.draw.pose == Pose::lie ? h.draw.y : h.draw.y + 2)};
    return true;
}

void render_room(Frame &f, const World &w, Room room, uint32_t t) {
    f.copy(room_pixels(room));
    const Props &p = w.props;

    // Props behind the heroes.
    if (room == kitchen) {
        if (p.pan_on_stove) {
            f.blit(HS_PAN, 108, 52);
            if (p.pancake_in_pan) f.blit(HS_PANCAKE, 114, 51);
        }
        if (p.bag_kitchen) f.blit(HS_BAG, 124, 52);
        if (p.fridge_open) f.rect(16, 54, 37, 87, HC_BULB);  // the open fridge glows
        if (p.foam) {
            f.blit(HS_FOAM_S, 70, 56);
            f.blit(HS_FOAM_S, 80, 55);
        }
    } else if (room == hall) {
        if (p.front_open) f.blit(HS_FRONT_OPEN, 125, 37);
        if (p.shoes_sofa) f.blit(HS_SHOES_S, 120, 92);
        if (p.shoes_igor) f.blit(HS_SHOES_I, 131, 93);
        // Igor's pillow stays on the sofa after the first evening.
        f.blit(HS_PILLOW_I, 97, 74);
    } else if (room == bath) {
        if (!p.curtain_closed) f.blit(HS_CURTAIN_OPEN, 99, 16);
    }

    // Heroes and the furniture in front of them, back to front.
    Drawable list[8];
    int n = 0;
    for (int who = 0; who < 2; ++who) {
        const Hero &h = w.hero[who];
        if (h.room != room || !h.visible) continue;
        list[n++] = {h.draw.pose == Pose::lie ? 70 : h.draw.y, 0, who};
    }
    if (room == hall) {
        list[n++] = {98, 1, HS_BLANKET};
        list[n++] = {117, 1, HS_OCC_DESK};
        list[n++] = {104, 1, HS_OCC_SIDE_TABLE};
    } else if (room == kitchen) {
        list[n++] = {110, 1, HS_OCC_TABLE};
    }
    for (int i = 1; i < n; ++i)
        for (int j = i; j > 0 && list[j].depth < list[j - 1].depth; --j) {
            const Drawable tmp = list[j];
            list[j] = list[j - 1];
            list[j - 1] = tmp;
        }
    for (int i = 0; i < n; ++i) {
        if (list[i].kind == 0) {
            draw_hero(f, w, list[i].index, t);
            continue;
        }
        const int id = list[i].index;
        if (id == HS_BLANKET) {
            const bool someone_in_bed = (w.hero[0].room == hall && w.hero[0].draw.pose == Pose::lie) ||
                                        (w.hero[1].room == hall && w.hero[1].draw.pose == Pose::lie);
            int blanket = HS_BLANKET;
            if (p.blanket == 1) blanket = HS_BLANKET_LEFT;
            else if (p.blanket == 2) blanket = HS_BLANKET_RIGHT;
            else if (p.blanket == 3) blanket = HS_BLANKET_MESSY;
            // A breathing rise of the blanket while someone sleeps.
            const int breathe = someone_in_bed && (t % 2800) < 1200 ? 1 : 0;
            f.blit(blanket, 9, 71 - breathe + (someone_in_bed ? 0 : 1));
        } else if (id == HS_OCC_DESK) {
            f.blit(id, HOME_OCC_DESK_X, HOME_OCC_DESK_Y);
            f.blit(p.laptop_on ? HS_LAPTOP_OFF : HS_LAPTOP_OFF, 21, 106);
            if (p.mug_desk) f.blit(p.mug_desk_igor ? HS_MUG_I : HS_MUG_S, 35, 108);
        } else if (id == HS_OCC_SIDE_TABLE) {
            f.blit(id, HOME_OCC_SIDE_TABLE_X, HOME_OCC_SIDE_TABLE_Y);
            if (p.mugs_side) {
                f.blit(HS_MUG_S, 132, 95);
                f.blit(HS_MUG_I, 139, 95);
            }
        } else if (id == HS_OCC_TABLE) {
            f.blit(id, HOME_OCC_TABLE_X, HOME_OCC_TABLE_Y);
            if (p.plates >= 1) f.blit(HS_PLATE, 54, 101);
            if (p.plates >= 2) f.blit(HS_PLATE, 93, 101);
            if (p.pancake_left) f.blit(HS_TOAST_HALF, 57, 99);
            if (p.pizza == 1) f.blit(HS_PIZZA, 74, 99);
            if (p.pizza == 2) {
                f.blit(HS_TOAST_HALF, 66, 100);
                f.blit(HS_TOAST_HALF, 86, 100);
            }
        }
    }

    // Props in front of the heroes.
    if (room == bath) {
        if (p.toilet_closed) f.blit(HS_TOILET_DOOR, 50, 30);
        if (p.curtain_closed) f.blit(HS_CURTAIN_CLOSED, 99, 16);
    }
    if (p.flying && room == kitchen) f.blit(HS_PANCAKE, p.fly_x - 3, p.fly_y - 1);

    // Emotes above the heroes (also for one hidden behind a door).
    for (int who = 0; who < 2; ++who) {
        const Hero &h = w.hero[who];
        if (h.room != room || h.emote == Emote::none) continue;
        emote(f, h.emote, h.draw.x, actor_top(h.draw), h.emote_age);
    }
}

}  // namespace home
