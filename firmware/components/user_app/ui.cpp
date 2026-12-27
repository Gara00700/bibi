#include "ui.h"
#include "home_actor.h"
#ifndef BIBI_SIMULATOR
#include "esp_heap_caps.h"
#endif

#include <cmath>
#include <cstdlib>

#include "bibi_fonts.h"

namespace ui {

lv_obj_t *clock_label, *battery_ring, *couple_pill, *couple_label, *couple_icon;
lv_obj_t *notice, *notice_title, *notice_icon;
lv_obj_t *settings_panel, *settings_list, *volume_value, *vibration_value, *me_value, *near_value, *wifi_value, *update_value;
lv_obj_t *reset_panel, *reset_hint;
lv_obj_t *pairing_panel, *pairing_steps, *pairing_title, *pairing_instruction, *pairing_qr_card, *pairing_qr,
    *pairing_code_label, *pairing_hint;
lv_obj_t *wifi_panel, *wifi_steps, *wifi_title, *wifi_instruction, *wifi_qr_card, *wifi_qr, *wifi_label, *wifi_hint,
    *wifi_footer;
lv_obj_t *update_panel, *update_ring, *update_label, *update_hint;
lv_obj_t *welcome_panel, *welcome_disk;

namespace {

constexpr int row_height = 74;
constexpr int row_width = 318;
constexpr int list_height = 330;

void draw_heart(lv_event_t *event) {
    lv_obj_t *object = lv_event_get_current_target_obj(event);
    if (!lv_obj_get_user_data(object)) return;
    lv_area_t area;
    lv_obj_get_coords(object, &area);
    const int cx = (area.x1 + area.x2) / 2, cy = (area.y1 + area.y2) / 2 + 1;
    auto *layer = lv_event_get_layer(event);
    lv_draw_rect_dsc_t round;
    lv_draw_rect_dsc_init(&round);
    round.bg_color = lv_color_hex(love);
    round.radius = LV_RADIUS_CIRCLE;
    for (int side = -1; side <= 1; side += 2) {
        const lv_area_t lobe = {cx + side * 5 - 6, cy - 9, cx + side * 5 + 5, cy + 2};
        lv_draw_rect(layer, &round, &lobe);
    }
    lv_draw_triangle_dsc_t tip;
    lv_draw_triangle_dsc_init(&tip);
    tip.color = lv_color_hex(love);
    tip.p[0] = {static_cast<lv_value_precise_t>(cx - 11), static_cast<lv_value_precise_t>(cy - 2)};
    tip.p[1] = {static_cast<lv_value_precise_t>(cx + 11), static_cast<lv_value_precise_t>(cy - 2)};
    tip.p[2] = {static_cast<lv_value_precise_t>(cx), static_cast<lv_value_precise_t>(cy + 10)};
    lv_draw_triangle(layer, &tip);
}

lv_obj_t *box(lv_obj_t *parent) {
    lv_obj_t *object = lv_obj_create(parent);
    lv_obj_remove_style_all(object);
    lv_obj_set_scrollable(object, false);
    lv_obj_set_clickable(object, false);
    return object;
}

lv_obj_t *disk(lv_obj_t *parent, int size, uint32_t color) {
    lv_obj_t *object = box(parent);
    lv_obj_set_size(object, size, size);
    lv_obj_set_style_radius(object, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(object, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(object, LV_OPA_COVER, 0);
    return object;
}

lv_obj_t *symbol(lv_obj_t *parent, const char *glyph, const lv_font_t *font, uint32_t color) {
    lv_obj_t *object = lv_label_create(parent);
    lv_label_set_text(object, glyph);
    lv_obj_set_style_text_font(object, font, 0);
    lv_obj_set_style_text_color(object, lv_color_hex(color), 0);
    lv_obj_center(object);
    return object;
}

void on_click(lv_event_t *event) {
    action(static_cast<Action>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event))));
}

lv_obj_t *pill_button(lv_obj_t *parent, const char *text_value, int x, int y, int width, uint32_t fill,
                      uint32_t ink, Action id) {
    lv_obj_t *button = lv_button_create(parent);
    lv_obj_remove_style_all(button);
    lv_obj_set_size(button, width, 54);
    lv_obj_align(button, LV_ALIGN_CENTER, x, y);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(fill), 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_70, LV_STATE_PRESSED);
    lv_obj_add_event_cb(button, on_click, LV_EVENT_CLICKED, reinterpret_cast<void *>(static_cast<intptr_t>(id)));
    lv_obj_t *caption = label(button, text_value, &bibi_font_20, ink, 0);
    lv_obj_center(caption);
    return button;
}

lv_obj_t *panel(lv_obj_t *screen) {
    lv_obj_t *object = box(screen);
    lv_obj_set_size(object, lv_pct(100), lv_pct(100));
    lv_obj_center(object);
    lv_obj_set_clickable(object, true);
    lv_obj_set_style_bg_color(object, lv_color_hex(background), 0);
    lv_obj_set_style_bg_opa(object, LV_OPA_COVER, 0);
    lv_obj_set_hidden(object, true);
    return object;
}

lv_obj_t *steps(lv_obj_t *parent, int y) {
    lv_obj_t *row = box(parent);
    lv_obj_set_size(row, LV_SIZE_CONTENT, 8);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, 6, 0);
    for (int i = 0; i < 3; ++i) {
        lv_obj_t *dot = disk(row, 8, surface_high);
        lv_obj_set_hidden(dot, true);
    }
    lv_obj_align(row, LV_ALIGN_CENTER, 0, y);
    return row;
}

// Two small pixel stages beside a fixed QR. Reuse the apartment's characters.
constexpr int gw = 96, gh = 156;
struct Guide {
    lv_obj_t *panel, *canvas, *card;
    uint16_t *pixels;
    bool sofa;
    bool centered;
};
Guide guides[4]{};
home::Frame *stage;
uint16_t guide_lut[256];
constexpr uint32_t night = 0x211932;

void *guide_memory(size_t bytes) {
#ifdef BIBI_SIMULATOR
    return std::malloc(bytes);
#else
    return heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#endif
}

void guide_tick(lv_timer_t *) {
    using namespace home;
    const uint32_t t = lv_tick_get();
    for (auto &g : guides) {
        if (!g.canvas || lv_obj_is_hidden(g.panel)) continue;
        const bool waiting = lv_obj_is_hidden(g.card);
        if (waiting != g.centered) {
            g.centered = waiting;
            lv_obj_align(g.canvas, LV_ALIGN_CENTER, (g.sofa ? -1 : 1) * (waiting ? 50 : 158), 4);
        }
        const int phase = (t / 160 + (g.sofa ? 0 : 6)) % 24;
        ActorDraw a;
        a.who = g.sofa ? Who::sofa : Who::igor;
        a.x = 16; a.y = 48;
        a.face = g.sofa ? Face::right : Face::left;
        a.frame = phase % 4;
        if (phase < 6) {
            a.face = Face::front;
            a.pose = Pose::wave;
            a.mouth = Mouth::open;
        } else if (waiting) {
            a.pose = Pose::hold;
            a.item = g.sofa ? Item::key : Item::phone;
        } else {
            a.pose = Pose::hand_out;
            a.lift = phase == 8 ? 2 : phase == 9 ? 1 : 0;
        }
        a.shadow = false;
        stage->clear(0);
        draw_actor(*stage, a, t);
        if (phase < 9) stage->blit(HS_HEART, 12, 3 - phase / 3);
        for (int y = 0; y < gh; ++y)
            for (int x = 0; x < gw; ++x)
                g.pixels[y * gw + x] = guide_lut[stage->at(x / 3, y / 3)];
        lv_obj_invalidate(g.canvas);
    }
}

void dress_guide(lv_obj_t *panel, lv_obj_t *card, lv_obj_t *speech, int first) {
    lv_obj_set_style_bg_color(panel, lv_color_hex(night), 0);
    lv_obj_set_style_bg_color(speech, lv_color_hex(0xFFF0D6), 0);
    lv_obj_set_style_bg_opa(speech, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(speech, lv_color_hex(0x361F37), 0);
    lv_obj_set_style_pad_hor(speech, 12, 0);
    lv_obj_set_style_pad_ver(speech, 6, 0);
    lv_obj_set_style_radius(speech, 10, 0);
    if (!stage) {
        stage = static_cast<home::Frame *>(guide_memory(sizeof(home::Frame)));
        if (!stage) return;
        home::relight(home::Light{}, guide_lut);
        guide_lut[0] = 0x20C6;
        lv_timer_create(guide_tick, 160, nullptr);
    }
    for (int i = 0; i < 2; ++i) {
        auto &g = guides[first + i];
        g.panel = panel; g.card = card; g.sofa = !i;
        g.pixels = static_cast<uint16_t *>(guide_memory(gw * gh * sizeof(uint16_t)));
        if (!g.pixels) continue;
        g.canvas = lv_canvas_create(panel);
        lv_canvas_set_buffer(g.canvas, g.pixels, gw, gh, LV_COLOR_FORMAT_RGB565);
        lv_obj_set_clickable(g.canvas, false);
        lv_obj_align(g.canvas, LV_ALIGN_CENTER, i ? 158 : -158, 4);
        lv_canvas_fill_bg(g.canvas, lv_color_hex(night), LV_OPA_COVER);
    }
}

lv_obj_t *qr_card(lv_obj_t *parent, lv_obj_t **qr, const char *data, int y) {
    lv_obj_t *card = box(parent);
    lv_obj_set_size(card, 208, 208);
    lv_obj_align(card, LV_ALIGN_CENTER, 0, y);
    lv_obj_set_style_radius(card, 16, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(0xFFF8F1), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    *qr = lv_qrcode_create(card);
    lv_qrcode_set_size(*qr, 172);
    lv_qrcode_set_dark_color(*qr, lv_color_hex(0x1A1210));
    lv_qrcode_set_light_color(*qr, lv_color_hex(0xFFF8F1));
    lv_qrcode_set_quiet_zone(*qr, false);
    if (data) lv_qrcode_set_data(*qr, data);
    lv_obj_center(*qr);
    return card;
}

lv_obj_t *settings_row(lv_obj_t *list, const char *glyph, const char *title, lv_obj_t **value, Action id,
                       uint32_t tint = accent) {
    lv_obj_t *row = lv_button_create(list);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, row_width, row_height);
    lv_obj_set_style_radius(row, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(row, lv_color_hex(surface_high), 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_snappable(row, true);
    lv_obj_add_event_cb(row, on_click, LV_EVENT_CLICKED, reinterpret_cast<void *>(static_cast<intptr_t>(id)));
    lv_obj_t *icon = disk(row, 50, tint == danger ? 0x3A1717 : accent_soft);
    lv_obj_align(icon, LV_ALIGN_LEFT_MID, 12, 0);
    symbol(icon, glyph, &lv_font_montserrat_24, tint);
    lv_obj_t *name = lv_label_create(row);
    lv_label_set_text(name, title);
    lv_obj_set_style_text_font(name, &bibi_font_20, 0);
    lv_obj_set_style_text_color(name, lv_color_hex(tint == danger ? danger : text), 0);
    lv_obj_align(name, LV_ALIGN_LEFT_MID, 76, value ? -11 : 0);
    if (value) {
        *value = lv_label_create(row);
        lv_label_set_text(*value, "");
        lv_obj_set_style_text_font(*value, &bibi_font_16, 0);
        lv_obj_set_style_text_color(*value, lv_color_hex(muted), 0);
        lv_obj_align(*value, LV_ALIGN_LEFT_MID, 76, 14);
    }
    return row;
}

void settings_scrolled(lv_event_t *) { refresh_settings_rows(); }

}  // namespace

lv_obj_t *label(lv_obj_t *parent, const char *text_value, const lv_font_t *font, uint32_t color, int y) {
    lv_obj_t *object = lv_label_create(parent);
    lv_label_set_text(object, text_value);
    lv_obj_set_style_text_font(object, font, 0);
    lv_obj_set_style_text_color(object, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(object, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_max_width(object, 300, 0);
    lv_label_set_long_mode(object, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_align(object, LV_ALIGN_CENTER, 0, y);
    return object;
}

void build_home(lv_obj_t *screen) {
    battery_ring = lv_arc_create(screen);
    lv_obj_remove_style_all(battery_ring);
    lv_obj_set_size(battery_ring, 448, 448);
    lv_obj_center(battery_ring);
    lv_arc_set_bg_angles(battery_ring, 236, 304);
    lv_arc_set_range(battery_ring, 0, 100);
    lv_arc_set_value(battery_ring, 0);
    lv_obj_set_style_arc_width(battery_ring, 5, LV_PART_MAIN);
    lv_obj_set_style_arc_color(battery_ring, lv_color_hex(surface_high), LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(battery_ring, true, LV_PART_MAIN);
    lv_obj_set_style_arc_width(battery_ring, 5, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(battery_ring, lv_color_hex(accent), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(battery_ring, true, LV_PART_INDICATOR);
    lv_obj_set_clickable(battery_ring, false);

    clock_label = label(screen, "", &bibi_font_20, text, -196);

    couple_pill = box(screen);
    lv_obj_set_size(couple_pill, LV_SIZE_CONTENT, 40);
    lv_obj_set_style_radius(couple_pill, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(couple_pill, lv_color_hex(surface), 0);
    lv_obj_set_style_bg_opa(couple_pill, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(couple_pill, 18, 0);
    lv_obj_set_style_pad_column(couple_pill, 9, 0);
    lv_obj_set_flex_flow(couple_pill, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(couple_pill, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    couple_icon = lv_label_create(couple_pill);
    lv_obj_set_style_text_font(couple_icon, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(couple_icon, lv_color_hex(accent), 0);
    couple_label = lv_label_create(couple_pill);
    lv_obj_set_style_text_font(couple_label, &bibi_font_16, 0);
    lv_obj_set_style_text_color(couple_label, lv_color_hex(text), 0);
    lv_obj_align(couple_pill, LV_ALIGN_CENTER, 0, 158);
    set_couple_line("", 0);

    notice = box(screen);
    lv_obj_set_size(notice, LV_SIZE_CONTENT, 58);
    lv_obj_set_style_radius(notice, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(notice, lv_color_hex(surface_high), 0);
    lv_obj_set_style_bg_opa(notice, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(notice, lv_color_hex(0x3D2F28), 0);
    lv_obj_set_style_border_width(notice, 1, 0);
    lv_obj_set_style_pad_left(notice, 12, 0);
    lv_obj_set_style_pad_right(notice, 22, 0);
    lv_obj_set_style_pad_column(notice, 10, 0);
    lv_obj_set_flex_flow(notice, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(notice, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *icon_disk = disk(notice, 38, 0x3A1724);
    lv_obj_add_event_cb(icon_disk, draw_heart, LV_EVENT_DRAW_POST, nullptr);
    notice_icon = lv_image_create(icon_disk);
    lv_image_set_scale(notice_icon, 64);  // 116 px reaction art shown at ~29 px
    lv_obj_center(notice_icon);
    notice_title = lv_label_create(notice);
    lv_obj_set_style_text_font(notice_title, &bibi_font_20, 0);
    lv_obj_set_style_text_color(notice_title, lv_color_hex(text), 0);
    lv_obj_align(notice, LV_ALIGN_CENTER, 0, 150);
    lv_obj_set_hidden(notice, true);
}

void build_panels(lv_obj_t *screen, const char *web_url) {
    // Settings: a round list like on a watch. Rows snap to the middle.
    settings_panel = panel(screen);
    label(settings_panel, "Настройки", &bibi_font_16, muted, -192);
    settings_list = box(settings_panel);
    lv_obj_set_size(settings_list, 360, list_height);
    lv_obj_center(settings_list);
    lv_obj_set_scrollable(settings_list, true);
    lv_obj_set_scroll_dir(settings_list, LV_DIR_VER);
    lv_obj_set_scroll_snap_y(settings_list, LV_SCROLL_SNAP_CENTER);
    lv_obj_set_scrollbar_mode(settings_list, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_flex_flow(settings_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(settings_list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_ver(settings_list, (list_height - row_height) / 2, 0);
    lv_obj_set_style_pad_row(settings_list, 6, 0);
    settings_row(settings_list, LV_SYMBOL_VOLUME_MAX, "Громкость", &volume_value, Action::volume);
    settings_row(settings_list, LV_SYMBOL_AUDIO, "Проверить звук", nullptr, Action::speaker_test);
    settings_row(settings_list, LV_SYMBOL_BELL, "Вибрация", &vibration_value, Action::vibration);
    settings_row(settings_list, LV_SYMBOL_EDIT, "Я в Биби", &me_value, Action::me_toggle);
    settings_row(settings_list, LV_SYMBOL_BLUETOOTH, "Рядом", &near_value, Action::near_toggle);
    settings_row(settings_list, LV_SYMBOL_PLAY, "Знакомство", nullptr, Action::introduction);
    settings_row(settings_list, LV_SYMBOL_WIFI, "Wi-Fi", &wifi_value, Action::wifi_setup);
    settings_row(settings_list, LV_SYMBOL_HOME, "Мой Биби", nullptr, Action::my_bibi);
    settings_row(settings_list, LV_SYMBOL_REFRESH, "Обновление", &update_value, Action::update_check);
    settings_row(settings_list, LV_SYMBOL_CLOSE, "Отвязать", nullptr, Action::reset_open, danger);
    lv_obj_add_event_cb(settings_list, settings_scrolled, LV_EVENT_SCROLL, nullptr);
    label(settings_panel, "PWR — назад", &bibi_font_16, muted, 192);

    // Unpairing.
    reset_panel = panel(screen);
    lv_obj_t *warning = disk(reset_panel, 64, 0x3A1717);
    lv_obj_align(warning, LV_ALIGN_CENTER, 0, -128);
    symbol(warning, LV_SYMBOL_WARNING, &lv_font_montserrat_26, danger);
    label(reset_panel, "Отвязать Биби?", &bibi_font_26, text, -66);
    label(reset_panel, "Он забудет вашу пару и покажет новый код. Фото останутся на сайте.",
          &bibi_font_16, muted, -10);
    reset_hint = label(reset_panel, "", &bibi_font_16, danger, 42);
    pill_button(reset_panel, "Отмена", -76, 104, 140, surface_high, text, Action::reset_cancel);
    pill_button(reset_panel, "Отвязать", 76, 104, 140, danger, 0x1A0B0B, Action::reset_confirm);

    // Pairing and "my BIBI".
    pairing_panel = panel(screen);
    lv_obj_add_event_cb(pairing_panel, on_click, LV_EVENT_CLICKED, reinterpret_cast<void *>(static_cast<intptr_t>(Action::pairing_close)));
    pairing_steps = steps(pairing_panel, -202);
    pairing_title = label(pairing_panel, "", &bibi_font_20, accent, -177);
    pairing_instruction = label(pairing_panel, "", &bibi_font_16, text, -139);
    pairing_qr_card = qr_card(pairing_panel, &pairing_qr, web_url, -6);
    pairing_code_label = label(pairing_panel, "", &bibi_font_26, accent, 124);
    lv_obj_set_style_text_letter_space(pairing_code_label, 3, 0);
    pairing_hint = label(pairing_panel, "", &bibi_font_16, muted, 158);

    // Wi-Fi setup.
    wifi_panel = panel(screen);
    wifi_steps = steps(wifi_panel, -202);
    wifi_title = label(wifi_panel, "", &bibi_font_20, accent, -177);
    wifi_instruction = label(wifi_panel, "", &bibi_font_16, text, -139);
    wifi_qr_card = qr_card(wifi_panel, &wifi_qr, nullptr, -6);
    wifi_label = label(wifi_panel, "", &bibi_font_26, accent, 124);
    wifi_hint = label(wifi_panel, "", &bibi_font_16, text, 156);
    wifi_footer = label(wifi_panel, "", &bibi_font_16, muted, 184);

    dress_guide(wifi_panel, wifi_qr_card, wifi_instruction, 0);
    dress_guide(pairing_panel, pairing_qr_card, pairing_instruction, 2);

    // Over-the-air update: a progress ring along the edge of the screen.
    update_panel = panel(screen);
    update_ring = lv_arc_create(update_panel);
    lv_obj_remove_style_all(update_ring);
    lv_obj_set_size(update_ring, 440, 440);
    lv_obj_center(update_ring);
    lv_arc_set_rotation(update_ring, 270);
    lv_arc_set_bg_angles(update_ring, 0, 360);
    lv_arc_set_range(update_ring, 0, 100);
    lv_obj_set_style_arc_width(update_ring, 10, LV_PART_MAIN);
    lv_obj_set_style_arc_color(update_ring, lv_color_hex(surface_high), LV_PART_MAIN);
    lv_obj_set_style_arc_width(update_ring, 10, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(update_ring, lv_color_hex(accent), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(update_ring, true, LV_PART_INDICATOR);
    lv_obj_set_clickable(update_ring, false);
    // The little house with gears and falling data: update_fx.cpp.
    label(update_panel, "Обновляем Биби", &bibi_font_20, text, -178);
    update_label = label(update_panel, "0%", &bibi_font_26, accent, 96);
    update_hint = label(update_panel, "Не выключай Биби", &bibi_font_16, muted, 132);

    // Welcome after pairing.
    welcome_panel = panel(screen);
    welcome_disk = disk(welcome_panel, 50, accent);
    lv_obj_align(welcome_disk, LV_ALIGN_CENTER, 0, -54);
    symbol(welcome_disk, LV_SYMBOL_OK, &lv_font_montserrat_26, 0x1A0F0A);
    label(welcome_panel, "Биби теперь твой!", &bibi_font_26, text, 58);
    label(welcome_panel, "Можно отправить первое фото", &bibi_font_16, muted, 94);
}

void set_battery(int percent) {
    if (!battery_ring) return;
    lv_arc_set_value(battery_ring, LV_CLAMP(0, percent, 100));
    lv_obj_set_style_arc_color(battery_ring, lv_color_hex(percent <= 15 ? danger : accent), LV_PART_INDICATOR);
}

void set_steps(lv_obj_t *row, int current, int total) {
    for (int i = 0; i < 3; ++i) {
        lv_obj_t *dot = lv_obj_get_child(row, i);
        lv_obj_set_hidden(dot, i >= total);
        const bool active = i + 1 == current;
        lv_obj_set_width(dot, active ? 24 : 8);
        lv_obj_set_style_bg_color(dot, lv_color_hex(active ? accent : i + 1 < current ? muted : surface_high), 0);
    }
}

void set_couple_line(const char *text_value, int icon) {
    if (!couple_pill) return;
    lv_label_set_text(couple_label, text_value);
    lv_label_set_text(couple_icon, icon == 2 ? LV_SYMBOL_ENVELOPE : icon == 1 ? LV_SYMBOL_BULLET : "");
    lv_obj_set_hidden(couple_icon, icon == 0);
    lv_obj_set_hidden(couple_pill, !text_value[0]);
}

void show_notice(const char *title, const lv_image_dsc_t *icon, bool heart) {
    lv_label_set_text(notice_title, title);
    lv_obj_t *icon_disk = lv_obj_get_parent(notice_icon);
    lv_obj_set_hidden(icon_disk, !icon && !heart);
    lv_obj_set_user_data(icon_disk, reinterpret_cast<void *>(heart && !icon));
    lv_obj_set_hidden(notice_icon, !icon);
    if (icon) lv_image_set_src(notice_icon, icon);
    lv_obj_set_hidden(notice, false);
    lv_obj_move_foreground(notice);
    lv_anim_t rise;
    lv_anim_init(&rise);
    lv_anim_set_var(&rise, notice);
    lv_anim_set_values(&rise, 26, 0);
    lv_anim_set_duration(&rise, 320);
    lv_anim_set_path_cb(&rise, lv_anim_path_ease_out);
    lv_anim_set_exec_cb(&rise, [](void *object, int32_t y) {
        lv_obj_set_style_translate_y(static_cast<lv_obj_t *>(object), y, 0);
    });
    lv_anim_start(&rise);
}

void hide_notice() {
    if (lv_obj_is_hidden(notice)) return;
    // Slides down a little and goes.
    lv_anim_t fall;
    lv_anim_init(&fall);
    lv_anim_set_var(&fall, notice);
    lv_anim_set_values(&fall, 0, 24);
    lv_anim_set_duration(&fall, 220);
    lv_anim_set_path_cb(&fall, lv_anim_path_ease_in);
    lv_anim_set_exec_cb(&fall, [](void *object, int32_t y) {
        lv_obj_set_style_translate_y(static_cast<lv_obj_t *>(object), y, 0);
    });
    lv_anim_set_completed_cb(&fall, [](lv_anim_t *anim) {
        lv_obj_t *object = static_cast<lv_obj_t *>(anim->var);
        lv_obj_set_hidden(object, true);
        lv_obj_set_style_translate_y(object, 0, 0);
    });
    lv_anim_start(&fall);
}

namespace {
// Only one ring can be visible. Its controls are permanent LVGL objects.
// Move the whole group on one clock, without changing styles or running
// a layout pass for every coordinate of every button and caption.
struct RingItem {
    lv_obj_t *object;
    int16_t x, y, dx, dy;
};
RingItem ring_items[32];
unsigned ring_count;

void move_ring(void *, int32_t remaining) {
    for (unsigned i = 0; i < ring_count; ++i) {
        const auto &item = ring_items[i];
        lv_obj_move_to(item.object, item.x - item.dx * remaining / 1024,
                       item.y - item.dy * remaining / 1024);
    }
}

void collect_ring(lv_obj_t *panel) {
    const uint32_t count = lv_obj_get_child_count(panel);
    for (uint32_t i = 0; i < count; ++i) {
        lv_obj_t *child = lv_obj_get_child(panel, i);
        if (lv_obj_is_hidden(child)) continue;
        if (lv_obj_get_width(child) >= 400 && lv_obj_get_height(child) >= 400) {
            collect_ring(child);
            continue;
        }
        const int x = lv_obj_get_x(child), y = lv_obj_get_y(child);
        const int dx = x + (lv_obj_get_width(child) - lv_obj_get_width(panel)) / 2;
        const int dy = y + (lv_obj_get_height(child) - lv_obj_get_height(panel)) / 2;
        if (std::abs(dx) + std::abs(dy) < 60 || ring_count >= 32) continue;
        ring_items[ring_count++] = {child, static_cast<int16_t>(x), static_cast<int16_t>(y),
                                    static_cast<int16_t>(dx / 8), static_cast<int16_t>(dy / 8)};
    }
}
}  // namespace

void pop_in(lv_obj_t *panel) {
    // Restore exact endpoints even when switching pages mid-animation.
    lv_anim_delete(ring_items, move_ring);
    move_ring(nullptr, 0);
    ring_count = 0;
    lv_obj_update_layout(panel);
    collect_ring(panel);
    if (!ring_count) return;
    lv_anim_t out;
    lv_anim_init(&out);
    lv_anim_set_var(&out, ring_items);
    lv_anim_set_values(&out, 1024, 0);
    lv_anim_set_duration(&out, 260);
    lv_anim_set_path_cb(&out, lv_anim_path_ease_out);
    lv_anim_set_exec_cb(&out, move_ring);
    lv_anim_set_completed_cb(&out, [](lv_anim_t *) { ring_count = 0; });
    if (!lv_anim_start(&out)) {
        move_ring(nullptr, 0);
        ring_count = 0;
    }
}

void set_update_progress(int percent) {
    lv_arc_set_value(update_ring, LV_CLAMP(0, percent, 100));
    if (percent >= 100) {
        lv_label_set_text(update_label, "Готово!");
        lv_label_set_text(update_hint, "Биби перезапускается…");
    } else {
        lv_label_set_text_fmt(update_label, "%d%%", percent);
        lv_label_set_text(update_hint, "Не выключай Биби");
    }
}

void play_welcome() {
    lv_anim_t reveal;
    lv_anim_init(&reveal);
    lv_anim_set_var(&reveal, welcome_disk);
    lv_anim_set_values(&reveal, 40, 136);
    lv_anim_set_duration(&reveal, 760);
    lv_anim_set_path_cb(&reveal, lv_anim_path_overshoot);
    lv_anim_set_exec_cb(&reveal, [](void *object, int32_t size) {
        lv_obj_set_size(static_cast<lv_obj_t *>(object), size, size);
    });
    lv_anim_start(&reveal);
}

void refresh_settings_rows() {
    lv_area_t list_area;
    lv_obj_get_coords(settings_list, &list_area);
    const int middle = (list_area.y1 + list_area.y2) / 2;
    const uint32_t count = lv_obj_get_child_count(settings_list);
    for (uint32_t i = 0; i < count; ++i) {
        lv_obj_t *row = lv_obj_get_child(settings_list, i);
        lv_area_t area;
        lv_obj_get_coords(row, &area);
        // Rows outside the viewport need no new styles until they enter it.
        if (area.y2 < list_area.y1 || area.y1 > list_area.y2) continue;
        // translate_x moves the row itself, so measure from its untranslated top.
        const int distance = (area.y1 + area.y2) / 2 - middle;
        // Eight brightness steps are enough; rows are restyled only when their
        // step or curve offset changes, which keeps scrolling smooth.
        const int far = LV_MIN(8, std::abs(distance) * 8 / 190);
        const int curve = distance * distance / 900;
        const bool centered = std::abs(distance) < row_height / 2;
        const intptr_t key = far | curve << 4 | (centered ? 1 << 30 : 0);
        if (reinterpret_cast<intptr_t>(lv_obj_get_user_data(row)) == key + 1) continue;
        lv_obj_set_user_data(row, reinterpret_cast<void *>(key + 1));
        // Rows follow the curve of the round screen and fade towards its edge.
        const int base = (lv_obj_get_width(settings_list) - lv_obj_get_width(row)) / 2;
        lv_obj_move_to(row, base + curve, lv_obj_get_y(row));
        lv_obj_set_style_bg_opa(row, centered ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        const bool risky = i + 1 == count;
        const lv_color_t dim = lv_color_hex(0x3A322D);
        const uint8_t mix = static_cast<uint8_t>(far * 255 / 8);
        lv_obj_set_style_text_color(lv_obj_get_child(row, 1),
                                    lv_color_mix(dim, lv_color_hex(risky ? danger : text), mix), 0);
        // Colour changes instead of opacity: opacity on a widget with children
        // makes LVGL render it through an extra layer.
        lv_obj_t *icon = lv_obj_get_child(row, 0);
        lv_obj_set_style_bg_color(icon, lv_color_mix(lv_color_hex(background),
                                  lv_color_hex(risky ? 0x3A1717 : accent_soft), mix), 0);
        lv_obj_set_style_text_color(lv_obj_get_child(icon, 0),
                                    lv_color_mix(dim, lv_color_hex(risky ? danger : accent), mix), 0);
        if (lv_obj_get_child_count(row) > 2)
            lv_obj_set_style_text_color(lv_obj_get_child(row, 2), lv_color_mix(dim, lv_color_hex(muted), mix), 0);
    }
}

void scroll_settings_to(int row, bool animate) {
    lv_obj_t *target = lv_obj_get_child(settings_list, row);
    if (target) lv_obj_scroll_to_view(target, animate ? LV_ANIM_ON : LV_ANIM_OFF);
    lv_obj_update_snap(settings_list, animate ? LV_ANIM_ON : LV_ANIM_OFF);
    refresh_settings_rows();
}

}  // namespace ui
