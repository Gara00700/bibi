#include "update_fx.h"

#include <cmath>
#include <cstdlib>

#include "icons.h"
#include "ui.h"

namespace {

constexpr int side = 466, center = side / 2;
constexpr int face_size = 196, face_y = 232;  // the face icon and its centre
constexpr float hat_top = face_y - face_size * 0.36f;  // where the hat sits on the head
constexpr int cube_count = 6, spark_count = 10;

lv_obj_t *face, *gear_big, *gear_small, *cubes[cube_count], *sparks[spark_count];
lv_timer_t *timer;
int species, progress;
uint32_t started, done_at;
bool running, active;

lv_obj_t *box(lv_obj_t *parent, int w, int h) {
    lv_obj_t *object = lv_obj_create(parent);
    lv_obj_remove_style_all(object);
    lv_obj_set_clickable(object, false);
    lv_obj_set_scrollable(object, false);
    lv_obj_set_size(object, w, h);
    return object;
}

void draw_face(lv_event_t *event) {
    lv_layer_t *layer = lv_event_get_layer(event);
    lv_area_t area;
    lv_obj_get_coords(lv_event_get_current_target_obj(event), &area);
    const float cx = (area.x1 + area.x2) / 2.0f, cy = area.y2 - face_size / 2.0f - 4;
    icons::draw(layer, icons::species_icon(species), cx, cy, face_size, ui::background);
    // A builder's hard hat: a yellow dome with a brim and a ridge.
    lv_draw_rect_dsc_t rect;
    lv_draw_rect_dsc_init(&rect);
    rect.bg_opa = LV_OPA_COVER;
    rect.bg_color = lv_color_hex(0xFFC93C);
    rect.radius = LV_RADIUS_CIRCLE;
    const float top = cy - face_size * 0.36f;
    lv_area_t dome = {static_cast<int32_t>(cx - 50), static_cast<int32_t>(top - 34), static_cast<int32_t>(cx + 50),
                      static_cast<int32_t>(top + 40)};
    lv_draw_rect(layer, &rect, &dome);
    rect.radius = 8;
    rect.bg_color = lv_color_hex(0xF2A81D);
    lv_area_t brim = {static_cast<int32_t>(cx - 66), static_cast<int32_t>(top + 2), static_cast<int32_t>(cx + 66),
                      static_cast<int32_t>(top + 16)};
    lv_draw_rect(layer, &rect, &brim);
    rect.radius = 4;
    lv_area_t ridge = {static_cast<int32_t>(cx - 7), static_cast<int32_t>(top - 34), static_cast<int32_t>(cx + 7),
                       static_cast<int32_t>(top + 2)};
    lv_draw_rect(layer, &rect, &ridge);
}

void draw_gear(lv_event_t *event) {
    lv_obj_t *target = lv_event_get_current_target_obj(event);
    lv_area_t area;
    lv_obj_get_coords(target, &area);
    const bool big = target == gear_big;
    const float cx = (area.x1 + area.x2) / 2.0f, cy = (area.y1 + area.y2) / 2.0f;
    const float r = big ? 26 : 16;
    const int teeth = big ? 10 : 7;
    // The small gear turns the other way, faster, so the teeth seem to mesh.
    const float turn = (lv_tick_get() - started) / (big ? 900.0f : -560.0f);
    const uint32_t color = big ? 0x9C8E85 : ui::accent;
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = lv_color_hex(color);
    line.width = big ? 9 : 7;
    for (int i = 0; i < teeth; ++i) {
        const float a = turn + i * 6.2832f / teeth;
        line.p1 = {static_cast<lv_value_precise_t>(cx + std::cos(a) * r * 0.7f),
                   static_cast<lv_value_precise_t>(cy + std::sin(a) * r * 0.7f)};
        line.p2 = {static_cast<lv_value_precise_t>(cx + std::cos(a) * (r + 7)),
                   static_cast<lv_value_precise_t>(cy + std::sin(a) * (r + 7))};
        lv_draw_line(lv_event_get_layer(event), &line);
    }
    lv_draw_rect_dsc_t rect;
    lv_draw_rect_dsc_init(&rect);
    rect.radius = LV_RADIUS_CIRCLE;
    rect.bg_opa = LV_OPA_COVER;
    rect.bg_color = lv_color_hex(color);
    lv_area_t body = {static_cast<int32_t>(cx - r), static_cast<int32_t>(cy - r), static_cast<int32_t>(cx + r),
                      static_cast<int32_t>(cy + r)};
    lv_draw_rect(lv_event_get_layer(event), &rect, &body);
    rect.bg_color = lv_color_hex(ui::background);
    const float hole = r * 0.36f;
    lv_area_t middle = {static_cast<int32_t>(cx - hole), static_cast<int32_t>(cy - hole),
                        static_cast<int32_t>(cx + hole), static_cast<int32_t>(cy + hole)};
    lv_draw_rect(lv_event_get_layer(event), &rect, &middle);
}

void tick(lv_timer_t *) {
    if (!running || !active) return;
    const uint32_t t = lv_tick_get() - started;
    // The face bobs as if it nods along with the work.
    lv_obj_set_style_translate_y(face, static_cast<int32_t>(std::sin(t / 260.0f) * 5), 0);
    lv_obj_invalidate(gear_big);
    lv_obj_invalidate(gear_small);
    const float head = hat_top - 24;  // the blocks land in the hat
    for (int i = 0; i < cube_count; ++i) {
        if (done_at) {
            lv_obj_set_hidden(cubes[i], true);
            continue;
        }
        // Blocks fall from the top in a loose stream and vanish into the hat.
        const float k = std::fmod(t / 1100.0f + i / static_cast<float>(cube_count), 1.0f);
        const float x = center + std::sin(i * 2.3f) * 46 * (1 - k);
        const float y = 74 + (head - 74) * k * k;
        lv_obj_set_pos(cubes[i], static_cast<int>(x) - 7, static_cast<int>(y) - 7);
        lv_obj_set_style_bg_opa(cubes[i], static_cast<lv_opa_t>(255 * (k < 0.85f ? 1 : (1 - k) / 0.15f)), 0);
        lv_obj_set_hidden(cubes[i], false);
    }
    for (int i = 0; i < spark_count; ++i) {
        if (!done_at) {
            lv_obj_set_hidden(sparks[i], true);
            continue;
        }
        // The finish: sparkles burst from the face and fade.
        const float k = LV_MIN(1.0f, (lv_tick_get() - done_at) / 800.0f);
        const float a = i * 6.2832f / spark_count;
        const float r = 40 + 130 * k;
        lv_obj_set_pos(sparks[i], center + static_cast<int>(std::cos(a) * r) - 6,
                       face_y + static_cast<int>(std::sin(a) * r) - 6);
        lv_obj_set_style_bg_opa(sparks[i], static_cast<lv_opa_t>(255 * (1 - k)), 0);
        lv_obj_set_hidden(sparks[i], k >= 1);
    }
}

}  // namespace

void update_fx_init(lv_obj_t *panel) {
    face = box(panel, face_size + 40, face_size + 20);
    lv_obj_set_pos(face, center - (face_size + 40) / 2, face_y + face_size / 2 + 4 - (face_size + 20));
    lv_obj_add_event_cb(face, draw_face, LV_EVENT_DRAW_MAIN, nullptr);
    gear_big = box(panel, 72, 72);
    lv_obj_set_pos(gear_big, center + 84, face_y - 84);
    lv_obj_add_event_cb(gear_big, draw_gear, LV_EVENT_DRAW_MAIN, nullptr);
    gear_small = box(panel, 50, 50);
    lv_obj_set_pos(gear_small, center + 136, face_y - 32);
    lv_obj_add_event_cb(gear_small, draw_gear, LV_EVENT_DRAW_MAIN, nullptr);
    static const uint32_t colors[cube_count] = {0xFF8A5B, 0x8FB8FF, 0x7DDBA3, 0xFFD95A, 0xFF8EA4, 0xC3A6EF};
    for (int i = 0; i < cube_count; ++i) {
        cubes[i] = box(panel, 14, 14);
        lv_obj_set_style_radius(cubes[i], 4, 0);
        lv_obj_set_style_bg_color(cubes[i], lv_color_hex(colors[i]), 0);
        lv_obj_set_style_bg_opa(cubes[i], LV_OPA_COVER, 0);
        lv_obj_set_hidden(cubes[i], true);
    }
    for (lv_obj_t *&spark : sparks) {
        spark = box(panel, 12, 12);
        lv_obj_set_style_radius(spark, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(spark, lv_color_hex(0xFFE66B), 0);
        lv_obj_set_style_bg_opa(spark, LV_OPA_COVER, 0);
        lv_obj_set_hidden(spark, true);
    }
    timer = lv_timer_create(tick, 40, nullptr);
    lv_timer_pause(timer);
}

void update_fx_start(int which) {
    species = which >= 0 && which <= 4 ? which : 0;
    progress = 0;
    done_at = 0;
    started = lv_tick_get();
    running = true;
    lv_obj_invalidate(face);
    lv_timer_resume(timer);
}

void update_fx_progress(int percent) {
    progress = percent;
    if (percent >= 100 && !done_at) done_at = lv_tick_get();
}

void update_fx_active(bool on) {
    active = on;
    if (running && on) lv_timer_resume(timer);
    else lv_timer_pause(timer);
}

void update_fx_stop() {
    running = false;
    lv_timer_pause(timer);
}
