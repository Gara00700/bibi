#include "icons.h"

#include <cmath>

namespace icons {
namespace {

struct Brush {
    lv_layer_t *layer;
    float cx, cy, s;  // centre and size; shapes use -0.5..0.5 units of s
    lv_opa_t opa;

    int32_t px(float u) const { return static_cast<int32_t>(std::lround(cx + u * s)); }
    int32_t py(float v) const { return static_cast<int32_t>(std::lround(cy + v * s)); }
    lv_opa_t fade(lv_opa_t value) const { return static_cast<lv_opa_t>(value * opa / 255); }

    void oval(float u, float v, float w, float h, uint32_t color, lv_opa_t alpha = LV_OPA_COVER,
              float radius = -1) const {
        lv_draw_rect_dsc_t rect;
        lv_draw_rect_dsc_init(&rect);
        rect.bg_color = lv_color_hex(color);
        rect.bg_opa = fade(alpha);
        rect.radius = radius < 0 ? LV_RADIUS_CIRCLE : static_cast<int32_t>(radius * s);
        const lv_area_t area = {px(u - w / 2), py(v - h / 2), px(u + w / 2) - 1, py(v + h / 2) - 1};
        lv_draw_rect(layer, &rect, &area);
    }

    void ring(float u, float v, float r, float width, uint32_t color, float from = 0, float to = 360,
              lv_opa_t alpha = LV_OPA_COVER, bool rounded = true) const {
        lv_draw_arc_dsc_t arc;
        lv_draw_arc_dsc_init(&arc);
        arc.center = {px(u), py(v)};
        arc.radius = static_cast<uint16_t>(std::lround(r * s));
        arc.width = static_cast<uint16_t>(std::fmax(1.0f, std::lround(width * s)));
        arc.start_angle = from;
        arc.end_angle = to;
        arc.rounded = rounded;
        arc.color = lv_color_hex(color);
        arc.opa = fade(alpha);
        lv_draw_arc(layer, &arc);
    }

    void line(float u1, float v1, float u2, float v2, float width, uint32_t color) const {
        lv_draw_line_dsc_t dsc;
        lv_draw_line_dsc_init(&dsc);
        dsc.p1 = {static_cast<lv_value_precise_t>(cx + u1 * s), static_cast<lv_value_precise_t>(cy + v1 * s)};
        dsc.p2 = {static_cast<lv_value_precise_t>(cx + u2 * s), static_cast<lv_value_precise_t>(cy + v2 * s)};
        dsc.width = static_cast<int32_t>(std::fmax(1.0f, std::lround(width * s)));
        dsc.round_start = 1;
        dsc.round_end = 1;
        dsc.color = lv_color_hex(color);
        dsc.opa = fade(LV_OPA_COVER);
        lv_draw_line(layer, &dsc);
    }

    void triangle(float u1, float v1, float u2, float v2, float u3, float v3, uint32_t color) const {
        lv_draw_triangle_dsc_t dsc;
        lv_draw_triangle_dsc_init(&dsc);
        dsc.p[0] = {static_cast<lv_value_precise_t>(cx + u1 * s), static_cast<lv_value_precise_t>(cy + v1 * s)};
        dsc.p[1] = {static_cast<lv_value_precise_t>(cx + u2 * s), static_cast<lv_value_precise_t>(cy + v2 * s)};
        dsc.p[2] = {static_cast<lv_value_precise_t>(cx + u3 * s), static_cast<lv_value_precise_t>(cy + v3 * s)};
        dsc.color = lv_color_hex(color);
        dsc.opa = fade(LV_OPA_COVER);
        lv_draw_triangle(layer, &dsc);
    }
};

void bowl(const Brush &b) {
    // Kibble heap, then the bowl in front of it: a half disk under the rim.
    b.oval(0, -0.04f, 0.62f, 0.34f, 0xC9824A);
    b.oval(-0.14f, -0.12f, 0.13f, 0.11f, 0xE3A266);
    b.oval(0.1f, -0.1f, 0.13f, 0.11f, 0xA9653A);
    b.oval(0.0f, -0.17f, 0.12f, 0.1f, 0xDB9658);
    b.ring(0, 0, 0.37f, 0.37f, food_color, 0, 180, LV_OPA_COVER, false);
    b.oval(0, 0, 0.86f, 0.12f, 0xFFCF94);
    b.oval(0.16f, 0.14f, 0.12f, 0.08f, 0xFFFFFF, LV_OPA_40);
}

void bone_shape(const Brush &b, float grow, uint32_t color) {
    const float a = -0.55f, c = std::cos(a), d = std::sin(a);
    const float half = 0.25f;
    b.line(-half * c, -half * d, half * c, half * d, 0.17f + grow * 2, color);
    for (int end = -1; end <= 1; end += 2) {
        const float x = end * half * c, y = end * half * d;
        // Two knobs at each end, across the bone.
        for (int side = -1; side <= 1; side += 2)
            b.oval(x + side * d * 0.08f + end * c * 0.03f, y - side * c * 0.08f + end * d * 0.03f,
                   0.2f + grow * 2, 0.2f + grow * 2, color);
    }
}

void bone(const Brush &b) {
    // A darker outline keeps the bone visible against the cream chest fur.
    bone_shape(b, 0.035f, 0xB9825A);
    bone_shape(b, 0, 0xFBEBD3);
    const float a = -0.55f, c = std::cos(a), d = std::sin(a);
    b.line(-0.12f * c, -0.12f * d - 0.03f, 0.12f * c, 0.12f * d - 0.03f, 0.04f, 0xFFFFFF);
}

void ball(const Brush &b) {
    b.oval(0, 0, 0.72f, 0.72f, 0xB9E35A);
    b.ring(-0.5f, 0, 0.42f, 0.05f, 0xFFFFFF, 320, 40, LV_OPA_80);
    b.ring(0.5f, 0, 0.42f, 0.05f, 0xFFFFFF, 140, 220, LV_OPA_80);
    b.oval(-0.13f, -0.16f, 0.16f, 0.12f, 0xFFFFFF, LV_OPA_50);
}

void bubbles(const Brush &b) {
    const float spots[3][3] = {{-0.1f, 0.08f, 0.26f}, {0.2f, -0.16f, 0.16f}, {0.22f, 0.24f, 0.11f}};
    for (const auto &spot : spots) {
        b.oval(spot[0], spot[1], spot[2] * 2, spot[2] * 2, clean_color, LV_OPA_30);
        b.ring(spot[0], spot[1], spot[2], 0.045f, clean_color);
        b.oval(spot[0] - spot[2] * 0.38f, spot[1] - spot[2] * 0.38f, spot[2] * 0.5f, spot[2] * 0.4f, 0xFFFFFF);
    }
}

void moon(const Brush &b, uint32_t behind) {
    b.oval(0, 0, 0.7f, 0.7f, energy_color);
    b.oval(0.17f, -0.14f, 0.58f, 0.58f, behind);
    b.oval(0.2f, 0.18f, 0.08f, 0.08f, 0xFFFFFF, LV_OPA_80);
    b.oval(0.3f, -0.3f, 0.06f, 0.06f, 0xFFFFFF, LV_OPA_60);
}

void sun(const Brush &b) {
    for (int i = 0; i < 8; ++i) {
        const float a = i * 0.785398f;
        b.line(std::cos(a) * 0.3f, std::sin(a) * 0.3f, std::cos(a) * 0.42f, std::sin(a) * 0.42f, 0.07f, fun_color);
    }
    b.oval(0, 0, 0.44f, 0.44f, fun_color);
}

void medicine(const Brush &b) {
    b.oval(0, 0, 0.72f, 0.72f, 0xFFF4EA, LV_OPA_COVER, 0.2f);
    b.oval(0, 0, 0.18f, 0.5f, health_color, LV_OPA_COVER, 0.05f);
    b.oval(0, 0, 0.5f, 0.18f, health_color, LV_OPA_COVER, 0.05f);
}

void egg(const Brush &b) {
    b.oval(0, 0.04f, 0.6f, 0.78f, 0xFFF1DD);
    b.oval(-0.12f, -0.12f, 0.12f, 0.1f, 0xFFB98F);
    b.oval(0.14f, 0.1f, 0.15f, 0.12f, 0xFFB98F);
    b.oval(-0.06f, 0.24f, 0.09f, 0.08f, 0xFFB98F);
}

void heart(const Brush &b) {
    b.oval(-0.15f, -0.08f, 0.38f, 0.38f, health_color);
    b.oval(0.15f, -0.08f, 0.38f, 0.38f, health_color);
    b.triangle(-0.33f, 0.0f, 0.33f, 0.0f, 0, 0.36f, health_color);
}

void poop(const Brush &b) {
    // Three soft coils with a shine, and two little stink lines.
    b.oval(0, 0.2f, 0.66f, 0.26f, 0x7A4A2C);
    b.oval(0, 0.04f, 0.5f, 0.24f, 0x8B5634);
    b.oval(0.02f, -0.11f, 0.32f, 0.2f, 0x9A6440);
    b.oval(0.06f, -0.24f, 0.12f, 0.12f, 0x9A6440);
    b.oval(-0.12f, 0.0f, 0.12f, 0.07f, 0xC08A60, LV_OPA_70);
    b.ring(-0.3f, -0.36f, 0.08f, 0.035f, 0x9AC48A, 120, 300, LV_OPA_80);
    b.ring(0.32f, -0.34f, 0.08f, 0.035f, 0x9AC48A, 240, 60, LV_OPA_80);
}

void broom(const Brush &b) {
    b.line(0.3f, -0.38f, -0.06f, 0.06f, 0.07f, 0xC9935E);
    b.triangle(-0.02f, 0.0f, -0.36f, 0.34f, 0.12f, 0.28f, 0xF3C969);
    b.triangle(-0.02f, 0.0f, -0.24f, 0.4f, 0.2f, 0.2f, 0xE2B24F);
    b.line(-0.1f, 0.08f, 0.06f, 0.06f, 0.06f, 0xB4532E);
    for (int i = 0; i < 3; ++i)
        b.oval(0.26f - i * 0.08f, 0.36f - i * 0.02f, 0.06f, 0.06f, 0xFFFFFF, LV_OPA_70);
}

void lamp(const Brush &b) {
    b.oval(0, -0.08f, 0.5f, 0.5f, 0xFFE07A);
    b.oval(-0.08f, -0.16f, 0.14f, 0.12f, 0xFFFFFF, LV_OPA_70);
    b.oval(0, 0.22f, 0.24f, 0.18f, 0xB8B0A8, LV_OPA_COVER, 0.04f);
    b.line(-0.1f, 0.2f, 0.1f, 0.2f, 0.03f, 0x8A827A);
    b.line(-0.1f, 0.26f, 0.1f, 0.26f, 0.03f, 0x8A827A);
}

void exclaim(const Brush &b) {
    b.oval(0, 0, 0.72f, 0.72f, 0xFF6B6B);
    b.oval(0, -0.08f, 0.12f, 0.34f, 0xFFFFFF, LV_OPA_COVER, 0.06f);
    b.oval(0, 0.2f, 0.12f, 0.12f, 0xFFFFFF);
}

void games(const Brush &b) {
    b.oval(0, 0.02f, 0.8f, 0.46f, 0xB39DFF, LV_OPA_COVER, 0.22f);
    b.oval(-0.24f, 0.02f, 0.2f, 0.06f, 0x3A2F66, LV_OPA_COVER, 0.03f);
    b.oval(-0.24f, 0.02f, 0.06f, 0.2f, 0x3A2F66, LV_OPA_COVER, 0.03f);
    b.oval(0.2f, -0.04f, 0.09f, 0.09f, 0xFF8A8A);
    b.oval(0.3f, 0.07f, 0.09f, 0.09f, 0xFFE07A);
}


void coin(const Brush &b) {
    b.oval(0, 0.03f, 0.72f, 0.72f, 0xC98A1E);
    b.oval(0, 0, 0.72f, 0.72f, coin_color);
    b.ring(0, 0, 0.27f, 0.05f, 0xE3A42C);
    // A paw print stamped in the middle.
    b.oval(0, 0.07f, 0.2f, 0.16f, 0xC98A1E);
    for (int i = -1; i <= 1; ++i) b.oval(i * 0.1f, -0.08f - (i ? 0 : 0.03f), 0.08f, 0.09f, 0xC98A1E);
    b.oval(-0.16f, -0.2f, 0.12f, 0.08f, 0xFFFFFF, LV_OPA_60);
}

void steak(const Brush &b) {
    b.oval(-0.04f, 0.02f, 0.7f, 0.52f, 0x9E3B2C);
    b.oval(-0.04f, 0.0f, 0.62f, 0.44f, 0xD8564A);
    b.ring(-0.04f, 0.0f, 0.24f, 0.045f, 0xF4D6C2, 200, 340);
    b.line(0.26f, 0.06f, 0.42f, 0.2f, 0.09f, 0xFBEBD3);
    b.oval(0.44f, 0.18f, 0.12f, 0.12f, 0xFBEBD3);
    b.oval(0.38f, 0.26f, 0.12f, 0.12f, 0xFBEBD3);
}

void cake(const Brush &b) {
    b.oval(0, 0.16f, 0.72f, 0.36f, 0xF5B6C8, LV_OPA_COVER, 0.06f);
    b.oval(0, 0.0f, 0.72f, 0.12f, 0xFFF4EA, LV_OPA_COVER, 0.06f);
    for (int i = -1; i <= 1; ++i) b.oval(i * 0.22f, 0.05f, 0.12f, 0.14f, 0xFFF4EA);
    b.oval(0, 0.22f, 0.72f, 0.05f, 0xE07A98);
    b.oval(0, -0.18f, 0.06f, 0.24f, 0x8FB8FF, LV_OPA_COVER, 0.02f);
    b.oval(0, -0.34f, 0.08f, 0.12f, 0xFFC94D);
}

void ice_cream(const Brush &b) {
    b.triangle(-0.2f, -0.02f, 0.2f, -0.02f, 0, 0.42f, 0xE0A35E);
    b.line(-0.1f, 0.06f, 0.08f, 0.22f, 0.03f, 0xB97A3A);
    b.line(0.1f, 0.06f, -0.06f, 0.24f, 0.03f, 0xB97A3A);
    b.oval(0, -0.12f, 0.44f, 0.34f, 0xFFB8D0);
    b.oval(0.02f, -0.32f, 0.26f, 0.22f, 0xFFF0D8);
    b.oval(0.04f, -0.44f, 0.1f, 0.1f, 0xFF5E87);
}

void vitamins(const Brush &b) {
    b.line(-0.2f, 0.2f, 0.2f, -0.2f, 0.3f, 0xFFF4EA);
    b.line(-0.2f, 0.2f, 0.0f, 0.0f, 0.3f, 0x7DDBA3);
    b.oval(0.1f, -0.16f, 0.08f, 0.06f, 0xFFFFFF, LV_OPA_80);
}

void bow(const Brush &b) {
    b.triangle(0, 0, -0.38f, -0.24f, -0.38f, 0.24f, 0xFF5E87);
    b.triangle(0, 0, 0.38f, -0.24f, 0.38f, 0.24f, 0xFF5E87);
    b.oval(0, 0, 0.18f, 0.2f, 0xE0406C);
    b.oval(-0.26f, -0.08f, 0.08f, 0.06f, 0xFFFFFF, LV_OPA_50);
}

void party_hat(const Brush &b) {
    b.triangle(-0.26f, 0.3f, 0.26f, 0.3f, 0.02f, -0.34f, 0x8FB8FF);
    b.line(-0.17f, 0.1f, 0.13f, 0.04f, 0.05f, 0xFFE07A);
    b.line(-0.09f, -0.1f, 0.08f, -0.13f, 0.05f, 0xFF8A8A);
    b.oval(0.02f, -0.36f, 0.14f, 0.14f, 0xFFE07A);
    b.oval(0, 0.3f, 0.6f, 0.08f, 0x6E95E8);
}

void glasses(const Brush &b) {
    // A bright frame keeps the dark lenses visible on dark buttons.
    for (int side = -1; side <= 1; side += 2) {
        b.oval(side * 0.2f, 0.02f, 0.38f, 0.32f, 0xFF8A5B, LV_OPA_COVER, 0.1f);
        b.oval(side * 0.2f, 0.02f, 0.3f, 0.24f, 0x2A1C24, LV_OPA_COVER, 0.07f);
        b.oval(side * 0.2f - 0.06f, -0.03f, 0.08f, 0.05f, 0xFFFFFF, LV_OPA_60);
    }
    b.line(-0.04f, -0.04f, 0.04f, -0.04f, 0.05f, 0xFF8A5B);
}

void crown(const Brush &b) {
    b.triangle(-0.34f, 0.2f, -0.34f, -0.22f, -0.12f, 0.06f, 0xFFC94D);
    b.triangle(-0.18f, 0.2f, 0.0f, -0.3f, 0.18f, 0.2f, 0xFFC94D);
    b.triangle(0.34f, 0.2f, 0.34f, -0.22f, 0.12f, 0.06f, 0xFFC94D);
    b.oval(0, 0.2f, 0.68f, 0.16f, 0xE3A42C, LV_OPA_COVER, 0.03f);
    b.oval(0, 0.2f, 0.1f, 0.1f, 0xFF5E87);
    b.oval(0, -0.3f, 0.08f, 0.08f, 0x8FE3B0);
}

void ring_icon(const Brush &b) {
    b.ring(0, 0.08f, 0.24f, 0.07f, 0xFFC94D);
    b.triangle(-0.12f, -0.2f, 0.12f, -0.2f, 0, -0.04f, 0x9DE1FF);
    b.oval(0, -0.24f, 0.24f, 0.1f, 0xC8F0FF, LV_OPA_COVER, 0.03f);
    b.oval(-0.04f, -0.25f, 0.05f, 0.04f, 0xFFFFFF);
}

void bag(const Brush &b) {
    b.ring(0, -0.14f, 0.13f, 0.05f, 0xC9935E, 180, 360);
    b.oval(0, 0.1f, 0.62f, 0.5f, 0xFF8A5B, LV_OPA_COVER, 0.1f);
    b.oval(0, 0.1f, 0.18f, 0.18f, coin_color);
}

void house(const Brush &b) {
    b.triangle(-0.4f, -0.02f, 0.4f, -0.02f, 0, -0.38f, 0xFF8A8A);
    b.oval(0, 0.18f, 0.56f, 0.4f, 0xFFE9D0, LV_OPA_COVER, 0.03f);
    b.oval(0, 0.26f, 0.16f, 0.24f, 0xC9935E, LV_OPA_COVER, 0.07f);
    b.oval(-0.16f, 0.1f, 0.06f, 0.06f, 0xFF5E87);
}


// A small round face with the ears of a species.
void face(const Brush &b, int species) {
    const uint32_t fur[] = {0xE8964E, 0xA4A6B0, 0xE8743A, 0xF7F2EB, 0xF7F2EB};
    const uint32_t dark = 0x4A4044, cream = 0xFFF1DE, pink = 0xF6A09E;
    const uint32_t c = fur[species];
    switch (species) {
        case 0:  // floppy dog ears
            b.oval(-0.3f, -0.02f, 0.2f, 0.4f, 0xB86E36);
            b.oval(0.3f, -0.02f, 0.2f, 0.4f, 0xB86E36);
            break;
        case 1:
        case 2:
            for (int side = -1; side <= 1; side += 2) {
                b.triangle(side * 0.34f, -0.06f, side * 0.06f, -0.22f, side * 0.3f, -0.46f, c);
                b.triangle(side * 0.28f, -0.12f, side * 0.13f, -0.2f, side * 0.27f, -0.36f, species == 2 ? cream : pink);
            }
            break;
        case 3:
            for (int side = -1; side <= 1; side += 2) {
                b.oval(side * 0.13f, -0.38f, 0.14f, 0.42f, c);
                b.oval(side * 0.13f, -0.36f, 0.06f, 0.3f, pink);
            }
            break;
        default:
            b.oval(-0.27f, -0.27f, 0.2f, 0.2f, dark);
            b.oval(0.27f, -0.27f, 0.2f, 0.2f, dark);
            break;
    }
    b.oval(0, 0.06f, 0.66f, 0.56f, c);
    if (species == 4) {
        b.oval(-0.14f, 0.04f, 0.16f, 0.2f, dark);
        b.oval(0.14f, 0.04f, 0.16f, 0.2f, dark);
    }
    b.oval(0, 0.2f, species == 2 ? 0.42f : 0.3f, 0.2f, cream);
    for (int side = -1; side <= 1; side += 2) b.oval(side * 0.14f, 0.04f, 0.07f, 0.09f, 0x2A1C24);
    b.oval(0, 0.15f, 0.09f, 0.06f, species == 1 || species == 3 ? pink : 0x34242C);
}


void scene(const Brush &b, int which) {
    switch (which) {
        case 0:  // forest: two firs
            for (int i = -1; i <= 1; i += 2) {
                const float x = i * 0.16f, k = i < 0 ? 1.0f : 0.8f;
                b.triangle(x - 0.22f * k, 0.18f, x + 0.22f * k, 0.18f, x, -0.36f * k, 0x4FA36A);
                b.triangle(x - 0.17f * k, -0.04f, x + 0.17f * k, -0.04f, x, -0.42f * k, 0x6CC386);
                b.oval(x, 0.26f, 0.06f, 0.16f, 0x9A6440);
            }
            break;
        case 1:  // park: a round tree and a bench
            b.oval(-0.14f, -0.12f, 0.46f, 0.42f, 0x6CC386);
            b.oval(-0.14f, 0.18f, 0.07f, 0.3f, 0x9A6440);
            b.oval(0.2f, 0.16f, 0.36f, 0.07f, 0xC9935E, LV_OPA_COVER, 0.02f);
            b.line(0.06f, 0.22f, 0.06f, 0.32f, 0.04f, 0x7A4C33);
            b.line(0.34f, 0.22f, 0.34f, 0.32f, 0.04f, 0x7A4C33);
            break;
        case 2:  // beach: sun over a wave
            b.oval(0.14f, -0.16f, 0.3f, 0.3f, 0xFFD95A);
            b.oval(0, 0.18f, 0.8f, 0.24f, 0x5FB6E8, LV_OPA_COVER, 0.1f);
            b.ring(-0.18f, 0.12f, 0.1f, 0.04f, 0xFFFFFF, 180, 360);
            b.ring(0.08f, 0.12f, 0.1f, 0.04f, 0xFFFFFF, 180, 360);
            break;
        case 3:  // snow: a snowflake
            for (int i = 0; i < 3; ++i) {
                const float a = i * 1.0472f;
                b.line(std::cos(a) * -0.34f, std::sin(a) * -0.34f, std::cos(a) * 0.34f, std::sin(a) * 0.34f, 0.06f,
                       0xCFE8FF);
            }
            b.oval(0, 0, 0.14f, 0.14f, 0xFFFFFF);
            break;
        case 4:  // space: a planet with a ring
            b.oval(0, 0, 0.44f, 0.44f, 0xC3A6EF);
            b.ring(0, 0, 0.32f, 0.04f, 0xFFD95A, 160, 380);
            b.oval(-0.3f, -0.3f, 0.06f, 0.06f, 0xFFFFFF);
            b.oval(0.32f, -0.22f, 0.04f, 0.04f, 0xFFFFFF);
            break;
        case 5:  // cafe: a cup
            b.oval(-0.04f, 0.08f, 0.46f, 0.4f, 0xFFF4EA, LV_OPA_COVER, 0.12f);
            b.ring(0.22f, 0.06f, 0.1f, 0.05f, 0xFFF4EA, 270, 90);
            b.oval(-0.04f, -0.08f, 0.38f, 0.08f, 0x8B5634);
            b.line(-0.1f, -0.22f, -0.06f, -0.38f, 0.04f, 0xD0C4BC);
            b.line(0.04f, -0.22f, 0.08f, -0.38f, 0.04f, 0xD0C4BC);
            break;
        case 6:  // bed
            b.oval(0, 0.1f, 0.78f, 0.36f, 0xC98AB0, LV_OPA_COVER, 0.18f);
            b.oval(0, 0.04f, 0.56f, 0.18f, 0xF4D7E6, LV_OPA_COVER, 0.09f);
            break;
        case 7:  // rug
            b.oval(0, 0.08f, 0.82f, 0.36f, 0xE07A5A);
            b.oval(0, 0.08f, 0.6f, 0.22f, 0xF3C969);
            b.oval(0, 0.08f, 0.32f, 0.1f, 0xE07A5A);
            break;
        case 8:  // plant
            b.oval(-0.12f, -0.12f, 0.24f, 0.4f, 0x6CC386);
            b.oval(0.12f, -0.1f, 0.24f, 0.38f, 0x4FA36A);
            b.oval(0, -0.2f, 0.2f, 0.36f, 0x7FD497);
            b.oval(0, 0.26f, 0.36f, 0.26f, 0xD9774E, LV_OPA_COVER, 0.06f);
            break;
        case 9:  // floor lamp
            b.triangle(-0.18f, -0.1f, 0.18f, -0.1f, 0, -0.42f, 0xFFE07A);
            b.line(0, -0.1f, 0, 0.32f, 0.05f, 0xB8B0A8);
            b.oval(0, 0.34f, 0.28f, 0.07f, 0x8A827A);
            break;
        case 10:  // picture
            b.oval(0, 0, 0.7f, 0.56f, 0xC9935E, LV_OPA_COVER, 0.04f);
            b.oval(0, 0, 0.58f, 0.44f, 0x9AC6F3, LV_OPA_COVER, 0.02f);
            b.triangle(-0.26f, 0.2f, 0.02f, -0.1f, 0.22f, 0.2f, 0x6CC386);
            b.oval(0.16f, -0.1f, 0.1f, 0.1f, 0xFFD95A);
            break;
        case 11:  // toys
            b.oval(0, 0.16f, 0.66f, 0.38f, 0x8FB8FF, LV_OPA_COVER, 0.06f);
            b.oval(-0.16f, -0.06f, 0.22f, 0.22f, 0xFF8A8A);
            b.oval(0.12f, -0.1f, 0.2f, 0.2f, 0xB9E35A);
            break;
        default:  // fir tree with lights
            b.triangle(-0.3f, 0.24f, 0.3f, 0.24f, 0, -0.16f, 0x3E8F5A);
            b.triangle(-0.22f, 0.04f, 0.22f, 0.04f, 0, -0.38f, 0x4FA36A);
            b.oval(0, 0.32f, 0.08f, 0.14f, 0x9A6440);
            b.oval(-0.1f, 0.12f, 0.07f, 0.07f, 0xFF5E87);
            b.oval(0.12f, 0.02f, 0.07f, 0.07f, 0xFFD95A);
            b.oval(-0.02f, -0.12f, 0.07f, 0.07f, 0x8FB8FF);
            b.oval(0, -0.42f, 0.1f, 0.1f, 0xFFD95A);
            break;
    }
}

}  // namespace

void draw(lv_layer_t *layer, Icon icon, float cx, float cy, float size, uint32_t behind, lv_opa_t opa) {
    const Brush b{layer, cx, cy, size, opa};
    switch (icon) {
        case Icon::bowl: bowl(b); break;
        case Icon::bone: bone(b); break;
        case Icon::ball: ball(b); break;
        case Icon::bubbles: bubbles(b); break;
        case Icon::moon: moon(b, behind); break;
        case Icon::sun: sun(b); break;
        case Icon::medicine: medicine(b); break;
        case Icon::egg: egg(b); break;
        case Icon::heart: heart(b); break;
        case Icon::poop: poop(b); break;
        case Icon::broom: broom(b); break;
        case Icon::lamp: lamp(b); break;
        case Icon::exclaim: exclaim(b); break;
        case Icon::games: games(b); break;
        case Icon::coin: coin(b); break;
        case Icon::steak: steak(b); break;
        case Icon::cake: cake(b); break;
        case Icon::ice_cream: ice_cream(b); break;
        case Icon::vitamins: vitamins(b); break;
        case Icon::bow: bow(b); break;
        case Icon::party_hat: party_hat(b); break;
        case Icon::glasses: glasses(b); break;
        case Icon::crown: crown(b); break;
        case Icon::ring: ring_icon(b); break;
        case Icon::bag: bag(b); break;
        case Icon::house: house(b); break;
        case Icon::face_dog:
        case Icon::face_cat:
        case Icon::face_fox:
        case Icon::face_bunny:
        case Icon::face_panda: face(b, static_cast<int>(icon) - static_cast<int>(Icon::face_dog)); break;
        case Icon::gift:
            b.oval(0, 0.12f, 0.64f, 0.46f, 0xFF8A8A, LV_OPA_COVER, 0.06f);
            b.oval(0, -0.14f, 0.72f, 0.14f, 0xFF5E87, LV_OPA_COVER, 0.04f);
            b.oval(0, 0.06f, 0.1f, 0.58f, 0xFFD95A);
            b.ring(-0.1f, -0.26f, 0.09f, 0.05f, 0xFFD95A);
            b.ring(0.1f, -0.26f, 0.09f, 0.05f, 0xFFD95A);
            break;
        case Icon::paw:
            b.oval(0, 0.12f, 0.36f, 0.3f, 0xFFB45B);
            for (int i = 0; i < 4; ++i) {
                static const float spots[4][2] = {{-0.26f, -0.06f}, {-0.1f, -0.24f}, {0.1f, -0.24f}, {0.26f, -0.06f}};
                b.oval(spots[i][0], spots[i][1], 0.16f, 0.18f, 0xFFB45B);
            }
            break;
        case Icon::jump:
            b.oval(0.14f, 0.24f, 0.4f, 0.18f, 0x9A6440, LV_OPA_COVER, 0.06f);
            b.ring(-0.12f, 0.1f, 0.26f, 0.05f, 0xFFD95A, 200, 340);
            b.oval(-0.34f, 0.2f, 0.12f, 0.12f, 0xFFB45B);
            break;
        case Icon::memory:
            b.oval(-0.16f, -0.16f, 0.26f, 0.26f, 0xFF6B6B, LV_OPA_COVER, 0.06f);
            b.oval(0.16f, -0.16f, 0.26f, 0.26f, 0xFFD95A, LV_OPA_COVER, 0.06f);
            b.oval(-0.16f, 0.16f, 0.26f, 0.26f, 0x8FB8FF, LV_OPA_COVER, 0.06f);
            b.oval(0.16f, 0.16f, 0.26f, 0.26f, 0x7DDBA3, LV_OPA_COVER, 0.06f);
            break;
        case Icon::tree:  // family tree: three linked hearts
            b.line(0, -0.18f, -0.22f, 0.16f, 0.05f, 0xC9935E);
            b.line(0, -0.18f, 0.22f, 0.16f, 0.05f, 0xC9935E);
            heart(Brush{b.layer, b.cx, b.cy - 0.2f * b.s, b.s * 0.5f, b.opa});
            heart(Brush{b.layer, b.cx - 0.24f * b.s, b.cy + 0.2f * b.s, b.s * 0.4f, b.opa});
            heart(Brush{b.layer, b.cx + 0.24f * b.s, b.cy + 0.2f * b.s, b.s * 0.4f, b.opa});
            break;
        case Icon::fish:
            b.oval(-0.04f, 0, 0.56f, 0.32f, 0x8FB8FF);
            b.triangle(0.2f, 0, 0.42f, -0.18f, 0.42f, 0.18f, 0x6E95E8);
            b.oval(-0.18f, -0.04f, 0.07f, 0.07f, 0x1C1418);
            break;
        case Icon::maze:
            b.oval(0, 0, 0.76f, 0.76f, 0xC9935E, LV_OPA_COVER, 0.1f);
            b.oval(0, 0, 0.62f, 0.62f, 0x231B18, LV_OPA_COVER, 0.07f);
            b.line(-0.16f, -0.31f, -0.16f, 0.12f, 0.06f, 0xC9935E);
            b.line(0.14f, 0.31f, 0.14f, -0.12f, 0.06f, 0xC9935E);
            b.oval(-0.24f, 0.2f, 0.12f, 0.12f, 0xFF8A5B);
            break;
        case Icon::snake:
            b.ring(-0.1f, 0.06f, 0.22f, 0.12f, 0x7DDBA3, 90, 360);
            b.oval(0.12f, -0.18f, 0.2f, 0.18f, 0x7DDBA3);
            b.oval(0.15f, -0.2f, 0.05f, 0.05f, 0x1C1418);
            break;
        case Icon::hand:
            b.oval(0, 0.1f, 0.42f, 0.44f, 0xFFC9A8, LV_OPA_COVER, 0.16f);
            for (int i = 0; i < 4; ++i) b.oval(-0.15f + i * 0.1f, -0.2f, 0.09f, 0.3f, 0xFFC9A8);
            b.oval(-0.26f, 0.06f, 0.24f, 0.1f, 0xFFC9A8);
            heart(Brush{b.layer, b.cx + 0.02f * b.s, b.cy + 0.12f * b.s, b.s * 0.22f, b.opa});
            break;
        case Icon::pencil:
            b.line(-0.26f, 0.26f, 0.22f, -0.22f, 0.16f, 0xFFD95A);
            b.triangle(-0.34f, 0.34f, -0.3f, 0.18f, -0.18f, 0.3f, 0xFFE9D0);
            b.line(0.18f, -0.18f, 0.26f, -0.26f, 0.16f, 0xFF8A8A);
            break;
        case Icon::mood:
            b.oval(0, 0, 0.62f, 0.62f, 0xFFD95A);
            b.oval(-0.11f, -0.07f, 0.08f, 0.1f, 0x2A1C24);
            b.oval(0.11f, -0.07f, 0.08f, 0.1f, 0x2A1C24);
            b.ring(0, 0.02f, 0.16f, 0.05f, 0x2A1C24, 20, 160);
            break;
        case Icon::santa_hat:
            b.triangle(-0.3f, 0.22f, 0.3f, 0.22f, 0.2f, -0.34f, 0xE84A5F);
            b.triangle(0.06f, -0.1f, 0.2f, -0.34f, 0.34f, -0.04f, 0xC7364C);
            b.oval(0, 0.24f, 0.7f, 0.16f, 0xFFF6EE, LV_OPA_COVER, 0.08f);
            b.oval(0.34f, -0.04f, 0.16f, 0.16f, 0xFFF6EE);
            break;
        case Icon::rare_egg:
        case Icon::heart_egg: {
            const bool heart_one = icon == Icon::heart_egg;
            b.oval(0, 0.04f, 0.5f, 0.64f, heart_one ? 0xFFD3E0 : 0xD9C8FF);
            b.oval(-0.08f, -0.12f, 0.12f, 0.16f, 0xFFFFFF, LV_OPA_60);
            if (heart_one) {
                heart(Brush{b.layer, b.cx, b.cy + 0.1f * b.s, b.s * 0.34f, b.opa});
            } else {
                b.oval(0.1f, 0.14f, 0.1f, 0.1f, 0xFFD95A);
                b.oval(-0.1f, 0.22f, 0.07f, 0.07f, 0x8FE3B0);
                b.oval(0.02f, -0.02f, 0.06f, 0.06f, 0xFF8A8A);
            }
            break;
        }
        default:
            if (icon >= Icon::forest) scene(b, static_cast<int>(icon) - static_cast<int>(Icon::forest));
            break;
    }
}

}  // namespace icons
