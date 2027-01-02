#include "home_actor.h"
#include "home_shop.h"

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

void arm(Frame &f, int sx, int sy, int ex, int ey, int hx, int hy, uint8_t sleeve, bool far = false, bool short_sleeves = false) {
    f.line(sx, sy, ex, ey, 1, HC_INK);
    f.line(ex, ey, hx, hy, 1, HC_INK);
    f.rect(hx - 1, hy - 1, hx + 2, hy + 2, HC_INK);
    const uint8_t fill = far ? home_shade[sleeve] : sleeve;
    const uint8_t skin = far ? HC_SKIN_D : HC_SKIN;
    f.line(sx, sy, ex, ey, 0, short_sleeves ? skin : fill);
    f.line(ex, ey, hx, hy, 0, short_sleeves ? skin : fill);
    if (short_sleeves) f.line(sx, sy, (sx + ex) / 2, (sy + ey) / 2, 0, fill);
    f.rect(hx, hy, hx + 1, hy + 1, far ? HC_SKIN_D : HC_SKIN);
}

void short_top(Frame &f, int x, int y, bool side, bool back, uint8_t color, uint8_t accent, bool dress) {
    const int half = side ? 4 : 6;
    for (int row = 1; row <= 10; ++row) {
        const int width = half - (row == 1 || row == 10 || (dress && row >= 6) ? 1 : 0);
        f.rect(x - width - 1, y + row, x + width + 1, y + row, HC_INK);
        if (row > 1 && row < 10) f.rect(x - width, y + row, x + width, y + row, color);
    }
    if (!back) {
        f.rect(x - 1, y + 1, x + 1, y + 2, HC_SKIN);
        if (dress) f.rect(x - half + 1, y + 8, x + half - 1, y + 8, accent);
        else {
            f.rect(x - 2, y + 5, x + 2, y + 5, accent);
            f.rect(x - 1, y + 6, x + 1, y + 6, accent);
        }
    }
}

void skirt_layer(Frame &f, int x, int hem, bool side, bool seated, uint8_t color, uint8_t accent) {
    const int rows = seated ? 5 : 6;
    for (int row = 0; row < rows; ++row) {
        const int half = (side ? 3 : 5) + row / 2;
        const int y = hem - 2 + row;
        f.rect(x - half - 1, y, x + half + 1, y, HC_INK);
        if (row + 1 < rows) f.rect(x - half, y, x + half, y, row == rows - 2 ? accent : color);
    }
}

void accessory_layer(Frame &f, const Placer &p, const ActorDraw &a, int head_y, int torso_y, const ShopItem &item) {
    const bool side = a.face == Face::right || a.face == Face::left;
    const auto c = item.accent;
    if (a.face == Face::back && item.cut != Cut::bow) return;
    switch (item.cut) {
        case Cut::bow: {
            const int x = side ? p.px(-5) : p.x - 6;
            f.rect(x - 3, head_y + 4, x + 3, head_y + 6, HC_INK);
            f.rect(x - 3, head_y + 5, x + 3, head_y + 5, c);
            f.put(x, head_y + 4, HC_WHITE);
            break;
        }
        case Cut::earrings:
            if (side) f.rect(p.px(-4), head_y + 14, p.px(-4), head_y + 16, c);
            else {
                f.rect(p.x - 8, head_y + 14, p.x - 8, head_y + 16, c);
                f.rect(p.x + 7, head_y + 14, p.x + 7, head_y + 16, c);
            }
            break;
        case Cut::necklace:
            f.rect(p.x - 1, torso_y + 3, p.x, torso_y + 4, c);
            break;
        case Cut::pin: {
            const int x = side ? p.px(2) : p.x + 3;
            f.put(x + 1, torso_y + 3, c);
            f.rect(x, torso_y + 4, x + 1, torso_y + 4, c);
            f.put(x, torso_y + 5, c);
            break;
        }
        case Cut::glasses: {
            auto lens = [&](int cx) {
                f.rect(cx - 1, head_y + 9, cx + 1, head_y + 9, c);
                f.rect(cx - 1, head_y + 14, cx + 1, head_y + 14, c);
                f.rect(cx - 2, head_y + 10, cx - 2, head_y + 13, c);
                f.rect(cx + 2, head_y + 10, cx + 2, head_y + 13, c);
            };
            if (side) lens(p.px(6));
            else {
                lens(p.x - 4);
                lens(p.x + 3);
                f.rect(p.x - 1, head_y + 10, p.x, head_y + 10, c);
            }
            break;
        }
        default: break;
    }
}

struct ArmPose { int ex, ey, hx, hy; };

// Front view: the left arm (viewer's left); the right arm is mirrored.
void front_arms(Pose pose, int frame, ArmPose &l, ArmPose &r) {
    l = {-1, 4, -2, 8};
    r = {1, 4, 1, 8};
    const bool alt = frame & 1;
    switch (pose) {
        case Pose::walk: {
            // Arms swing opposite to the legs.
            const bool step = (frame >> 1) & 1;
            l = {-1, 4, step ? -1 : -3, step ? 7 : 8};
            r = {1, 4, step ? 2 : 0, step ? 8 : 7};
            break;
        }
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
        case Pose::yawn:
            r = {2, 2, -4, -2};
            break;
        case Pose::think:
            r = {3, 3, -3, -1};
            l = {0, 5, 4, 5};   // the other arm under the elbow
            break;
        case Pose::facepalm:
            r = {2, 0, -4, -7};
            break;
        case Pose::clap:
            l = alt ? ArmPose{0, 3, 5, 2} : ArmPose{-1, 3, 2, 3};
            r = alt ? ArmPose{0, 3, -4, 2} : ArmPose{1, 3, -1, 3};
            break;
        case Pose::heart_hands:
            l = {-5, -9, 4, -19};
            r = {5, -9, -3, -19};
            break;
        case Pose::scratch:
            r = {4, -4, 1, alt ? -15 : -14};
            break;
        case Pose::blow_kiss:
            r = alt ? ArmPose{4, 0, 7, -4} : ArmPose{2, 2, -4, -1};
            break;
        case Pose::phone_call:
            r = {3, 1, 2, -7};
            break;
        case Pose::cross_arms:
            l = {1, 4, 7, 4};
            r = {-1, 4, -6, 5};
            break;
        case Pose::laugh:
            l = {-2, 5, 3, 6};
            r = {2, 5, -2, 6};
            break;
        case Pose::jump:
            l = {-3, -3, -5, -9};
            r = {3, -3, 4, -9};
            break;
        case Pose::point:
            r = {4, 2, 8, 1};
            break;
        case Pose::tickle:
            l = {0, 3, alt ? 4 : 3, alt ? 1 : 2};
            r = {0, 3, alt ? -3 : -2, alt ? 2 : 1};
            break;
        case Pose::pillow_swing:
            r = alt ? ArmPose{3, -3, 2, -10} : ArmPose{4, 1, 7, -2};
            l = alt ? ArmPose{-3, -3, -1, -10} : ArmPose{-1, 4, -2, 8};
            break;
        case Pose::high_five:
            r = {4, -3, 6, -9};
            break;
        case Pose::sit:
        case Pose::sit_lean:
        case Pose::sit_doze:
            // One hand rests on the knee, the other beside it. Keep the
            // elbows under the shoulders instead of forming a mirrored V.
            l = {0, 4, 2, 8};
            r = {0, 5, 0, 8};
            if (pose == Pose::sit_lean) {
                l = {0, 5, 0, 8};
                r = {0, 4, -2, 8};
            } else if (pose == Pose::sit_doze) {
                r = {0, 5, -2, 8};
            }
            break;
        case Pose::sit_floor:
            l = {-2, 5, 1, 8};
            r = {2, 5, -1, 8};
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
            near = {4, 2, alt ? 9 : 8, alt ? -2 : -1};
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
        case Pose::yawn:
            near = {3, 2, 5, -3};
            break;
        case Pose::think:
            near = {3, 3, 4, -2};
            break;
        case Pose::facepalm:
            near = {3, 1, 4, -6};
            break;
        case Pose::clap:
            near = {3, 3, alt ? 6 : 5, 2};
            far = {3, 3, alt ? 6 : 7, 2};
            break;
        case Pose::heart_hands:
        case Pose::jump:
            near = {2, -4, 2, -10};
            far = {1, -4, 1, -10};
            break;
        case Pose::scratch:
            near = {1, -4, -2, alt ? -14 : -13};
            break;
        case Pose::blow_kiss:
            near = alt ? ArmPose{5, 0, 9, -3} : ArmPose{3, 2, 5, -2};
            break;
        case Pose::phone_call:
            near = {2, 2, 2, -7};
            break;
        case Pose::cross_arms:
            near = {2, 4, 4, 4};
            far = {2, 4, 4, 5};
            break;
        case Pose::laugh:
            near = {2, 5, 3, 6};
            break;
        case Pose::point:
            near = {4, 1, 8, 0};
            break;
        case Pose::tickle:
            near = {5, 2, 8, alt ? 1 : 2};
            far = {5, 2, 8, alt ? 2 : 1};
            break;
        case Pose::pillow_swing:
            near = alt ? ArmPose{2, -3, 1, -10} : ArmPose{4, 1, 8, -1};
            far = alt ? ArmPose{1, -3, 0, -10} : ArmPose{4, 1, 8, 0};
            break;
        case Pose::high_five:
            near = {3, -2, 6, -7};
            break;
        case Pose::bow:
            near = {1, 4, 2, 8};
            break;
        default:
            break;
    }
}

void face_front(Frame &f, int hx, int hy, const ActorDraw &a, bool blink, uint32_t t = 0) {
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
            case Eyes::heart:
                f.put(x - 1, ey, HC_EMOTE_HEART);
                f.put(x + 2, ey, HC_EMOTE_HEART);
                f.rect(x - 1, ey + 1, x + 2, ey + 1, HC_EMOTE_HEART);
                f.rect(x, ey + 2, x + 1, ey + 2, HC_EMOTE_HEART);
                f.put(x, ey, HC_INK);
                f.put(x + 1, ey, HC_INK);
                break;
            case Eyes::angry:
                f.rect(x, ey + 1, x + 1, ey + 2, HC_INK);
                f.put(i == 0 ? x : x + 1, ey + 2, a.who == Who::sofa ? HC_IRIS : HC_IRIS_IGOR);
                if (i == 0) {
                    f.put(x - 1, ey - 2, HC_INK);
                    f.rect(x, ey - 1, x + 1, ey - 1, HC_INK);
                } else {
                    f.put(x + 2, ey - 2, HC_INK);
                    f.rect(x, ey - 1, x + 1, ey - 1, HC_INK);
                }
                break;
            case Eyes::star:
                f.rect(x, ey, x + 1, ey + 2, HC_INK);
                f.rect(x, ey + 2, x + 1, ey + 2, a.who == Who::sofa ? HC_IRIS : HC_IRIS_IGOR);
                f.put(x, ey, HC_WHITE);
                f.put(x + 1, ey + 1, HC_WHITE);
                if ((t / 300) % 2 == static_cast<uint32_t>(i)) f.put(i == 0 ? x - 2 : x + 3, ey - 1, HC_STAR);
                break;
            case Eyes::dizzy:
                f.put(x - 1, ey, HC_INK);
                f.put(x + 2, ey, HC_INK);
                f.rect(x, ey + 1, x + 1, ey + 1, HC_INK);
                f.put(x - 1, ey + 2, HC_INK);
                f.put(x + 2, ey + 2, HC_INK);
                break;
            case Eyes::teary:
                f.rect(x, ey, x + 1, ey + 2, HC_INK);
                f.rect(x, ey + 2, x + 1, ey + 2, HC_WATER);
                f.put(x, ey, HC_WHITE);
                f.put(i == 0 ? x - 1 : x + 2, ey - 2, HC_INK);
                if (i == 0) f.put(x - 1, ey + 3 + static_cast<int>((t / 180) % 4), HC_WATER);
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
        case Mouth::cat:
            f.put(mx - 2, my, HC_INK);
            f.put(mx - 1, my + 1, HC_INK);
            f.rect(mx, my, mx + 1, my, HC_INK);
            f.put(mx + 2, my + 1, HC_INK);
            f.put(mx + 3, my, HC_INK);
            break;
        case Mouth::wobble:
            f.put(mx - 1, my + 1, HC_INK);
            f.rect(mx, my, mx + 1, my, HC_INK);
            f.put(mx + 2, my + 1, HC_INK);
            break;
        case Mouth::kiss:
            f.rect(mx, my, mx + 1, my + 1, HC_LIP);
            f.put(mx + 2, my, HC_INK);
            f.put(mx + 2, my + 1, HC_INK);
            break;
        case Mouth::yawn:
            f.rect(mx - 1, my - 1, mx + 2, my + 2, HC_INK);
            f.rect(mx, my, mx + 1, my + 1, HC_MOUTH);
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
        case Eyes::heart:
            f.rect(ex, ey + 1, ex + 1, ey + 1, HC_EMOTE_HEART);
            f.put(ex, ey, HC_EMOTE_HEART);
            f.put(ex + 1, ey, HC_EMOTE_HEART);
            f.put(p.flip ? ex + 1 : ex, ey + 2, HC_EMOTE_HEART);
            break;
        case Eyes::dizzy:
            f.put(ex - 1, ey, HC_INK);
            f.put(ex + 1, ey, HC_INK);
            f.put(ex, ey + 1, HC_INK);
            f.put(ex - 1, ey + 2, HC_INK);
            f.put(ex + 1, ey + 2, HC_INK);
            break;
        case Eyes::angry:
            f.rect(ex, ey + 1, ex + 1, ey + 2, HC_INK);
            f.rect(ex - 1, ey - 1, ex + 2, ey - 1, HC_INK);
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
        case Mouth::cat:
            f.put(mx, hy + 15, HC_INK);
            f.put(p.px(7), hy + 16, HC_INK);
            break;
        case Mouth::yawn:
            f.rect(mx - 1, hy + 14, mx, hy + 17, HC_INK);
            f.put(p.flip ? mx : mx - 1, hy + 15, HC_MOUTH);
            f.put(p.flip ? mx : mx - 1, hy + 16, HC_MOUTH);
            break;
        case Mouth::kiss:
            f.put(mx, hy + 15, HC_LIP);
            f.put(mx, hy + 16, HC_LIP);
            f.put(p.px(9), hy + 15, HC_INK);
            break;
        default:
            f.put(mx, hy + 16, HC_INK);
            f.put(p.px(7), hy + 16, HC_INK);
            break;
    }
}

void draw_item(Frame &f, Item item, int hx, int hy) {
    if (item == Item::towel || item == Item::folded_blanket) {
        f.rect(hx - 3, hy - 3, hx + 3, hy + 1, HC_INK);
        const bool blanket = item == Item::folded_blanket;
        f.rect(hx - 2, hy - 2, hx + 2, hy, blanket ? HC_BLANKET : HC_CREAM);
        f.line(hx - 2, hy, hx + 2, hy, 0, blanket ? HC_BLANKET_L : HC_DENIM);
        return;
    }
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
        case Item::toast_half: return HS_TOAST_HALF;
        case Item::pizza: return HS_PIZZA;
        case Item::phone: return HS_PHONE;
        case Item::gift: return HS_GIFT_BOX;
        case Item::flowers: return HS_FLOWERS;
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
        case Pose::sit_read:
        case Pose::sit_doze: return a.y - 26 - a.lift;
        case Pose::sit_floor: return a.y - 29 - a.lift;
        case Pose::bow: return a.y - 29 - a.lift;
        default: return a.y - 32 - a.lift;
    }
}

bool pose_seated(Pose pose) {
    return pose == Pose::sit || pose == Pose::sit_side || pose == Pose::sit_lean || pose == Pose::sit_eat ||
           pose == Pose::sit_type || pose == Pose::sit_read || pose == Pose::sit_doze || pose == Pose::sit_floor;
}

namespace {

// A pose's own face when the caller left the everyday one (open eyes, a smile).
ActorDraw with_pose_face(const ActorDraw &in) {
    ActorDraw a = in;
    if (a.eyes != Eyes::open || a.mouth != Mouth::smile) return a;
    const bool alt = a.frame & 1;
    switch (a.pose) {
        case Pose::yawn: a.eyes = Eyes::closed; a.mouth = Mouth::yawn; break;
        case Pose::laugh: a.eyes = Eyes::happy; a.mouth = alt ? Mouth::grin : Mouth::open; break;
        case Pose::sit_doze: a.eyes = Eyes::closed; a.mouth = (a.frame % 4) == 3 ? Mouth::o : Mouth::flat; break;
        case Pose::bow: a.eyes = Eyes::closed; break;
        case Pose::heart_hands: a.eyes = Eyes::happy; a.mouth = Mouth::cat; a.blush = true; break;
        case Pose::blow_kiss: a.eyes = alt ? Eyes::wink : Eyes::closed; a.mouth = Mouth::kiss; a.blush = true; break;
        case Pose::cross_arms: a.eyes = Eyes::angry; a.mouth = Mouth::pout; break;
        case Pose::think: a.eyes = (a.frame / 3) % 2 ? Eyes::side_left : Eyes::side_right; a.mouth = Mouth::flat; break;
        case Pose::facepalm: a.eyes = Eyes::closed; a.mouth = Mouth::wobble; break;
        case Pose::tickle: a.eyes = Eyes::happy; a.mouth = Mouth::grin; break;
        case Pose::jump:
        case Pose::high_five:
        case Pose::clap: a.eyes = Eyes::happy; a.mouth = Mouth::open; break;
        case Pose::scratch: a.eyes = Eyes::happy; a.mouth = Mouth::wobble; a.blush = true; break;
        case Pose::phone_call: a.mouth = (a.frame % 3) ? Mouth::open : Mouth::smile; break;
        case Pose::pillow_swing: a.eyes = Eyes::happy; a.mouth = Mouth::grin; break;
        default: break;
    }
    return a;
}

}  // namespace

void draw_actor(Frame &f, const ActorDraw &in, uint32_t t) {
    const ActorDraw a = with_pose_face(in);
    const Look &look = looks[static_cast<int>(a.who)];
    const bool blink = blinking(a.who, t + (a.who == Who::igor ? 1700 : 0));
    const bool sofa = a.who == Who::sofa;
    const auto *top = shop_active(sofa ? sofa_top : igor_top);
    const auto *bottom = shop_active(sofa ? sofa_bottom : igor_bottom);
    const auto *pajama = shop_active(sofa ? sofa_sleepwear : igor_sleepwear);
    const auto *accessory = shop_active(sofa ? sofa_accessory : igor_accessory);
    const bool dress = !a.pyjamas && !a.fit_bottom && top && top->cut == Cut::dress;
    const bool tee = !a.pyjamas && top && top->cut == Cut::tee;
    const bool skirt = !a.pyjamas && !dress && bottom && bottom->cut == Cut::skirt;
    const bool shorts = !a.pyjamas && !dress && bottom && bottom->cut == Cut::shorts;
    const uint8_t sleeve = a.pyjamas ? look.sleeve_pj : look.sleeve;
    const uint8_t pants = a.pyjamas && pajama ? look.sleeve_pj : look.pants;
    const uint8_t pants_d = a.pyjamas && pajama ? home_shade[pants] : look.pants_d;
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
    const bool floor = a.pose == Pose::sit_floor;
    const bool seated = pose_seated(a.pose) && !floor;
    const bool side_seat = a.pose == Pose::sit_side || a.pose == Pose::sit_eat;
    int bob = a.lift;
    if (a.pose == Pose::walk && (a.frame & 1)) bob += 1;
    if (a.pose == Pose::stretch) bob += 1;
    if (a.pose == Pose::laugh && (a.frame & 1)) bob += 1;
    if (a.pose == Pose::jump) {
        static const int8_t arc[6] = {0, 3, 5, 6, 5, 3};
        bob += arc[a.frame % 6];
    }
    if (a.pose == Pose::clap && (a.frame % 4) == 1) bob += 1;
    const int y = a.y - bob;
    const int x = a.x;
    // Body anchor: the hem of the torso.
    const int hem = seated ? y : floor ? y - 3 : y - 6;
    const int torso_y = hem - 10;
    int head_y = torso_y - 16 - breath;
    if (a.pose == Pose::sit_lean) head_y += 2;
    if (a.pose == Pose::sit_doze) head_y += 1 + ((a.frame % 4) == 3 ? 0 : 1);
    if (a.pose == Pose::bow) head_y += 3;
    if (a.pose == Pose::laugh && (a.frame & 1)) head_y -= 1;
    // Sofa's loose hair follows the steps.
    const int sway = sofa && a.pose == Pose::walk ? ((a.frame >> 1) & 1) : 0;

    if (a.shadow && !seated) f.shadow(a.x, a.y, a.pose == Pose::jump ? 7 - bob / 3 : 7);
    auto hat = [&] {
        if (a.hat == 3 && a.face == Face::front) {
            f.rect(x + 4, head_y + 14, x + 5, head_y + 14, HC_TOAST);
            f.put(x + 4, head_y + 15, HC_BROWN);
        }
        if (a.hat == 1) f.blit(HS_PANCAKE_HEAD, x - 3, head_y - 1);
        if (a.hat == 2 && a.face != Face::back) f.blit(HS_FOAM, (a.face == Face::right ? x + 3 : a.face == Face::left ? x - 7 : x - 2), head_y + 13);
    };

    Placer p{f, x, 0, flip};

    auto lower_leg = [&](int x0, int y0, int x1, int y1, uint8_t color) {
        leg(f, x0, y0, x1, y1, dress || skirt || shorts ? HC_SKIN : color);
        if (shorts && y1 - y0 >= 2) f.rect(x0, y0, x1, y0 + (y1 - y0) / 2, color);
    };
    // Legs.
    if (floor) {
        // Cross-legged: the knees out to the sides, the feet tucked in.
        lower_leg(x - 7, y - 3, x + 6, y - 1, pants);
        if (!dress && !skirt) f.rect(x - 1, y - 2, x, y - 1, pants_d);
        shoe(f, x - 4, y, 3);
        shoe(f, x + 1, y, 3);
    } else if (!seated) {
        if (side) {
            static const int8_t stride[4] = {0, 2, 0, -2};
            const int s = a.pose == Pose::walk ? stride[a.frame & 3] : 0;
            const int back = p.px(-1 - s), front = p.px(-1 + s);
            lower_leg(back - 1, y - 6, back + 1, y - 1, pants_d);
            shoe(f, flip ? back - 2 : back - 1, y, 4);
            lower_leg(front - 1, y - 6, front + 1, y - 1, pants);
            shoe(f, flip ? front - 2 : front - 1, y, 4);
        } else {
            const bool stepping = a.pose == Pose::dance || a.pose == Pose::walk;
            const int phase = a.pose == Pose::walk ? (a.frame >> 1) & 1 : a.frame & 1;
            const int lift_l = stepping && phase ? 1 : 0;
            const int lift_r = stepping && !phase ? 1 : 0;
            lower_leg(x - 4, y - 6 - lift_l, x - 2, y - 1 - lift_l, pants);
            lower_leg(x + 1, y - 6 - lift_r, x + 3, y - 1 - lift_r, pants);
            shoe(f, x - 5, y - lift_l, 4);
            shoe(f, x + 1, y - lift_r, 4);
        }
    } else if (side_seat) {
        const int hip = p.px(-1), knee = p.px(6);
        leg(f, hip < knee ? hip : knee, y - 3, hip < knee ? knee : hip, y, dress || skirt ? HC_SKIN : pants);
        const int shin = p.px(5);
        lower_leg(shin - 1, y, shin + 1, y + 5, pants);
        shoe(f, flip ? shin - 3 : shin - 1, y + 7, 4);
    } else {
        lower_leg(x - 4, y, x - 2, y + 3, pants);
        lower_leg(x + 1, y, x + 3, y + 3, pants);
        shoe(f, x - 5, y + 5, 4);
        shoe(f, x + 1, y + 5, 4);
    }

    if (dress || skirt)
        skirt_layer(f, x, hem, side, seated, dress ? sleeve : pants, dress ? top->accent : bottom->accent);

    auto torso = [&] {
        if (tee || dress) short_top(f, x, torso_y, side, a.face == Face::back, sleeve, top->accent, dress);
        else if (side) p.sprite(a.pyjamas ? look.pj_side : look.torso_side, -7, torso_y);
        else f.blit(a.pyjamas ? look.pj_front : a.face == Face::back ? look.torso_back : look.torso_front,
                    x - 8, torso_y);
        if (a.pyjamas && pajama && a.face != Face::back)
            f.put(side ? p.px(3) : x + 3, torso_y + 5, pajama->accent);
    };
    auto dress_details = [&] {
        if (accessory && (!a.pyjamas || accessory->cut == Cut::bow))
            accessory_layer(f, p, a, head_y, torso_y, *accessory);
    };
    const int sh_y = torso_y + 2;
    if (side) {
        ArmPose near, far;
        side_arms(a.pose, a.frame, near, far);
        // Far arm behind the body.
        const int fsx = p.px(1);
        arm(f, fsx, sh_y, p.px(1 + far.ex), sh_y + far.ey, p.px(1 + far.hx), sh_y + far.hy, sleeve, true, tee || dress);
        if (sofa) p.sprite(HS_SOFA_HAIR_SIDE, -12 + a.braid_lag - sway, head_y + 13 + sway);
        torso();
        p.sprite(look.head_side, -10, head_y);
        face_side(f, p, head_y, a, blink);
        dress_details();
        const int nsx = p.px(0);
        arm(f, nsx, sh_y, p.px(near.ex), sh_y + near.ey, p.px(near.hx), sh_y + near.hy, sleeve, false, tee || dress);
        if (a.item != Item::none) draw_item(f, a.item, p.px(near.hx), sh_y + near.hy);
        hat();
        return;
    }

    if (a.face == Face::back) {
        ArmPose l, r;
        front_arms(a.pose, a.frame, l, r);
        torso();
        arm(f, x - 6, sh_y, x - 6 + l.ex, sh_y + l.ey, x - 6 + l.hx, sh_y + l.hy, sleeve, false, tee || dress);
        arm(f, x + 5, sh_y, x + 5 + r.ex, sh_y + r.ey, x + 5 + r.hx, sh_y + r.hy, sleeve, false, tee || dress);
        f.blit(look.head_back, x - 11, head_y);
        if (sofa) f.blit(HS_SOFA_HAIR_BACK, x - 9 + a.braid_lag, head_y + 15);
        dress_details();
        hat();
        return;
    }

    ArmPose l, r;
    front_arms(a.pose, a.frame, l, r);
    if (sofa) f.blit(HS_SOFA_HAIR_FRONT, x - 11 + a.braid_lag, head_y + 13 + sway);
    torso();
    const int hx = x - 11;  // Keep the head, hair and neck aligned while seated.
    f.blit(look.head_front, hx, head_y);
    face_front(f, hx, head_y, a, blink, t);
    dress_details();
    arm(f, x - 6, sh_y, x - 6 + l.ex, sh_y + l.ey, x - 6 + l.hx, sh_y + l.hy, sleeve, false, tee || dress);
    arm(f, x + 5, sh_y, x + 5 + r.ex, sh_y + r.ey, x + 5 + r.hx, sh_y + r.hy, sleeve, false, tee || dress);
    if (a.item != Item::none) {
        if (a.pose == Pose::hold || a.pose == Pose::type || a.pose == Pose::sit_read || a.pose == Pose::sit_type)
            draw_item(f, a.item, x, sh_y + 6);
        else draw_item(f, a.item, x + 5 + r.hx, sh_y + r.hy);
    }
    hat();
}

}  // namespace home
