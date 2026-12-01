#include "catch_game.h"

#include <cmath>
#include <cstdlib>

#include "bibi_fonts.h"
#include "icons.h"
#include "ui.h"

namespace {

constexpr int side = 466;
constexpr uint32_t length_ms = 20000;
constexpr int bone_count = 5;
constexpr int bone_size = 48;
constexpr int bowl_w = 110, bowl_h = 70, bowl_y = 330;
constexpr int catch_half_width = 58;

struct Bone {
    lv_obj_t *object;
    float x, y, speed;
    bool falling;
};

lv_obj_t *panel_obj, *bowl, *score_label, *time_ring;
Bone bones[bone_count];
lv_timer_t *timer;
catch_game_done_cb on_done;
catch_game_catch_cb on_catch;
uint32_t started, last_tick, next_spawn;
float bowl_x = side / 2.0f, tilt;
int caught, dropped;

void draw_icon(lv_event_t *event) {
    lv_obj_t *object = lv_event_get_current_target_obj(event);
    lv_area_t area;
    lv_obj_get_coords(object, &area);
    const auto icon = static_cast<icons::Icon>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(object)));
    icons::draw(lv_event_get_layer(event), icon, (area.x1 + area.x2 + 1) / 2.0f, (area.y1 + area.y2 + 1) / 2.0f,
                lv_area_get_width(&area), ui::background);
}

lv_obj_t *sprite(icons::Icon icon, int w, int h) {
    lv_obj_t *object = lv_obj_create(panel_obj);
    lv_obj_remove_style_all(object);
    lv_obj_set_size(object, w, h);
    lv_obj_set_clickable(object, false);
    lv_obj_set_user_data(object, reinterpret_cast<void *>(static_cast<intptr_t>(icon)));
    lv_obj_add_event_cb(object, draw_icon, LV_EVENT_DRAW_MAIN, nullptr);
    return object;
}

void show_score() { lv_label_set_text_fmt(score_label, "%d", caught); }

void finish() {
    lv_timer_pause(timer);
    lv_obj_set_hidden(panel_obj, true);
    if (on_done) on_done(caught, dropped);
}

void tick(lv_timer_t *) {
    const uint32_t now = lv_tick_get();
    const float dt = (now - last_tick) / 1000.0f;
    last_tick = now;
    const uint32_t elapsed = now - started;
    if (elapsed >= length_ms) {
        finish();
        return;
    }
    lv_arc_set_value(time_ring, static_cast<int32_t>(100 - elapsed * 100 / length_ms));

    // The bowl glides towards where the tilt points.
    const float target = side / 2.0f + tilt * 1.7f;
    bowl_x += (target - bowl_x) * std::fmin(1.0f, dt * 9);
    bowl_x = LV_CLAMP(110.0f, bowl_x, side - 110.0f);
    lv_obj_set_pos(bowl, static_cast<int>(bowl_x) - bowl_w / 2, bowl_y);

    // Bones come faster as the time runs out.
    const float pace = elapsed / static_cast<float>(length_ms);
    if (static_cast<int32_t>(now - next_spawn) >= 0) {
        for (Bone &bone : bones) {
            if (bone.falling) continue;
            bone.falling = true;
            bone.x = 120 + std::rand() % (side - 240);
            bone.y = 40;
            bone.speed = 130 + 130 * pace + std::rand() % 40;
            lv_obj_set_hidden(bone.object, false);
            break;
        }
        next_spawn = now + static_cast<uint32_t>(950 - 450 * pace);
    }
    for (Bone &bone : bones) {
        if (!bone.falling) continue;
        bone.y += bone.speed * dt;
        if (bone.y >= bowl_y && bone.y < bowl_y + 30 && std::fabs(bone.x - bowl_x) < catch_half_width) {
            bone.falling = false;
            lv_obj_set_hidden(bone.object, true);
            ++caught;
            show_score();
            if (on_catch) on_catch();
            continue;
        }
        if (bone.y > side - 30) {
            bone.falling = false;
            lv_obj_set_hidden(bone.object, true);
            ++dropped;
            continue;
        }
        lv_obj_set_pos(bone.object, static_cast<int>(bone.x) - bone_size / 2, static_cast<int>(bone.y) - bone_size / 2);
    }
}

}  // namespace

void catch_game_init(lv_obj_t *screen) {
    panel_obj = lv_obj_create(screen);
    lv_obj_remove_style_all(panel_obj);
    lv_obj_set_size(panel_obj, side, side);
    lv_obj_center(panel_obj);
    lv_obj_set_scrollable(panel_obj, false);
    lv_obj_set_clickable(panel_obj, true);
    lv_obj_set_style_bg_color(panel_obj, lv_color_hex(ui::background), 0);
    lv_obj_set_style_bg_opa(panel_obj, LV_OPA_COVER, 0);
    lv_obj_set_hidden(panel_obj, true);

    time_ring = lv_arc_create(panel_obj);
    lv_obj_remove_style_all(time_ring);
    lv_obj_set_size(time_ring, 452, 452);
    lv_obj_center(time_ring);
    lv_arc_set_rotation(time_ring, 270);
    lv_arc_set_bg_angles(time_ring, 0, 360);
    lv_arc_set_range(time_ring, 0, 100);
    lv_obj_set_style_arc_width(time_ring, 6, LV_PART_MAIN);
    lv_obj_set_style_arc_color(time_ring, lv_color_hex(ui::surface_high), LV_PART_MAIN);
    lv_obj_set_style_arc_width(time_ring, 6, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(time_ring, lv_color_hex(icons::fun_color), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(time_ring, true, LV_PART_INDICATOR);
    lv_obj_set_clickable(time_ring, false);

    score_label = ui::label(panel_obj, "0", &bibi_font_26, ui::text, -170);
    ui::label(panel_obj, "Наклоняй брелок", &bibi_font_16, ui::muted, -140);
    for (Bone &bone : bones) {
        bone.object = sprite(icons::Icon::bone, bone_size, bone_size);
        lv_obj_set_hidden(bone.object, true);
    }
    bowl = sprite(icons::Icon::bowl, bowl_w, bowl_h);
    timer = lv_timer_create(tick, 30, nullptr);
    lv_timer_pause(timer);
}

void catch_game_start(catch_game_done_cb done, catch_game_catch_cb catch_cb) {
    on_done = done;
    on_catch = catch_cb;
    caught = dropped = 0;
    tilt = 0;
    bowl_x = side / 2.0f;
    started = last_tick = lv_tick_get();
    next_spawn = started + 700;
    for (Bone &bone : bones) {
        bone.falling = false;
        lv_obj_set_hidden(bone.object, true);
    }
    show_score();
    lv_arc_set_value(time_ring, 100);
    lv_obj_set_hidden(panel_obj, false);
    lv_obj_move_foreground(panel_obj);
    lv_timer_reset(timer);
    lv_timer_resume(timer);
}

void catch_game_tilt(int x) { tilt = LV_CLAMP(-100, x, 100); }

bool catch_game_running() { return panel_obj && !lv_obj_is_hidden(panel_obj); }

void catch_game_stop() {
    if (!catch_game_running()) return;
    on_done = nullptr;
    finish();
}
