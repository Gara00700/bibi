#include "home_scene.h"

#include <cmath>
#include "home_shake.h"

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

void bed_badge(Frame &f, int x, int y, int value) {
    constexpr uint16_t glyphs[] = {
        0x7B6F, 0x2C97, 0x73E7, 0x73CF, 0x5BC9, 0x79CF, 0x79EF,
        0x7249, 0x7BEF, 0x7BCF, 0x0AA8, 0x05D0,
    };
    int symbols[5];
    int n = 0;
    if (value == 0) {
        symbols[n++] = 11;  // +
        symbols[n++] = 8;
        symbols[n++] = 1;
    } else {
        while (value) {
            symbols[n++] = value % 10;
            value /= 10;
        }
        symbols[n++] = 10;  // x
    }
    f.rect(x - 2, y - 2, x + n * 4, y + 6, HC_INK);
    for (int i = 0; i < n; ++i)
        for (int dy = 0; dy < 5; ++dy)
            for (int dx = 0; dx < 3; ++dx)
                if (glyphs[symbols[n - 1 - i]] & (1u << (14 - dy * 3 - dx)))
                    f.put(x + i * 4 + dx, y + dy, HC_CREAM);
}

void draw_hero(Frame &f, const World &w, int who, uint32_t t) {
    const Hero &h = w.hero[who];
    draw_actor(f, h.draw, t);
}

void draw_shower(Frame &f, const World &world, uint32_t t) {
    constexpr int left = 99, right = 142, top = 16, bottom = 85, seam = 121;
    const bool running = world.props.curtain_closed;
    const int phase = static_cast<int>(t / 150);
    if (running) {
        // Condensation lets the rear wall show through in patches.
        for (int y = top + 2; y < bottom; y += 2)
            for (int x = left + 2 + (y / 2 % 2) * 2; x < right - 1; x += 4)
                f.rect(x, y, x + 1, y + 1, HC_TILE_L);

        const auto behind_glass = [](const Hero &hero) {
            return hero.room == bath && !hero.visible && hero.draw.x >= 105 && hero.draw.y >= 85;
        };
        const bool together = behind_glass(world.hero[0]) && behind_glass(world.hero[1]);
        for (const Hero &hero : world.hero) {
            if (!behind_glass(hero)) continue;
            // The hair outline identifies the hero.
            const bool sofa = hero.draw.who == Who::sofa;
            const int x = together ? (sofa ? 113 : 129)
                                   : 116 + ((phase / 3) % 2) * 2;
            const int y = 42 + (!together && phase % 6 >= 3 ? 2 : 0);
            const uint8_t shadow = HC_METAL;
            f.rect(x - 4, y + 2, x + 4, y + 10, shadow);
            f.rect(x - 6, y + 3, x + 5, y + 8, shadow);
            if (sofa) {
                f.rect(x - 5, y - 2, x + 4, y + 1, HC_GOLD_D);
                f.rect(x - 7, y, x + 6, y + 3, HC_GOLD_D);
                f.rect(x - 7, y + 4, x - 5, y + 10, HC_GOLD_D);
                f.rect(x - 9, y + 9, x - 6, y + 14, HC_GOLD_D);
                f.rect(x - 10, y + 13, x - 8, y + 17 + (!together ? phase % 2 : 0), HC_GOLD_D);
            } else {
                f.rect(x - 5, y - 2, x + 5, y + 3, HC_BROWN_D);
                f.rect(x - 3, y - 4, x + 2, y - 2, HC_BROWN_D);
                f.rect(x + 4, y - 3, x + 6, y, HC_BROWN_D);
                f.rect(x - 7, y + 1, x - 5, y + 4, HC_BROWN_D);
                f.rect(x + 4, y + 3, x + 6, y + 5, HC_BROWN_D);
            }
            f.rect(x - 8, y + 10, x + 7, y + 15, shadow);
            f.rect(x - 6, y + 16, x + 5, y + 24, shadow);
            const bool raised = phase % 8 < 4;
            if (together) {
                const int toward = sofa ? 1 : -1;
                f.line(x + toward * 5, y + 13, x + toward * 10, y + 15, 1, shadow);
                f.line(x - toward * 5, y + 12, x - toward * 8, y + 19, 1, shadow);
            } else {
                if (raised) f.line(x + 6, y + 13, x + 9, y + 3, 1, shadow);
                else f.line(x + 6, y + 13, x + 8, y + 21, 1, shadow);
                f.line(x - 6, y + 12, x - 9, y + (raised ? 19 : 6), 1, shadow);
            }
            for (int i = 0; i < 4; ++i)
                f.rect(x - 6 + i * 3, y + 25, x - 5 + i * 3, y + 27 - (i % 2), HC_TILE_D);
        }
        if (together) {
            f.blit(HS_HEART, 118, 30 - phase % 7);
            f.blit(HS_HEART_S, 107, 34 - (phase + 2) % 8);
            f.blit(HS_HEART_S, 130, 35 - (phase + 5) % 8);
        }
        f.blit(HS_STEAM, 109, 13 - phase % 6);
        f.blit(HS_STEAM, 124, 11 - (phase + 3) % 6);
        for (int i = 0; i < 5; ++i) {
            const int x = 105 + i * 7;
            const int y = 26 + (phase * 3 + i * 13) % 54;
            f.rect(x, y, x, y + 2, HC_SKY3);
            f.put(x + 1, 86 + (phase + i) % 4, HC_SKY2);
        }
    }

    // Frame and reflections remain visible when the glass is clear.
    f.rect(left, top, right, top + 1, HC_METAL_D);
    f.rect(left, bottom - 1, right, bottom, HC_METAL_D);
    f.rect(left, top, left + 1, bottom, HC_METAL_D);
    f.rect(right - 1, top, right, bottom, HC_METAL_D);
    f.rect(seam, top + 2, seam, bottom - 2, HC_METAL_D);
    f.rect(seam + 3, 54, seam + 4, 60, HC_METAL_D);
    f.line(103, 37, 115, 25, 0, HC_TILE_L);
    f.line(103, 44, 110, 37, 0, HC_TILE_L);
    f.line(127, 44, 137, 34, 0, HC_TILE_L);
}

}  // namespace

bool ShakeDetector::sample(uint32_t now, int16_t x, int16_t y, int16_t z) {
    constexpr int32_t moving = 370;  // 0.36 g; bridges a softer swing
    constexpr int32_t strong = 614;  // 0.60 g; several turns still need force
    constexpr uint32_t shortest_half_swing = 45;
    constexpr uint32_t direction_timeout = 320;
    constexpr uint32_t quiet_timeout = 320, reversal_timeout = 550;
    constexpr uint32_t required_ms = 2000, final_sample_grace = 100;
    constexpr unsigned required_reversals = 6, required_strong_turns = 3;
    const int32_t samples[] = {x, y, z};
    if (!initialized || now - last_sample > 120) {
        for (int i = 0; i < 3; ++i) gravity[i] = samples[i];
        last_sample = now;
        initialized = true;
        previous_energy = motion_energy = 0;
        reversals = strong_turns = 0;
        fired = false;
        return false;
    }
    last_sample = now;
    int32_t motion[3];
    motion_energy = 0;
    int32_t dot = 0;
    for (int i = 0; i < 3; ++i) {
        const int32_t delta = samples[i] - gravity[i];
        gravity[i] += delta / 8;
        motion[i] = delta / 16;
        motion_energy += motion[i] * motion[i];
        dot += previous[i] * motion[i];
    }

    if (now - last_motion > quiet_timeout) {
        previous_energy = 0;
        reversals = strong_turns = 0;
        fired = false;
    }
    if (!fired && previous_energy && now - (reversals ? last_reversal : first_motion) > reversal_timeout) {
        previous_energy = 0;
        reversals = strong_turns = 0;
    }
    const auto should_fire = [&] {
        if (fired || now - first_motion < required_ms || now - last_motion > final_sample_grace ||
            reversals < required_reversals || strong_turns < required_strong_turns) return false;
        fired = true;
        return true;
    };
    // The hand can stop on a low-amplitude sample just as the two seconds end.
    if (motion_energy < moving * moving) return should_fire();
    last_motion = now;
    const uint32_t interval = now - last_turn;
    const bool opposite = previous_energy && dot < 0 &&
        16 * static_cast<int64_t>(dot) * dot >= static_cast<int64_t>(motion_energy) * previous_energy;
    const bool turn = opposite && interval >= shortest_half_swing && interval <= direction_timeout;
    if (!previous_energy) first_motion = now;
    if (turn) {
        last_reversal = now;
        ++reversals;
        if (motion_energy >= strong * strong || previous_energy >= strong * strong) ++strong_turns;
    }
    // Let the reference follow the hand when the shake changes axis. A shift
    // in direction is not a reversal, but does not erase recent strong turns.
    if (!previous_energy || turn || interval > direction_timeout) {
        for (int i = 0; i < 3; ++i) previous[i] = motion[i];
        previous_energy = motion_energy;
        last_turn = now;
    } else if (dot > 0 && motion_energy > previous_energy) {
        for (int i = 0; i < 3; ++i) previous[i] = motion[i];
        previous_energy = motion_energy;
    }
    return should_fire();
}

void spin_room(const Frame &source, Frame &destination, uint32_t elapsed) {
    constexpr int fixed = 1024;
    constexpr int center = W / 2;
    const float t = static_cast<float>(elapsed) / ShakeScene::spin_ms;
    const float angle = t * t * (3 - 2 * t) * 6.2831853f;
    const int c = static_cast<int>(std::cos(angle) * fixed);
    const int s = static_cast<int>(std::sin(angle) * fixed);
    constexpr int origin = center * fixed + fixed / 2;
    for (int y = 0; y < H; ++y) {
        int sx = origin - center * c + (y - center) * s;
        int sy = origin + center * s + (y - center) * c;
        for (int x = 0; x < W; ++x, sx += c, sy -= s) {
            const int ix = sx >> 10;
            const int iy = sy >> 10;
            destination.px[y * W + x] = static_cast<unsigned>(ix) < W &&
                                        static_cast<unsigned>(iy) < H ? source.px[iy * W + ix] : static_cast<uint8_t>(HC_INK);
        }
    }
}

Bubble react_to_shake(World &world, Room room, uint32_t elapsed) {
    world.bubble = {};
    unsigned present = 0;
    for (int who = 0; who < 2; ++who) {
        Hero &hero = world.hero[who];
        if (!hero.visible || hero.room != room || hero.draw.pose == Pose::lie ||
            hero.draw.pose == Pose::sit_doze) continue;
        present |= 1u << who;
        hero.draw.eyes = Eyes::sad;
        hero.draw.mouth = Mouth::open;
        hero.emote = Emote::bang;
        hero.emote_age = elapsed % ShakeScene::line_ms;
    }
    if (!present || elapsed < ShakeScene::spin_ms || elapsed >= ShakeScene::total_ms) return {};
    const uint32_t talk = elapsed - ShakeScene::spin_ms;
    const bool second = talk >= ShakeScene::line_ms;
    if (second && present != 3) return {};
    const int who = second || present == 2 ? 1 : 0;
    return {who, shake_line(who), talk % ShakeScene::line_ms, ShakeScene::line_ms};
}

const char *shake_line(int who) {
    return who == 0 ? "Эй, у меня голова кружится!" : "Ой, держусь за люстру!";
}

namespace {
struct SwitchPosition { int x, y; };
constexpr SwitchPosition kitchen_switch{136, 48}, bath_switch{46, 47};

bool can_react_to_light(const Hero &hero, Room room) {
    return hero.visible && hero.room == room && hero.draw.pose != Pose::lie &&
           hero.draw.pose != Pose::sit_doze;
}
}  // namespace

bool ApartmentLights::hit(Room room, int x, int y) {
    if (room == hall) {
        const bool shade = x >= 104 && x <= 126 && y >= 41 && y <= 56;
        const bool stand = x >= 109 && x <= 121 && y >= 54 && y <= 95;
        return shade || stand;
    }
    if (room >= room_count) return false;
    const SwitchPosition point = room == kitchen ? kitchen_switch : bath_switch;
    return x >= point.x - 6 && x <= point.x + 6 &&
           y >= point.y - 7 && y <= point.y + 7;
}

int ApartmentLights::toggle(Room room, const World &world, uint32_t now) {
    Switch &lamp = switches[room];
    lamp.setting = lamp.setting < 0 ? 1 : -1;
    lamp.switched_at = now;
    lamp.occupants = 0;
    if (lamp.setting < 0) {
        for (int who = 0; who < 2; ++who)
            if (can_react_to_light(world.hero[who], room)) lamp.occupants |= 1u << who;
    }
    return lamp.setting;
}

Bubble ApartmentLights::apply(Room room, World &world, uint32_t now) const {
    const Switch &lamp = switches[room];
    Light &lighting = world.light[room];
    if (lamp.setting > 0) {
        lighting.lamp = 1000;
        return {};
    }
    if (lamp.setting == 0) return {};
    lighting.lamp = 0;
    lighting.garland = 0;
    lighting.master = 380 + lighting.day * 190 / 1000;
    constexpr uint32_t line_ms = 2700;
    const uint32_t elapsed = now - lamp.switched_at;
    if (!lamp.occupants || elapsed >= 2 * line_ms) return {};
    const bool first_line = elapsed < line_ms;
    const int first = (lamp.occupants & 1) ? 0 : 1;
    const int who = !first_line && lamp.occupants == 3 ? 1 - first : first;
    Hero &hero = world.hero[who];
    if (!can_react_to_light(hero, room)) return {};
    hero.emote = first_line ? Emote::question : Emote::bang;
    hero.emote_age = elapsed % line_ms;
    if (hero.draw.face == Face::front) {
        hero.draw.eyes = first_line ? Eyes::wide : Eyes::sad;
        hero.draw.mouth = Mouth::open;
    }
    return {who, first_line ? "Эй, кто выключил свет?" : "Включи скорее, ничего не видно!",
            elapsed % line_ms, line_ms};
}

void ApartmentLights::draw(Frame &target, Room room) const {
    if (room == hall) return;
    const SwitchPosition point = room == kitchen ? kitchen_switch : bath_switch;
    const int x = point.x, y = point.y;
    target.rect(x - 3, y - 4, x + 3, y + 4, HC_INK);
    target.rect(x - 2, y - 3, x + 2, y + 3, HC_METAL);
    target.rect(x - 1, y - 2, x + 1, y + 2, HC_LAPTOP_D);
    const int rocker_y = setting(room) < 0 ? y + 1 : y - 2;
    target.rect(x - 1, rocker_y, x + 1, rocker_y + 1, HC_WHITE);
    if (setting(room) < 0) target.put(x + 2, y - 3, HC_GARLAND);
}

bool bathroom_fixture_hit(Room room, bool shower, int x, int y) {
    if (room != bath) return false;
    return shower ? x >= 99 && x <= 143 && y >= 16 && y <= 92
                  : x >= 16 && x <= 43 && y >= 55 && y <= 87;
}

bool bed_hit(Room room, int x, int y) {
    return room == hall && x >= 9 && x <= 62 && y >= 51 && y <= 105;
}

bool wall_photo_hit(Room room, int x, int y) {
    return room == hall && x >= 28 && x <= 47 && y >= 22 && y <= 43;
}

bool fridge_note_hit(Room room, int x, int y) {
    return room == kitchen && x >= 15 && x <= 37 && y >= 31 && y <= 51;
}

void draw_wall_photo(Frame &f, const uint8_t *photo) {
    for (int y = 0; y < frame_photo_h; ++y)
        for (int x = 0; x < frame_photo_w; ++x)
            f.put(32 + x, 26 + y, photo[y * frame_photo_w + x]);
}

void draw_fridge_note(Frame &f, bool heart) {
    f.rect(23, 36, 34, 49, HC_INK);
    f.rect(24, 37, 33, 48, HC_CREAM);
    f.rect(27, 35, 29, 37, HC_PINK_D);
    if (heart) f.blit(HS_HEART_S, 26, 40);
    else {
        f.rect(26, 40, 31, 40, HC_LAPTOP_D);
        f.rect(26, 43, 31, 43, HC_LAPTOP_D);
        f.rect(26, 46, 29, 46, HC_LAPTOP_D);
    }
}

uint8_t photo_palette_index(uint16_t rgb565) {
    const int r = (rgb565 >> 11) * 255 / 31;
    const int g = ((rgb565 >> 5) & 63) * 255 / 63;
    const int b = (rgb565 & 31) * 255 / 31;
    int best_distance = 200000;
    uint8_t best = HC_INK;
    for (int i = 1; i < HOME_PALETTE_SIZE; ++i) {
        if (home_palette_class[i] != normal) continue;
        const uint32_t color = home_palette_rgb[i];
        const int dr = r - static_cast<int>(color >> 16);
        const int dg = g - static_cast<int>((color >> 8) & 255);
        const int db = b - static_cast<int>(color & 255);
        const int distance = dr * dr + dg * dg + db * db;
        if (distance < best_distance) {
            best_distance = distance;
            best = static_cast<uint8_t>(i);
        }
    }
    return best;
}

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
    }
    // Snow behind the glass, inside the window frames.
    if (p.snow && room != bath && !(p.rain && room == hall)) {
        const int x0 = room == hall ? 74 : 62, x1 = room == hall ? 94 : 92;
        const int y0 = room == hall ? 23 : 21, y1 = room == hall ? 49 : 45;
        for (int i = 0; i < 12; ++i) {
            const uint32_t speed = 70 + static_cast<uint32_t>(i) * 9;
            const int h = y1 - y0;
            const int y = y0 + static_cast<int>((t / speed + static_cast<uint32_t>(i) * 7) % static_cast<uint32_t>(h));
            const int sway = static_cast<int>((t / 500 + static_cast<uint32_t>(i)) % 4) == 0 ? 1 : 0;
            const int x = x0 + (i * 13 + 5) % (x1 - x0) + sway;
            f.put(x, y, HC_WHITE);
        }
    }
    if (p.rain && room == hall) {
        for (int i = 0; i < 10; ++i) {
            const int x = 76 + (i * 11) % 17;
            const int y = 24 + static_cast<int>((t / 55 + i * 7) % 21);
            f.put(x, y, HC_WATER);
            f.put(x - 1, y + 1, HC_SKY2);
        }
    }
    // The New Year's salute: bursts of light in the hall window.
    if (p.fireworks && room == hall) {
        static const int8_t dirs[8][2] = {{3, 0}, {2, 2}, {0, 3}, {-2, 2}, {-3, 0}, {-2, -2}, {0, -3}, {2, -2}};
        static const uint8_t colours[4] = {HC_EMOTE_HEART, HC_GOLD_L, HC_GARLAND, HC_EMOTE};
        for (int k = 0; k < 2; ++k) {
            const uint32_t cycle = (t + static_cast<uint32_t>(k) * 450) / 900;
            const uint32_t phase = (t + static_cast<uint32_t>(k) * 450) % 900;
            const int cx = 76 + static_cast<int>((cycle * 7 + static_cast<uint32_t>(k) * 11) % 17);
            const int cy = 27 + static_cast<int>((cycle * 5 + static_cast<uint32_t>(k) * 3) % 10);
            const int r = static_cast<int>(phase / 180) + 1;   // 1 .. 5, growing
            const uint8_t c = colours[(cycle + static_cast<uint32_t>(k)) % 4];
            if (phase < 120) {
                f.put(cx, cy + 3, c);
                continue;
            }
            for (const auto &d : dirs) {
                f.put(cx + d[0] * r / 3, cy + d[1] * r / 3, c);
                if (r > 2) f.put(cx + d[0] * (r - 2) / 3, cy + d[1] * (r - 2) / 3, HC_EMOTE);  // a bright trail
            }
        }
    }
    if (room == hall) {
        if (p.front_open) f.blit(HS_FRONT_OPEN, 125, 37);
        if (p.shoes_sofa) f.blit(HS_SHOES_S, 120, 92);
        if (p.shoes_igor) f.blit(HS_SHOES_I, 131, 93);
        // Igor's pillow stays on the sofa after the first evening.
        f.blit(HS_PILLOW_I, 97, 74);
    } else if (room == bath) {
        draw_shower(f, w, t);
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
        if (p.tree) list[n++] = {130, 1, HS_XMAS_TREE_A};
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
        if (id == HS_XMAS_TREE_A) {
            // The lights blink by swapping their two colours; presents underneath.
            f.blit((t / 700) % 2 ? HS_XMAS_TREE_B : HS_XMAS_TREE_A, 116, 104);
            f.blit(HS_PRESENT_A, 112, 125);
            f.blit(HS_PRESENT_B, 128, 126);
            continue;
        }
        if (id == HS_BLANKET) {
            const bool someone_in_bed = (w.hero[0].room == hall && w.hero[0].draw.pose == Pose::lie) ||
                                        (w.hero[1].room == hall && w.hero[1].draw.pose == Pose::lie);
            int blanket = HS_BLANKET;
            if (p.blanket == 1) blanket = HS_BLANKET_LEFT;
            else if (p.blanket == 2) blanket = HS_BLANKET_RIGHT;
            else if (p.blanket == 3) blanket = HS_BLANKET_MESSY;
            // A breathing rise of the blanket while someone sleeps.
            const int breathe = someone_in_bed && (t % 2800) < 1200 ? 1 : 0;
            const int bed_age = p.bed_hearts_ms;
            if (bed_age >= 0) {
                const int lift = 4 + (bed_age / 180 % 4 == 1 ? 2 : 0);
                f.blit(HS_BLANKET, 9, 72);
                f.blit(HS_BLANKET, 9, 72 - lift);
            } else {
                f.blit(blanket, 9, 71 - breathe + (someone_in_bed ? 0 : 1));
            }
        } else if (id == HS_OCC_DESK) {
            f.blit(id, HOME_OCC_DESK_X, HOME_OCC_DESK_Y);
            f.blit(HS_LAPTOP_OFF, 20, 104);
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

    if (room == hall && p.picnic_cups) {
        f.blit(HS_MUG_S, 82, 124);
        f.blit(HS_MUG_I, 90, 126);
    }
    if (room == hall && p.sofa_throw) {
        f.rect(69, 87, 101, 94, HC_INK);
        f.rect(70, 87, 100, 93, HC_BLANKET);
        f.rect(71, 87, 99, 88, HC_BLANKET_L);
        f.rect(70, 91, 100, 93, HC_BLANKET_D);
    }

    // Props in front of the heroes.
    if (room == bath) {
        if (p.toilet_closed) f.blit(HS_TOILET_DOOR, 50, 30);

    }
    if (p.flying && room == kitchen) f.blit(HS_PANCAKE, p.fly_x - 3, p.fly_y - 1);

    if (room == hall && p.bed_hearts_ms >= 0) {
        for (int i = 0; i < 5; ++i) {
            const int age = (p.bed_hearts_ms + i * 270) % 1350;
            const int x = 17 + i * 9 + (age / 130 % 3);
            f.blit(i % 2 ? HS_HEART_S : HS_HEART, x, 66 - age / 55);
        }
        bed_badge(f, 31, 43, 0);
        if (p.bed_taps) bed_badge(f, 65, 79, p.bed_taps);
    }
    // Emotes above the heroes (also for one hidden behind a door).
    for (int who = 0; who < 2; ++who) {
        const Hero &h = w.hero[who];
        if (h.room != room || h.emote == Emote::none) continue;
        emote(f, h.emote, h.draw.x, actor_top(h.draw), h.emote_age);
    }
}

}  // namespace home
