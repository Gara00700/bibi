#include "room.h"

#include <cmath>
#include <cstdlib>
#include <initializer_list>

namespace room {
namespace {

constexpr int side = 466;
constexpr int floor_y = 318;  // where the floor starts; the pet's paws stand at 352

lv_obj_t *canvas;
uint8_t *pixels;
bool painted;
Place painted_place;
Daytime painted_time;
uint8_t painted_furniture;

constexpr int particle_count = 14;
lv_obj_t *particles[particle_count];
float px[particle_count], py[particle_count], pv[particle_count], pphase[particle_count];
Weather weather = Weather::none;
uint32_t last_tick;

uint32_t blend(uint32_t a, uint32_t b, float t) {
    auto mix = [&](int shift) {
        const float x = (a >> shift & 0xFF) + ((b >> shift & 0xFF) - static_cast<float>(a >> shift & 0xFF)) * t;
        return static_cast<uint32_t>(x < 0 ? 0 : x > 255 ? 255 : x) << shift;
    };
    return mix(16) | mix(8) | mix(0);
}

struct Painter {
    lv_layer_t *layer;
    float dark;  // 0 day .. 1 night, darkens what it paints

    uint32_t tint(uint32_t color) const { return blend(color, 0x141230, dark * 0.62f); }

    void rect(int x1, int y1, int x2, int y2, uint32_t color, int radius = 0, uint32_t to = 0xFFFFFFFF,
              lv_opa_t opa = LV_OPA_COVER) const {
        lv_draw_rect_dsc_t dsc;
        lv_draw_rect_dsc_init(&dsc);
        dsc.bg_color = lv_color_hex(tint(color));
        dsc.bg_opa = opa;
        dsc.radius = radius;
        if (to != 0xFFFFFFFF) {
            dsc.bg_grad.dir = LV_GRAD_DIR_VER;
            dsc.bg_grad.stops_count = 2;
            dsc.bg_grad.stops[0].color = lv_color_hex(tint(color));
            dsc.bg_grad.stops[0].opa = opa;
            dsc.bg_grad.stops[1].color = lv_color_hex(tint(to));
            dsc.bg_grad.stops[1].opa = opa;
            dsc.bg_grad.stops[1].frac = 255;
        }
        const lv_area_t area = {x1, y1, x2, y2};
        lv_draw_rect(layer, &dsc, &area);
    }
    void oval(int cx, int cy, int w, int h, uint32_t color, lv_opa_t opa = LV_OPA_COVER) const {
        rect(cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2, color, LV_RADIUS_CIRCLE, 0xFFFFFFFF, opa);
    }
    // Raw colour, not darkened: lights and stars.
    void glow(int cx, int cy, int w, int h, uint32_t color, lv_opa_t opa) const {
        lv_draw_rect_dsc_t dsc;
        lv_draw_rect_dsc_init(&dsc);
        dsc.bg_color = lv_color_hex(color);
        dsc.bg_opa = opa;
        dsc.radius = LV_RADIUS_CIRCLE;
        const lv_area_t area = {cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2};
        lv_draw_rect(layer, &dsc, &area);
    }
    void tri(int x1, int y1, int x2, int y2, int x3, int y3, uint32_t color) const {
        lv_draw_triangle_dsc_t dsc;
        lv_draw_triangle_dsc_init(&dsc);
        dsc.p[0] = {static_cast<lv_value_precise_t>(x1), static_cast<lv_value_precise_t>(y1)};
        dsc.p[1] = {static_cast<lv_value_precise_t>(x2), static_cast<lv_value_precise_t>(y2)};
        dsc.p[2] = {static_cast<lv_value_precise_t>(x3), static_cast<lv_value_precise_t>(y3)};
        dsc.color = lv_color_hex(tint(color));
        lv_draw_triangle(layer, &dsc);
    }
    void line(int x1, int y1, int x2, int y2, int width, uint32_t color, lv_opa_t opa = LV_OPA_COVER) const {
        lv_draw_line_dsc_t dsc;
        lv_draw_line_dsc_init(&dsc);
        dsc.p1 = {static_cast<lv_value_precise_t>(x1), static_cast<lv_value_precise_t>(y1)};
        dsc.p2 = {static_cast<lv_value_precise_t>(x2), static_cast<lv_value_precise_t>(y2)};
        dsc.width = width;
        dsc.round_start = dsc.round_end = 1;
        dsc.color = lv_color_hex(tint(color));
        dsc.opa = opa;
        lv_draw_line(layer, &dsc);
    }
    void arc(int cx, int cy, int r, int width, int from, int to, uint32_t color) const {
        lv_draw_arc_dsc_t dsc;
        lv_draw_arc_dsc_init(&dsc);
        dsc.center = {cx, cy};
        dsc.radius = static_cast<uint16_t>(r);
        dsc.width = static_cast<uint16_t>(width);
        dsc.start_angle = from;
        dsc.end_angle = to;
        dsc.rounded = 1;
        dsc.color = lv_color_hex(tint(color));
        lv_draw_arc(layer, &dsc);
    }
};

void sky(const Painter &p, Daytime time, int bottom) {
    static const uint32_t top[] = {0xFFC3A0, 0x7FC3F5, 0xF2907A, 0x0E1433};
    static const uint32_t low[] = {0xFFEBCB, 0xD2EDFF, 0x7C6AA8, 0x2A3166};
    Painter raw = p;
    raw.dark = 0;
    raw.rect(0, 0, side, bottom, top[static_cast<int>(time)], 0, low[static_cast<int>(time)]);
    if (time == Daytime::night) {
        for (int i = 0; i < 40; ++i) {
            const int x = (i * 97 + 31) % side, y = (i * 53 + 17) % (bottom - 20);
            raw.glow(x, y, i % 5 ? 3 : 5, i % 5 ? 3 : 5, 0xFFFFFF, i % 3 ? 160 : 230);
        }
        raw.glow(352, 92, 54, 54, 0xFFF4D6, LV_OPA_COVER);
        raw.glow(366, 84, 46, 46, 0x1A2148, LV_OPA_COVER);  // crescent
    } else if (time == Daytime::evening) {
        raw.glow(356, bottom - 40, 70, 70, 0xFFB46A, LV_OPA_COVER);
    } else {
        raw.glow(354, 92, 74, 74, 0xFFF0A0, 90);
        raw.glow(354, 92, 52, 52, 0xFFE07A, LV_OPA_COVER);
    }
}

void window(const Painter &p, Daytime time) {
    p.rect(62, 92, 196, 232, 0xFFFFFF, 10);
    Painter raw = p;
    raw.dark = 0;
    static const uint32_t top[] = {0xFFC3A0, 0x8CCBF7, 0xF2907A, 0x101638};
    static const uint32_t low[] = {0xFFE6C4, 0xD8F0FF, 0x8C78B0, 0x2A3166};
    raw.rect(72, 102, 186, 222, top[static_cast<int>(time)], 6, low[static_cast<int>(time)]);
    if (time == Daytime::night) {
        raw.glow(150, 132, 26, 26, 0xFFF4D6, LV_OPA_COVER);
        for (int i = 0; i < 6; ++i) raw.glow(84 + i * 17, 114 + (i * 23) % 60, 3, 3, 0xFFFFFF, 200);
    } else {
        raw.glow(150, 134, 30, 30, time == Daytime::evening ? 0xFFB46A : 0xFFE07A, LV_OPA_COVER);
        raw.glow(104, 180, 46, 18, 0xFFFFFF, 200);
    }
    p.rect(127, 102, 131, 222, 0xFFFFFF);
    p.rect(72, 160, 186, 164, 0xFFFFFF);
    p.rect(56, 228, 202, 240, 0xE9D8C6, 6);
}

void fir(const Painter &p, int x, int base, int h, uint32_t color, bool snowy) {
    p.rect(x - 5, base - h / 5, x + 5, base, 0x7A4C33);
    for (int i = 0; i < 3; ++i) {
        const int top = base - h + i * h / 4, width = h / 3 + i * h / 9;
        p.tri(x - width, top + h / 3, x + width, top + h / 3, x, top, color);
        if (snowy) p.tri(x - width / 3, top + h / 9, x + width / 3, top + h / 9, x, top, 0xFFFFFF);
    }
}

void paint_place(const Painter &p, Place place, Daytime time) {
    switch (place) {
        case Place::home:
        case Place::cafe: {
            const bool cafe = place == Place::cafe;
            p.rect(0, 0, side, floor_y, cafe ? 0xF6D7C3 : 0xF2DEC8);
            if (cafe)
                for (int x = 0; x < side; x += 44) p.rect(x, 0, x + 18, floor_y, 0xF9E3D3);
            p.rect(0, 250, side, floor_y, cafe ? 0xE8BCA6 : 0xE4C9AE);
            p.rect(0, floor_y - 6, side, floor_y, 0xFFFFFF);
            window(p, time);
            if (cafe) {
                p.rect(290, 150, 420, 158, 0xA9653A, 3);
                for (int i = 0; i < 3; ++i) {
                    p.rect(300 + i * 40, 124, 326 + i * 40, 150, i == 1 ? 0xFF8A8A : 0xFFF4EA, 6);
                }
                for (int y = floor_y; y < side; y += 36)
                    for (int x = ((y - floor_y) / 36 % 2) * 36; x < side; x += 72) p.rect(x, y, x + 36, y + 36, 0xF4EDE6);
                p.rect(0, floor_y, side, side, 0xC9A48A, 0, 0xFFFFFFFF, LV_OPA_40);
            } else {
                p.rect(0, floor_y, side, side, 0xC99260, 0, 0xA9744A);
                for (int y = floor_y + 26; y < side; y += 30) p.rect(0, y, side, y + 2, 0x9A6440);
            }
            break;
        }
        case Place::forest:
        case Place::park:
        case Place::snow: {
            const bool snowy = place == Place::snow;
            sky(p, time, floor_y);
            p.oval(100, floor_y + 20, 420, 150, snowy ? 0xE2ECF6 : place == Place::park ? 0x9AD58F : 0x2E6B4A);
            p.oval(380, floor_y + 30, 380, 130, snowy ? 0xF2F7FC : place == Place::park ? 0x86CC7E : 0x3D7F57);
            if (place == Place::park) {
                for (int x : {78, 396}) {
                    p.rect(x - 6, 200, x + 6, floor_y, 0x8B5634);
                    p.oval(x, 186, 110, 96, 0x5FB46A);
                    p.oval(x - 18, 170, 60, 50, 0x7FD497);
                }
            } else {
                const uint32_t green = snowy ? 0x2F6B55 : 0x2F7A4C;
                fir(p, 58, floor_y + 6, 170, green, snowy);
                fir(p, 128, floor_y, 120, snowy ? 0x3B7D62 : 0x3E8F5A, snowy);
                fir(p, 352, floor_y, 128, snowy ? 0x3B7D62 : 0x3E8F5A, snowy);
                fir(p, 414, floor_y + 6, 176, green, snowy);
            }
            p.rect(0, floor_y, side, side, snowy ? 0xEEF4FA : place == Place::park ? 0x7CC36E : 0x4F9A57,
                   0, snowy ? 0xD6E2EE : place == Place::park ? 0x5FA35A : 0x3D7F47);
            if (place == Place::park) p.oval(233, side - 10, 260, 150, 0xE6C99A);
            break;
        }
        case Place::beach:
            sky(p, time, 250);
            p.rect(0, 240, side, floor_y, 0x2F8FD0, 0, 0x5FB6E8);
            for (int x = 30; x < side; x += 70) p.arc(x, 268, 16, 3, 200, 340, 0xFFFFFF);
            for (int x = 64; x < side; x += 70) p.arc(x, 296, 14, 3, 200, 340, 0xFFFFFF);
            p.rect(0, floor_y, side, side, 0xF6DCA8, 0, 0xE8C27E);
            p.oval(110, floor_y - 4, 170, 28, 0xF6DCA8);
            for (int i = 0; i < 4; ++i) p.oval(70 + i * 110, 400 + (i % 2) * 20, 10, 6, 0xFFF4EA);
            break;
        case Place::space: {
            Painter raw = p;
            raw.dark = 0;
            raw.rect(0, 0, side, side, 0x0B0E26, 0, 0x1C1F4A);
            for (int i = 0; i < 70; ++i) {
                const int x = (i * 131 + 7) % side, y = (i * 71 + 29) % floor_y;
                raw.glow(x, y, i % 7 ? 3 : 6, i % 7 ? 3 : 6, i % 11 ? 0xFFFFFF : 0xFFD95A, i % 4 ? 170 : 240);
            }
            raw.glow(108, 118, 96, 96, 0xC3A6EF, LV_OPA_COVER);
            raw.glow(94, 104, 34, 26, 0xD8C4FF, LV_OPA_COVER);
            p.arc(108, 118, 72, 5, 190, 350, 0xFFD95A);
            raw.glow(372, 92, 30, 30, 0x8FE3B0, LV_OPA_COVER);
            raw.rect(0, floor_y, side, side, 0x9A9CB0, 0, 0x6E7088);
            for (int i = 0; i < 5; ++i) raw.glow(60 + i * 90, 360 + (i % 3) * 26, 46 - i * 4, 14, 0x7E8098, 255);
            break;
        }
    }
}

void paint_furniture(const Painter &p, Place place, Daytime time, uint8_t furniture) {
    auto has = [&](Furniture f) { return furniture >> static_cast<int>(f) & 1; };
    const bool indoor = place == Place::home || place == Place::cafe;
    if (has(Furniture::fir_tree)) {
        fir(p, 82, 336, 170, 0x3E8F5A, place == Place::snow);
        Painter raw = p;
        raw.dark = 0;
        const uint32_t lights[] = {0xFF5E87, 0xFFD95A, 0x8FB8FF, 0x8FE3B0};
        for (int i = 0; i < 9; ++i) raw.glow(62 + (i * 37) % 44, 214 + i * 12, 8, 8, lights[i % 4], 240);
        raw.glow(82, 166, 16, 16, 0xFFD95A, LV_OPA_COVER);
    }
    if (has(Furniture::floor_lamp)) {
        if (time == Daytime::evening || time == Daytime::night) {
            Painter raw = p;
            raw.dark = 0;
            raw.glow(404, 210, 150, 150, 0xFFD98A, 40);
        }
        p.line(404, 196, 404, 332, 5, 0xB8B0A8);
        p.oval(404, 334, 46, 10, 0x8A827A);
        p.tri(378, 200, 430, 200, 404, 164, 0xFFE07A);
    }
    if (has(Furniture::picture) && indoor) {
        p.rect(292, 92, 392, 166, 0xC9935E, 6);
        p.rect(300, 100, 384, 158, 0x9AC6F3, 3);
        p.tri(306, 156, 336, 118, 366, 156, 0x6CC386);
        p.oval(368, 116, 16, 16, 0xFFD95A);
    }
    if (has(Furniture::rug)) {
        p.oval(233, 360, 330, 60, 0xE07A5A);
        p.oval(233, 360, 270, 44, 0xF3C969);
        p.oval(233, 360, 170, 24, 0xE07A5A);
    }
    if (has(Furniture::bed)) {
        p.rect(26, 310, 150, 356, 0xC98AB0, 22);
        p.rect(40, 304, 136, 334, 0xF4D7E6, 16);
    }
    if (has(Furniture::bowl)) {
        // In front of the bed, clear of the pet.
        p.oval(104, 392, 70, 16, 0x5A3A2A);
        p.rect(76, 370, 132, 390, 0x8FB8FF, 10);
        p.oval(104, 370, 56, 12, 0xC98A5A);
        p.oval(98, 367, 14, 7, 0x9A6440);
        p.oval(112, 368, 12, 7, 0xB07848);
    }
    if (has(Furniture::plant)) {
        p.oval(404, 272, 34, 62, 0x6CC386);
        p.oval(388, 290, 30, 50, 0x4FA36A);
        p.oval(420, 288, 30, 50, 0x7FD497);
        p.rect(386, 308, 422, 346, 0xD9774E, 8);
    }
    if (has(Furniture::toys)) {
        p.rect(330, 326, 382, 356, 0x8FB8FF, 6);
        p.oval(344, 320, 22, 22, 0xFF8A8A);
        p.oval(366, 318, 20, 20, 0xB9E35A);
    }
}

}  // namespace

void init(lv_obj_t *screen) {
    canvas = lv_canvas_create(screen);
    pixels = static_cast<uint8_t *>(std::malloc(side * side * 2));
    if (pixels) lv_canvas_set_buffer(canvas, pixels, side, side, LV_COLOR_FORMAT_RGB565);
    lv_obj_set_pos(canvas, 0, 0);
    lv_obj_set_clickable(canvas, false);
    lv_obj_move_to_index(canvas, 0);
    lv_obj_set_hidden(canvas, true);
    for (int i = 0; i < particle_count; ++i) {
        lv_obj_t *dot = lv_obj_create(screen);
        lv_obj_remove_style_all(dot);
        lv_obj_set_clickable(dot, false);
        lv_obj_set_scrollable(dot, false);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_move_to_index(dot, 1);
        lv_obj_set_hidden(dot, true);
        particles[i] = dot;
    }
}

void show(Place place, Daytime time, uint8_t furniture) {
    if (!canvas || !pixels) return;
    if (!painted || place != painted_place || time != painted_time || furniture != painted_furniture) {
        lv_layer_t layer;
        lv_canvas_init_layer(canvas, &layer);
        const Painter p{&layer, time == Daytime::night ? 1.0f : time == Daytime::evening ? 0.35f : 0.0f};
        paint_place(p, place, time);
        paint_furniture(p, place, time, furniture);
        lv_canvas_finish_layer(canvas, &layer);
        painted = true;
        painted_place = place;
        painted_time = time;
        painted_furniture = furniture;
        lv_obj_invalidate(canvas);
    }
    lv_obj_set_hidden(canvas, false);
}

void hide() {
    if (canvas) lv_obj_set_hidden(canvas, true);
    set_weather(Weather::none);
}

bool shown() { return canvas && !lv_obj_is_hidden(canvas); }

void set_weather(Weather kind) {
    if (kind == weather) return;
    weather = kind;
    for (int i = 0; i < particle_count; ++i) {
        lv_obj_t *dot = particles[i];
        if (!dot) continue;
        const bool on = kind != Weather::none && (kind != Weather::butterflies || i < 5) &&
                        (kind != Weather::fireflies || i < 9);
        lv_obj_set_hidden(dot, !on);
        if (!on) continue;
        px[i] = static_cast<float>(std::rand() % side);
        py[i] = static_cast<float>(std::rand() % (floor_y + 40));
        pv[i] = 0.6f + (std::rand() % 100) / 100.0f;
        pphase[i] = (std::rand() % 628) / 100.0f;
        int w = 6, h = 6;
        uint32_t color = 0xFFFFFF;
        switch (kind) {
            case Weather::rain: w = 3; h = 14; color = 0xBFE2FF; break;
            case Weather::snow: w = h = 5 + i % 4; break;
            case Weather::butterflies: w = 14; h = 10; color = i % 2 ? 0xFFB8D0 : 0xFFE07A; break;
            case Weather::fireflies: w = h = 6; color = 0xE8FF8A; break;
            default: w = h = 4; break;
        }
        lv_obj_set_size(dot, w, h);
        lv_obj_set_style_radius(dot, kind == Weather::rain ? 2 : LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, lv_color_hex(color), 0);
    }
}

void tick(uint32_t now) {
    const float dt = last_tick ? LV_MIN(100u, now - last_tick) / 1000.0f : 0.04f;
    last_tick = now;
    if (weather == Weather::none || !shown()) return;
    const float t = now / 1000.0f;
    for (int i = 0; i < particle_count; ++i) {
        lv_obj_t *dot = particles[i];
        if (!dot || lv_obj_is_hidden(dot)) continue;
        switch (weather) {
            case Weather::rain:
                py[i] += 420 * pv[i] * dt;
                px[i] -= 60 * dt;
                break;
            case Weather::snow:
                py[i] += 34 * pv[i] * dt;
                px[i] += std::sin(t * 1.3f + pphase[i]) * 18 * dt;
                break;
            case Weather::butterflies:
                px[i] += std::cos(t * 0.7f + pphase[i]) * 50 * dt;
                py[i] += std::sin(t * 2.1f + pphase[i]) * 40 * dt;
                lv_obj_set_width(dot, 4 + static_cast<int>(10 * std::fabs(std::sin(t * 9 + pphase[i]))));
                break;
            case Weather::fireflies:
                px[i] += std::cos(t * 0.5f + pphase[i]) * 14 * dt;
                py[i] += std::sin(t * 0.8f + pphase[i]) * 10 * dt;
                lv_obj_set_style_bg_opa(dot, static_cast<lv_opa_t>(120 + 120 * std::sin(t * 3 + pphase[i])), 0);
                break;
            case Weather::stars:
                lv_obj_set_style_bg_opa(dot, static_cast<lv_opa_t>(110 + 140 * std::fabs(std::sin(t * 1.7f + pphase[i]))), 0);
                break;
            default:
                break;
        }
        if (py[i] > floor_y + 60) {
            py[i] = -10;
            px[i] = static_cast<float>(std::rand() % (side + 60));
        }
        if (px[i] < -20) px[i] += side + 40;
        if (px[i] > side + 20) px[i] -= side + 40;
        if (py[i] < -20) py[i] = -20;
        lv_obj_set_pos(dot, static_cast<int32_t>(px[i]), static_cast<int32_t>(py[i]));
    }
}

Daytime daytime_at(int hour) {
    return hour >= 6 && hour < 11 ? Daytime::morning : hour >= 11 && hour < 17 ? Daytime::day :
           hour >= 17 && hour < 21 ? Daytime::evening : Daytime::night;
}

bool outdoor(Place place) {
    return place == Place::forest || place == Place::park || place == Place::beach || place == Place::snow;
}

}  // namespace room
