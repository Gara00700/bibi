#include "together.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

#include "bibi_fonts.h"
#include "home_view.h"
#include "icons.h"
#include "ui.h"

namespace {

constexpr int side = 466, center = side / 2;
constexpr int most_points = 3000;   // about 12 KB to send

TogetherHooks hooks;
lv_obj_t *menu_panel, *hand_panel, *draw_panel, *mood_panel;
lv_obj_t *hand_pad, *hand_status;
lv_obj_t *canvas, *draw_status, *swatches[drawing_colors];
lv_obj_t *mood_status;
uint8_t *canvas_pixels;
bool holding, partner_holding;
uint32_t pressed_at;
// Sofa and Igor next to the heart, painted from the flat's sprites.
constexpr int hero_w = 90, hero_h = 120;
lv_obj_t *hero_canvas[2];
uint16_t *hero_pixels[2];
bool heroes_happy = false;

void paint_heroes(bool happy) {
    for (int who = 0; who < 2; ++who) {
        if (!hero_pixels[who]) {
            hero_pixels[who] = static_cast<uint16_t *>(std::malloc(hero_w * hero_h * 2));
            if (!hero_pixels[who]) return;
            lv_canvas_set_buffer(hero_canvas[who], hero_pixels[who], hero_w, hero_h, LV_COLOR_FORMAT_RGB565);
        }
        home_view_paint_hero(hero_pixels[who], hero_w, hero_h, who, happy);
        lv_obj_invalidate(hero_canvas[who]);
    }
    heroes_happy = happy;
}

void free_heroes() {
    for (int who = 0; who < 2; ++who) {
        if (!hero_pixels[who]) continue;
        lv_canvas_set_buffer(hero_canvas[who], nullptr, 0, 0, LV_COLOR_FORMAT_RGB565);
        std::free(hero_pixels[who]);
        hero_pixels[who] = nullptr;
    }
}

void pulse_pad(int strength) {
    // One beat: the glow swells and goes.
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, hand_pad);
    lv_anim_set_values(&anim, strength, 0);
    lv_anim_set_duration(&anim, 380);
    lv_anim_set_path_cb(&anim, lv_anim_path_ease_out);
    lv_anim_set_exec_cb(&anim, [](void *object, int32_t value) {
        lv_obj_set_style_shadow_width(static_cast<lv_obj_t *>(object), value * 2, 0);
        lv_obj_set_style_shadow_spread(static_cast<lv_obj_t *>(object), value / 3, 0);
    });
    lv_anim_start(&anim);
}
lv_timer_t *status_timer;

// The drawing: strokes as they will be sent.
uint8_t *strokes;
size_t strokes_size;
size_t stroke_count_at;   // where the point count of the current stroke is
int stroke_points, total_points, color_index = 1;
lv_point_t last_point;

constexpr uint32_t palette[drawing_colors] = {0xFFF4EA, 0xFF8A5B, 0xFF5E87, 0xFFD95A, 0x7DDBA3, 0x8FB8FF};

lv_obj_t *full_panel(lv_obj_t *screen) {
    lv_obj_t *panel = lv_obj_create(screen);
    lv_obj_remove_style_all(panel);
    lv_obj_set_size(panel, side, side);
    lv_obj_center(panel);
    lv_obj_set_scrollable(panel, false);
    lv_obj_set_style_bg_color(panel, lv_color_hex(ui::background), 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    lv_obj_set_hidden(panel, true);
    return panel;
}

void touched() {
    if (hooks.touched) hooks.touched();
}

void show_only(lv_obj_t *panel) {
    for (lv_obj_t *other : {menu_panel, hand_panel, draw_panel, mood_panel})
        lv_obj_set_hidden(other, other != panel);
    if (panel) lv_obj_move_foreground(panel);
    if (panel == menu_panel || panel == mood_panel) ui::pop_in(panel);
}

// A round button with an icon drawn in it and a caption below.
lv_obj_t *icon_button(lv_obj_t *parent, icons::Icon icon, const char *caption, int x, int y, int size,
                      lv_event_cb_t clicked, void *data) {
    lv_obj_t *button = lv_button_create(parent);
    lv_obj_remove_style_all(button);
    lv_obj_set_size(button, size, size);
    lv_obj_align(button, LV_ALIGN_CENTER, x, y);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(ui::surface_high), 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(ui::accent_soft), LV_STATE_PRESSED);
    lv_obj_set_user_data(button, reinterpret_cast<void *>(static_cast<intptr_t>(icon)));
    lv_obj_add_event_cb(button, [](lv_event_t *event) {
        lv_obj_t *target = lv_event_get_current_target_obj(event);
        lv_area_t area;
        lv_obj_get_coords(target, &area);
        icons::draw(lv_event_get_layer(event),
                    static_cast<icons::Icon>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(target))),
                    (area.x1 + area.x2 + 1) / 2.0f, (area.y1 + area.y2 + 1) / 2.0f, lv_area_get_width(&area) * 0.6f,
                    ui::surface_high);
    }, LV_EVENT_DRAW_POST, nullptr);
    lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, data);
    if (caption) {
        lv_obj_t *text = ui::label(parent, caption, &bibi_font_16, ui::muted, 0);
        lv_obj_align(text, LV_ALIGN_CENTER, x, y + size / 2 + 12);
    }
    return button;
}

// ---------------------------------------------------------------- moods

void draw_mood_face(lv_layer_t *layer, int mood, float cx, float cy, float size) {
    static const uint32_t colors[mood_count] = {0xFFD95A, 0xFF8EA4, 0xC3A6EF, 0x9DB8FF,
                                                0x8FB8FF, 0xFF6B6B, 0xFFB45B, 0x7DDBA3};
    const float r = size / 2;
    lv_draw_rect_dsc_t rect;
    lv_draw_rect_dsc_init(&rect);
    rect.radius = LV_RADIUS_CIRCLE;
    rect.bg_opa = LV_OPA_COVER;
    rect.bg_color = lv_color_hex(colors[(mood - 1) % mood_count]);
    auto oval = [&](float x, float y, float w, float h, uint32_t color) {
        rect.bg_color = lv_color_hex(color);
        const lv_area_t area = {static_cast<int32_t>(x - w / 2), static_cast<int32_t>(y - h / 2),
                                static_cast<int32_t>(x + w / 2), static_cast<int32_t>(y + h / 2)};
        lv_draw_rect(layer, &rect, &area);
    };
    oval(cx, cy, size, size, colors[(mood - 1) % mood_count]);
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = lv_color_hex(0x2A1C24);
    line.width = static_cast<int32_t>(std::fmax(2.0f, size / 16));
    line.round_start = line.round_end = 1;
    auto stroke = [&](float x1, float y1, float x2, float y2) {
        line.p1 = {static_cast<lv_value_precise_t>(x1), static_cast<lv_value_precise_t>(y1)};
        line.p2 = {static_cast<lv_value_precise_t>(x2), static_cast<lv_value_precise_t>(y2)};
        lv_draw_line(layer, &line);
    };
    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.color = lv_color_hex(0x2A1C24);
    arc.width = line.width;
    arc.rounded = 1;
    auto mouth = [&](float y, float radius, float from, float to) {
        arc.center = {static_cast<int32_t>(cx), static_cast<int32_t>(y)};
        arc.radius = static_cast<uint16_t>(radius);
        arc.start_angle = from;
        arc.end_angle = to;
        lv_draw_arc(layer, &arc);
    };
    const float ex = r * 0.36f, ey = cy - r * 0.16f, es = r * 0.18f;
    switch (mood) {
        case 2:  // love: heart-red eyes
            oval(cx - ex, ey, es * 1.4f, es * 1.4f, 0xE0406C);
            oval(cx + ex, ey, es * 1.4f, es * 1.4f, 0xE0406C);
            break;
        case 4:  // tired: closed eyes
        case 8:  // ill
            stroke(cx - ex - es * 0.6f, ey, cx - ex + es * 0.6f, ey);
            stroke(cx + ex - es * 0.6f, ey, cx + ex + es * 0.6f, ey);
            break;
        default:
            oval(cx - ex, ey, es, es * 1.2f, 0x2A1C24);
            oval(cx + ex, ey, es, es * 1.2f, 0x2A1C24);
            break;
    }
    switch (mood) {
        case 1:
        case 2: mouth(cy + r * 0.06f, r * 0.42f, 20, 160); break;           // smile
        case 3:                                                             // missing: small mouth, a tear
            stroke(cx - r * 0.14f, cy + r * 0.4f, cx + r * 0.14f, cy + r * 0.4f);
            oval(cx + ex, ey + es * 1.5f, es * 0.6f, es * 0.9f, 0x6EC6FF);
            break;
        case 4: oval(cx, cy + r * 0.4f, r * 0.22f, r * 0.26f, 0x2A1C24); break;  // yawning
        case 5: mouth(cy + r * 0.72f, r * 0.34f, 205, 335); break;          // frown
        case 6:                                                             // angry brows and frown
            stroke(cx - ex - es, ey - es * 1.6f, cx - ex + es, ey - es * 0.8f);
            stroke(cx + ex + es, ey - es * 1.6f, cx + ex - es, ey - es * 0.8f);
            mouth(cy + r * 0.72f, r * 0.34f, 205, 335);
            break;
        case 7: stroke(cx - r * 0.26f, cy + r * 0.38f, cx + r * 0.26f, cy + r * 0.38f); break;  // busy
        default:                                                            // ill: wavy mouth
            stroke(cx - r * 0.3f, cy + r * 0.4f, cx - r * 0.1f, cy + r * 0.32f);
            stroke(cx - r * 0.1f, cy + r * 0.32f, cx + r * 0.1f, cy + r * 0.44f);
            stroke(cx + r * 0.1f, cy + r * 0.44f, cx + r * 0.3f, cy + r * 0.36f);
            break;
    }
}

void mood_clicked(lv_event_t *event) {
    touched();
    const int mood = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event)));
    if (hooks.mood) hooks.mood(mood);
}

void build_mood(lv_obj_t *screen) {
    mood_panel = full_panel(screen);
    ui::label(mood_panel, "Как ты?", &bibi_font_26, ui::text, -16);
    mood_status = ui::label(mood_panel, "Половинка увидит", &bibi_font_16, ui::muted, 18);
    for (int i = 0; i < mood_count; ++i) {
        const float angle = (-90 + 45 * i) * 0.0174533f;
        const int x = static_cast<int>(std::lround(std::cos(angle) * 158));
        const int y = static_cast<int>(std::lround(std::sin(angle) * 158)) - 10;
        lv_obj_t *button = lv_button_create(mood_panel);
        lv_obj_remove_style_all(button);
        lv_obj_set_size(button, 64, 64);
        lv_obj_align(button, LV_ALIGN_CENTER, x, y);
        lv_obj_set_user_data(button, reinterpret_cast<void *>(static_cast<intptr_t>(i + 1)));
        lv_obj_add_event_cb(button, [](lv_event_t *event) {
            lv_obj_t *target = lv_event_get_current_target_obj(event);
            lv_area_t area;
            lv_obj_get_coords(target, &area);
            const int mood = static_cast<int>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(target)));
            const bool down = lv_obj_has_state(target, LV_STATE_PRESSED);
            draw_mood_face(lv_event_get_layer(event), mood, (area.x1 + area.x2 + 1) / 2.0f,
                           (area.y1 + area.y2 + 1) / 2.0f, down ? 56 : 60);
        }, LV_EVENT_DRAW_MAIN, nullptr);
        lv_obj_add_event_cb(button, mood_clicked, LV_EVENT_CLICKED, reinterpret_cast<void *>(static_cast<intptr_t>(i + 1)));
        lv_obj_t *caption = ui::label(mood_panel, mood_word(i + 1), &bibi_font_16, ui::muted, 0);
        lv_obj_align(caption, LV_ALIGN_CENTER, x, y + 44);
    }
}

// ---------------------------------------------------------------- hand

void update_hand() {
    if (!hand_pad) return;
    const bool both = holding && partner_holding;
    lv_obj_set_style_border_color(hand_pad, lv_color_hex(both ? 0xFF5E87 : holding ? ui::accent : ui::surface_high), 0);
    lv_obj_set_style_bg_color(hand_pad, lv_color_hex(both ? 0x3A1724 : ui::surface), 0);
    lv_label_set_text(hand_status, both ? "Вы держитесь за руки" :
                      holding ? (partner_holding ? "" : "Ждём, когда половинка приложит палец") :
                      partner_holding ? "Половинка держит тебя за руку!" :
                      "Стучи по сердцу — у половинки застучит. Держи — возьмёшь за руку");
    if (both) {
        // A heartbeat on the pad.
        lv_anim_t anim;
        lv_anim_init(&anim);
        lv_anim_set_var(&anim, hand_pad);
        lv_anim_set_values(&anim, 0, 18);
        lv_anim_set_duration(&anim, 420);
        lv_anim_set_playback_duration(&anim, 480);
        lv_anim_set_repeat_count(&anim, LV_ANIM_REPEAT_INFINITE);
        lv_anim_set_exec_cb(&anim, [](void *object, int32_t value) {
            lv_obj_set_style_shadow_width(static_cast<lv_obj_t *>(object), value * 2, 0);
            lv_obj_set_style_shadow_spread(static_cast<lv_obj_t *>(object), value / 3, 0);
        });
        lv_anim_start(&anim);
    } else {
        lv_anim_delete(hand_pad, nullptr);
        lv_obj_set_style_shadow_width(hand_pad, 0, 0);
    }
    if (both != heroes_happy || !hero_pixels[0]) paint_heroes(both);
}

void hand_pressed(lv_event_t *event) {
    const lv_event_code_t code = lv_event_get_code(event);
    touched();
    const bool down = code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING;
    if (down == holding) return;
    holding = down;
    const uint32_t now = lv_tick_get();
    if (down) {
        pressed_at = now;
    } else if (now - pressed_at < 300) {
        // A tap: one beat here and on the partner's keychain.
        if (hooks.tap) hooks.tap();
        pulse_pad(14);
    }
    if (hooks.hand) hooks.hand(holding);
    update_hand();
}

void build_hand(lv_obj_t *screen) {
    hand_panel = full_panel(screen);
    ui::label(hand_panel, "Сердце", &bibi_font_20, ui::text, -190);
    for (int who = 0; who < 2; ++who) {
        hero_canvas[who] = lv_canvas_create(hand_panel);
        lv_obj_set_size(hero_canvas[who], hero_w, hero_h);
        lv_obj_align(hero_canvas[who], LV_ALIGN_CENTER, who ? 62 : -62, -100);
        lv_obj_set_clickable(hero_canvas[who], false);
    }
    hand_status = ui::label(hand_panel, "", &bibi_font_16, ui::muted, -6);
    lv_obj_set_width(hand_status, 320);
    lv_obj_set_style_text_align(hand_status, LV_TEXT_ALIGN_CENTER, 0);
    hand_pad = lv_obj_create(hand_panel);
    lv_obj_remove_style_all(hand_pad);
    lv_obj_set_size(hand_pad, 150, 150);
    lv_obj_align(hand_pad, LV_ALIGN_CENTER, 0, 100);
    lv_obj_set_style_radius(hand_pad, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(hand_pad, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(hand_pad, 6, 0);
    lv_obj_set_style_border_opa(hand_pad, LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_color(hand_pad, lv_color_hex(0xFF5E87), 0);
    lv_obj_set_style_shadow_opa(hand_pad, LV_OPA_60, 0);
    lv_obj_set_clickable(hand_pad, true);
    lv_obj_add_event_cb(hand_pad, [](lv_event_t *event) {
        lv_obj_t *target = lv_event_get_current_target_obj(event);
        lv_area_t area;
        lv_obj_get_coords(target, &area);
        icons::draw(lv_event_get_layer(event), icons::Icon::heart, (area.x1 + area.x2 + 1) / 2.0f,
                    (area.y1 + area.y2 + 1) / 2.0f, 74, ui::surface);
    }, LV_EVENT_DRAW_POST, nullptr);
    for (lv_event_code_t code : {LV_EVENT_PRESSED, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST})
        lv_obj_add_event_cb(hand_pad, hand_pressed, code, nullptr);
}

// ---------------------------------------------------------------- drawing

void select_color(int index) {
    color_index = index;
    for (int i = 0; i < drawing_colors; ++i) {
        lv_obj_set_style_border_width(swatches[i], i == index ? 4 : 0, 0);
        lv_obj_set_size(swatches[i], i == index ? 40 : 32, i == index ? 40 : 32);
    }
}

void clear_drawing() {
    if (canvas_pixels) lv_canvas_fill_bg(canvas, lv_color_hex(0x000000), LV_OPA_COVER);
    strokes_size = 0;
    total_points = stroke_points = 0;
    if (strokes) {
        strokes[0] = 'B';
        strokes[1] = 'D';
        strokes[2] = 1;
        strokes_size = 3;
    }
}

void put16(uint8_t *at, int value) {
    at[0] = static_cast<uint8_t>(value & 0xFF);
    at[1] = static_cast<uint8_t>(value >> 8);
}

void add_point(lv_point_t p) {
    if (!strokes || total_points >= most_points) return;
    put16(strokes + strokes_size, LV_CLAMP(0, p.x, side - 1));
    put16(strokes + strokes_size + 2, LV_CLAMP(0, p.y, side - 1));
    strokes_size += 4;
    ++stroke_points;
    ++total_points;
    put16(strokes + stroke_count_at, stroke_points);
}

void paint_segment(lv_point_t a, lv_point_t b) {
    if (!canvas_pixels) return;
    lv_layer_t layer;
    lv_canvas_init_layer(canvas, &layer);
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = lv_color_hex(palette[color_index]);
    line.width = 8;
    line.round_start = line.round_end = 1;
    line.p1 = {static_cast<lv_value_precise_t>(a.x), static_cast<lv_value_precise_t>(a.y)};
    line.p2 = {static_cast<lv_value_precise_t>(b.x), static_cast<lv_value_precise_t>(b.y)};
    if (a.x == b.x && a.y == b.y) line.p2.x += 1;  // a dot
    lv_draw_line(&layer, &line);
    lv_canvas_finish_layer(canvas, &layer);
}

void canvas_touched(lv_event_t *event) {
    const lv_event_code_t code = lv_event_get_code(event);
    touched();
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    if (code == LV_EVENT_PRESSED) {
        if (!strokes || total_points >= most_points) return;
        // A new stroke: colour, then its point count.
        strokes[strokes_size++] = static_cast<uint8_t>(color_index);
        stroke_count_at = strokes_size;
        strokes_size += 2;
        stroke_points = 0;
        add_point(p);
        paint_segment(p, p);
        last_point = p;
    } else if (code == LV_EVENT_PRESSING) {
        if (std::abs(p.x - last_point.x) + std::abs(p.y - last_point.y) < 4) return;
        if (total_points >= most_points) {
            together_say("Холст полон, отправляй");
            return;
        }
        add_point(p);
        paint_segment(last_point, p);
        last_point = p;
    }
}

void build_draw(lv_obj_t *screen) {
    draw_panel = full_panel(screen);
    canvas = lv_canvas_create(draw_panel);
    lv_obj_set_size(canvas, side, side);
    lv_obj_set_pos(canvas, 0, 0);
    lv_obj_set_clickable(canvas, true);
    for (lv_event_code_t code : {LV_EVENT_PRESSED, LV_EVENT_PRESSING})
        lv_obj_add_event_cb(canvas, canvas_touched, code, nullptr);
    // Colours along the top edge.
    for (int i = 0; i < drawing_colors; ++i) {
        const float angle = (-90 + (i - 2.5f) * 17) * 0.0174533f;
        lv_obj_t *swatch = lv_button_create(draw_panel);
        lv_obj_remove_style_all(swatch);
        lv_obj_set_style_radius(swatch, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(swatch, lv_color_hex(palette[i]), 0);
        lv_obj_set_style_bg_opa(swatch, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(swatch, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_border_opa(swatch, LV_OPA_COVER, 0);
        lv_obj_set_ext_click_area(swatch, 8);
        lv_obj_align(swatch, LV_ALIGN_CENTER, static_cast<int>(std::cos(angle) * 190),
                     static_cast<int>(std::sin(angle) * 190));
        lv_obj_add_event_cb(swatch, [](lv_event_t *event) {
            touched();
            select_color(static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event))));
        }, LV_EVENT_CLICKED, reinterpret_cast<void *>(static_cast<intptr_t>(i)));
        swatches[i] = swatch;
    }
    auto text_button = [](const char *text, int x, uint32_t color, lv_event_cb_t clicked) {
        lv_obj_t *button = lv_button_create(draw_panel);
        lv_obj_remove_style_all(button);
        lv_obj_set_size(button, 128, 48);
        lv_obj_align(button, LV_ALIGN_CENTER, x, 168);
        lv_obj_set_style_radius(button, 24, 0);
        lv_obj_set_style_bg_color(button, lv_color_hex(color), 0);
        lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
        lv_obj_t *caption = ui::label(button, text, &bibi_font_20, color == ui::accent ? 0x1A0F0A : ui::text, 0);
        lv_obj_center(caption);
        lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, nullptr);
    };
    text_button("Стереть", -70, ui::surface_high, [](lv_event_t *) {
        touched();
        clear_drawing();
    });
    text_button("Отправить", 70, ui::accent, [](lv_event_t *) {
        touched();
        if (total_points < 3) {
            together_say("Сначала нарисуй что-нибудь");
            return;
        }
        if (hooks.send_drawing) hooks.send_drawing(strokes, strokes_size);
    });
    draw_status = ui::label(draw_panel, "", &bibi_font_16, ui::muted, 124);
}

void open_draw() {
    // The canvas and the strokes live only while drawing: about 450 KB.
    if (!canvas_pixels) {
        canvas_pixels = static_cast<uint8_t *>(std::malloc(side * side * 2));
        if (canvas_pixels) lv_canvas_set_buffer(canvas, canvas_pixels, side, side, LV_COLOR_FORMAT_RGB565);
    }
    if (!strokes) strokes = static_cast<uint8_t *>(std::malloc(3 + most_points * 4 + 3 * most_points));
    if (!canvas_pixels || !strokes) {
        together_say("Не хватает памяти для холста");
        return;
    }
    clear_drawing();
    select_color(color_index);
    lv_label_set_text(draw_status, "Рисуй пальцем");
    show_only(draw_panel);
}

void free_draw() {
    if (canvas_pixels) {
        lv_canvas_set_buffer(canvas, nullptr, 0, 0, LV_COLOR_FORMAT_RGB565);
        std::free(canvas_pixels);
        canvas_pixels = nullptr;
    }
    std::free(strokes);
    strokes = nullptr;
    strokes_size = 0;
}

// ---------------------------------------------------------------- menu

void build_menu(lv_obj_t *screen) {
    menu_panel = full_panel(screen);
    lv_obj_add_event_cb(menu_panel, [](lv_event_t *) { together_close(); }, LV_EVENT_GESTURE, nullptr);
    ui::label(menu_panel, "Вместе", &bibi_font_26, ui::text, -16);
    ui::label(menu_panel, "с половинкой", &bibi_font_16, ui::muted, 16);
    struct Item { icons::Icon icon; const char *name; int x, y; int which; };
    static const Item items[] = {
        {icons::Icon::hand, "Сердце", 0, -150, 0}, {icons::Icon::pencil, "Рисунок", 150, -8, 1},
        {icons::Icon::mood, "Настроение", 0, 128, 2}, {icons::Icon::heart, "Скучаю", -150, -8, 3},
    };
    for (const Item &item : items)
        icon_button(menu_panel, item.icon, item.name, item.x, item.y - 12, 82, [](lv_event_t *event) {
            touched();
            switch (static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event)))) {
                case 0: if (hooks.open_hand) hooks.open_hand(); break;
                case 1: open_draw(); break;
                case 2: show_only(mood_panel); break;
                default: if (hooks.wave) hooks.wave(); break;
            }
        }, reinterpret_cast<void *>(static_cast<intptr_t>(item.which)));
}

}  // namespace

const char *mood_word(int mood) {
    static const char *const words[mood_count] = {"Радуюсь", "Люблю", "Скучаю", "Нет сил",
                                                  "Грущу",   "Злюсь", "Много дел", "Болею"};
    return mood >= 1 && mood <= mood_count ? words[mood - 1] : "";
}

uint32_t drawing_color(int index) { return palette[index >= 0 && index < drawing_colors ? index : 0]; }

void together_init(lv_obj_t *screen, const TogetherHooks &with) {
    hooks = with;
    build_menu(screen);
    build_hand(screen);
    build_draw(screen);
    build_mood(screen);
    status_timer = lv_timer_create([](lv_timer_t *timer) {
        lv_timer_pause(timer);
        if (!lv_obj_is_hidden(draw_panel)) lv_label_set_text(draw_status, "Рисуй пальцем");
        if (!lv_obj_is_hidden(mood_panel)) lv_label_set_text(mood_status, "Половинка увидит");
    }, 2200, nullptr);
    lv_timer_pause(status_timer);
}

void together_open() {
    free_draw();
    show_only(menu_panel);
}

void together_open_hand() {
    holding = false;
    partner_holding = false;
    show_only(hand_panel);
    update_hand();
}

void together_open_draw() { open_draw(); }

void together_open_mood() { show_only(mood_panel); }

bool together_open_now() {
    if (!menu_panel) return false;
    for (lv_obj_t *panel : {menu_panel, hand_panel, draw_panel, mood_panel})
        if (!lv_obj_is_hidden(panel)) return true;
    return false;
}

bool together_holding() { return holding && !lv_obj_is_hidden(hand_panel); }

void together_close() {
    if (!menu_panel) return;
    if (holding && hooks.hand) hooks.hand(false);
    holding = partner_holding = false;
    lv_anim_delete(hand_pad, nullptr);
    free_heroes();
    free_draw();
    show_only(nullptr);
}

void together_hand_partner(bool held) {
    if (held == partner_holding) return;
    partner_holding = held;
    if (!lv_obj_is_hidden(hand_panel)) update_hand();
}

void together_heart_beat() {
    if (!hand_pad || lv_obj_is_hidden(hand_panel)) return;
    pulse_pad(20);
}

void together_say(const char *text) {
    lv_obj_t *target = !lv_obj_is_hidden(draw_panel) ? draw_status : !lv_obj_is_hidden(mood_panel) ? mood_status :
                       !lv_obj_is_hidden(hand_panel) ? hand_status : nullptr;
    if (!target) return;
    lv_label_set_text(target, text);
    lv_timer_reset(status_timer);
    lv_timer_resume(status_timer);
}
