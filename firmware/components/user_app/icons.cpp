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

void heart(const Brush &b) {
    b.oval(-0.15f, -0.08f, 0.38f, 0.38f, health_color);
    b.oval(0.15f, -0.08f, 0.38f, 0.38f, health_color);
    b.triangle(-0.33f, 0.0f, 0.33f, 0.0f, 0, 0.36f, health_color);
}

void house(const Brush &b) {
    b.triangle(-0.4f, -0.02f, 0.4f, -0.02f, 0, -0.38f, 0xFF8A8A);
    b.oval(0, 0.18f, 0.56f, 0.4f, 0xFFE9D0, LV_OPA_COVER, 0.03f);
    b.oval(0, 0.26f, 0.16f, 0.24f, 0xC9935E, LV_OPA_COVER, 0.07f);
    b.oval(-0.16f, 0.1f, 0.06f, 0.06f, 0xFF5E87);
}


// A small round face with the ears of a species.

}  // namespace

void draw(lv_layer_t *layer, Icon icon, float cx, float cy, float size, uint32_t, lv_opa_t opa) {
    const Brush b{layer, cx, cy, size, opa};
    switch (icon) {
        case Icon::heart: heart(b); break;
        case Icon::house: house(b); break;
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
    }
}

}  // namespace icons
