#include "pet.h"

#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "bibi_fonts.h"
#include "icons.h"
#include "genes.h"
#include "pet_art.h"

namespace {

// ------------------------------------------------------------ geometry
// Head-local coordinates are those of the painted adult head (193 x 166 at
// scale 0.9). Smaller forms scale them by k: Pen does it for the face, and
// layout() for the layers.
constexpr float design_scale = 0.9f;
constexpr int screen_side = 466;
constexpr int ground_y = 352;  // where the paws stand, the same for every size
constexpr float eye_x = 36, eye_y = 77;
constexpr float mouth_y = 116;
constexpr float nose_y = 106;
constexpr float tilt_pivot_x = 96, tilt_pivot_y = 140;

// Pixel geometry of the current form, set by layout().
float k = 1;
int head_x0 = 233 - 96, head_y0 = 82, head_w = 193, head_h = 166;
int ear_left_x = -7, ear_right_x = 121, ear_y = -27, ear_pivot_x = 36, ear_pivot_y = 84, ear_w = 72;
int body_x = head_x0 + 8, body_y = head_y0 + 135, body_pivot_x = 88, body_pivot_y = 135;
int tail_x = head_x0 + 148, tail_y = head_y0 + 169, tail_pivot_x = 14, tail_pivot_y = 85;
int pivot_x = 96, pivot_y = 140;  // head tilt pivot
// The head group is larger than the head so tilted and flopping ears are not
// clipped; children sit at (group_pad_x, group_pad_y).
int group_pad_x = 44, group_pad_y = 52;
// The effects layer covers the head with room above and to the sides.
int fx_x, fx_y, fx_w, fx_h;

constexpr uint32_t eye_dark = 0x2A1C24;
constexpr uint32_t eye_deep = 0x120A10;
constexpr uint32_t line_dark = 0x4A2E34;
constexpr uint32_t brow_color = 0x7A4630;
constexpr uint32_t mouth_dark = 0x5C1F31;
constexpr uint32_t tongue_pink = 0xF27D90;
constexpr uint32_t tongue_shade = 0xD45A72;
constexpr uint32_t blush_pink = 0xFF8EA4;
constexpr uint32_t heart_red = 0xFF4F7E;
constexpr uint32_t star_yellow = 0xFFD45C;

enum class Eyes : uint8_t { normal, big, round, happy, closed, squeeze, heart, spiral, half, sparkle };
enum class Brows : uint8_t { none, raised, angry, sad };
enum class Mouth : uint8_t { w, smile, big_smile, o, flat, frown, wobbly, pant, small, chew };
enum class Fx : uint8_t { none, hearts, sparkles, stars, question, anger, sweat, bubbles, heal };

struct Style {
    Eyes eyes;
    Brows brows;
    Mouth mouth;
    int8_t ear_left, ear_right;  // degrees, positive turns the ear outward and down
    uint8_t blush;               // 0..255
    uint8_t tail_amp;            // degrees
    uint16_t tail_period;        // ms per wag, 0 = still
    int8_t tilt;                 // head tilt in degrees
    uint8_t hop;                 // px, repeated hops while the mood lasts
    Fx fx;
};

constexpr Style styles[] = {
    /* idle      */ {Eyes::normal, Brows::none, Mouth::w, 10, 10, 0, 12, 1500, 0, 0, Fx::none},
    /* happy     */ {Eyes::happy, Brows::none, Mouth::smile, 22, 22, 160, 26, 340, 0, 0, Fx::none},
    /* excited   */ {Eyes::sparkle, Brows::raised, Mouth::big_smile, 0, 0, 110, 32, 240, 0, 14, Fx::sparkles},
    /* love      */ {Eyes::heart, Brows::none, Mouth::smile, 18, 18, 200, 20, 480, 4, 0, Fx::hearts},
    /* sleepy    */ {Eyes::half, Brows::none, Mouth::w, 26, 26, 0, 0, 0, 0, 0, Fx::none},
    /* surprised */ {Eyes::round, Brows::raised, Mouth::o, -8, -8, 0, 8, 700, 0, 0, Fx::none},
    /* dizzy     */ {Eyes::spiral, Brows::none, Mouth::wobbly, 22, 22, 70, 0, 0, 0, 0, Fx::stars},
    /* grumpy    */ {Eyes::half, Brows::angry, Mouth::frown, 32, 32, 0, 0, 0, 0, 0, Fx::anger},
    /* curious   */ {Eyes::big, Brows::raised, Mouth::small, -6, 26, 0, 8, 900, 11, 0, Fx::question},
    /* sad       */ {Eyes::big, Brows::sad, Mouth::frown, 36, 36, 0, 0, 0, -5, 0, Fx::none},
    /* hot       */ {Eyes::half, Brows::none, Mouth::pant, 24, 24, 80, 6, 800, 0, 0, Fx::sweat},
    /* cold      */ {Eyes::squeeze, Brows::sad, Mouth::flat, 28, 28, 40, 0, 0, 0, 0, Fx::none},
    /* boop      */ {Eyes::squeeze, Brows::none, Mouth::w, 18, 18, 130, 18, 380, 0, 0, Fx::none},
    /* hungry    */ {Eyes::big, Brows::sad, Mouth::small, 30, 30, 0, 6, 1200, -4, 0, Fx::none},
    /* sick      */ {Eyes::half, Brows::sad, Mouth::flat, 38, 38, 0, 0, 0, -3, 0, Fx::none},
    /* eating    */ {Eyes::happy, Brows::none, Mouth::chew, 20, 20, 90, 24, 420, 0, 0, Fx::none},
    /* refuse    */ {Eyes::squeeze, Brows::angry, Mouth::flat, 26, 26, 0, 0, 0, 0, 0, Fx::none},
    /* bath      */ {Eyes::squeeze, Brows::none, Mouth::o, 40, 40, 60, 0, 0, 0, 0, Fx::bubbles},
    /* playing   */ {Eyes::sparkle, Brows::raised, Mouth::big_smile, 0, 0, 110, 32, 240, 0, 10, Fx::none},
    /* healed    */ {Eyes::happy, Brows::none, Mouth::smile, 16, 16, 140, 22, 420, 0, 0, Fx::heal},
    /* naughty   */ {Eyes::half, Brows::angry, Mouth::wobbly, -4, 30, 0, 30, 260, 8, 0, Fx::none},
};
static_assert(sizeof(styles) / sizeof(styles[0]) == static_cast<int>(PetMood::naughty) + 1,
              "one style per mood");

struct Spring {
    float x = 0, v = 0;
    void step(float target, float stiffness, float damping, float dt) {
        v += ((target - x) * stiffness - v * damping) * dt;
        x += v * dt;
    }
};

struct Particle {
    float x, y, vx, vy;
    float age, life, size, spin;
    uint8_t kind;  // 0 heart, 1 sparkle, 2 z, 3 bubble, 4 green plus
};

// Props sit in front of the body, in a layer of their own along the bottom.
constexpr int prop_x = 20, prop_y = 268, prop_w = 426, prop_h = 160;
constexpr int bowl_cx = 233, bowl_rim_y = 350;
// The thought bubble stays in one place on the screen (it does not follow the
// head), so it only redraws when its icon changes.
int want_cx = 350, want_cy = 96;
constexpr int want_w = 86, want_h = 70;
constexpr int egg_w = 200, egg_h = 250;

lv_obj_t *root;
lv_obj_t *tail_image;
lv_obj_t *body_image;
lv_obj_t *head_group;
lv_obj_t *ear_images[2];
lv_obj_t *head_image;
lv_obj_t *face;
lv_obj_t *fx;
lv_obj_t *prop_layer;
lv_obj_t *want_layer;
lv_obj_t *egg_layer;
PetProp prop = PetProp::none;
uint32_t prop_started, prop_duration;
int want_icon = -1;
int dirt_level;
PetAge pet_age = PetAge::grown;
int poop_count;
int worn = -1;  // shop::Item order: bow, party hat, glasses, crown start at 4
bool egg_mode;
int egg_cracks;
Spring egg_wobble;
int shown_egg_x;

PetMood base_mood = PetMood::idle;
PetMood shown_mood = PetMood::idle;
PetMood temporary_mood = PetMood::idle;
uint32_t temporary_until;
bool temporary_active;
uint32_t mood_started;

Spring head_dx, head_dy, tilt, ears[2], hop;
float tail_phase, tail_amp, tail_period = 1500, blush;
float look_x, look_y, look_target_x, look_target_y;
bool touch_look;
float lean_x, lean_y;
float wobble;  // 0..1, decays after a shake
float blink;   // 0 open .. 1 closed
uint32_t next_blink, blink_started;
bool double_blink;
uint32_t next_glance, next_twitch, next_hop;
uint32_t last_update;
float clock_s;
int sleep_level;
Particle particles[14];
float spawn_timer;
int head_screen_x = head_x0, head_screen_y = head_y0;
int shown_tilt = 0, shown_ears[2] = {0, 0}, shown_tail = 0, shown_hop = 0;
int shown_head_x = 0, shown_head_y = 0;
unsigned shown_frame;
uint32_t shown_face = ~0u;

// Rounds value but keeps the shown integer until value moves more than band
// away from it, so a spring that wobbles around x.5 does not flicker.
int steady(float value, int shown, float band) {
    return std::fabs(value - shown) > band ? static_cast<int>(std::lround(value)) : shown;
}
bool visible = true;

const Style &style() { return styles[static_cast<int>(shown_mood)]; }

float frand(float low, float high) { return low + (high - low) * (std::rand() % 10000) / 9999.0f; }

// --------------------------------------------------------------- drawing

struct Pen {
    lv_layer_t *layer;
    float ox, oy;      // screen position of the head origin
    float cos_t, sin_t;  // head tilt
    float scale = 1;   // head-local units to pixels (k for the puppy, 1 for screen drawing)

    // Head-local point to screen, following the tilt.
    lv_point_precise_t at(float x, float y) const {
        const float dx = (x - tilt_pivot_x) * scale, dy = (y - tilt_pivot_y) * scale;
        return {static_cast<lv_value_precise_t>(ox + tilt_pivot_x * scale + dx * cos_t - dy * sin_t),
                static_cast<lv_value_precise_t>(oy + tilt_pivot_y * scale + dx * sin_t + dy * cos_t)};
    }

    void ellipse(float cx, float cy, float w, float h, uint32_t color, lv_opa_t opa = LV_OPA_COVER,
                 uint32_t gradient_to = 0xFFFFFFFF) const {
        const auto c = at(cx, cy);
        w *= scale;
        h *= scale;
        lv_draw_rect_dsc_t rect;
        lv_draw_rect_dsc_init(&rect);
        rect.bg_color = lv_color_hex(color);
        rect.bg_opa = opa;
        rect.radius = LV_RADIUS_CIRCLE;
        if (gradient_to != 0xFFFFFFFF) {
            rect.bg_grad.dir = LV_GRAD_DIR_VER;
            rect.bg_grad.stops_count = 2;
            rect.bg_grad.stops[0].color = lv_color_hex(color);
            rect.bg_grad.stops[0].opa = opa;
            rect.bg_grad.stops[0].frac = 0;
            rect.bg_grad.stops[1].color = lv_color_hex(gradient_to);
            rect.bg_grad.stops[1].opa = opa;
            rect.bg_grad.stops[1].frac = 255;
        }
        const lv_area_t area = {static_cast<int32_t>(std::lround(c.x - w / 2)),
                                static_cast<int32_t>(std::lround(c.y - h / 2)),
                                static_cast<int32_t>(std::lround(c.x + w / 2)) - 1,
                                static_cast<int32_t>(std::lround(c.y + h / 2)) - 1};
        lv_draw_rect(layer, &rect, &area);
    }

    void arc(float cx, float cy, float radius, float width, float from, float to, uint32_t color,
             lv_opa_t opa = LV_OPA_COVER, bool rounded = true) const {
        const auto c = at(cx, cy);
        const float turn = std::atan2(sin_t, cos_t) * 57.2958f;
        lv_draw_arc_dsc_t dsc;
        lv_draw_arc_dsc_init(&dsc);
        dsc.center = {static_cast<int32_t>(std::lround(c.x)), static_cast<int32_t>(std::lround(c.y))};
        dsc.radius = static_cast<uint16_t>(std::lround(radius * scale));
        dsc.width = static_cast<uint16_t>(std::fmax(1.0f, std::lround(width * scale)));
        dsc.start_angle = std::fmod(from + turn + 720.0f, 360.0f);
        dsc.end_angle = std::fmod(to + turn + 720.0f, 360.0f);
        dsc.rounded = rounded;
        dsc.color = lv_color_hex(color);
        dsc.opa = opa;
        lv_draw_arc(layer, &dsc);
    }

    void line(float x1, float y1, float x2, float y2, float width, uint32_t color,
              lv_opa_t opa = LV_OPA_COVER) const {
        lv_draw_line_dsc_t dsc;
        lv_draw_line_dsc_init(&dsc);
        dsc.p1 = at(x1, y1);
        dsc.p2 = at(x2, y2);
        dsc.width = static_cast<int32_t>(std::fmax(1.0f, std::lround(width * scale)));
        dsc.round_start = 1;
        dsc.round_end = 1;
        dsc.color = lv_color_hex(color);
        dsc.opa = opa;
        lv_draw_line(layer, &dsc);
    }

    void triangle(float x1, float y1, float x2, float y2, float x3, float y3, uint32_t color,
                  lv_opa_t opa = LV_OPA_COVER) const {
        lv_draw_triangle_dsc_t dsc;
        lv_draw_triangle_dsc_init(&dsc);
        dsc.p[0] = at(x1, y1);
        dsc.p[1] = at(x2, y2);
        dsc.p[2] = at(x3, y3);
        dsc.color = lv_color_hex(color);
        dsc.opa = opa;
        lv_draw_triangle(layer, &dsc);
    }

    void heart(float cx, float cy, float size, uint32_t color, lv_opa_t opa = LV_OPA_COVER) const {
        const float r = size * 0.3f;
        ellipse(cx - size * 0.26f, cy - size * 0.1f, r * 2, r * 2, color, opa);
        ellipse(cx + size * 0.26f, cy - size * 0.1f, r * 2, r * 2, color, opa);
        triangle(cx - size * 0.55f, cy - size * 0.02f, cx + size * 0.55f, cy - size * 0.02f,
                 cx, cy + size * 0.55f, color, opa);
    }

    void sparkle(float cx, float cy, float size, uint32_t color, lv_opa_t opa = LV_OPA_COVER) const {
        const float t = size * 0.22f;
        triangle(cx - t, cy, cx + t, cy, cx, cy - size, color, opa);
        triangle(cx - t, cy, cx + t, cy, cx, cy + size, color, opa);
        triangle(cx, cy - t, cx, cy + t, cx - size, cy, color, opa);
        triangle(cx, cy - t, cx, cy + t, cx + size, cy, color, opa);
    }

    void star(float cx, float cy, float radius, float spin, uint32_t color, lv_opa_t opa = LV_OPA_COVER) const {
        float px[10], py[10];
        for (int i = 0; i < 10; ++i) {
            const float angle = spin + i * 0.6283185f - 1.5707963f;
            const float r = i % 2 ? radius * 0.45f : radius;
            px[i] = cx + std::cos(angle) * r;
            py[i] = cy + std::sin(angle) * r;
        }
        for (int i = 0; i < 10; ++i)
            triangle(cx, cy, px[i], py[i], px[(i + 1) % 10], py[(i + 1) % 10], color, opa);
    }
};

uint32_t eye_color_for(float cx);

void draw_pill_eye(const Pen &pen, float cx, float cy, float w, float h, float gx, float gy, bool shine) {
    const uint32_t color = eye_color_for(cx);
    // Coloured eyes get a dark pupil-like bottom; brown ones stay as they were.
    pen.ellipse(cx, cy, w, h, color, LV_OPA_COVER, color == eye_dark ? eye_deep : 0x120A10);
    if (!shine || h < 10) return;
    const float scale = w / 24.0f;
    pen.ellipse(cx - 4.5f * scale + gx * 0.4f, cy - h * 0.2f + gy * 0.3f, 9 * scale, 9 * scale, 0xFFFFFF);
    pen.ellipse(cx + 5 * scale + gx * 0.4f, cy + h * 0.2f, 4 * scale, 4 * scale, 0xFFFFFF, LV_OPA_80);
}

void draw_eye(const Pen &pen, int side, Eyes eyes, float sleep) {
    const float cx = 96 + side * eye_x + look_x * 7;
    const float cy = eye_y + look_y * 5;
    const float closed = std::fmax(blink, sleep);
    switch (eyes) {
        case Eyes::happy:
            pen.arc(cx, cy + 8, 13, 5, 205, 335, line_dark);
            return;
        case Eyes::closed:
            pen.arc(cx, cy - 4, 12, 4, 25, 155, line_dark);
            return;
        case Eyes::squeeze: {
            const float s = static_cast<float>(side);
            pen.line(cx - 10 * s, cy - 8, cx + 8 * s, cy, 4.5f, line_dark);
            pen.line(cx + 8 * s, cy, cx - 10 * s, cy + 8, 4.5f, line_dark);
            return;
        }
        case Eyes::heart: {
            const float pulse = 1 + 0.12f * std::sin(clock_s * 9);
            pen.heart(cx, cy, 30 * pulse, heart_red);
            pen.ellipse(cx - 6 * pulse, cy - 6 * pulse, 6, 6, 0xFFFFFF, LV_OPA_80);
            return;
        }
        case Eyes::spiral: {
            const float spin = clock_s * 420 * side;
            for (int i = 0; i < 4; ++i)
                pen.arc(cx, cy, 3.5f + i * 3.4f, 2.6f, spin + i * 95, spin + i * 95 + 250, line_dark);
            return;
        }
        default:
            break;
    }
    float w = 24, h = 32;
    if (eyes == Eyes::big) { w = 28; h = 36; }
    if (eyes == Eyes::round) { w = 30; h = 30; }
    if (pet_age == PetAge::young) { w *= 1.2f; h *= 1.18f; }  // big baby eyes
    if (eyes == Eyes::half) h = 32 * (1 - 0.55f * (1 - closed));
    h *= 1 - closed;
    if (h < 6) {
        pen.arc(cx, cy - 6, 11, 4, 30, 150, line_dark);
        return;
    }
    draw_pill_eye(pen, cx, cy + (eyes == Eyes::half ? 5 : 0), w, h, look_x * 4, look_y * 4, true);
    if (eyes == Eyes::half) pen.line(cx - 13, cy + 5 - h / 2, cx + 13, cy + 5 - h / 2, 3, line_dark, LV_OPA_70);
    if (eyes == Eyes::big && h > 20) pen.ellipse(cx + 2, cy + 9, 6, 6, 0xFFFFFF, LV_OPA_60);
    if (eyes == Eyes::sparkle && h > 20) {
        const float twinkle = 7 + 2 * std::sin(clock_s * 12 + side);
        pen.sparkle(cx - 3, cy - 5, twinkle, 0xFFFFFF);
    }
}

void draw_brows(const Pen &pen, Brows brows) {
    if (pet_age == PetAge::old) {
        // Bushy grey brows and whiskers of an old dog, over any expression.
        for (int side = -1; side <= 1; side += 2) {
            const float cx = 96 + side * eye_x;
            const float lift = brows == Brows::raised ? -5 : brows == Brows::sad ? 3 : 0;
            pen.arc(cx, 64 + lift, 15, 6, 210, 330, 0xE8E2DA, LV_OPA_90);
            for (int i = 0; i < 3; ++i)
                pen.ellipse(96 + side * (30 + i * 7), 128 + i * 3, 3, 3, 0xD8D0C8, LV_OPA_80);
        }
        if (brows != Brows::angry) return;
    }
    for (int side = -1; side <= 1; side += 2) {
        const float cx = 96 + side * eye_x + look_x * 4;
        const float s = static_cast<float>(side);
        switch (brows) {
            case Brows::raised:
                pen.arc(cx, 62, 14, 4, 215, 325, brow_color, LV_OPA_80);
                break;
            // s points outward, so cx - 12 * s is the inner end of the brow.
            case Brows::angry:
                pen.line(cx - 12 * s, 57, cx + 11 * s, 47, 5, brow_color);
                break;
            case Brows::sad:
                pen.line(cx - 12 * s, 47, cx + 11 * s, 56, 5, brow_color, LV_OPA_90);
                break;
            default:
                break;
        }
    }
}

void draw_tongue(const Pen &pen, float x, float y, float w, float h) {
    pen.ellipse(x, y + h / 2, w, h, tongue_pink, LV_OPA_COVER, tongue_shade);
    pen.line(x, y + 3, x, y + h - 5, 2, tongue_shade, LV_OPA_70);
}

void draw_mouth(const Pen &pen, Mouth mouth) {
    const float x = 96;
    const float y = mouth_y;
    switch (mouth) {
        case Mouth::w:
            pen.line(x, y - 4, x, y, 3, line_dark);
            pen.arc(x - 9, y, 9, 3, 10, 170, line_dark);
            pen.arc(x + 9, y, 9, 3, 10, 170, line_dark);
            break;
        case Mouth::small:
            pen.line(x, y - 4, x, y, 3, line_dark);
            pen.arc(x - 6, y, 6, 3, 10, 170, line_dark);
            pen.arc(x + 6, y, 6, 3, 10, 170, line_dark);
            break;
        case Mouth::smile:
        case Mouth::big_smile:
        case Mouth::pant: {
            const float r = mouth == Mouth::big_smile ? 21 : 17;
            pen.arc(x, y - 2, r / 2, r / 2, 0, 180, mouth_dark);
            pen.ellipse(x, y - 2 + r * 0.25f, r, r * 0.5f, mouth_dark);
            const float tongue = mouth == Mouth::pant ? 20 + 5 * std::sin(clock_s * 14) :
                                 mouth == Mouth::big_smile ? 17 : 11;
            draw_tongue(pen, x, y + r * 0.15f, r * 0.72f, tongue);
            pen.arc(x - 9, y - 2, 9, 3, 0, 160, line_dark);
            pen.arc(x + 9, y - 2, 9, 3, 20, 180, line_dark);
            break;
        }
        case Mouth::o: {
            const float open = 1 + 0.1f * std::sin(clock_s * 6);
            pen.ellipse(x, y + 7, 13 * open, 15 * open, mouth_dark);
            pen.ellipse(x, y + 10, 8 * open, 6 * open, tongue_pink, LV_OPA_80);
            break;
        }
        case Mouth::flat:
            pen.line(x - 10, y + 4, x + 10, y + 4, 3, line_dark);
            break;
        case Mouth::chew:
            if (std::sin(clock_s * 15) > 0) {
                pen.ellipse(x, y + 5, 18, 11, mouth_dark);
                pen.ellipse(x, y + 8, 10, 5, tongue_pink, LV_OPA_80);
            } else {
                pen.line(x, y - 4, x, y, 3, line_dark);
                pen.arc(x - 8, y, 8, 3, 10, 170, line_dark);
                pen.arc(x + 8, y, 8, 3, 10, 170, line_dark);
            }
            break;
        case Mouth::frown:
            pen.arc(x, y + 14, 11, 3, 215, 325, line_dark);
            break;
        case Mouth::wobbly: {
            float px = x - 14, py = y + 4;
            for (int i = 1; i <= 6; ++i) {
                const float nx = x - 14 + i * 28 / 6.0f;
                const float ny = y + 4 + 3 * std::sin(i * 1.7f + clock_s * 10);
                pen.line(px, py, nx, ny, 3, line_dark);
                px = nx;
                py = ny;
            }
            draw_tongue(pen, x + 8, y + 5, 10, 14 + 2 * std::sin(clock_s * 8));
            break;
        }
    }
}

// Clothes from the shop, in head-local units (the face layer has room above
// the head for them).
void draw_clothes(const Pen &pen, int item) {
    constexpr int bow = 4, party_hat = 5, glasses = 6, crown = 7, santa_hat = 24;
    auto icon = [&](icons::Icon which, float x, float y, float size) {
        const auto c = pen.at(x, y);
        icons::draw(pen.layer, which, c.x, c.y, size * pen.scale, 0x000000);
    };
    switch (item) {
        case bow: icon(icons::Icon::bow, 34, 14, 52); break;
        case party_hat: icon(icons::Icon::party_hat, 96, -16, 78); break;
        case crown: icon(icons::Icon::crown, 96, -2, 76); break;
        case santa_hat: icon(icons::Icon::santa_hat, 104, -14, 84); break;
        case glasses:
            // Sunglasses over both eyes.
            for (int side = -1; side <= 1; side += 2) {
                pen.ellipse(96 + side * eye_x, eye_y + 2, 52, 40, 0x1C1418, 235);
                pen.ellipse(96 + side * eye_x - 10, eye_y - 6, 12, 7, 0xFFFFFF, LV_OPA_50);
            }
            pen.line(96 - 12, eye_y - 4, 96 + 12, eye_y - 4, 4, 0x1C1418);
            pen.line(96 - eye_x - 24, eye_y - 4, 96 - eye_x - 36, eye_y - 10, 4, 0x1C1418);
            pen.line(96 + eye_x + 24, eye_y - 4, 96 + eye_x + 36, eye_y - 10, 4, 0x1C1418);
            break;
        default: break;
    }
}

void draw_face(lv_event_t *event) {
    lv_area_t area;
    lv_obj_get_coords(face, &area);
    const float angle = tilt.x * 0.0174533f;
    Pen pen{lv_event_get_layer(event), static_cast<float>(area.x1), static_cast<float>(area.y1),
            std::cos(angle), std::sin(angle), k};
    const Style &s = style();
    const float sleep = sleep_level / 1000.0f;
    Eyes eyes = s.eyes;
    if (sleep_level >= 850) eyes = Eyes::closed;
    else if (sleep_level > 0 && eyes == Eyes::normal) eyes = Eyes::half;
    if (blush > 2) {
        const lv_opa_t opa = static_cast<lv_opa_t>(blush * 0.45f);
        for (int side = -1; side <= 1; side += 2) {
            pen.ellipse(96 + side * 63, 113, 34, 22, blush_pink, opa / 2);
            pen.ellipse(96 + side * 63, 113, 24, 14, blush_pink, opa);
        }
    }
    // Mud appears spot by spot as the puppy gets dirtier.
    static constexpr int16_t spots[][5] = {{44, 38, 20, 13, 15}, {150, 48, 16, 12, 30}, {58, 140, 22, 13, 45},
                                           {138, 136, 14, 10, 60}, {22, 98, 12, 16, 72}, {172, 96, 14, 11, 85}};
    for (const auto &spot : spots) {
        if (dirt_level < spot[4]) continue;
        pen.ellipse(spot[0], spot[1], spot[2], spot[3], 0x7A4E33, 150);
        pen.ellipse(spot[0] + spot[2] * 0.35f, spot[1] + 3, spot[2] * 0.5f, spot[3] * 0.6f, 0x5E3A25, 120);
    }
    draw_brows(pen, s.brows);
    draw_eye(pen, -1, eyes, eyes == Eyes::half || eyes == Eyes::normal ? sleep * 0.8f : 0);
    draw_eye(pen, 1, eyes, eyes == Eyes::half || eyes == Eyes::normal ? sleep * 0.8f : 0);
    draw_mouth(pen, sleep_level >= 850 ? Mouth::w : s.mouth);
    if (shown_mood == PetMood::sick) {
        // A thermometer in the corner of the mouth. Drawn with the face, so a
        // sick puppy costs no more redraws than a calm one.
        pen.line(112, 121, 150, 104, 7, 0xE9E4EF);
        pen.line(130, 113, 150, 104, 3, 0xFF6B6B);
        pen.ellipse(112, 121, 11, 11, 0xFF6B6B);
    }
    draw_clothes(pen, worn);
}

void draw_fx(lv_event_t *event) {
    lv_area_t area;
    lv_obj_get_coords(fx, &area);
    // Effects use head-local coordinates without tilt.
    Pen pen{lv_event_get_layer(event), static_cast<float>(head_screen_x), static_cast<float>(head_screen_y), 1, 0, k};
    const Style &s = style();
    for (const auto &p : particles) {
        if (p.life <= 0) continue;
        const float t = p.age / p.life;
        const lv_opa_t opa = static_cast<lv_opa_t>(255 * (t < 0.15f ? t / 0.15f : t > 0.7f ? (1 - t) / 0.3f : 1));
        if (p.kind == 0) pen.heart(p.x, p.y, p.size, heart_red, opa);
        else if (p.kind == 1) pen.sparkle(p.x, p.y, p.size * (1 - std::fabs(t - 0.5f)), 0xFFF3C4, opa);
        else if (p.kind == 3) {
            pen.ellipse(p.x, p.y, p.size, p.size, icons::clean_color, opa / 4);
            pen.arc(p.x, p.y, p.size / 2, 2, 0, 359, 0xDDFBF6, opa);
            pen.ellipse(p.x - p.size * 0.2f, p.y - p.size * 0.2f, p.size * 0.28f, p.size * 0.22f, 0xFFFFFF, opa);
        } else if (p.kind == 4) {
            const float r = p.size / 2;
            pen.line(p.x - r, p.y, p.x + r, p.y, p.size * 0.32f, 0x7DDBA3, opa);
            pen.line(p.x, p.y - r, p.x, p.y + r, p.size * 0.32f, 0x7DDBA3, opa);
        } else {
            lv_draw_label_dsc_t label;
            lv_draw_label_dsc_init(&label);
            label.text = "z";
            label.font = p.size > 22 ? &bibi_font_26 : &bibi_font_20;
            label.color = lv_color_hex(0xCFC4FF);
            label.opa = opa;
            const auto c = pen.at(p.x, p.y);
            const lv_area_t box = {static_cast<int32_t>(c.x), static_cast<int32_t>(c.y),
                                   static_cast<int32_t>(c.x) + 30, static_cast<int32_t>(c.y) + 34};
            lv_draw_label(pen.layer, &label, &box);
        }
    }
    const float bob = std::sin(clock_s * 4) * 4;
    if (prop == PetProp::bone) {
        const float left = 1 - std::fmin(1.0f, (lv_tick_get() - prop_started) / static_cast<float>(prop_duration));
        const auto c = pen.at(96, 128);
        icons::draw(pen.layer, icons::Icon::bone, c.x, c.y, (44 + 40 * left) * k, 0);
    }
    if (s.fx == Fx::stars) {
        for (int i = 0; i < 3; ++i) {
            const float a = clock_s * 3.2f + i * 2.094f;
            pen.star(96 + std::cos(a) * 74, 4 + std::sin(a) * 16, 10, clock_s * 2 + i, star_yellow,
                     std::sin(a) > 0 ? LV_OPA_COVER : LV_OPA_70);
        }
    } else if (s.fx == Fx::question) {
        lv_draw_label_dsc_t label;
        lv_draw_label_dsc_init(&label);
        label.text = "?";
        label.font = &bibi_font_26;
        label.color = lv_color_hex(0xFFF4E8);
        const lv_area_t box = {head_screen_x + 168, static_cast<int32_t>(head_screen_y - 30 + bob),
                               head_screen_x + 200, static_cast<int32_t>(head_screen_y + 6 + bob)};
        lv_draw_label(pen.layer, &label, &box);
    } else if (s.fx == Fx::anger) {
        const float pulse = 1 + 0.15f * std::sin(clock_s * 10);
        const float cx = 168, cy = 6;
        for (int i = 0; i < 4; ++i) {
            const float a = i * 1.5708f + 0.785f;
            const float ix = cx + std::cos(a) * 5 * pulse, iy = cy + std::sin(a) * 5 * pulse;
            const float ox = cx + std::cos(a) * 13 * pulse, oy = cy + std::sin(a) * 13 * pulse;
            pen.line(ix, iy, ox, oy, 4, 0xFF5A5A);
        }
    } else if (s.fx == Fx::bubbles) {
        // A cap of foam on the head.
        static constexpr int16_t foam[][3] = {{60, 12, 34}, {88, 2, 42}, {120, 6, 38}, {146, 18, 28}, {38, 26, 24}};
        for (const auto &f : foam) {
            pen.ellipse(f[0], f[1] + bob * 0.3f, f[2], f[2] * 0.8f, 0xFFFFFF, LV_OPA_90);
            pen.ellipse(f[0] - f[2] * 0.15f, f[1] - f[2] * 0.12f + bob * 0.3f, f[2] * 0.4f, f[2] * 0.3f, 0xE6FBF8);
        }
    } else if (s.fx == Fx::sweat) {
        const float slide = std::fmod(clock_s * 9, 26.0f);
        const float x = 166, y = 26 + slide;
        const lv_opa_t opa = static_cast<lv_opa_t>(255 * (1 - slide / 26));
        pen.triangle(x - 6, y, x + 6, y, x, y - 13, 0x8FD3FF, opa);
        pen.ellipse(x, y + 1, 12, 12, 0x8FD3FF, opa);
        pen.ellipse(x - 2, y, 4, 4, 0xFFFFFF, opa);
    }
}

float prop_progress() {
    if (!prop_duration) return 1;
    return std::fmin(1.0f, (lv_tick_get() - prop_started) / static_cast<float>(prop_duration));
}

void draw_prop(lv_event_t *event) {
    Pen pen{lv_event_get_layer(event), 0, 0, 1, 0};
    // Poops wait next to the puppy until somebody cleans them up.
    static constexpr int16_t spots[4][2] = {{98, 376}, {368, 376}, {146, 406}, {320, 406}};
    for (int i = 0; i < poop_count; ++i)
        icons::draw(pen.layer, icons::Icon::poop, spots[i][0], spots[i][1], 46, 0);
    if (prop == PetProp::bowl) {
        // The bowl matches the puppy's size.
        const float left = 1 - prop_progress(), s = 0.45f + 0.55f * k;
        const float rim = bowl_rim_y + (1 - s) * 30;
        if (left > 0.02f) {
            pen.ellipse(bowl_cx, rim - (2 + 8 * left) * s, (40 + 50 * left) * s, (12 + 24 * left) * s, 0xC9824A);
            if (left > 0.3f) {
                pen.ellipse(bowl_cx - 18 * s, rim - 12 * left * s, 14 * s, 11 * s, 0xE3A266);
                pen.ellipse(bowl_cx + 16 * s, rim - 10 * left * s, 14 * s, 11 * s, 0xA9653A);
                pen.ellipse(bowl_cx, rim - 22 * left * s, 13 * s, 10 * s, 0xDB9658);
            }
        }
        pen.arc(bowl_cx, rim, 54 * s, 54 * s, 0, 180, icons::food_color, LV_OPA_COVER, false);
        pen.ellipse(bowl_cx, rim, 124 * s, 16 * s, 0xFFCF94);
        pen.ellipse(bowl_cx + 22 * s, rim + 22 * s, 18 * s, 10 * s, 0xFFFFFF, LV_OPA_40);
    } else if (prop == PetProp::ball) {
        const float t = (lv_tick_get() - prop_started) / 1000.0f;
        const float x = bowl_cx + std::sin(t * 2.4f) * 128;
        const float lift = std::fabs(std::sin(t * 5.5f)) * 78;
        pen.ellipse(x, 414, 44 - lift * 0.25f, 8, 0x000000, LV_OPA_40);
        pen.ellipse(x, 414, 36 - lift * 0.2f, 6, 0x2A221E);
        icons::draw(pen.layer, icons::Icon::ball, x, 388 - lift, 58, 0);
    }
}

float ball_look() {
    const float t = (lv_tick_get() - prop_started) / 1000.0f;
    return std::sin(t * 2.4f) * 0.9f;
}

void draw_want(lv_event_t *event) {
    if (want_icon < 0) return;
    Pen pen{lv_event_get_layer(event), 0, 0, 1, 0};
    constexpr uint32_t cloud = 0xFFF4EA;
    pen.ellipse(want_cx - 40, want_cy + 36, 10, 10, cloud);
    pen.ellipse(want_cx - 27, want_cy + 26, 15, 15, cloud);
    pen.ellipse(want_cx, want_cy, want_w, want_h, cloud);
    pen.ellipse(want_cx - 22, want_cy - 18, 40, 34, cloud);
    pen.ellipse(want_cx + 22, want_cy - 16, 38, 32, cloud);
    icons::draw(pen.layer, static_cast<icons::Icon>(want_icon), want_cx, want_cy, 48, cloud);
}

void draw_egg(lv_event_t *event) {
    lv_area_t area;
    lv_obj_get_coords(egg_layer, &area);
    Pen pen{lv_event_get_layer(event), static_cast<float>(area.x1), static_cast<float>(area.y1), 1, 0};
    const float cx = egg_w / 2.0f, cy = egg_h / 2.0f - 6;
    pen.ellipse(cx, egg_h - 20, 150, 22, 0x1E1714);
    pen.ellipse(cx, cy, 160, 200, 0xFFF1DD, LV_OPA_COVER, 0xF2D2B0);
    pen.ellipse(cx - 34, cy - 50, 34, 44, 0xFFFFFF, LV_OPA_50);
    static constexpr int16_t spots[][4] = {{-30, -10, 30, 24}, {34, 20, 36, 28}, {-14, 58, 24, 20}, {38, -54, 20, 16}};
    for (const auto &spot : spots)
        pen.ellipse(cx + spot[0], cy + spot[1], spot[2], spot[3], 0xFFB98F);
    // Each crack is a zigzag that starts at the top and runs further down.
    static constexpr int16_t zig[][2] = {{-6, -96}, {6, -76}, {-10, -58}, {8, -40}, {-6, -22},
                                         {12, -6}, {-4, 10}, {14, 26}};
    const int points = egg_cracks <= 0 ? 0 : 2 + egg_cracks + egg_cracks / 2;
    for (int i = 1; i < points && i < 8; ++i)
        pen.line(cx + zig[i - 1][0], cy + zig[i - 1][1], cx + zig[i][0], cy + zig[i][1], 4, 0x8A6A55);
    if (egg_cracks >= 3) {
        pen.line(cx + 8, cy - 40, cx + 34, cy - 50, 3, 0x8A6A55);
        pen.line(cx - 6, cy - 22, cx - 36, cy - 18, 3, 0x8A6A55);
    }
}

// -------------------------------------------------------------- particles

void spawn(uint8_t kind) {
    for (auto &p : particles) {
        if (p.life > 0) continue;
        p.kind = kind;
        p.age = 0;
        if (kind == 0) {
            p = {frand(20, 170), frand(-10, 30), frand(-8, 8), frand(-38, -26), 0, frand(1.6f, 2.2f),
                 frand(12, 18), 0, kind};
        } else if (kind == 1) {
            const float a = frand(0, 6.283f);
            p = {96 + std::cos(a) * frand(95, 120), 70 + std::sin(a) * frand(70, 100), 0, 0, 0,
                 frand(0.5f, 0.8f), frand(10, 16), 0, kind};
        } else if (kind == 3) {
            p = {frand(0, 192), frand(10, 150), frand(-8, 8), frand(-34, -16), 0, frand(1.1f, 1.8f),
                 frand(10, 22), 0, kind};
        } else if (kind == 4) {
            p = {frand(30, 160), frand(50, 110), frand(-5, 5), frand(-34, -24), 0, frand(1.2f, 1.6f),
                 frand(11, 16), 0, kind};
        } else {
            p = {150, 10, 16, -22, 0, 2.4f, frand(18, 26), 0, kind};
        }
        return;
    }
}

void update_particles(float dt) {
    const Style &s = style();
    spawn_timer -= dt;
    if (spawn_timer <= 0) {
        if (s.fx == Fx::hearts) { spawn(0); spawn_timer = 0.45f; }
        else if (s.fx == Fx::sparkles) { spawn(1); spawn_timer = 0.16f; }
        else if (s.fx == Fx::bubbles) { spawn(3); spawn_timer = 0.1f; }
        else if (s.fx == Fx::heal) { spawn(4); spawn_timer = 0.22f; }
        else if (sleep_level >= 900) { spawn(2); spawn_timer = 1.3f; }
        else spawn_timer = 0.2f;
    }
    for (auto &p : particles) {
        if (p.life <= 0) continue;
        p.age += dt;
        if (p.age >= p.life) {
            p.life = 0;
            continue;
        }
        p.x += (p.vx + (p.kind == 0 ? std::sin(p.age * 5 + p.size) * 10 : 0)) * dt;
        p.y += p.vy * dt;
    }
}

bool particles_alive() {
    for (const auto &p : particles)
        if (p.life > 0) return true;
    return false;
}

// ------------------------------------------------------------------ setup

lv_obj_t *plain(lv_obj_t *parent) {
    lv_obj_t *object = lv_obj_create(parent);
    lv_obj_remove_style_all(object);
    lv_obj_set_scrollable(object, false);
    lv_obj_set_clickable(object, false);
    lv_obj_set_overflow_visible(object, true);
    return object;
}

lv_obj_t *picture(lv_obj_t *parent, const lv_image_dsc_t *source, int x, int y, int pivot_x, int pivot_y) {
    lv_obj_t *image = lv_image_create(parent);
    lv_image_set_src(image, source);
    lv_obj_set_pos(image, x, y);
    lv_image_set_pivot(image, pivot_x, pivot_y);
    lv_image_set_antialias(image, true);
    lv_obj_set_clickable(image, false);
    return image;
}

void apply_mood(PetMood mood, uint32_t now) {
    if (mood == shown_mood) return;
    const Eyes before = style().eyes;
    shown_mood = mood;
    mood_started = now;
    // Blink across a change of eye shape so the face never pops.
    if (style().eyes != before) {
        blink_started = now;
        next_blink = now + 2600 + std::rand() % 2000;
    }
    if (mood == PetMood::surprised) hop.v -= 260;
    if (mood == PetMood::curious) look_target_x = 0.7f;
}

// Ear positions follow the tilted head: their pivots turn around the tilt pivot.
void place_ears(float angle) {
    const int pivots[2][2] = {{ear_left_x + ear_pivot_x, ear_y + ear_pivot_y},
                              {ear_right_x + ear_w - ear_pivot_x, ear_y + ear_pivot_y}};
    for (int i = 0; i < 2; ++i) {
        const float dx = pivots[i][0] - pivot_x, dy = pivots[i][1] - pivot_y;
        const float px = pivot_x + dx * std::cos(angle) - dy * std::sin(angle);
        const float py = pivot_y + dx * std::sin(angle) + dy * std::cos(angle);
        lv_obj_set_pos(ear_images[i],
                       group_pad_x + static_cast<int>(std::lround(px)) - (i ? ear_w - ear_pivot_x : ear_pivot_x),
                       group_pad_y + static_cast<int>(std::lround(py)) - ear_pivot_y);
    }
}

// ------------------------------------------------------------------- forms

// LZ4 block decoder (the format lz4.block.compress writes). Returns the
// number of bytes written, or 0 for broken data.
size_t unpack(const uint8_t *src, size_t size, uint8_t *dst, size_t capacity) {
    const uint8_t *in = src, *end = src + size;
    uint8_t *out = dst, *out_end = dst + capacity;
    while (in < end) {
        const unsigned token = *in++;
        size_t literals = token >> 4;
        if (literals == 15) {
            unsigned byte;
            do {
                if (in >= end) return 0;
                byte = *in++;
                literals += byte;
            } while (byte == 255);
        }
        if (literals > static_cast<size_t>(end - in) || literals > static_cast<size_t>(out_end - out)) return 0;
        std::memcpy(out, in, literals);
        out += literals;
        in += literals;
        if (in >= end) break;  // the last sequence has no match
        if (end - in < 2) return 0;
        const size_t offset = in[0] | in[1] << 8;
        in += 2;
        if (!offset || offset > static_cast<size_t>(out - dst)) return 0;
        size_t length = token & 15;
        if (length == 15) {
            unsigned byte;
            do {
                if (in >= end) return 0;
                byte = *in++;
                length += byte;
            } while (byte == 255);
        }
        length += 4;
        if (length > static_cast<size_t>(out_end - out)) return 0;
        const uint8_t *match = out - offset;
        while (length--) *out++ = *match++;  // may overlap, so byte by byte
    }
    return static_cast<size_t>(out - dst);
}

// -------------------------------------------------------------- the look
// The pieces of pet_art.c are painted in grey with colour regions. Here they
// are coloured from the genes, patterned and scaled down for the stage, into
// RGB565A8 images LVGL draws. Two sets: the new look is built into the spare
// one while LVGL still shows the other.

enum Piece { piece_head, piece_ear_left, piece_ear_right, piece_body, piece_tail, piece_count };

struct Built {
    lv_image_dsc_t images[piece_count];
    uint8_t *pixels[piece_count];
    const pet_piece_t *pieces[piece_count];
    float k;  // painted grown-up pixels to screen pixels
    float tail_dx, tail_dy;  // grown-up pixels the tail moves for a long body
};
Built built[2];
int shown_set = -1;
PetLook current_look;
bool have_look;
uint32_t eye_colors[2] = {eye_dark, eye_dark};
uint32_t eye_color_for(float cx) { return eye_colors[cx < 96 ? 0 : 1]; }

// Grown-up size of each species relative to the dog.
constexpr float species_size[genes::species_count] = {1.0f, 0.96f, 0.96f, 0.86f, 1.0f};

struct Rgb { float r, g, b; };

Rgb rgb(uint32_t c) {
    return {static_cast<float>(c >> 16 & 0xFF), static_cast<float>(c >> 8 & 0xFF), static_cast<float>(c & 0xFF)};
}

Rgb hsv(float h, float s, float v) {
    h = std::fmod(h, 360.0f) / 60.0f;
    const int i = static_cast<int>(h);
    const float f = h - i, p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    float r = v, g = t, b = p;
    switch (i) {
        case 1: r = q; g = v; b = p; break;
        case 2: r = p; g = v; b = t; break;
        case 3: r = p; g = q; b = v; break;
        case 4: r = t; g = p; b = v; break;
        case 5: r = v; g = p; b = q; break;
        default: break;
    }
    return {r * 255, g * 255, b * 255};
}

uint32_t hash3(int x, int y, uint32_t seed) {
    uint32_t h = static_cast<uint32_t>(x) * 0x8DA6B343u ^ static_cast<uint32_t>(y) * 0xD8163841u ^ seed * 0xCB1AB31Fu;
    h ^= h >> 13;
    h *= 0x5BD1E995u;
    return h ^ (h >> 15);
}

struct Paint {
    genes::Genes g;
    Rgb base, mark, cream, pink, nose;
    bool rainbow, starry, ghost, shine, shaggy;
    uint32_t seed;
};

bool heart_at(float x, float y, float cx, float cy, float size) {
    const float u = (x - cx) / size, v = -(y - cy) / size + 0.25f;
    const float a = u * u + v * v - 1;
    return a * a * a - u * u * v * v * v <= 0;
}

// Whether a fur pixel of a piece shows the pattern's marking colour.
// x, y: position in the grown-up piece, w, h: its size.
bool marked(const Paint &p, Piece piece, const pet_piece_t &src, float x, float y) {
    using genes::Pattern;
    const float w = src.w, h = src.h;
    const bool head = piece == piece_head, body = piece == piece_body, tail = piece == piece_tail;
    const bool ear = !head && !body && !tail;
    switch (p.g.pattern) {
        case Pattern::spots: {
            constexpr int cell = 22;
            const int cx = static_cast<int>(x) / cell, cy = static_cast<int>(y) / cell;
            const uint32_t r = hash3(cx, cy, p.seed + piece * 7);
            if (r % 3 == 0) return false;
            const float dx = x - (cx * cell + 5 + r % 12), dy = y - (cy * cell + 5 + (r >> 5) % 12);
            const float radius = 5.0f + (r >> 10) % 5;
            return dx * dx + dy * dy < radius * radius;
        }
        case Pattern::socks:
            if (body) return y > h * 0.78f;
            if (tail) return std::hypot(x - src.pivot_x, y - src.pivot_y) > 0.62f * std::fmax(w, h);
            if (ear) return src.front ? y > h * 0.62f : y < h * 0.32f;
            return false;
        case Pattern::mask:
            if (head) return y < h * 0.36f && std::fabs(x - w * 0.5f) > w * 0.05f;
            if (body) return y < h * 0.3f;
            return true;
        case Pattern::saddle: {
            if (!body) return tail;
            const float u = (x - w * 0.5f) / (w * 0.5f), v = (y - h * 0.12f) / (h * 0.36f);
            return u * u + v * v < 1;
        }
        case Pattern::stripes:
            if (head)
                return y < h * 0.32f && std::fabs(x - w * 0.5f) < w * 0.28f &&
                       static_cast<int>((x - w * 0.5f + 400) / 8) % 2 == 0;
            if (body) return std::sin(y * 0.32f + std::sin(x * 0.08f) * 2.2f) > 0.45f && std::fabs(x - w * 0.5f) > w * 0.16f;
            if (tail) return std::sin(std::hypot(x - src.pivot_x, y - src.pivot_y) * 0.42f) > 0.35f;
            return false;
        case Pattern::heart:
            return body && heart_at(x, y, w * 0.5f, h * 0.40f, w * 0.15f);
        default:
            return false;
    }
}

Rgb region_color(const Paint &p, int region, bool mark_here, float global_y, bool star) {
    switch (region) {
        case PET_REGION_CREAM: return mark_here && p.g.pattern == genes::Pattern::heart ? p.mark : p.cream;
        case PET_REGION_PINK: return p.pink;
        case PET_REGION_NOSE: return p.nose;
        case PET_REGION_MARK: return p.mark;
        default:
            if (mark_here) return p.mark;
            if (star) return {255, 250, 220};
            if (p.rainbow) return hsv(30 + (global_y + 140) * 0.9f, 0.42f, 0.98f);
            return p.base;
    }
}

float sample(const uint8_t *plane, int w, int h, float x, float y) {
    x = std::fmin(std::fmax(x, 0.0f), w - 1.0f);
    y = std::fmin(std::fmax(y, 0.0f), h - 1.0f);
    const int x0 = static_cast<int>(x), y0 = static_cast<int>(y);
    const int x1 = x0 + 1 < w ? x0 + 1 : x0, y1 = y0 + 1 < h ? y0 + 1 : y0;
    const float fx = x - x0, fy = y - y0;
    const float top = plane[y0 * w + x0] + (plane[y0 * w + x1] - plane[y0 * w + x0]) * fx;
    const float bottom = plane[y1 * w + x0] + (plane[y1 * w + x1] - plane[y1 * w + x0]) * fx;
    return top + (bottom - top) * fy;
}

uint8_t channel(float base, float tone) {
    const float v = tone < 1 ? base * (0.62f + 0.38f * tone) : base + (255 - base) * (tone - 1) * 0.45f;
    return static_cast<uint8_t>(v < 0 ? 0 : v > 255 ? 255 : v);
}

bool build_piece(const pet_piece_t &src, Piece piece, const Paint &paint, float k, bool mirror, lv_image_dsc_t &image,
                 uint8_t *&pixels) {
    const int w = src.w, h = src.h, n = w * h;
    uint8_t *raw = static_cast<uint8_t *>(std::malloc(src.raw_size));
    if (!raw) return false;
    if (unpack(src.packed, src.packed_size, raw, src.raw_size) != src.raw_size) {
        std::free(raw);
        return false;
    }
    const uint8_t *alpha = raw, *tone = raw + n, *ids = raw + 2 * n, *mix = raw + 3 * n;
    const int ow = LV_MAX(1, static_cast<int>(std::lround(w * k))), oh = LV_MAX(1, static_cast<int>(std::lround(h * k)));
    std::free(pixels);
    pixels = static_cast<uint8_t *>(std::malloc(static_cast<size_t>(ow) * oh * 3));
    if (!pixels) {
        std::free(raw);
        return false;
    }
    auto *color = reinterpret_cast<uint16_t *>(pixels);
    uint8_t *cover = pixels + ow * oh * 2;
    const bool fur_noise = paint.g.coat != genes::Coat::smooth || paint.shaggy;
    for (int oy = 0; oy < oh; ++oy) {
        const float sy = (oy + 0.5f) / k - 0.5f;
        for (int ox = 0; ox < ow; ++ox) {
            const float sx = ((mirror ? ow - 1 - ox : ox) + 0.5f) / k - 0.5f;
            const int nx = LV_CLAMP(0, static_cast<int>(std::lround(sx)), w - 1);
            const int ny = LV_CLAMP(0, static_cast<int>(std::lround(sy)), h - 1);
            const uint8_t regions = ids[ny * w + nx];
            const int under = regions & 15, top = regions >> 4;
            const float a = sample(alpha, w, h, sx, sy) / 255.0f;
            float t = sample(tone, w, h, sx, sy) / 127.5f;
            const float m = sample(mix, w, h, sx, sy) / 255.0f;
            const bool fur = under == PET_REGION_FUR || top == PET_REGION_FUR;
            const bool mark_here = (fur || top == PET_REGION_CREAM) && marked(paint, piece, src, sx, sy);
            const bool star = paint.starry && fur && hash3(nx, ny, piece) % 89 == 0;
            if (fur) {
                // Coat texture on top of the painted grain.
                switch (paint.g.coat) {
                    case genes::Coat::curly: t += 0.16f * std::sin(sx * 0.7f) * std::sin(sy * 0.7f); break;
                    case genes::Coat::fluffy: t += ((hash3(nx, ny / 2, 3) & 255) / 255.0f - 0.5f) * 0.1f; break;
                    default: break;
                }
                if (paint.g.coat == genes::Coat::shaggy || paint.shaggy)
                    t += ((hash3(nx, ny / 5, 9) & 255) / 255.0f - 0.5f) * 0.26f;
                if (paint.shine) t *= 1.06f;
            }
            (void)fur_noise;
            const float global_y = src.y + sy;
            const Rgb below = region_color(paint, under, mark_here, global_y, star);
            const Rgb above = region_color(paint, top, mark_here, global_y, star);
            const float r = below.r + (above.r - below.r) * m, g = below.g + (above.g - below.g) * m,
                        b = below.b + (above.b - below.b) * m;
            const float tt = star ? 1.5f : t;
            const uint8_t cr = channel(r, tt), cg = channel(g, tt), cb = channel(b, tt);
            const int i = oy * ow + ox;
            color[i] = static_cast<uint16_t>((cr >> 3) << 11 | (cg >> 2) << 5 | cb >> 3);
            cover[i] = static_cast<uint8_t>(std::lround(a * (paint.ghost && fur ? 0.62f : 1.0f) * 255));
        }
    }
    std::free(raw);
    std::memset(&image, 0, sizeof(image));
    image.header.magic = LV_IMAGE_HEADER_MAGIC;
    image.header.cf = LV_COLOR_FORMAT_RGB565A8;
    image.header.w = ow;
    image.header.h = oh;
    image.header.stride = ow * 2;
    image.data_size = ow * oh * 3;
    image.data = pixels;
    return true;
}

Paint paint_for(const PetLook &look) {
    Paint p = {};
    p.g = genes::unpack(look.genes);
    if (look.flags & pet_look_cupid) {
        p.g.pattern = genes::Pattern::heart;
        p.g.marking = 13;
    }
    p.rainbow = p.g.base == genes::rainbow;
    p.starry = p.g.base == genes::starry;
    p.ghost = p.g.base == genes::ghost;
    p.base = rgb(genes::color_rgb(p.g.base));
    p.mark = rgb(genes::color_rgb(p.g.marking >= genes::rainbow ? 4 : p.g.marking));
    p.cream = rgb(p.ghost ? 0xF4F8FF : 0xFFF1DE);
    p.pink = rgb(0xF6A09E);
    p.nose = rgb(0x34242C);
    p.shine = look.flags & pet_look_shine;
    p.shaggy = look.flags & pet_look_shaggy;
    p.seed = look.genes;
    return p;
}

bool build_look(const PetLook &look, float size, Built &set) {
    if (!genes::valid(look.genes)) return false;
    const Paint paint = paint_for(look);
    const int species = static_cast<int>(paint.g.species);
    set.k = look.scale_milli / static_cast<float>(PET_ADULT_SCALE_MILLI) * species_size[species] * size;
    set.pieces[piece_head] = &pet_heads[species];
    set.pieces[piece_body] = &pet_bodies[paint.g.long_body ? PET_LONG_BODY : species];
    // Tails are placed for the usual body; a dachshund's is lower and wider.
    const pet_piece_t &usual = pet_bodies[species], &body = *set.pieces[piece_body];
    set.tail_dx = (static_cast<float>(body.w) - usual.w) / 2;
    set.tail_dy = static_cast<float>(body.y + body.h) - (usual.y + usual.h);
    set.pieces[piece_ear_left] = set.pieces[piece_ear_right] = &pet_ears[static_cast<int>(paint.g.ears)];
    set.pieces[piece_tail] = &pet_tails[static_cast<int>(paint.g.tail)];
    for (int i = 0; i < piece_count; ++i)
        if (!build_piece(*set.pieces[i], static_cast<Piece>(i), paint, set.k, i == piece_ear_right, set.images[i],
                         set.pixels[i]))
            return false;
    return true;
}

void free_look(Built &set) {
    for (uint8_t *&pixels : set.pixels) {
        std::free(pixels);
        pixels = nullptr;
    }
}

int scaled(float value) { return static_cast<int>(std::lround(value * k)); }

// Places every piece for the current look. Paws stay on the same ground line,
// so a small pet sits lower on the screen with room above it.
void layout(const Built &set) {
    const pet_piece_t &ear = *set.pieces[piece_ear_left], &body_piece = *set.pieces[piece_body],
                      &tail_piece = *set.pieces[piece_tail];
    k = set.k;
    head_w = set.images[piece_head].header.w;
    head_h = set.images[piece_head].header.h;
    ear_w = set.images[piece_ear_left].header.w;
    head_x0 = 233 - head_w / 2;
    head_y0 = ground_y - scaled(body_piece.y) - static_cast<int>(set.images[piece_body].header.h);
    ear_left_x = scaled(ear.x);
    ear_right_x = head_w - ear_left_x - ear_w;
    ear_y = scaled(ear.y);
    ear_pivot_x = scaled(ear.pivot_x);
    ear_pivot_y = scaled(ear.pivot_y);
    body_x = head_x0 + scaled(body_piece.x);
    body_y = head_y0 + scaled(body_piece.y);
    body_pivot_x = scaled(body_piece.pivot_x);
    body_pivot_y = scaled(body_piece.pivot_y);
    tail_x = head_x0 + scaled(tail_piece.x + set.tail_dx);
    tail_y = head_y0 + scaled(tail_piece.y + set.tail_dy);
    tail_pivot_x = scaled(tail_piece.pivot_x);
    tail_pivot_y = scaled(tail_piece.pivot_y);
    pivot_x = scaled(tilt_pivot_x);
    pivot_y = scaled(tilt_pivot_y);
    group_pad_x = scaled(44) + 4;
    group_pad_y = LV_MAX(scaled(52), -ear_y) + 4;  // tall ears need room above the head
    fx_x = head_x0 - 70;
    fx_y = LV_MAX(0, head_y0 - 72);
    fx_w = head_w + 140;
    fx_h = head_h + 120 + (head_y0 - 72 - fx_y);
    want_cx = LV_MIN(head_x0 + head_w + 22, 360);
    want_cy = LV_MAX(70, head_y0 + 14);

    lv_image_set_src(tail_image, &set.images[piece_tail]);
    lv_image_set_src(body_image, &set.images[piece_body]);
    lv_image_set_src(ear_images[0], &set.images[piece_ear_left]);
    lv_image_set_src(ear_images[1], &set.images[piece_ear_right]);
    lv_image_set_src(head_image, &set.images[piece_head]);
    // Floppy ears hang over the head, the others stand behind it.
    lv_obj_move_to_index(head_image, ear.front ? 0 : 2);
    lv_image_set_pivot(tail_image, tail_pivot_x, tail_pivot_y);
    lv_image_set_pivot(body_image, body_pivot_x, body_pivot_y);
    lv_image_set_pivot(ear_images[0], ear_pivot_x, ear_pivot_y);
    lv_image_set_pivot(ear_images[1], ear_w - ear_pivot_x, ear_pivot_y);
    lv_image_set_pivot(head_image, pivot_x, pivot_y);
    lv_obj_set_pos(tail_image, tail_x, tail_y + shown_hop);
    lv_obj_set_pos(body_image, body_x, body_y + shown_hop);
    lv_obj_set_size(head_group, head_w + 2 * group_pad_x, head_h + group_pad_y + scaled(24));
    head_screen_x = head_x0 + shown_head_x;
    head_screen_y = head_y0 + shown_head_y + shown_hop;
    lv_obj_set_pos(head_group, head_screen_x - group_pad_x, head_screen_y - group_pad_y);
    lv_obj_set_pos(head_image, group_pad_x, group_pad_y);
    place_ears(shown_tilt * 0.0174533f);
    lv_obj_set_pos(face, group_pad_x, group_pad_y);
    lv_obj_set_size(face, head_w, head_h + scaled(20));
    lv_obj_set_pos(fx, fx_x, fx_y);
    lv_obj_set_size(fx, fx_w, fx_h);
    lv_obj_set_pos(want_layer, want_cx - 56, want_cy - 50);
    lv_obj_invalidate(root);
}

// ------------------------------------------------------------- portraits
// A still pet with any look, for the partner's pet on a visit, the wedding and
// the family tree. Its own pieces are freed when it hides.

constexpr int portrait_slots = 7;  // 0-2: visits, games and the tree; 3-6: grandparents

struct Portrait {
    lv_obj_t *root;
    lv_obj_t *images[piece_count];
    lv_obj_t *face;
    Built set;
    float margin_x;  // pixels left of the head origin (room for the left ear)
    int height;      // from the top of the ears to the paws
    int head_w;
    bool love;
};
Portrait portraits[portrait_slots];

void draw_portrait_face(lv_event_t *event) {
    auto *p = static_cast<Portrait *>(lv_event_get_user_data(event));
    lv_area_t area;
    lv_obj_get_coords(p->face, &area);
    const Pen pen{lv_event_get_layer(event), static_cast<float>(area.x1), static_cast<float>(area.y1), 1, 0, p->set.k};
    for (int side = -1; side <= 1; side += 2) {
        pen.ellipse(96 + side * 63, 113, 30, 18, blush_pink, 110);
        if (p->love) pen.heart(96 + side * eye_x, eye_y, 30, heart_red);
        else pen.arc(96 + side * eye_x, eye_y + 8, 13, 5, 205, 335, line_dark);
    }
    pen.arc(96, mouth_y - 2, 8.5f, 8.5f, 0, 180, mouth_dark);
    pen.ellipse(96, mouth_y + 2, 17, 8.5f, mouth_dark);
    draw_tongue(pen, 96, mouth_y + 2.5f, 12, 11);
    pen.arc(96 - 9, mouth_y - 2, 9, 3, 0, 160, line_dark);
    pen.arc(96 + 9, mouth_y - 2, 9, 3, 20, 180, line_dark);
}

bool same_look(const PetLook &a, const PetLook &b) {
    return a.genes == b.genes && a.scale_milli == b.scale_milli && a.flags == b.flags;
}

}  // namespace

void pet_portrait_show(int slot, lv_obj_t *parent, const PetLook &look, int cx, int ground, float size, bool love) {
    if (slot < 0 || slot >= portrait_slots) return;
    Portrait &p = portraits[slot];
    if (!build_look(look, size, p.set)) return;
    p.love = love;
    // Without a parent the portrait stands on the home screen, right above the
    // pet and below the overlay.
    const bool home = !parent;
    if (home) parent = lv_obj_get_parent(root);
    if (!p.root) {
        p.root = plain(parent);
        for (int i : {piece_tail, piece_body, piece_ear_left, piece_ear_right, piece_head})
            p.images[i] = picture(p.root, nullptr, 0, 0, 0, 0);
        p.face = plain(p.root);
        lv_obj_add_event_cb(p.face, draw_portrait_face, LV_EVENT_DRAW_MAIN, &p);
    } else if (lv_obj_get_parent(p.root) != parent) {
        lv_obj_set_parent(p.root, parent);
    }
    const Built &set = p.set;
    const float kk = set.k;
    const pet_piece_t &ear = *set.pieces[piece_ear_left];
    const int ear_w = set.images[piece_ear_left].header.w;
    p.head_w = set.images[piece_head].header.w;
    p.margin_x = std::fmax(0.0f, -ear.x * kk) + 4;
    const float margin_y = std::fmax(0.0f, -ear.y * kk) + 4;
    float right = p.head_w;
    for (int i = 0; i < piece_count; ++i) {
        const pet_piece_t &piece = *set.pieces[i];
        float x = piece.x * kk, y = piece.y * kk;
        if (i == piece_tail) {
            x += set.tail_dx * kk;
            y += set.tail_dy * kk;
        }
        if (i == piece_ear_right) x = p.head_w - ear.x * kk - ear_w;
        if (i == piece_head) x = y = 0;
        lv_image_set_src(p.images[i], &set.images[i]);
        lv_obj_set_pos(p.images[i], static_cast<int32_t>(std::lround(p.margin_x + x)),
                       static_cast<int32_t>(std::lround(margin_y + y)));
        right = std::fmax(right, x + set.images[i].header.w);
    }
    lv_obj_move_to_index(p.images[piece_head], ear.front ? 2 : 4);
    lv_obj_set_pos(p.face, static_cast<int32_t>(std::lround(p.margin_x)), static_cast<int32_t>(std::lround(margin_y)));
    lv_obj_set_size(p.face, p.head_w, static_cast<int32_t>(set.images[piece_head].header.h + 20 * kk));
    const pet_piece_t &body_piece = *set.pieces[piece_body];
    p.height = static_cast<int>(margin_y + body_piece.y * kk + set.images[piece_body].header.h);
    lv_obj_set_size(p.root, static_cast<int32_t>(p.margin_x + right + 4), p.height);
    if (home) lv_obj_move_to_index(p.root, lv_obj_get_index(root) + 1);
    pet_portrait_move(slot, cx, ground);
    lv_obj_set_hidden(p.root, false);
    lv_obj_invalidate(p.root);
}

void pet_portrait_move(int slot, int cx, int ground) {
    if (slot < 0 || slot >= portrait_slots || !portraits[slot].root) return;
    Portrait &p = portraits[slot];
    lv_obj_set_pos(p.root, cx - static_cast<int>(std::lround(p.margin_x + p.head_w / 2.0f)), ground - p.height);
}

void pet_portrait_hide(int slot) {
    if (slot < 0 || slot >= portrait_slots) return;
    Portrait &p = portraits[slot];
    if (p.root) {
        lv_obj_set_hidden(p.root, true);
        for (lv_obj_t *image : p.images) lv_image_set_src(image, nullptr);
    }
    free_look(p.set);
}

void pet_set_wear(int item) {
    if (item == worn) return;
    worn = item;
    if (face) lv_obj_invalidate(face);
}

void pet_set_offset(int dx) {
    if (root) lv_obj_align(root, LV_ALIGN_CENTER, dx, 0);
}

void pet_set_look(const PetLook &look) {
    if (!root || (have_look && same_look(look, current_look))) return;
    const int spare = shown_set == 0 ? 1 : 0;
    if (!build_look(look, 1.0f, built[spare])) return;  // keep the old look when memory is short
    current_look = look;
    have_look = true;
    const genes::Genes g = genes::unpack(look.genes);
    eye_colors[0] = genes::eye_rgb(g.eyes, -1);
    eye_colors[1] = genes::eye_rgb(g.eyes, 1);
    layout(built[spare]);
    shown_set = spare;
    lv_obj_invalidate(face);
}

void pet_set_age(PetAge age) {
    if (age == pet_age) return;
    pet_age = age;
    if (face) lv_obj_invalidate(face);
}

void pet_set_poops(int poops) {
    poops = LV_CLAMP(0, poops, 4);
    if (poops == poop_count) return;
    poop_count = poops;
    if (prop_layer) lv_obj_invalidate(prop_layer);
}

void pet_init(lv_obj_t *parent) {
    root = plain(parent);
    lv_obj_set_size(root, screen_side, screen_side);
    lv_obj_center(root);
    tail_image = picture(root, nullptr, 0, 0, 0, 0);
    body_image = picture(root, nullptr, 0, 0, 0, 0);
    head_group = plain(root);
    ear_images[0] = picture(head_group, nullptr, 0, 0, 0, 0);
    ear_images[1] = picture(head_group, nullptr, 0, 0, 0, 0);
    head_image = picture(head_group, nullptr, 0, 0, 0, 0);
    face = plain(head_group);
    lv_obj_add_event_cb(face, draw_face, LV_EVENT_DRAW_MAIN, nullptr);
    // Hats and crowns stick out above the head.
    lv_obj_add_event_cb(face, [](lv_event_t *event) { lv_event_set_ext_draw_size(event, 90); },
                        LV_EVENT_REFR_EXT_DRAW_SIZE, nullptr);
    lv_obj_refresh_ext_draw_size(face);
    fx = plain(root);
    lv_obj_add_event_cb(fx, draw_fx, LV_EVENT_DRAW_MAIN, nullptr);
    prop_layer = plain(root);
    lv_obj_set_pos(prop_layer, prop_x, prop_y);
    lv_obj_set_size(prop_layer, prop_w, prop_h);
    lv_obj_add_event_cb(prop_layer, draw_prop, LV_EVENT_DRAW_MAIN, nullptr);
    want_layer = plain(root);
    lv_obj_set_size(want_layer, 112, 100);
    lv_obj_add_event_cb(want_layer, draw_want, LV_EVENT_DRAW_MAIN, nullptr);
    lv_obj_set_hidden(want_layer, true);
    egg_layer = plain(root);
    lv_obj_set_size(egg_layer, egg_w, egg_h);
    lv_obj_align(egg_layer, LV_ALIGN_CENTER, 0, 8);
    lv_obj_add_event_cb(egg_layer, draw_egg, LV_EVENT_DRAW_MAIN, nullptr);
    lv_obj_set_hidden(egg_layer, true);
    ears[0].x = ears[1].x = styles[0].ear_left;
    tail_amp = styles[0].tail_amp;
    pet_set_look({genes::pack({}), PET_ADULT_SCALE_MILLI, 0});  // a ginger dog until the app says otherwise
}

void pet_set_visible(bool shown) {
    visible = shown;
    if (root) lv_obj_set_hidden(root, !shown);
}

void pet_set_base(PetMood mood) { base_mood = mood; }

void pet_show(PetMood mood, uint32_t duration_ms) {
    temporary_mood = mood;
    temporary_until = lv_tick_get() + duration_ms;
    temporary_active = true;
}

PetMood pet_current_mood() { return shown_mood; }

void pet_look(int screen_x, int screen_y) {
    touch_look = true;
    look_target_x = LV_CLAMP(-100, (screen_x - 233) * 100 / 160, 100) / 100.0f;
    look_target_y = LV_CLAMP(-100, (screen_y - (head_y0 + static_cast<int>(80 * k))) * 100 / 160, 100) / 100.0f;
}

void pet_release_look() { touch_look = false; }

void pet_lean(int x, int y) {
    // Ignore accelerometer noise while BIBI lies still.
    lean_x = std::abs(x) < 12 ? 0 : LV_CLAMP(-100, x, 100) / 100.0f;
    lean_y = std::abs(y) < 12 ? 0 : LV_CLAMP(-100, y, 100) / 100.0f;
}

void pet_shake(int strength) {
    const float s = LV_CLAMP(0, strength, 100) / 100.0f;
    head_dx.v += frand(-1, 1) * 600 * s;
    head_dy.v += frand(-1, 1) * 300 * s;
    for (auto &ear : ears) ear.v += frand(-1, 1) * 900 * s;
    tilt.v += frand(-1, 1) * 260 * s;
    wobble = std::fmax(wobble, s);
}

bool pet_is_nose(int screen_x, int screen_y) {
    const int dx = screen_x - (head_screen_x + static_cast<int>(96 * k));
    const int dy = screen_y - (head_screen_y + static_cast<int>(nose_y * k));
    const int r = static_cast<int>(26 * k) + 4;
    return visible && !egg_mode && dx * dx + dy * dy <= r * r;
}

void pet_prop(PetProp shown, uint32_t duration_ms) {
    prop = shown;
    prop_started = lv_tick_get();
    prop_duration = duration_ms;
    if (prop_layer) lv_obj_invalidate(prop_layer);
}

void pet_want(int icon) {
    if (icon == want_icon || !want_layer) return;
    want_icon = icon;
    lv_obj_set_hidden(want_layer, icon < 0 || egg_mode);
    lv_obj_invalidate(want_layer);
}

bool pet_is_want(int screen_x, int screen_y) {
    const int dx = screen_x - want_cx, dy = screen_y - want_cy;
    return visible && !egg_mode && want_icon >= 0 && dx * dx + dy * dy <= 56 * 56;
}

void pet_set_dirt(int dirt) {
    dirt = LV_CLAMP(0, dirt, 100);
    if (dirt == dirt_level) return;
    dirt_level = dirt;
    if (face) lv_obj_invalidate(face);
}

void pet_set_egg(bool egg, int cracks) {
    if (!root) return;
    if (egg == egg_mode && cracks == egg_cracks) return;
    egg_cracks = cracks;
    lv_obj_invalidate(egg_layer);
    if (egg == egg_mode) return;
    egg_mode = egg;
    for (lv_obj_t *part : {tail_image, body_image, head_group, fx, prop_layer})
        lv_obj_set_hidden(part, egg);
    lv_obj_set_hidden(want_layer, egg || want_icon < 0);
    lv_obj_set_hidden(egg_layer, !egg);
    if (!egg) {
        // Hatched: a happy hop out of the shell.
        hop.v -= 420;
        for (int i = 0; i < 10; ++i) spawn(1);
    }
}

void pet_egg_tap() {
    egg_wobble.v += (egg_wobble.x > 0 ? -1 : 1) * 380;
}

void pet_update(uint32_t now, int sleep) {
    if (!root) return;
    if (!last_update) last_update = now;
    float dt = (now - last_update) / 1000.0f;
    last_update = now;
    if (dt > 0.2f) dt = 0.2f;
    clock_s += dt;
    sleep_level = LV_CLAMP(0, sleep, 1000);
    if (!visible) return;
    if (egg_mode) {
        for (float left = dt; left > 0; left -= 0.008f)
            egg_wobble.step(0, 160, 7, std::fmin(left, 0.008f));
        const int x = steady(egg_wobble.x, shown_egg_x, 0.75f);
        if (x != shown_egg_x) {
            shown_egg_x = x;
            lv_obj_align(egg_layer, LV_ALIGN_CENTER, x, 8 + std::abs(x) / 6);
        }
        return;
    }

    if (temporary_active && static_cast<int32_t>(temporary_until - now) <= 0) temporary_active = false;
    PetMood mood = temporary_active ? temporary_mood : base_mood;
    if (sleep_level > 0 && !temporary_active) mood = PetMood::sleepy;
    apply_mood(mood, now);
    const Style &s = style();

    // Blinks, glances and ear twitches keep the idle puppy alive.
    if (!next_blink) next_blink = now + 1500;
    if (static_cast<int32_t>(now - next_blink) >= 0) {
        blink_started = now;
        double_blink = std::rand() % 5 == 0;
        next_blink = now + 2400 + std::rand() % 3200;
    }
    const uint32_t blink_age = now - blink_started;
    blink = blink_age < 70 ? blink_age / 70.0f : blink_age < 150 ? 1 - (blink_age - 70) / 80.0f : 0;
    if (double_blink && blink_age >= 220 && blink_age < 370) {
        const uint32_t age = blink_age - 220;
        blink = age < 70 ? age / 70.0f : 1 - (age - 70) / 80.0f;
    }
    const bool prop_active = prop != PetProp::none && now - prop_started < prop_duration;
    if (prop != PetProp::none && !prop_active) {
        prop = PetProp::none;
        lv_obj_invalidate(prop_layer);
    }
    if (prop == PetProp::ball) look_target_x = ball_look(), look_target_y = 0.8f;
    else if (shown_mood == PetMood::eating) look_target_x = 0, look_target_y = 1;
    else if (!touch_look && static_cast<int32_t>(now - next_glance) >= 0) {
        const bool center = std::rand() % 3 == 0;
        look_target_x = center ? 0 : frand(-0.9f, 0.9f);
        look_target_y = center ? 0 : frand(-0.5f, 0.6f);
        if (shown_mood == PetMood::curious) look_target_x = 0.7f;
        next_glance = now + 1400 + std::rand() % 2600;
    }
    if (static_cast<int32_t>(now - next_twitch) >= 0) {
        if (sleep_level < 500) ears[std::rand() % 2].v += frand(-1, 1) * 380;
        next_twitch = now + 5000 + std::rand() % 7000;
    }
    if (s.hop && static_cast<int32_t>(now - next_hop) >= 0) {
        hop.v -= s.hop * 24;
        next_hop = now + 520;
    }

    // Springs, integrated in small steps for stability.
    wobble = std::fmax(0.0f, wobble - dt * 0.45f);
    const float breathe = std::sin(clock_s * (sleep_level > 500 ? 1.6f : 2.2f)) * (sleep_level > 500 ? 2.6f : 1.4f);
    const float shiver = shown_mood == PetMood::cold ? std::sin(clock_s * 70) * 1.6f : 0;
    const float dizzy = shown_mood == PetMood::dizzy ? 1.0f : wobble;
    for (float left = dt; left > 0; left -= 0.008f) {
        const float step = std::fmin(left, 0.008f);
        look_x += (look_target_x - look_x) * std::fmin(1.0f, step * 9);
        look_y += (look_target_y - look_y) * std::fmin(1.0f, step * 9);
        const float target_x = look_x * 6 + lean_x * 10 + shiver + dizzy * std::sin(clock_s * 7) * 9 +
                               (shown_mood == PetMood::refuse ? std::sin(clock_s * 17) * 9 : 0);
        const float shake_no = shown_mood == PetMood::refuse ? std::sin(clock_s * 17) * 7 : 0;
        const float dip = shown_mood == PetMood::eating ? 12 + std::sin(clock_s * 15) * 2.5f : 0;
        const float target_y = look_y * 3 + lean_y * 5 + breathe + sleep_level / 1000.0f * 6 + dip;
        const float before = head_dx.v;
        head_dx.step(target_x, 140, 11, step);
        head_dy.step(target_y, 140, 11, step);
        const float accel = (head_dx.v - before) / step;
        tilt.step(s.tilt + dizzy * std::sin(clock_s * 5.5f) * 8 + shake_no, 90, 10, step);
        const float droop = sleep_level / 1000.0f * 10;
        ears[0].step(s.ear_left + droop - lean_x * 8, 70, 5.5f, step);
        ears[1].step(s.ear_right + droop + lean_x * 8, 70, 5.5f, step);
        // Ears lag behind the head, the follow-through that makes them feel soft.
        ears[0].v += accel * 0.06f * step;
        ears[1].v -= accel * 0.06f * step;
        hop.step(0, 220, 16, step);
        if (hop.x > 0) { hop.x = 0; hop.v = 0; }
    }
    tail_amp += (s.tail_amp - tail_amp) * std::fmin(1.0f, dt * 4);
    if (s.tail_period) tail_period += (s.tail_period - tail_period) * std::fmin(1.0f, dt * 4);
    // An old dog wags slower.
    tail_phase += dt * 6.2832f / (tail_period / 1000.0f) * (pet_age == PetAge::old ? 0.6f : 1.0f);
    blush += (s.blush - blush) * std::fmin(1.0f, dt * 5);
    update_particles(dt);

    // Hand LVGL only visible changes. Springs never settle exactly, and every
    // new position or angle redraws the head (rotations are the most expensive
    // thing LVGL does), so changes below a pixel or a degree are dropped.
    const int hop_px = steady(hop.x, shown_hop, 0.75f);
    const int head_x = steady(head_dx.x, shown_head_x, 0.75f);
    const int head_y = steady(head_dy.x, shown_head_y, 0.75f);
    if (head_x != shown_head_x || head_y != shown_head_y || hop_px != shown_hop) {
        shown_head_x = head_x;
        shown_head_y = head_y;
        head_screen_x = head_x0 + head_x;
        head_screen_y = head_y0 + head_y + hop_px;
        lv_obj_set_pos(head_group, head_screen_x - group_pad_x, head_screen_y - group_pad_y);
    }
    if (hop_px != shown_hop) {
        shown_hop = hop_px;
        lv_obj_set_pos(body_image, body_x, body_y + hop_px);
        lv_obj_set_pos(tail_image, tail_x, tail_y + hop_px);
    }
    // Small tilts snap to zero, so the head is a plain (fast) image most of the time.
    const int tilt_degrees = std::fabs(tilt.x) < 1.5f ? 0 : steady(tilt.x, shown_tilt, 1.0f);
    if (tilt_degrees != shown_tilt) {
        shown_tilt = tilt_degrees;
        lv_image_set_rotation(head_image, tilt_degrees * 10);
        // Ears ride on the tilted head: move their pivots around the tilt pivot.
        const float a = tilt_degrees * 0.0174533f;
        place_ears(a);
    }
    for (int i = 0; i < 2; ++i) {
        const int angle = steady((i ? ears[i].x : -ears[i].x) + shown_tilt, shown_ears[i], 1.5f);
        if (angle != shown_ears[i]) {
            shown_ears[i] = angle;
            lv_image_set_rotation(ear_images[i], angle * 10);
        }
    }
    // Tail, face effects and particles animate at 20 fps; that is plenty for them.
    const unsigned frame = static_cast<unsigned>(clock_s * 20);
    const bool new_frame = frame != shown_frame;
    shown_frame = frame;
    if (new_frame) {
        const int tail_angle = static_cast<int>(std::lround(tail_amp * std::sin(tail_phase) / 3)) * 3;
        if (tail_angle != shown_tail) {
            shown_tail = tail_angle;
            lv_image_set_rotation(tail_image, tail_angle * 10);
        }
        if (s.fx != Fx::none || particles_alive() || prop == PetProp::bone) lv_obj_invalidate(fx);
        if (prop == PetProp::bowl || prop == PetProp::ball) lv_obj_invalidate(prop_layer);
    }
    // The face redraws only when something on it changes.
    const bool animated_face = s.eyes == Eyes::heart || s.eyes == Eyes::spiral || s.eyes == Eyes::sparkle ||
                               s.mouth == Mouth::pant || s.mouth == Mouth::wobbly || s.mouth == Mouth::o ||
                               s.mouth == Mouth::chew;
    const uint32_t face_key = static_cast<uint32_t>(shown_mood) |
        static_cast<uint32_t>(std::lround(look_x * 7) + 16) << 4 |
        static_cast<uint32_t>(std::lround(look_y * 5) + 16) << 9 |
        static_cast<uint32_t>(std::lround(blink * 8)) << 14 |
        static_cast<uint32_t>(sleep_level / 125) << 18 |
        static_cast<uint32_t>(std::lround(blush / 32)) << 22 |
        (animated_face ? (frame & 0x3F) << 26 : 0u);
    if (face_key != shown_face) {
        shown_face = face_key;
        lv_obj_invalidate(face);
    }
}
