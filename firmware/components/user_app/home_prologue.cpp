#include "home_prologue.h"

#include <initializer_list>

#include "home_actor.h"

namespace home {

namespace prologue {

uint32_t chapter_start(Chapter c) {
    switch (c) {
        case room: return t_fade;
        case light: return t_switch;
        case note: return t_note;
        default: return 0;
    }
}

Chapter chapter_at(uint32_t t) {
    if (t >= t_note) return note;
    if (t >= t_switch) return light;
    if (t >= t_fade) return room;
    return greeting;
}

uint32_t next_beat(uint32_t t) {
    static const uint32_t beats[] = {t_jump, t_hello, t_fade, t_igor, t_sofa, t_switch, t_note, t_end};
    for (uint32_t b : beats)
        if (t < b) return b;
    return t_end;
}

}  // namespace prologue

namespace {

using namespace prologue;

int lerp(int a, int b, uint32_t t, uint32_t t0, uint32_t t1) {
    if (t <= t0) return a;
    if (t >= t1) return b;
    return a + (b - a) * static_cast<int>(t - t0) / static_cast<int>(t1 - t0);
}

// Ease out, 0..1000.
int ease_out(uint32_t t, uint32_t t0, uint32_t t1) {
    if (t <= t0) return 0;
    if (t >= t1) return 1000;
    const int p = static_cast<int>((t - t0) * 1000 / (t1 - t0));
    const int q = 1000 - p;
    return 1000 - q * q / 1000 * q / 1000;
}

// Ease out with a small overshoot, 0..1080..1000.
int ease_back(uint32_t t, uint32_t t0, uint32_t t1) {
    if (t <= t0) return 0;
    if (t >= t1) return 1000;
    const int p = static_cast<int>((t - t0) * 1000 / (t1 - t0));
    const int base = 1000 - (1000 - p) * (1000 - p) / 1000;
    const int bump = p > 600 ? (p - 600) * (1000 - p) / 400 * 3 / 10 : 0;
    return base + bump;
}

// A big eye with lashes and two highlights. side: -1 her right eye (viewer's
// left), +1 the other; the lash flicks outwards.
void eye(Frame &f, int x, int y, int side, int look, bool blink, bool happy) {
    x += look;
    const int ox = x + side * 4;
    if (blink || happy) {
        const int d = happy ? -1 : 1;  // happy: an arch; closed: a soft curve down
        f.put(x - 3, y + 1 - d, HC_INK);
        f.rect(x - 2, y + 1 - d * 0, x - 2, y + 1, HC_INK);
        f.rect(x - 1, y + 1 + d, x + 1, y + 1 + d, HC_INK);
        f.rect(x - 1, y + 2 + d, x + 1, y + 2 + d, HC_INK);
        f.put(x + 2, y + 1, HC_INK);
        f.put(x + 3, y + 1 - d, HC_INK);
        f.put(ox + side, y - d, HC_INK);
        return;
    }
    f.rect(x - 2, y - 3, x + 2, y + 3, HC_IRIS);
    f.rect(x - 2, y + 1, x + 2, y + 3, HC_IRIS_L);
    f.rect(x - 1, y - 2, x + 1, y + 1, HC_INK);
    f.rect(x - 3, y - 3, x - 3, y + 2, HC_INK);
    f.rect(x + 3, y - 3, x + 3, y + 2, HC_INK);
    f.rect(x - 3, y - 4, x + 3, y - 4, HC_INK);
    f.rect(x - 2, y - 5, x + 2, y - 5, HC_INK);
    f.put(ox, y - 5, HC_INK);
    f.put(ox + side, y - 6, HC_INK);
    f.rect(x - 2, y - 3, x - 1, y - 2, HC_WHITE);
    f.put(x + 1, y + 1, HC_WHITE);
    f.rect(x - 1, y + 4, x + 1, y + 4, HC_SKIN_D);
}

enum class CloseMouth { smile, grin, o };

void closeup(Frame &f, int hy, int look, bool blink, bool happy, CloseMouth mouth, int hair_lag, bool body) {
    const int hx = 29;
    // Loose hair behind; it bounces a little after the jump.
    f.blit(HS_CU_HAIR_BACK, hx, hy + hair_lag);
    if (body) f.blit(HS_CU_BODY, 29, hy + 74);
    f.blit(HS_CU_HEAD, hx, hy);
    eye(f, hx + 38, hy + 52, -1, look, blink, happy);
    eye(f, hx + 58, hy + 52, 1, look, blink, happy);
    f.rect(hx + 27, hy + 61, hx + 32, hy + 62, HC_BLUSH);
    f.rect(hx + 64, hy + 61, hx + 69, hy + 62, HC_BLUSH);
    f.put(hx + 28, hy + 61, HC_PINK);
    f.put(hx + 65, hy + 61, HC_PINK);
    const int mx = hx + 48, my = hy + 67;
    switch (mouth) {
        case CloseMouth::smile:
            f.put(mx - 2, my, HC_MOUTH);
            f.rect(mx - 1, my + 1, mx + 1, my + 1, HC_MOUTH);
            f.put(mx + 2, my, HC_MOUTH);
            break;
        case CloseMouth::grin:
            f.rect(mx - 3, my - 1, mx + 3, my + 1, HC_MOUTH);
            f.rect(mx - 2, my + 2, mx + 2, my + 2, HC_MOUTH);
            f.rect(mx - 2, my - 1, mx + 2, my - 1, HC_WHITE);
            f.rect(mx - 1, my + 1, mx + 1, my + 2, HC_LIP);
            break;
        case CloseMouth::o:
            f.rect(mx - 1, my - 1, mx + 1, my + 1, HC_MOUTH);
            f.put(mx, my + 1, HC_LIP);
            break;
    }
}

// Igor behind the sofa: the sofa (from the room picture) covers his body.
void cover_with_sofa(Frame &f) {
    for (int y = 64; y <= 96; ++y)
        for (int x = 59; x <= 111; ++x) f.px[y * W + x] = home_room_hall[y * W + x];
}

void sparkle_heart(Frame &f, uint32_t t, uint32_t t0) {
    static const char *rows[] = {".XX.XX.", "XXXXXXX", "XXXXXXX", ".XXXXX.", "..XXX..", "...X..."};
    if (t < t0 || t > t0 + 1000) return;
    const uint32_t k = t - t0;
    int idx = 0;
    for (int r = 0; r < 6; ++r)
        for (int c = 0; c < 7; ++c) {
            if (rows[r][c] != 'X') continue;
            ++idx;
            // Pixels gather one by one, then the heart fades.
            if (k < static_cast<uint32_t>(idx * 14)) continue;
            if (k > 800 && ((idx + static_cast<int>(k / 60)) & 1)) continue;
            const int x = 114 + c * 3, y = 12 + r * 3;
            f.rect(x, y, x + 1, y + 1, (idx & 1) ? HC_GARLAND : HC_GARLAND2);
        }
}

}  // namespace

void prologue_render(Frame &f, uint32_t t, bool auto_reach, bool with_key, uint32_t wall_ms, PrologueView &o) {
    o = PrologueView();
    o.light.day = 0;
    o.light.lamp = 0;
    o.light.garland = 0;
    o.light.screen = 0;
    const bool blink = (wall_ms % 3300) < 130;

    if (t < t_room) {
        o.closeup = true;
        f.clear(0);
        o.light.master = t < t_fade ? 1000 : lerp(1000, 0, t, t_fade, t_room);
        o.light.day = 1000;  // the close-up is lit by her own warm light
        if (t < t_peek) {
            // A warm dot in the dark.
            const int r = lerp(0, 3, t, 0, t_peek);
            for (int dy = -r; dy <= r; ++dy)
                for (int dx = -r; dx <= r; ++dx)
                    if (dx * dx + dy * dy <= r * r) f.put(77 + dx, 77 + dy, HC_FLAME);
            return;
        }
        int hy;
        int look = 0;
        bool happy = false;
        CloseMouth mouth = CloseMouth::smile;
        int braid_lag = 0;
        if (t < t_jump) {
            hy = 158 - (158 - 96) * ease_out(t, t_peek, 1150) / 1000;
            if (t >= 800 && t < 1000) look = 1;
            else if (t >= 1000 && t < 1250) look = -1;
            mouth = CloseMouth::o;
        } else {
            const int p = ease_back(t, t_jump, t_knock);
            hy = 96 + (30 - 96) * p / 1000;
            // The hair trails the jump and settles with a bounce.
            if (t < t_knock) braid_lag = (1000 - p) * 5 / 1000 + 1;
            else if (t < t_knock + 360) braid_lag = (t - t_knock) < 180 ? -2 : 1;
        }
        if (t >= t_hello && t < t_hello + 700) {
            happy = true;
            mouth = CloseMouth::grin;
        } else if (t >= t_hello) {
            mouth = CloseMouth::grin;
        }
        closeup(f, hy, look, blink && !happy, happy, mouth, braid_lag, t >= t_jump);
        if (t < t_jump) {
            const int fy = lerp(158, 137, t, t_peek, 700);
            f.blit(HS_CU_FINGERS, 38, fy);
            f.blit(HS_CU_FINGERS, 95, fy);
            return;
        }
        if (t >= t_knock && t < t_hello) {
            // Knock, knock: the finger taps the glass twice and rings spread.
            const uint32_t k1 = 2400, k2 = 2950;
            const bool down = (t >= k1 && t < k1 + 120) || (t >= k2 && t < k2 + 120);
            f.blit(HS_CU_FIST, 98, 64 + (down ? 2 : 0));
            const int tip_x = 98 + 13, tip_y = 64 + 10;
            for (uint32_t k : {k1, k2}) {
                if (t >= k && t < k + 520) {
                    const int r = 2 + static_cast<int>((t - k) * 16 / 520);
                    f.ring(tip_x, tip_y, r, HC_PAPER);
                    if (r > 6) f.ring(tip_x, tip_y, r - 4, HC_SILL);
                }
            }
            if (t >= 2200) {
                o.bubble_who = 0;
                o.bubble_x = 77;
                o.bubble_y = hy + 6;
                o.text = "Тук-тук! Софа?";
                o.text_age = t - 2200;
            }
        } else if (t >= t_hello) {
            if (t < 5600) {
                const int wave = ((t - t_hello) / 220) % 2 ? 3 : -2;
                f.blit(HS_CU_PALM, 100 + wave, 58);
            } else {
                f.blit(HS_CU_PALM, 62, 104);  // a hand on her chest: «я»
            }
            if (t >= 4100) {
                o.bubble_who = 0;
                o.bubble_x = 77;
                o.bubble_y = hy + 6;
                o.text = "Привет! Я — маленькая ты.";
                o.text_age = t - 4100;
            }
        }
        return;
    }

    // The dark room behind her, faintly lit so the heroes read.
    f.copy(home_room_hall);
    o.light.master = lerp(0, 1000, t, t_room, t_room + 400);
    o.light.lamp = 220;
    const uint32_t lit = t_light;
    if (t >= lit) {
        o.light.lamp = lerp(220, 1000, t, lit, lit + 300);
        o.light.garland = lerp(0, 1000, t, lit + 300, lit + 800);
        o.light.screen = 0;
    }
    // Things that appear with the light: the two mugs.
    if (t >= lit + 600) {
        f.blit(HS_MUG_S, 132, 95);
        f.blit(HS_MUG_I, 139, 95);
    }

    ActorDraw sofa, igor;
    sofa.who = Who::sofa;
    igor.who = Who::igor;
    bool igor_visible = false, igor_behind = false;
    sofa.x = 85;
    sofa.y = 118;

    // Sofa steps back into the room and shows it around.
    if (t < 8400) {
        sofa.pose = Pose::walk;
        sofa.frame = static_cast<int>((t - t_room) / 130);
        sofa.y = lerp(130, 118, t, t_room, 8400);
        sofa.face = Face::front;
    } else if (t < t_igor) {
        sofa.pose = t < 9200 ? Pose::shrug : Pose::cheer;
        sofa.frame = static_cast<int>((t - 8400) / 260);
        sofa.eyes = Eyes::happy;
        sofa.mouth = Mouth::open;
        if (t >= 7900) {
            o.bubble_who = 0;
            o.text = "Я теперь живу в Биби!";
            o.text_age = t - 7900;
        }
    }
    if (t >= 7900 && t < t_igor) {
        o.bubble_who = 0;
        o.text = "Я теперь живу в Биби!";
        o.text_age = t - 7900;
    }
    // Igor behind the sofa with his pillow.
    if (t >= t_igor && t < t_sofa) {
        if (t < 10600) {
            // Something moves behind the sofa.
            const int bob = ((t - t_igor) / 150) % 2;
            f.blit(HS_PILLOW_I, 92, 59 - bob);
        } else {
            igor_visible = true;
            igor.item = Item::pillow;
            if (t < 11200) {
                igor_behind = true;
                igor.x = 100;
                igor.y = lerp(100, 82, t, 10600, 11200);
                igor.face = Face::front;
                igor.eyes = Eyes::side_left;
            } else if (t < 11800) {
                igor_behind = t < 11450;
                igor.x = lerp(100, 120, t, 11200, 11800);
                igor.y = lerp(82, 102, t, 11200, 11800);
                igor.pose = Pose::walk;
                igor.frame = static_cast<int>((t - 11200) / 120);
                igor.face = Face::right;
            } else {
                igor.x = 120;
                igor.y = 102;
                igor.pose = Pose::wave;
                igor.frame = static_cast<int>((t - 11800) / 220);
                igor.eyes = Eyes::happy;
                igor.mouth = Mouth::grin;
            }
        }
        sofa.pose = Pose::stand;
        sofa.face = t >= 10700 ? Face::right : Face::front;
        sofa.eyes = t >= 10700 && t < 11800 ? Eyes::wide : Eyes::open;
        sofa.mouth = t >= 10700 && t < 11800 ? Mouth::o : Mouth::smile;
        if (t >= 11300) {
            o.bubble_who = 1;
            o.text = "Я тоже. Диван мой!";
            o.text_age = t - 11300;
        }
    }
    // Sofa takes the middle of the sofa, then pats the seat next to her.
    if (t >= t_sofa) {
        igor_visible = true;
        if (t < 14000) {
            sofa.pose = Pose::walk;
            sofa.face = Face::back;
            sofa.frame = static_cast<int>((t - t_sofa) / 130);
            sofa.y = lerp(118, 90, t, t_sofa, 14000);
            sofa.x = 85;
        } else {
            sofa.pose = Pose::sit;
            sofa.x = t < 15200 ? 85 : 80;
            sofa.y = 88;
            if (t >= 14800 && t < 15400) {
                sofa.pose = Pose::pat;
                sofa.eyes = Eyes::happy;
                sofa.mouth = Mouth::open;
                sofa.frame = static_cast<int>((t - 14800) / 150);
            }
        }
        if (t < 15400) {
            igor.x = 120;
            igor.y = 102;
            igor.item = Item::pillow;
            igor.eyes = t >= 14200 ? Eyes::side_left : Eyes::open;
            igor.mouth = t >= 14200 ? Mouth::flat : Mouth::smile;
        } else if (t < 16000) {
            igor.pose = Pose::walk;
            igor.x = lerp(120, 98, t, 15400, 15900);
            igor.y = lerp(102, 88, t, 15400, 15900);
            igor.face = Face::left;
            igor.frame = static_cast<int>((t - 15400) / 120);
            igor.item = Item::pillow;
        } else {
            igor.pose = Pose::sit;
            igor.x = 98;
            igor.y = 88;
        }
        if (t >= 14300 && t < t_switch) {
            o.bubble_who = 0;
            o.text = "Вообще-то наш.";
            o.text_age = t - 14300;
        }
    }
    // The pillow goes onto the sofa.
    if (t >= 15900) f.blit(HS_PILLOW_I, 103, 74);

    // The switch.
    if (t >= t_switch && t < lit) {
        sofa.pose = Pose::point_up;
        sofa.x = 80;
        sofa.y = 88;
        sofa.face = Face::front;
        if (auto_reach && t >= t_reach) {
            // Nobody tapped: she gets up and pulls the cord herself.
            sofa.pose = t < 20700 ? Pose::walk : Pose::reach;
            sofa.face = Face::right;
            sofa.frame = static_cast<int>((t - t_reach) / 120);
            sofa.x = lerp(80, 110, t, t_reach, 20700);
            sofa.y = lerp(88, 100, t, t_reach, 20700);
        } else {
            o.waiting_switch = true;
        }
        o.switch_x = 122;
        o.switch_y = 61;
        // Pulsing glow around the pull cord.
        const int r = 2 + static_cast<int>((wall_ms / 260) % 3);
        f.ring(122, 61, r, HC_FLAME);
        f.ring(122, 61, r + 3, (wall_ms / 260) % 2 ? HC_FLAME : HC_SHADE_D);
        o.bubble_who = 0;
        o.text = "Зажжём свет?";
        o.text_age = t - t_switch;
    }
    if (t >= lit) {
        sofa.pose = Pose::sit;
        sofa.x = 80;
        sofa.y = 88;
        if (auto_reach && t < lit + 900) {
            sofa.pose = Pose::walk;
            sofa.face = Face::left;
            sofa.frame = static_cast<int>((t - lit) / 120);
            sofa.x = lerp(110, 80, t, lit, lit + 800);
            sofa.y = lerp(100, 88, t, lit, lit + 800);
            if (t >= lit + 800) {
                sofa.pose = Pose::sit;
                sofa.x = 80;
                sofa.y = 88;
            }
        }
        sparkle_heart(f, t, lit + 600);
        if (t >= t_note) {
            // Heads together; Sofa's on his shoulder.
            sofa.pose = Pose::sit_lean;
            igor.pose = Pose::sit_lean;
            sofa.eyes = Eyes::closed;
            igor.eyes = Eyes::happy;
            sofa.x = 84;
            igor.x = 97;
        } else if (t >= lit + 500) {
            sofa.eyes = Eyes::happy;
            igor.eyes = Eyes::happy;
        }
    }

    // Draw: Igor first when he is behind the sofa.
    if (igor_visible && igor_behind) {
        draw_actor(f, igor, wall_ms + 1700);
        cover_with_sofa(f);
    }
    if (igor_visible && !igor_behind && igor.y < sofa.y) draw_actor(f, igor, wall_ms + 1700);
    draw_actor(f, sofa, wall_ms);
    if (igor_visible && !igor_behind && igor.y >= sofa.y) draw_actor(f, igor, wall_ms + 1700);
    f.blit(HS_OCC_DESK, HOME_OCC_DESK_X, HOME_OCC_DESK_Y);
    f.blit(HS_LAPTOP_OFF, 21, 106);
    f.blit(HS_OCC_SIDE_TABLE, HOME_OCC_SIDE_TABLE_X, HOME_OCC_SIDE_TABLE_Y);
    if (t >= lit + 600) {
        f.blit(HS_MUG_S, 132, 95);
        f.blit(HS_MUG_I, 139, 95);
    }
    f.blit(HS_BLANKET, 9, 72);

    // The note with Igor's signature unfolds over the sofa.
    if (t >= t_note && (t < t_end || !with_key)) {
        const home_sprite_t &card = home_sprites[HS_NOTE_CARD];
        const int open = lerp(2, card.h, t, t_note, t_note + 400);
        const int x0 = 77 - card.w / 2, y0 = 22;
        const int top = y0 + (card.h - open) / 2;
        for (int y = 0; y < open; ++y) {
            const int sy = (card.h - open) / 2 + y;
            for (int x = 0; x < card.w; ++x) {
                const uint8_t c = card.px[sy * card.w + x];
                if (c) f.put(x0 + x, top + y, c);
            }
        }
        if (t >= t_note + 400) {
            o.note = true;
            o.note_x = x0;
            o.note_y = y0;
            o.note_w = card.w;
            o.note_h = card.h;
        }
        // A star twinkles in the window.
        if ((wall_ms / 700) % 2) f.blit(HS_SPARK, 92, 26);
    }
    if (with_key && t >= t_key) {
        // A new keychain: Sofa hands over a little key for the Wi-Fi.
        o.note = false;
        o.bubble_who = 0;
        o.text = "Подключим наш дом к Wi-Fi?";
        o.text_age = t - t_key;
    }

    if (o.bubble_who >= 0) {
        const ActorDraw &who = o.bubble_who == 0 ? sofa : igor;
        o.bubble_x = who.x;
        o.bubble_y = actor_top(who);
    }
    if (with_key && t >= t_key) {
        // Redraw Sofa standing with the key held out.
        f.copy(home_room_hall);
        f.blit(HS_PILLOW_I, 103, 74);
        ActorDraw s2 = sofa, i2 = igor;
        s2.pose = Pose::hand_out;
        s2.item = Item::key;
        s2.x = 82;
        s2.y = 116;
        s2.face = Face::front;
        s2.eyes = Eyes::open;
        s2.mouth = Mouth::smile;
        i2.pose = Pose::sit;
        i2.x = 98;
        i2.y = 88;
        i2.eyes = Eyes::happy;
        draw_actor(f, i2, wall_ms + 1700);
        f.blit(HS_OCC_DESK, HOME_OCC_DESK_X, HOME_OCC_DESK_Y);
        f.blit(HS_LAPTOP_OFF, 21, 106);
        f.blit(HS_OCC_SIDE_TABLE, HOME_OCC_SIDE_TABLE_X, HOME_OCC_SIDE_TABLE_Y);
        f.blit(HS_MUG_S, 132, 95);
        f.blit(HS_MUG_I, 139, 95);
        f.blit(HS_BLANKET, 9, 72);
        draw_actor(f, s2, wall_ms);
        o.bubble_x = s2.x;
        o.bubble_y = actor_top(s2);
    }
}

}  // namespace home
