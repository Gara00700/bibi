#include "power_fx.h"

#include <cmath>
#include <cstdlib>
#include <initializer_list>

#include "bibi_fonts.h"
#include "home_actor.h"
#ifndef BIBI_SIMULATOR
#include "esp_heap_caps.h"
#endif
#include "ui.h"

namespace {

constexpr int side = 466, center = side / 2;
// The battery in the middle of the overlay.
constexpr int body_w = 112, body_h = 142, body_x = center - body_w / 2, body_y = 143, inner = 10;
constexpr int body_bottom = body_y + body_h;
// The cable comes up from the bottom edge, where the USB port is.
constexpr int plug_top = 372, plug_h = 28, cable_w = 14;
constexpr int pulse_count = 5, spark_count = 8;
constexpr uint32_t energy = 0x79E7EE, charge_green = 0x90E6AA, low_red = 0xFF6971;
constexpr uint32_t charge_bg = 0x131C21, full_bg = 0x13201A, neutral_bg = 0x211A1E;

enum class Mode : uint8_t { none, plugged, unplugged, full, low };
Mode mode = Mode::none;
uint32_t started;
int shown_percent;
home::Who charge_hero = home::Who::igor;

constexpr int scene_width = 112, scene_height = 70, scene_zoom = 3;
constexpr uint32_t walk_ms = 690, connected_at = 1050, fade_at = 1520, fade_ms = 520;
home::Frame *scene_frame;
uint16_t *scene_pixels;
uint16_t scene_colors[HOME_PALETTE_SIZE];
lv_obj_t *scene_canvas, *battery_panel;

lv_obj_t *overlay, *title, *subtitle, *level_label, *body, *cap, *fill, *glow, *symbol, *cable, *plug, *prongs[2];
lv_obj_t *pulses[pulse_count], *sparks[spark_count];
lv_timer_t *timer;
// Home screen.
lv_obj_t *home_spark;
lv_timer_t *home_timer;
bool home_charging, home_visible;
int home_percent = -1;

lv_obj_t *rect(lv_obj_t *parent, int w, int h, uint32_t color, int radius) {
    lv_obj_t *object = lv_obj_create(parent);
    lv_obj_remove_style_all(object);
    lv_obj_set_clickable(object, false);
    lv_obj_set_scrollable(object, false);
    lv_obj_set_size(object, w, h);
    lv_obj_set_style_radius(object, radius, 0);
    lv_obj_set_style_bg_color(object, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(object, LV_OPA_COVER, 0);
    return object;
}

float ease_out(float t) {
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    return 1 - (1 - t) * (1 - t) * (1 - t);
}

void *scene_alloc(size_t size) {
#ifdef BIBI_SIMULATOR
    return std::malloc(size);
#else
    return heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#endif
}

void ellipse(home::Frame &frame, int cx, int cy, int rx, int ry, uint8_t color) {
    for (int y = -ry; y <= ry; ++y)
        for (int x = -rx; x <= rx; ++x)
            if (x * x * ry * ry + y * y * rx * rx <= rx * rx * ry * ry)
                frame.put(cx + x, cy + y, color);
}

void draw_charge_scene(uint32_t t) {
    using namespace home;
    Frame &f = *scene_frame;
    f.rect(0, 0, scene_width - 1, scene_height - 1, HC_CLEAR);
    // A small pool of light under the character and the charging stand.
    ellipse(f, 58, 60, 47, 8, HC_INK_SOFT);
    ellipse(f, 82, 59, 22, 5, HC_INK);
    f.rect(73, 54, 91, 59, HC_LILAC_D);
    f.rect(70, 58, 94, 60, HC_INK);
    f.rect(72, 58, 92, 58, HC_LILAC);
    f.rect(80, 16, 85, 26, HC_PINK_D);
    f.rect(81, 17, 84, 20, HC_INK);
    ellipse(f, 83, 39, 18, 18, HC_INK);
    ellipse(f, 83, 39, 16, 16, HC_PINK_D);
    ellipse(f, 82, 38, 15, 15, HC_PINK);
    ellipse(f, 82, 38, 11, 11, HC_INK);
    const bool connected = t >= connected_at;
    ellipse(f, 82, 38, 9, 9, connected ? HC_GREEN_D : HC_LAPTOP_D);
    if (connected) {
        f.blit(HS_HEART_S, 80, 35);
        f.put(86, 33, HC_WHITE);
    } else {
        f.line(77, 35, 82, 32, 0, HC_INK_SOFT);
    }
    f.rect(66, 49, 71, 52, HC_INK);

    ActorDraw hero;
    hero.who = charge_hero;
    hero.x = t < walk_ms ? 20 + static_cast<int>(34 * ease_out(t / static_cast<float>(walk_ms)))
                         : 54 + static_cast<int>(4 * ease_out((t - walk_ms) / static_cast<float>(connected_at - walk_ms)));
    hero.y = 62;
    hero.face = connected && t >= connected_at + 260 ? Face::front : Face::right;
    hero.pose = t < walk_ms ? Pose::walk : hero.face == Face::right ? Pose::hand_out : Pose::stand;
    hero.frame = static_cast<int>(t / 95);
    hero.eyes = connected ? Eyes::happy : Eyes::open;
    hero.mouth = connected ? Mouth::grin : Mouth::smile;
    const int tip_x = connected ? 67 : hero.x + (t < walk_ms ? 2 : 8);
    const int tip_y = t < walk_ms ? 55 : 50;
    f.line(2, 67, 18, 66, 1, HC_INK);
    f.line(18, 66, tip_x - 9, 64, 1, HC_INK);
    f.line(tip_x - 9, 64, tip_x - 3, tip_y, 1, HC_INK);
    f.line(18, 65, tip_x - 9, 63, 0, HC_LAPTOP_D);
    f.line(tip_x - 9, 63, tip_x - 3, tip_y, 0, connected ? HC_GARLAND : HC_LAPTOP_D);
    draw_actor(f, hero, t);
    f.rect(tip_x - 4, tip_y - 1, tip_x, tip_y + 2, HC_INK);
    f.rect(tip_x - 3, tip_y, tip_x - 1, tip_y + 1, connected ? HC_GARLAND : HC_CREAM);
    if (connected) {
        const int pulse = static_cast<int>((t - connected_at) % 400) / 75 + 2;
        f.put(66, 50 - pulse, HC_GARLAND);
        f.put(66 - pulse, 48 - pulse, HC_WHITE);
        f.put(91 + pulse, 27 - pulse, HC_SKY3);
        f.put(92, 23 - pulse, HC_WHITE);
    }
    for (int y = 0; y < scene_height; ++y)
        for (int x = 0; x < scene_width; ++x)
            scene_pixels[y * scene_width + x] = scene_colors[f.px[y * W + x]];
    lv_obj_invalidate(scene_canvas);
}

void init_charge_scene(lv_obj_t *parent) {
    scene_frame = static_cast<home::Frame *>(scene_alloc(sizeof(home::Frame)));
    scene_pixels = static_cast<uint16_t *>(scene_alloc(scene_height * scene_width * sizeof(uint16_t)));
    if (!scene_frame || !scene_pixels) {
        std::free(scene_frame);
        std::free(scene_pixels);
        return;
    }
    for (int i = 0; i < HOME_PALETTE_SIZE; ++i)
        scene_colors[i] = lv_color_to_u16(lv_color_hex(i == HC_CLEAR ? charge_bg : home_palette_rgb[i]));
    scene_canvas = lv_canvas_create(parent);
    lv_canvas_set_buffer(scene_canvas, scene_pixels, scene_width, scene_height, LV_COLOR_FORMAT_RGB565);
    lv_image_set_pivot(scene_canvas, 0, 0);
    lv_image_set_scale(scene_canvas, LV_SCALE_NONE * scene_zoom);
    lv_image_set_antialias(scene_canvas, false);
    lv_obj_set_pos(scene_canvas, center - scene_width * scene_zoom / 2, 144);
    lv_obj_set_clickable(scene_canvas, false);
    lv_obj_set_hidden(scene_canvas, true);
}

void draw_symbol(lv_event_t *event) {
    if (mode != Mode::plugged && mode != Mode::full) return;
    lv_obj_t *target = lv_event_get_current_target_obj(event);
    lv_area_t area;
    lv_obj_get_coords(target, &area);
    const float cx = (area.x1 + area.x2) / 2.0f, cy = (area.y1 + area.y2) / 2.0f;
    if (mode == Mode::full) {
        lv_draw_line_dsc_t stroke;
        lv_draw_line_dsc_init(&stroke);
        stroke.color = lv_color_hex(0x183623);
        stroke.width = 9;
        stroke.round_start = true;
        stroke.round_end = true;
        stroke.p1 = {static_cast<lv_value_precise_t>(cx - 20), static_cast<lv_value_precise_t>(cy + 1)};
        stroke.p2 = {static_cast<lv_value_precise_t>(cx - 5), static_cast<lv_value_precise_t>(cy + 16)};
        lv_draw_line(lv_event_get_layer(event), &stroke);
        stroke.p1 = stroke.p2;
        stroke.p2 = {static_cast<lv_value_precise_t>(cx + 22), static_cast<lv_value_precise_t>(cy - 18)};
        lv_draw_line(lv_event_get_layer(event), &stroke);
        return;
    }
    lv_draw_triangle_dsc_t dsc;
    lv_draw_triangle_dsc_init(&dsc);
    dsc.color = lv_color_hex(0xEAFDFF);
    dsc.opa = LV_OPA_COVER;
    // Two triangles make a lightning bolt.
    dsc.p[0] = {static_cast<lv_value_precise_t>(cx + 10), static_cast<lv_value_precise_t>(cy - 44)};
    dsc.p[1] = {static_cast<lv_value_precise_t>(cx - 22), static_cast<lv_value_precise_t>(cy + 6)};
    dsc.p[2] = {static_cast<lv_value_precise_t>(cx + 4), static_cast<lv_value_precise_t>(cy + 6)};
    lv_draw_triangle(lv_event_get_layer(event), &dsc);
    dsc.p[0] = {static_cast<lv_value_precise_t>(cx - 10), static_cast<lv_value_precise_t>(cy + 44)};
    dsc.p[1] = {static_cast<lv_value_precise_t>(cx + 22), static_cast<lv_value_precise_t>(cy - 6)};
    dsc.p[2] = {static_cast<lv_value_precise_t>(cx - 4), static_cast<lv_value_precise_t>(cy - 6)};
    lv_draw_triangle(lv_event_get_layer(event), &dsc);
}

void set_level(float percent, uint32_t color) {
    const int room = body_h - 2 * inner;
    const int h = LV_CLAMP(0, static_cast<int>(room * percent / 100), room);
    lv_obj_set_size(fill, body_w - 2 * inner, LV_MAX(1, h));
    lv_obj_set_pos(fill, body_x + inner, body_bottom - inner - h);
    lv_obj_set_hidden(fill, h <= 0);
    lv_obj_set_style_bg_color(fill, lv_color_hex(color), 0);
    const uint32_t shade = color == energy ? 0x288BA0 : color == low_red ? 0xB8202E : 0x3C9A67;
    lv_obj_set_style_bg_grad_color(fill, lv_color_hex(shade), 0);
}

void place_cable(int drop) {
    lv_obj_set_pos(plug, center - 22, plug_top + drop);
    lv_obj_set_pos(cable, center - cable_w / 2, plug_top + plug_h + drop);
    for (int i = 0; i < 2; ++i) lv_obj_set_pos(prongs[i], center - 12 + i * 18, plug_top - 12 + drop);
}

void finish() {
    mode = Mode::none;
    lv_timer_pause(timer);
    lv_obj_set_hidden(overlay, true);
}

void tick(lv_timer_t *) {
    const uint32_t t = lv_tick_get() - started;
    switch (mode) {
        case Mode::plugged: {
            const uint32_t intro = scene_canvas ? fade_at : 0;
            if (scene_canvas && t < fade_at) {
                draw_charge_scene(t);
                break;
            }
            if (scene_canvas && t < fade_at + fade_ms) {
                const float fade = ease_out((t - fade_at) / static_cast<float>(fade_ms));
                draw_charge_scene(t);
                lv_obj_set_style_opa(scene_canvas, static_cast<lv_opa_t>(255 * (1 - fade)), 0);
                lv_obj_set_style_opa(battery_panel, static_cast<lv_opa_t>(255 * fade), 0);
                lv_obj_set_hidden(battery_panel, false);
            } else if (scene_canvas && !lv_obj_is_hidden(scene_canvas)) {
                lv_obj_set_hidden(scene_canvas, true);
                lv_obj_set_style_opa(battery_panel, LV_OPA_COVER, 0);
                lv_obj_set_hidden(battery_panel, false);
            }
            const uint32_t flow = t - intro;
            place_cable(static_cast<int>(150 * (1 - ease_out(flow / 450.0f))));
            const float filled = ease_out((static_cast<float>(flow) - 120) / 1250.0f);
            set_level(shown_percent * filled, energy);
            for (int i = 0; i < pulse_count; ++i) {
                const bool on = flow > 420;
                lv_obj_set_hidden(pulses[i], !on);
                if (!on) continue;
                const float path = side + 10 - plug_top + 22;
                const float phase = std::fmod((flow - 420) * 0.32f + i * path / pulse_count, path);
                const int y = side + 10 - static_cast<int>(phase);
                lv_obj_set_pos(pulses[i], center - 4, y - 12);
                // Brighter as it reaches the battery.
                lv_obj_set_style_bg_opa(pulses[i], static_cast<lv_opa_t>(120 + 135 * phase / path), 0);
            }
            const float beat = 0.5f + 0.5f * std::sin(t / 160.0f);
            lv_obj_set_style_shadow_width(glow, static_cast<int32_t>(12 + 26 * beat * filled), 0);
            lv_obj_set_style_shadow_opa(glow, static_cast<lv_opa_t>(90 + 120 * filled), 0);
            if (flow > 2650) finish();
            break;
        }
        case Mode::unplugged:
            place_cable(static_cast<int>(160 * ease_out(t / 500.0f)));
            for (lv_obj_t *pulse : pulses) lv_obj_set_hidden(pulse, true);
            lv_obj_set_style_shadow_width(glow, static_cast<int32_t>(20 * (1 - ease_out(t / 600.0f))), 0);
            if (t > 1600) finish();
            break;
        case Mode::full: {
            set_level(100, charge_green);
            for (int i = 0; i < spark_count; ++i) {
                // Sparkles fly out from the battery and fade.
                const float k = std::fmod(t / 900.0f + i / static_cast<float>(spark_count), 1.0f);
                const float angle = i * 6.2832f / spark_count + t / 1500.0f;
                const float r = 70 + 90 * k;
                const int y = body_y + body_h / 2 + static_cast<int>(std::sin(angle) * r) - 5;
                lv_obj_set_hidden(sparks[i], y < 133);
                if (y < 133) continue;
                lv_obj_set_pos(sparks[i], center + static_cast<int>(std::cos(angle) * r) - 5, y);
                lv_obj_set_style_bg_opa(sparks[i], static_cast<lv_opa_t>(255 * (1 - k)), 0);
            }
            lv_obj_set_style_shadow_width(glow, static_cast<int32_t>(24 + 12 * std::sin(t / 200.0f)), 0);
            if (t > 3000) finish();
            break;
        }
        case Mode::low: {
            // A red sliver that blinks, and a plug outline bobbing below.
            const bool on = (t / 380) % 2 == 0;
            set_level(LV_MAX(3, shown_percent), low_red);
            lv_obj_set_hidden(fill, !on);
            lv_obj_set_style_border_color(body, lv_color_hex(on ? low_red : 0x6B5A50), 0);
            place_cable(static_cast<int>(8 + 8 * std::sin(t / 220.0f)));
            if (t > 3200) finish();
            break;
        }
        case Mode::none:
            break;
    }
}

void start(Mode which, const char *heading, const char *line, int percent) {
    mode = which;
    started = lv_tick_get();
    shown_percent = LV_CLAMP(0, percent, 100);
    lv_label_set_text(title, heading);
    lv_label_set_text(subtitle, line);
    lv_label_set_text_fmt(level_label, "%d%%", shown_percent);
    const bool intro = which == Mode::plugged && scene_canvas;
    if (scene_canvas) {
        lv_obj_set_style_opa(scene_canvas, LV_OPA_COVER, 0);
        lv_obj_set_hidden(scene_canvas, !intro);
    }
    lv_obj_set_hidden(battery_panel, intro);
    lv_obj_set_style_opa(battery_panel, LV_OPA_COVER, 0);
    const uint32_t accent = which == Mode::plugged ? energy : which == Mode::low ? low_red : charge_green;
    const uint32_t surface = which == Mode::plugged ? charge_bg : which == Mode::full ? full_bg : neutral_bg;
    lv_obj_set_style_bg_color(overlay, lv_color_hex(surface), 0);
    lv_obj_set_style_bg_color(glow, lv_color_hex(surface), 0);
    lv_obj_set_style_bg_color(body, lv_color_hex(surface), 0);
    lv_obj_set_style_text_color(level_label, lv_color_hex(accent), 0);
    const bool cable_shown = which != Mode::full;
    for (lv_obj_t *part : {cable, plug, prongs[0], prongs[1]}) lv_obj_set_hidden(part, !cable_shown);
    // The plug outline of "low" is only a hint: dim and hollow.
    const bool ghost = which == Mode::low;
    for (lv_obj_t *part : {cable, plug, prongs[0], prongs[1]}) {
        lv_obj_set_style_bg_opa(part, ghost ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(part, ghost ? 3 : 0, 0);
    }
    for (lv_obj_t *pulse : pulses) lv_obj_set_hidden(pulse, true);
    for (lv_obj_t *spark : sparks) lv_obj_set_hidden(spark, which != Mode::full);
    lv_obj_set_style_border_color(body, lv_color_hex(which == Mode::low ? low_red : 0xFFF4EA), 0);
    lv_obj_set_style_shadow_color(glow, lv_color_hex(accent), 0);
    lv_obj_set_style_shadow_width(glow, which == Mode::low ? 0 : 14, 0);
    set_level(which == Mode::plugged ? 0 : shown_percent, accent);
    place_cable(which == Mode::plugged ? 150 : 0);
    lv_obj_set_hidden(overlay, false);
    lv_obj_move_foreground(overlay);
    lv_obj_invalidate(symbol);
    lv_timer_reset(timer);
    lv_timer_resume(timer);
    tick(timer);
}

// ------------------------------------------------------------ home arc

void home_tick(lv_timer_t *) {
    if (!home_visible || home_percent < 0 || (!home_charging && home_percent > 10)) {
        lv_obj_set_hidden(home_spark, true);
        return;
    }
    const uint32_t now = lv_tick_get();
    // The battery arc of the home screen: 236..304 degrees, radius 221.
    float value;
    if (home_charging) {
        // A spark runs from the start of the arc to the charge, again and again.
        value = std::fmod(now / 1400.0f, 1.0f) * LV_MAX(8, home_percent);
        lv_obj_set_style_bg_color(home_spark, lv_color_hex(energy), 0);
        lv_obj_set_style_bg_opa(home_spark, LV_OPA_COVER, 0);
    } else {
        // Little charge: the end of the arc blinks red.
        value = home_percent;
        lv_obj_set_style_bg_color(home_spark, lv_color_hex(low_red), 0);
        lv_obj_set_style_bg_opa(home_spark, (now / 600) % 2 ? LV_OPA_COVER : LV_OPA_20, 0);
    }
    const float angle = (236 + 68 * value / 100) * 0.0174533f;
    lv_obj_set_pos(home_spark, center + static_cast<int>(std::cos(angle) * 221) - 6,
                   center + static_cast<int>(std::sin(angle) * 221) - 6);
    lv_obj_set_hidden(home_spark, false);
}

}  // namespace

void power_fx_init(lv_obj_t *screen) {
    overlay = rect(screen, side, side, ui::background, 0);
    lv_obj_center(overlay);
    lv_obj_set_clickable(overlay, true);  // a tap closes it
    lv_obj_add_event_cb(overlay, [](lv_event_t *) { power_fx_hide(); }, LV_EVENT_CLICKED, nullptr);
    title = ui::label(overlay, "", &bibi_font_26, ui::text, -151);
    subtitle = ui::label(overlay, "", &bibi_font_16, ui::muted, -122);
    init_charge_scene(overlay);
    battery_panel = rect(overlay, side, side, 0, 0);
    lv_obj_set_style_bg_opa(battery_panel, LV_OPA_TRANSP, 0);
    level_label = ui::label(battery_panel, "", &bibi_font_26, ui::text, 78);
    // The glow sits behind the battery: a shadow of a rounded box.
    glow = rect(battery_panel, body_w, body_h, ui::background, 22);
    lv_obj_set_pos(glow, body_x, body_y);
    lv_obj_set_style_shadow_spread(glow, 4, 0);
    cap = rect(battery_panel, 40, 12, 0xFFF4EA, 4);
    lv_obj_set_pos(cap, center - 20, body_y - 10);
    body = rect(battery_panel, body_w, body_h, ui::background, 22);
    lv_obj_set_pos(body, body_x, body_y);
    lv_obj_set_style_border_width(body, 6, 0);
    lv_obj_set_style_border_opa(body, LV_OPA_COVER, 0);
    fill = rect(battery_panel, body_w - 2 * inner, 10, charge_green, 12);
    lv_obj_set_style_bg_grad_dir(fill, LV_GRAD_DIR_VER, 0);
    symbol = rect(battery_panel, body_w, body_h, 0, 0);
    lv_obj_set_style_bg_opa(symbol, LV_OPA_TRANSP, 0);
    lv_obj_set_pos(symbol, body_x, body_y);
    lv_obj_add_event_cb(symbol, draw_symbol, LV_EVENT_DRAW_MAIN, nullptr);
    cable = rect(battery_panel, cable_w, side - plug_top, 0x4A403A, 8);
    plug = rect(battery_panel, 44, plug_h, 0x6B5A50, 8);
    for (lv_obj_t *&prong : prongs) prong = rect(battery_panel, 6, 14, 0xC9C2BC, 2);
    for (lv_obj_t *part : {cable, plug, prongs[0], prongs[1]}) {
        lv_obj_set_style_border_color(part, lv_color_hex(0x9C8E85), 0);
        lv_obj_set_style_border_opa(part, LV_OPA_COVER, 0);
    }
    for (lv_obj_t *&pulse : pulses) {
        pulse = rect(battery_panel, 8, 24, energy, 4);
        lv_obj_set_style_shadow_color(pulse, lv_color_hex(energy), 0);
        lv_obj_set_style_shadow_width(pulse, 12, 0);
    }
    for (lv_obj_t *&spark : sparks) spark = rect(battery_panel, 10, 10, 0xFFE66B, LV_RADIUS_CIRCLE);
    lv_obj_set_hidden(overlay, true);
    timer = lv_timer_create(tick, 30, nullptr);
    lv_timer_pause(timer);

    home_spark = rect(screen, 12, 12, energy, LV_RADIUS_CIRCLE);
    lv_obj_set_style_shadow_color(home_spark, lv_color_hex(energy), 0);
    lv_obj_set_style_shadow_width(home_spark, 10, 0);
    lv_obj_set_hidden(home_spark, true);
    home_timer = lv_timer_create(home_tick, 40, nullptr);
}

void power_fx_plugged(int percent, int who) {
    charge_hero = who == 0 ? home::Who::sofa : home::Who::igor;
    start(Mode::plugged, "Зарядка началась", "Кабель подключён", percent);
}

void power_fx_unplugged(int percent) {
    start(Mode::unplugged, "Кабель отключён", "Остаток заряда", percent);
}

void power_fx_full() { start(Mode::full, "Зарядка завершена", "Кабель можно отключить", 100); }

void power_fx_low(int percent) {
    start(Mode::low, "Мало заряда", "Пора подключить кабель", percent);
}

bool power_fx_showing() { return mode != Mode::none; }

void power_fx_hide() {
    if (mode != Mode::none) finish();
}

void power_fx_home(bool charging, int percent, bool visible) {
    home_charging = charging;
    home_percent = percent;
    home_visible = visible;
    if (home_spark) {
        if (visible) lv_obj_move_foreground(home_spark);
        lv_timer_resume(home_timer);
        if (!visible || percent < 0 || (!charging && percent > 10)) {
            lv_obj_set_hidden(home_spark, true);
            lv_timer_pause(home_timer);
        }
    }
}
