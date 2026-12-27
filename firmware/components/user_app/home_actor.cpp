#include "home_actor.h"

namespace home {
namespace {

struct Look {
    int head_front, head_side, head_back, torso_front, torso_side, torso_back, pj_front, pj_side;
    uint8_t sleeve, sleeve_pj, pants, pants_d;
};

const Look looks[2] = {
    {HS_SOFA_HEAD_FRONT, HS_SOFA_HEAD_SIDE, HS_SOFA_HEAD_BACK, HS_SOFA_TORSO_FRONT, HS_SOFA_TORSO_SIDE,
     HS_SOFA_TORSO_BACK, HS_SOFA_PJ_FRONT, HS_SOFA_PJ_SIDE, HC_PINK, HC_PJ2, HC_LILAC, HC_LILAC_D},
    {HS_IGOR_HEAD_FRONT, HS_IGOR_HEAD_SIDE, HS_IGOR_HEAD_BACK, HS_IGOR_TORSO_FRONT, HS_IGOR_TORSO_SIDE,
     HS_IGOR_TORSO_BACK, HS_IGOR_PJ_FRONT, HS_IGOR_PJ_SIDE, HC_GREEN, HC_PJ, HC_DENIM, HC_DENIM_D},
};

uint32_t mix32(uint32_t v) {
    v ^= v >> 16;
    v *= 0x7feb352dU;
    v ^= v >> 15;
    v *= 0x846ca68bU;
    v ^= v >> 16;
    return v;
}

// Blinks at uneven intervals, different for each hero.
bool blinking(Who who, uint32_t t) {
    const uint32_t period = who == Who::sofa ? 3700 : 4300;
    const uint32_t cycle = t / period;
    const uint32_t offset = mix32(cycle * 2 + static_cast<uint32_t>(who)) % (period - 400);
    const uint32_t in = t % period;
    if (in >= offset && in < offset + 140) return true;
    // Now and then a double blink.
    return (mix32(cycle + 99) & 7) == 0 && in >= offset + 260 && in < offset + 380;
}

struct Placer {
    Frame &f;
    int x, y;
    bool flip;
    // dx: left edge of the sprite relative to x when facing right.
    void sprite(int id, int dx, int dy, int from = -1, int to = -1) const {
        const int w = home_sprites[id].w;
        f.blit(id, flip ? x - dx - w + 1 : x + dx, y + dy, flip, from, to);
    }
    int px(int dx) const { return flip ? x - dx : x + dx; }
};

void leg(Frame &f, int x0, int y0, int x1, int y1, uint8_t pants) {
    f.rect(x0 - 1, y0, x1 + 1, y1, HC_INK);
    if (y1 - 1 >= y0) f.rect(x0, y0, x1, y1 - 1, pants);
}

void shoe(Frame &f, int x0, int y, int w) {
    f.rect(x0 - 1, y - 2, x0 + w, y, HC_INK);
    f.rect(x0, y - 1, x0 + w - 1, y - 1, HC_SHOE);
}

void arm(Frame &f, int sx, int sy, int ex, int ey, int hx, int hy, uint8_t sleeve, bool far = false) {
    f.line(sx, sy, ex, ey, 1, HC_INK);
    f.line(ex, ey, hx, hy, 1, HC_INK);
    f.rect(hx - 1, hy - 1, hx + 2, hy + 2, HC_INK);
    const uint8_t fill = far ? home_shade[sleeve] : sleeve;
    f.line(sx, sy, ex, ey, 0, fill);
    f.line(ex, ey, hx, hy, 0, fill);
    f.rect(hx, hy, hx + 1, hy + 1, far ? HC_SKIN_D : HC_SKIN);
}

struct ArmPose { int ex, ey, hx, hy; };

// Front view: the left arm (viewer's left); the right arm is mirrored.
void front_arms(Pose pose, int frame, ArmPose &l, ArmPose &r) {
    l = {-1, 4, -2, 8};
    r = {1, 4, 1, 8};
    const bool alt = frame & 1;
    switch (pose) {
        case Pose::wave:
            r = {4, -2, alt ? 7 : 5, alt ? -6 : -8};
            break;
        case Pose::point_up:
            r = {3, -3, 4, -8};
            break;
        case Pose::cheer:
        case Pose::stretch:
            l = {-3, -3, -4, -9};
            r = {3, -3, 3, -9};
            if (pose == Pose::cheer && alt) {
                l = {-4, -2, -6, -7};
                r = {4, -2, 5, -7};
            }
            break;
        case Pose::hold:
        case Pose::type:
        case Pose::sit_type:
        case Pose::sit_read:
        case Pose::hand_out:
            l = {0, 4, 3, 6};
            r = {0, 4, -3, 6};
            if (pose == Pose::type || pose == Pose::sit_type) {
                l.hy = alt ? 5 : 6;
                r.hy = alt ? 6 : 5;
            }
            if (pose == Pose::hand_out) r = {2, 3, 4, 4};
            break;
        case Pose::hips:
            l = {-4, 3, -1, 6};
            r = {4, 3, 0, 6};
            break;
        case Pose::brush:
            r = {2, 2, -2, -1 + (alt ? 1 : 0)};
            break;
        case Pose::knock:
            r = {3, 0, 4, alt ? -4 : -5};
            break;
        case Pose::shrug:
            l = {-4, 1, -6, -2};
            r = {4, 1, 5, -2};
            break;
        case Pose::dance:
            l = alt ? ArmPose{-4, -1, -6, -5} : ArmPose{-3, 3, -5, 6};
            r = alt ? ArmPose{3, 3, 4, 6} : ArmPose{4, -1, 5, -5};
            break;
        case Pose::pat:
            r = {3, 4, 6, alt ? 7 : 6};
            break;
        case Pose::reach:
            r = {3, -1, 5, -5};
            break;
        default:
            break;
    }
}

// Side view facing right: the near arm and the far arm, x forward.
void side_arms(Pose pose, int frame, ArmPose &near, ArmPose &far) {
    const bool alt = frame & 1;
    near = {0, 4, 0, 8};
    far = {1, 4, 1, 8};
    switch (pose) {
        case Pose::walk: {
            static const int8_t swing[4] = {0, 2, 0, -2};
            const int s = swing[frame & 3];
            near = {s / 2, 4, s, 8};
            far = {-s / 2, 4, -s, 8};
            break;
        }
        case Pose::hold:
        case Pose::hand_out:
            near = {3, 3, 6, 3};
            far = {3, 3, 6, 2};
            break;
        case Pose::reach:
            near = {3, -1, 6, -4 + (alt ? 1 : 0)};
            break;
        case Pose::sit_eat:
            near = alt ? ArmPose{3, 2, 4, -3} : ArmPose{3, 3, 6, 3};
            far = {3, 3, 6, 3};
            break;
        case Pose::type:
            near = {2, 4, 6, alt ? 4 : 5};
            far = {2, 4, 6, alt ? 5 : 4};
            break;
        case Pose::hug:
            near = {4, 3, 8, 1};   // a bent arm around the other
            far = {3, 2, 7, -2};
            break;
        case Pose::wave:
            near = {5, 0, alt ? 9 : 8, alt ? -4 : -6};  // forward, clear of the face
            break;
        case Pose::brush:
            near = {3, 2, 4, -2 + (alt ? 1 : 0)};
            break;
        case Pose::point_up:
            near = {3, -3, 5, -7};
            break;
        case Pose::cheer:
        case Pose::stretch:
            near = {2, -3, 3, -9};
            far = {1, -3, 1, -9};
            break;
        case Pose::hips:
            near = {-2, 3, 1, 6};
            break;
        case Pose::pat:
            near = {2, 4, 5, alt ? 7 : 6};
            break;
        case Pose::shrug:
            near = {3, 1, 5, -2};
            break;
        case Pose::dance:
            near = alt ? ArmPose{2, -2, 4, -6} : ArmPose{2, 3, 5, 5};
            far = alt ? ArmPose{2, 3, 5, 5} : ArmPose{2, -2, 4, -6};
            break;
        default:
            break;
    }
}

void face_front(Frame &f, int hx, int hy, const ActorDraw &a, bool blink) {
    // hx, hy: the head sprite's top-left corner.
    Eyes eyes = a.eyes;
    if (blink && (eyes == Eyes::open || eyes == Eyes::side_left || eyes == Eyes::side_right || eyes == Eyes::sad))
        eyes = Eyes::blink;
    const int ex[2] = {hx + 6, hx + 14};
    const int ey = hy + 11;
    for (int i = 0; i < 2; ++i) {
        const int x = ex[i];
        switch (eyes) {
            case Eyes::open:
            case Eyes::sad:
            case Eyes::side_left:
            case Eyes::side_right:
            case Eyes::wide: {
                const int sx = eyes == Eyes::side_left ? -1 : eyes == Eyes::side_right ? 1 : 0;
                f.rect(x + sx, ey, x + sx + 1, ey + 2, HC_INK);
                // Eye colour in the lower half: Sofa green, Igor brown.
                f.rect(x + sx, ey + 2, x + sx + 1, ey + 2, a.who == Who::sofa ? HC_IRIS : HC_IRIS_IGOR);
                f.put(x + sx, ey, HC_WHITE);
                if (eyes == Eyes::wide) f.put(x + sx + 1, ey + 2, HC_WHITE);
                if (eyes == Eyes::sad) {
                    f.put(i == 0 ? x - 1 : x + 2, ey - 2, HC_INK);
                    f.put(i == 0 ? x : x + 1, ey - 3, HC_INK);
                }
                break;
            }
            case Eyes::blink:
                f.rect(x - 1, ey + 2, x + 2, ey + 2, HC_INK);
                break;
            case Eyes::happy:
                f.put(x - 1, ey + 2, HC_INK);
                f.rect(x, ey + 1, x + 1, ey + 1, HC_INK);
                f.put(x + 2, ey + 2, HC_INK);
                break;
            case Eyes::closed:
                f.put(x - 1, ey + 1, HC_INK);
                f.rect(x, ey + 2, x + 1, ey + 2, HC_INK);
                f.put(x + 2, ey + 1, HC_INK);
                break;
            case Eyes::wink:
                if (i == 1) {
                    f.put(x - 1, ey + 2, HC_INK);
                    f.rect(x, ey + 1, x + 1, ey + 1, HC_INK);
                    f.put(x + 2, ey + 2, HC_INK);
                } else {
                    f.rect(x, ey, x + 1, ey + 2, HC_INK);
                    f.put(x, ey, HC_WHITE);
                }
                break;
        }
    }
    const int by = hy + 14;
    const bool blush = a.blush || a.who == Who::sofa || eyes == Eyes::happy;
    if (blush) {
        f.rect(hx + 4, by, hx + 5, by, HC_BLUSH);
        f.rect(hx + 16, by, hx + 17, by, HC_BLUSH);
    }
    const int mx = hx + 10, my = hy + 15;
    switch (a.mouth) {
        case Mouth::smile:
            f.put(mx - 1, my, HC_INK);
            f.rect(mx, my + 1, mx + 1, my + 1, HC_INK);
            f.put(mx + 2, my, HC_INK);
            break;
        case Mouth::open:
        case Mouth::grin:
            f.rect(mx - 1, my, mx + 2, my + 1, HC_INK);
            f.rect(mx, my + 1, mx + 1, my + 1, HC_MOUTH);
            if (a.mouth == Mouth::grin) f.rect(mx, my, mx + 1, my, HC_WHITE);
            break;
        case Mouth::flat:
            f.rect(mx, my + 1, mx + 1, my + 1, HC_INK);
            break;
        case Mouth::o:
            f.rect(mx, my, mx + 1, my + 1, HC_INK);
            break;
        case Mouth::pout:
            f.rect(mx, my + 1, mx + 1, my + 1, HC_INK);
            f.put(mx + 2, my, HC_INK);
            break;
        case Mouth::tongue:
            f.rect(mx - 1, my, mx + 2, my, HC_INK);
            f.rect(mx, my + 1, mx + 1, my + 1, HC_BLUSH);
            break;
    }
}

void face_side(Frame &f, const Placer &p, int hy, const ActorDraw &a, bool blink) {
    Eyes eyes = a.eyes;
    if (blink && (eyes == Eyes::open || eyes == Eyes::sad || eyes == Eyes::side_left || eyes == Eyes::side_right))
        eyes = Eyes::blink;
    // Head sprite left edge is x-10 facing right; the eye sits at columns 15..16.
    const int e0 = p.px(5), e1 = p.px(6);
    const int ex = e0 < e1 ? e0 : e1;
    const int ey = hy + 11;
    switch (eyes) {
        case Eyes::blink:
        case Eyes::closed:
            f.rect(ex - 1, ey + 2, ex + 1, ey + 2, HC_INK);
            break;
        case Eyes::happy:
        case Eyes::wink:
            f.put(ex - 1, ey + 2, HC_INK);
            f.rect(ex, ey + 1, ex + 1, ey + 1, HC_INK);
            f.put(ex + 2, ey + 2, HC_INK);
            break;
        default:
            f.rect(ex, ey, ex + 1, ey + 2, HC_INK);
            f.rect(ex, ey + 2, ex + 1, ey + 2, a.who == Who::sofa ? HC_IRIS : HC_IRIS_IGOR);
            f.put(p.flip ? ex : ex + 1, ey, HC_WHITE);
            if (eyes == Eyes::wide) f.put(p.flip ? ex + 1 : ex, ey + 2, HC_WHITE);
            break;
    }
    f.rect(p.px(3) < p.px(4) ? p.px(3) : p.px(4), hy + 14, p.px(3) < p.px(4) ? p.px(4) : p.px(3), hy + 14, HC_BLUSH);
    const int mx = p.px(8);
    switch (a.mouth) {
        case Mouth::open:
        case Mouth::grin:
        case Mouth::o:
            f.rect(mx - 1, hy + 15, mx, hy + 16, HC_INK);
            f.put(p.flip ? mx : mx - 1, hy + 16, HC_MOUTH);
            break;
        case Mouth::smile:
            f.put(mx, hy + 15, HC_INK);
            f.put(p.px(7), hy + 16, HC_INK);
            break;
        default:
            f.put(mx, hy + 16, HC_INK);
            f.put(p.px(7), hy + 16, HC_INK);
            break;
    }
}

void draw_item(Frame &f, Item item, int hx, int hy) {
    const int id = item_sprite(item);
    if (id < 0) return;
    const home_sprite_t &s = home_sprites[id];
    f.blit(id, hx - s.w / 2 + 1, hy - s.h + 2);
}

}  // namespace

int item_sprite(Item item) {
    switch (item) {
        case Item::plate: return HS_PLATE;
        case Item::pancake: return HS_PANCAKE;
        case Item::pan: return HS_PAN;
        case Item::mug_s: return HS_MUG_S;
        case Item::mug_i: return HS_MUG_I;
        case Item::book: return HS_BOOK;
        case Item::bag: return HS_BAG;
        case Item::brush: return HS_BRUSH_S;
        case Item::pillow: return HS_PILLOW_I;
        case Item::key: return HS_KEY;
        case Item::toast: return HS_TOAST;
        case Item::pizza: return HS_PIZZA;
        case Item::phone: return HS_PHONE;
        default: return -1;
    }
}

int actor_top(const ActorDraw &a) {
    switch (a.pose) {
        case Pose::lie: return a.y - 19;
        case Pose::sit:
        case Pose::sit_side:
        case Pose::sit_lean:
        case Pose::sit_eat:
        case Pose::sit_type:
        case Pose::sit_read: return a.y - 26 - a.lift;
        default: return a.y - 32 - a.lift;
    }
}

void draw_actor(Frame &f, const ActorDraw &a, uint32_t t) {
    const Look &look = looks[static_cast<int>(a.who)];
    const bool blink = blinking(a.who, t + (a.who == Who::igor ? 1700 : 0));
    const bool sofa = a.who == Who::sofa;
    const uint8_t sleeve = a.pyjamas ? look.sleeve_pj : look.sleeve;
    // Breathing: the head rises a pixel for part of a slow cycle.
    const uint32_t breath_period = sofa ? 2600 : 3000;
    const int breath = (t % breath_period) < breath_period * 45 / 100 ? 1 : 0;

    if (a.pose == Pose::lie) {
        const int hx = a.x - 11, hy = a.y - 19 + (breath ? 0 : 0);
        f.blit(look.head_front, hx, hy);
        ActorDraw sleepy = a;
        if (sleepy.eyes == Eyes::open) sleepy.eyes = Eyes::closed;
        face_front(f, hx, hy, sleepy, false);
        return;
    }

    const bool side = a.face == Face::right || a.face == Face::left;
    const bool flip = a.face == Face::left;
    const bool seated = a.pose == Pose::sit || a.pose == Pose::sit_side || a.pose == Pose::sit_lean ||
                        a.pose == Pose::sit_eat || a.pose == Pose::sit_type || a.pose == Pose::sit_read;
    const bool side_seat = a.pose == Pose::sit_side || a.pose == Pose::sit_eat;
    int bob = a.lift;
    if (a.pose == Pose::walk && (a.frame & 1)) bob += 1;
    if (a.pose == Pose::stretch) bob += 1;
    const int y = a.y - bob;
    const int x = a.x;
    // Body anchor: the hem of the torso.
    const int hem = seated ? y : y - 6;
    const int torso_y = hem - 10;
    int head_y = torso_y - 16 - breath;
    if (a.pose == Pose::sit_lean) head_y += 2;

    if (a.shadow && !seated) f.shadow(a.x, a.y, 7);
    auto hat = [&] {
        if (a.hat == 1) f.blit(HS_PANCAKE_HEAD, x - 3, head_y - 1);
        if (a.hat == 2 && a.face != Face::back) f.blit(HS_FOAM, (a.face == Face::right ? x + 3 : a.face == Face::left ? x - 7 : x - 2), head_y + 13);
    };

    Placer p{f, x, 0, flip};

    // Legs.
    if (!seated) {
        if (side) {
            static const int8_t stride[4] = {0, 2, 0, -2};
            const int s = a.pose == Pose::walk ? stride[a.frame & 3] : 0;
            const int back = p.px(-1 - s), front = p.px(-1 + s);
            leg(f, back - 1, y - 6, back + 1, y - 1, look.pants_d);
            shoe(f, flip ? back - 2 : back - 1, y, 4);
            leg(f, front - 1, y - 6, front + 1, y - 1, look.pants);
            shoe(f, flip ? front - 2 : front - 1, y, 4);
        } else {
            const int lift_l = a.pose == Pose::dance && (a.frame & 1) ? 1 : 0;
            const int lift_r = a.pose == Pose::dance && !(a.frame & 1) ? 1 : 0;
            leg(f, x - 4, y - 6 - lift_l, x - 2, y - 1 - lift_l, look.pants);
            leg(f, x + 1, y - 6 - lift_r, x + 3, y - 1 - lift_r, look.pants);
            shoe(f, x - 5, y - lift_l, 4);
            shoe(f, x + 1, y - lift_r, 4);
        }
    } else if (side_seat) {
        const int hip = p.px(-1), knee = p.px(6);
        leg(f, hip < knee ? hip : knee, y - 3, hip < knee ? knee : hip, y, look.pants);
        const int shin = p.px(5);
        leg(f, shin - 1, y, shin + 1, y + 5, look.pants);
        shoe(f, flip ? shin - 3 : shin - 1, y + 7, 4);
    } else {
        leg(f, x - 4, y, x - 2, y + 3, look.pants);
        leg(f, x + 1, y, x + 3, y + 3, look.pants);
        shoe(f, x - 5, y + 5, 4);
        shoe(f, x + 1, y + 5, 4);
    }

    const int sh_y = torso_y + 2;
    if (side) {
        ArmPose near, far;
        side_arms(a.pose, a.frame, near, far);
        // Far arm behind the body.
        const int fsx = p.px(1);
        arm(f, fsx, sh_y, p.px(1 + far.ex), sh_y + far.ey, p.px(1 + far.hx), sh_y + far.hy, sleeve, true);
        if (sofa) p.sprite(HS_SOFA_HAIR_SIDE, -12 + a.braid_lag, head_y + 13);
        p.sprite(a.pyjamas ? look.pj_side : look.torso_side, -7, torso_y);
        p.sprite(look.head_side, -10, head_y);
        face_side(f, p, head_y, a, blink);
        const int nsx = p.px(0);
        arm(f, nsx, sh_y, p.px(near.ex), sh_y + near.ey, p.px(near.hx), sh_y + near.hy, sleeve);
        if (a.item != Item::none) draw_item(f, a.item, p.px(near.hx), sh_y + near.hy);
        hat();
        return;
    }

    if (a.face == Face::back) {
        ArmPose l, r;
        front_arms(a.pose, a.frame, l, r);
        f.blit(a.pyjamas ? look.pj_front : look.torso_back, x - 8, torso_y);
        arm(f, x - 6, sh_y, x - 6 + l.ex, sh_y + l.ey, x - 6 + l.hx, sh_y + l.hy, sleeve);
        arm(f, x + 5, sh_y, x + 5 + r.ex, sh_y + r.ey, x + 5 + r.hx, sh_y + r.hy, sleeve);
        f.blit(look.head_back, x - 11, head_y);
        if (sofa) f.blit(HS_SOFA_HAIR_BACK, x - 9 + a.braid_lag, head_y + 15);
        hat();
        return;
    }

    ArmPose l, r;
    front_arms(a.pose, a.frame, l, r);
    if (sofa) f.blit(HS_SOFA_HAIR_FRONT, x - 11 + a.braid_lag, head_y + 13);
    f.blit(a.pyjamas ? look.pj_front : look.torso_front, x - 8, torso_y);
    const int hx = x - 11 + (a.pose == Pose::sit_lean ? (sofa ? 2 : -2) : 0);
    f.blit(look.head_front, hx, head_y);
    face_front(f, hx, head_y, a, blink);
    arm(f, x - 6, sh_y, x - 6 + l.ex, sh_y + l.ey, x - 6 + l.hx, sh_y + l.hy, sleeve);
    arm(f, x + 5, sh_y, x + 5 + r.ex, sh_y + r.ey, x + 5 + r.hx, sh_y + r.hy, sleeve);
    if (a.item != Item::none) {
        if (a.pose == Pose::hold || a.pose == Pose::type || a.pose == Pose::sit_read || a.pose == Pose::sit_type)
            draw_item(f, a.item, x, sh_y + 6);
        else draw_item(f, a.item, x + 5 + r.hx, sh_y + r.hy);
    }
    hat();
}

}  // namespace home
