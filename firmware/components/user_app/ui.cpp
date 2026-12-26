#include "ui.h"

#include <cmath>
#include <cstdlib>

#include "bibi_fonts.h"
#include "icons.h"
#include "genes.h"
#include "shop.h"

namespace ui {

lv_obj_t *clock_label, *battery_ring, *couple_pill, *couple_label, *couple_icon;
lv_obj_t *notice, *notice_title, *notice_icon, *needs_layer, *care_hint;
lv_obj_t *settings_panel, *settings_list, *vibration_value, *background_value, *near_value, *wifi_value, *update_value;
lv_obj_t *care_panel, *care_name, *care_age, *care_status;
lv_obj_t *memorial_panel, *memorial_title, *memorial_text;
lv_obj_t *species_panel, *name_panel, *name_label, *name_gender, *letters_panel, *letters_name, *letters_letter,
    *passport_panel, *album_panel, *tree_panel, *tree_names[3], *tree_text;
lv_obj_t *shop_panel, *proposal_panel, *proposal_text, *wedding_panel, *wedding_title, *wedding_text;
lv_obj_t *status_panel, *games_panel, *game_label, *game_arrows;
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

lv_obj_t *qr_card(lv_obj_t *parent, lv_obj_t **qr, const char *data, int y) {
    lv_obj_t *card = box(parent);
    lv_obj_set_size(card, 204, 204);
    lv_obj_align(card, LV_ALIGN_CENTER, 0, y);
    lv_obj_set_style_radius(card, 30, 0);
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

// ---------------------------------------------------------------- care

int need_levels[5] = {100, 100, 100, 100, 100};
CareView care_view = {{100, 100, 100, 100, 100}, false, true, false, false, 0, 0};

struct CareInfo {
    const char *title;
    icons::Icon icon;
    int need;       // meter around the button: a tama::Need, 5 for discipline, -1 for none
    uint32_t color;
};
constexpr CareInfo care_info[care_button_count] = {
    {"Еда", icons::Icon::bowl, 0, icons::food_color},
    {"Лакомство", icons::Icon::bone, -1, icons::food_color},
    {"Игры", icons::Icon::games, 1, icons::fun_color},
    {"Спать", icons::Icon::moon, 2, icons::energy_color},
    {"Лечить", icons::Icon::medicine, 4, icons::health_color},
    {"Мытьё", icons::Icon::bubbles, 3, icons::clean_color},
    {"Уборка", icons::Icon::broom, -1, 0xF3C969},
    {"Воспитать", icons::Icon::exclaim, 5, 0xFF8A8A},
    {"Магазин", icons::Icon::bag, -1, icons::coin_color},
};
constexpr int care_radius = 150;
constexpr int care_size = 70;
lv_obj_t *care_buttons[care_button_count];
lv_obj_t *care_labels[care_button_count];

uint32_t meter_color(int level, uint32_t color) { return level < 20 ? danger : color; }

// A button matters now: its icon is bright, otherwise faded.
bool care_relevant(CareButton button) {
    switch (button) {
        case CareButton::heal: return care_view.sick;
        case CareButton::flush: return care_view.poops > 0;
        case CareButton::scold: return care_view.misbehaving;
        case CareButton::light:
        case CareButton::shop: return true;
        default: return !care_view.asleep;
    }
}

void draw_care_button(lv_event_t *event) {
    lv_obj_t *button = lv_event_get_current_target_obj(event);
    const int index = static_cast<int>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(button)));
    const CareInfo &info = care_info[index];
    const auto which = static_cast<CareButton>(index);
    lv_area_t area;
    lv_obj_get_coords(button, &area);
    const float cx = (area.x1 + area.x2 + 1) / 2.0f, cy = (area.y1 + area.y2 + 1) / 2.0f;
    auto *layer = lv_event_get_layer(event);
    const bool on = care_relevant(which);
    if (info.need >= 0 && (which != CareButton::heal || care_view.sick)) {
        lv_draw_arc_dsc_t arc;
        lv_draw_arc_dsc_init(&arc);
        arc.center = {static_cast<int32_t>(cx), static_cast<int32_t>(cy)};
        arc.radius = care_size / 2 + 6;
        arc.width = 4;
        arc.rounded = 1;
        arc.color = lv_color_hex(surface_high);
        arc.start_angle = 0;
        arc.end_angle = 360;
        lv_draw_arc(layer, &arc);
        const int level = LV_CLAMP(0, info.need == 5 ? care_view.discipline : need_levels[info.need], 100);
        if (level > 0) {
            arc.color = lv_color_hex(info.need == 5 ? info.color : meter_color(level, info.color));
            arc.start_angle = 270;
            arc.end_angle = 270 + 360 * level / 100.0f;
            if (arc.end_angle >= 360) arc.end_angle -= 360;
            if (level >= 100) arc.start_angle = 0, arc.end_angle = 360;
            lv_draw_arc(layer, &arc);
        }
    }
    icons::Icon icon = info.icon;
    if (which == CareButton::light) icon = care_view.asleep && !care_view.light_on ? icons::Icon::sun :
                                           care_view.asleep ? icons::Icon::lamp : icons::Icon::moon;
    icons::draw(layer, icon, cx, cy, 42, surface_high, on ? LV_OPA_COVER : LV_OPA_30);
    if (which == CareButton::flush && care_view.poops > 0) {
        // Poop count badge.
        lv_draw_rect_dsc_t badge;
        lv_draw_rect_dsc_init(&badge);
        badge.bg_color = lv_color_hex(0x8B5634);
        badge.radius = LV_RADIUS_CIRCLE;
        const lv_area_t spot = {static_cast<int32_t>(cx + 14), static_cast<int32_t>(cy - 34),
                                static_cast<int32_t>(cx + 35), static_cast<int32_t>(cy - 13)};
        lv_draw_rect(layer, &badge, &spot);
        lv_draw_label_dsc_t number;
        lv_draw_label_dsc_init(&number);
        char digits[4];
        lv_snprintf(digits, sizeof(digits), "%d", care_view.poops);
        number.text = digits;
        number.text_local = 1;
        number.font = &bibi_font_16;
        number.color = lv_color_hex(text);
        number.align = LV_TEXT_ALIGN_CENTER;
        const lv_area_t box = {spot.x1, spot.y1 + 1, spot.x2, spot.y2};
        lv_draw_label(layer, &number, &box);
    }
}

void action_on(lv_obj_t *object, lv_event_code_t code, Action id) {
    lv_obj_add_event_cb(object, on_click, code, reinterpret_cast<void *>(static_cast<intptr_t>(id)));
}

lv_obj_t *round_button(lv_obj_t *parent, int size, int x, int y, Action id) {
    lv_obj_t *button = lv_button_create(parent);
    lv_obj_remove_style_all(button);
    lv_obj_set_size(button, size, size);
    lv_obj_align(button, LV_ALIGN_CENTER, x, y);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(surface_high), 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(0x3A2D26), LV_STATE_PRESSED);
    action_on(button, LV_EVENT_CLICKED, id);
    return button;
}

void build_care(lv_obj_t *screen) {
    care_panel = panel(screen);
    action_on(care_panel, LV_EVENT_GESTURE_DOWN, Action::care_close);
    for (int i = 0; i < care_button_count; ++i) {
        const float angle = (-90 + 360.0f / care_button_count * i) * 0.0174533f;
        const int x = static_cast<int>(std::lround(std::cos(angle) * care_radius));
        const int y = static_cast<int>(std::lround(std::sin(angle) * care_radius));
        lv_obj_t *button = round_button(care_panel, care_size, x, y - 8, care_action(static_cast<CareButton>(i)));
        lv_obj_set_user_data(button, reinterpret_cast<void *>(static_cast<intptr_t>(i)));
        lv_obj_add_event_cb(button, draw_care_button, LV_EVENT_DRAW_POST, nullptr);
        // Room around the meter ring and badge, so they are not clipped.
        lv_obj_set_ext_draw_size(button, 10);
        care_buttons[i] = button;
        care_labels[i] = label(care_panel, care_info[i].title, &bibi_font_16, muted, 0);
        lv_obj_align(care_labels[i], LV_ALIGN_CENTER, x, y + care_size / 2 + 4);
    }
    // The middle opens the status screen.
    lv_obj_t *middle = lv_button_create(care_panel);
    lv_obj_remove_style_all(middle);
    lv_obj_set_size(middle, 170, 130);
    lv_obj_align(middle, LV_ALIGN_CENTER, 0, -4);
    lv_obj_set_style_radius(middle, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(middle, lv_color_hex(surface), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(middle, LV_OPA_COVER, LV_STATE_PRESSED);
    action_on(middle, LV_EVENT_CLICKED, Action::status_open);
    care_name = label(middle, "Биби", &bibi_font_26, text, -30);
    care_age = label(middle, "", &bibi_font_16, muted, 0);
    care_status = label(middle, "", &bibi_font_16, good, 24);
    label(middle, "Статус", &bibi_font_16, 0x6E625A, 50);
}

// ------------------------------------------------------------------ status

int status_food, status_fun, status_discipline, status_love;

void draw_meter(lv_event_t *event) {
    lv_obj_t *object = lv_event_get_current_target_obj(event);
    const int kind = static_cast<int>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(object)));
    const int value = kind == 0 ? status_food : kind == 1 ? status_fun : kind == 2 ? status_discipline : status_love;
    // Any food at all shows one heart; love is counted in hearts already.
    const int filled = kind == 3 ? value : value <= 0 ? 0 : (value + 24) / 25;
    lv_area_t area;
    lv_obj_get_coords(object, &area);
    auto *layer = lv_event_get_layer(event);
    for (int i = 0; i < 4; ++i) {
        const float cx = area.x1 + 15 + i * 34, cy = (area.y1 + area.y2) / 2.0f;
        if (kind == 3) {
            icons::draw(layer, icons::Icon::heart, cx, cy, 30, background, i < filled ? LV_OPA_COVER : 40);
            if (i < filled) icons::draw(layer, icons::Icon::heart, cx - 4, cy - 4, 9, background, 150);
        } else if (kind < 2) {
            if (i < filled) icons::draw(layer, icons::Icon::heart, cx, cy, 30, background);
            else icons::draw(layer, icons::Icon::heart, cx, cy, 30, background, 40);
        } else {
            lv_draw_rect_dsc_t bar;
            lv_draw_rect_dsc_init(&bar);
            bar.bg_color = lv_color_hex(i < filled ? 0xFF8A8A : surface_high);
            bar.radius = 4;
            const lv_area_t box = {static_cast<int32_t>(cx - 13), static_cast<int32_t>(cy - 6),
                                   static_cast<int32_t>(cx + 13), static_cast<int32_t>(cy + 6)};
            lv_draw_rect(layer, &bar, &box);
        }
    }
}

lv_obj_t *status_name, *status_age, *status_family, *status_weight, *status_coins, *status_generation,
    *status_mistakes;
lv_obj_t *status_meters[4];

lv_obj_t *status_row(const char *key, int y) {
    lv_obj_t *name = label(status_panel, key, &bibi_font_16, muted, y);
    lv_obj_set_width(name, 150);
    lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_align(name, LV_ALIGN_CENTER, -82, y);
    return name;
}

lv_obj_t *status_value(int y) {
    lv_obj_t *value = label(status_panel, "", &bibi_font_16, text, y);
    lv_obj_set_width(value, 150);
    lv_obj_set_style_text_align(value, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_align(value, LV_ALIGN_CENTER, 86, y);
    return value;
}

void build_status(lv_obj_t *screen) {
    status_panel = panel(screen);
    action_on(status_panel, LV_EVENT_CLICKED, Action::status_close);
    status_name = label(status_panel, "", &bibi_font_26, text, -164);
    status_age = label(status_panel, "", &bibi_font_16, muted, -132);
    status_family = label(status_panel, "", &bibi_font_16, love, -106);
    const char *const keys[] = {"Сытость", "Счастье", "Дисциплина", "Симпатия"};
    for (int i = 0; i < 4; ++i) {
        const int y = -70 + i * 32;
        status_row(keys[i], y);
        lv_obj_t *meter = box(status_panel);
        lv_obj_set_size(meter, 140, 32);
        lv_obj_align(meter, LV_ALIGN_CENTER, 82, y);
        lv_obj_set_user_data(meter, reinterpret_cast<void *>(static_cast<intptr_t>(i)));
        lv_obj_add_event_cb(meter, draw_meter, LV_EVENT_DRAW_MAIN, nullptr);
        status_meters[i] = meter;
    }
    status_row("Вес", 64);
    status_weight = status_value(64);
    status_row("Монеты", 94);
    status_coins = status_value(94);
    lv_obj_set_style_text_color(status_coins, lv_color_hex(icons::coin_color), 0);
    status_row("Поколение", 124);
    status_generation = status_value(124);
    status_row("Ошибки ухода", 154);
    status_mistakes = status_value(154);
    label(status_panel, "Коснись — назад", &bibi_font_16, 0x6E625A, 190);
}

// ------------------------------------------------------------------- games

lv_obj_t *games_pages[2];
int games_page_shown;

void build_games(lv_obj_t *screen) {
    // Games on a ring, like the care screen, on two pages; tap the middle to go back.
    games_panel = panel(screen);
    action_on(games_panel, LV_EVENT_GESTURE_DOWN, Action::games_close);
    struct Game { const char *name; icons::Icon icon; Action id; };
    static const Game first[] = {
        {"Угадайка", icons::Icon::ball, Action::game_guess}, {"Ловля", icons::Icon::bone, Action::game_catch},
        {"Пузыри", icons::Icon::bubbles, Action::game_bubbles}, {"Прыжки", icons::Icon::jump, Action::game_jump},
        {"Прятки", icons::Icon::plant, Action::game_hide}, {"Память", icons::Icon::memory, Action::game_memory},
        {"Трюки", icons::Icon::paw, Action::game_train}, {"Ещё", icons::Icon::games, Action::games_page},
    };
    static const Game second[] = {
        {"Рыбалка", icons::Icon::fish, Action::game_fishing}, {"Лабиринт", icons::Icon::maze, Action::game_maze},
        {"Змейка", icons::Icon::snake, Action::game_snake}, {"В гости", icons::Icon::house, Action::game_visit},
        {"Назад", icons::Icon::games, Action::games_page},
    };
    const Game *pages[2] = {first, second};
    const int counts[2] = {8, 5};
    for (int page = 0; page < 2; ++page) {
        lv_obj_t *holder = box(games_panel);
        lv_obj_set_size(holder, 466, 466);
        lv_obj_center(holder);
        games_pages[page] = holder;
        for (int i = 0; i < counts[page]; ++i) {
            const Game &game = pages[page][i];
            const float angle = (-90 + 360.0f / counts[page] * i) * 0.0174533f;
            const int x = static_cast<int>(std::lround(std::cos(angle) * care_radius));
            const int y = static_cast<int>(std::lround(std::sin(angle) * care_radius));
            lv_obj_t *button = round_button(holder, care_size, x, y - 8, game.id);
            lv_obj_set_user_data(button, reinterpret_cast<void *>(static_cast<intptr_t>(game.icon)));
            lv_obj_add_event_cb(button, [](lv_event_t *event) {
                lv_obj_t *target = lv_event_get_current_target_obj(event);
                lv_area_t area;
                lv_obj_get_coords(target, &area);
                icons::draw(lv_event_get_layer(event),
                            static_cast<icons::Icon>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(target))),
                            (area.x1 + area.x2 + 1) / 2.0f, (area.y1 + area.y2 + 1) / 2.0f, 44, surface_high);
            }, LV_EVENT_DRAW_POST, nullptr);
            lv_obj_t *caption = label(holder, game.name, &bibi_font_16, muted, 0);
            lv_obj_align(caption, LV_ALIGN_CENTER, x, y + care_size / 2 + 4);
        }
    }
    lv_obj_t *middle = lv_button_create(games_panel);
    lv_obj_remove_style_all(middle);
    lv_obj_set_size(middle, 170, 130);
    lv_obj_align(middle, LV_ALIGN_CENTER, 0, -4);
    action_on(middle, LV_EVENT_CLICKED, Action::games_close);
    label(middle, "Во что", &bibi_font_26, text, -26);
    label(middle, "играем?", &bibi_font_26, text, 6);
    label(middle, "Игры дают монеты", &bibi_font_16, icons::coin_color, 40);
    show_games_page(0);
}

// The needs ring on the home screen: two short arcs on each side.
struct NeedArc { int need; int from; uint32_t color; icons::Icon icon; };
constexpr NeedArc need_arcs[] = {
    {0, 146, icons::food_color, icons::Icon::bowl},
    {1, 184, icons::fun_color, icons::Icon::ball},
    {2, 326, icons::energy_color, icons::Icon::moon},
    {3, 4, icons::clean_color, icons::Icon::bubbles},
};
constexpr int need_span = 30;

void draw_needs(lv_event_t *event) {
    auto *layer = lv_event_get_layer(event);
    lv_area_t area;
    lv_obj_get_coords(needs_layer, &area);
    const int cx = (area.x1 + area.x2 + 1) / 2, cy = (area.y1 + area.y2 + 1) / 2;
    for (const NeedArc &arc_info : need_arcs) {
        const int level = LV_CLAMP(0, need_levels[arc_info.need], 100);
        lv_draw_arc_dsc_t arc;
        lv_draw_arc_dsc_init(&arc);
        arc.center = {cx, cy};
        arc.radius = 222;
        arc.width = 6;
        arc.rounded = 1;
        arc.color = lv_color_hex(surface_high);
        arc.start_angle = arc_info.from;
        arc.end_angle = arc_info.from + need_span;
        lv_draw_arc(layer, &arc);
        // Every arc fills upwards from its lower end. On the left side that is
        // the smaller angle (LVGL angles run clockwise from 3 o'clock).
        const bool left = arc_info.from > 90 && arc_info.from < 270;
        const float filled = need_span * level / 100.0f;
        if (filled >= 1) {
            arc.color = lv_color_hex(meter_color(level, arc_info.color));
            arc.start_angle = left ? arc_info.from : arc_info.from + need_span - filled;
            arc.end_angle = left ? arc_info.from + filled : arc_info.from + need_span;
            lv_draw_arc(layer, &arc);
        }
        const float mid = (arc_info.from + need_span / 2.0f) * 0.0174533f;
        icons::draw(layer, arc_info.icon, cx + std::cos(mid) * 194, cy + std::sin(mid) * 194, 24, background,
                    level < 20 ? LV_OPA_COVER : LV_OPA_70);
    }
}

// -------------------------------------------------------------------- shop

ShopView shop_view = {0, "", 1, 1, 0, "", true, false, nullptr, false};
lv_obj_t *shop_coins, *shop_page, *shop_icon, *shop_name, *shop_about, *shop_note, *shop_buy, *shop_buy_label,
    *shop_use, *shop_use_label, *shop_gift;

void draw_icon_disk(lv_event_t *event) {
    lv_obj_t *object = lv_event_get_current_target_obj(event);
    lv_area_t area;
    lv_obj_get_coords(object, &area);
    icons::draw(lv_event_get_layer(event), icons::item_icon(shop_view.item), (area.x1 + area.x2 + 1) / 2.0f,
                (area.y1 + area.y2 + 1) / 2.0f, 96, surface_high);
}

void draw_coin(lv_event_t *event) {
    lv_obj_t *object = lv_event_get_current_target_obj(event);
    lv_area_t area;
    lv_obj_get_coords(object, &area);
    icons::draw(lv_event_get_layer(event), icons::Icon::coin, area.x1 - 16.0f, (area.y1 + area.y2 + 1) / 2.0f, 26,
                background);
}

lv_obj_t *arrow_button(lv_obj_t *parent, const char *glyph, int x, int y, Action id) {
    lv_obj_t *button = round_button(parent, 58, x, y, id);
    lv_obj_set_style_bg_opa(button, LV_OPA_TRANSP, 0);
    symbol(button, glyph, &lv_font_montserrat_24, muted);
    return button;
}

void build_shop(lv_obj_t *screen) {
    shop_panel = panel(screen);
    action_on(shop_panel, LV_EVENT_GESTURE_DOWN, Action::shop_close);
    action_on(shop_panel, LV_EVENT_GESTURE_LEFT, Action::shop_next);
    action_on(shop_panel, LV_EVENT_GESTURE_RIGHT, Action::shop_prev);
    shop_coins = label(shop_panel, "0", &bibi_font_20, icons::coin_color, -176);
    lv_obj_add_event_cb(shop_coins, draw_coin, LV_EVENT_DRAW_POST, nullptr);
    lv_obj_set_ext_draw_size(shop_coins, 34);
    lv_obj_set_style_translate_x(shop_coins, 14, 0);
    lv_obj_t *section = pill_button(shop_panel, "", 0, -136, 190, surface_high, text, Action::shop_category);
    lv_obj_set_height(section, 40);
    shop_page = lv_obj_get_child(section, 0);
    lv_obj_set_style_text_font(shop_page, &bibi_font_16, 0);
    shop_icon = disk(shop_panel, 136, surface_high);
    lv_obj_align(shop_icon, LV_ALIGN_CENTER, 0, -36);
    lv_obj_add_event_cb(shop_icon, draw_icon_disk, LV_EVENT_DRAW_POST, nullptr);
    arrow_button(shop_panel, LV_SYMBOL_LEFT, -158, -36, Action::shop_prev);
    arrow_button(shop_panel, LV_SYMBOL_RIGHT, 158, -36, Action::shop_next);
    shop_name = label(shop_panel, "", &bibi_font_26, text, 52);
    shop_about = label(shop_panel, "", &bibi_font_16, muted, 84);
    shop_note = label(shop_panel, "", &bibi_font_16, good, 110);
    shop_buy = pill_button(shop_panel, "", -70, 156, 132, icons::coin_color, 0x1A0F0A, Action::shop_buy);
    shop_buy_label = lv_obj_get_child(shop_buy, 0);
    shop_use = pill_button(shop_panel, "", 70, 156, 132, surface_high, text, Action::shop_use);
    shop_use_label = lv_obj_get_child(shop_use, 0);
    shop_gift = round_button(shop_panel, 50, 92, -96, Action::shop_gift);
    lv_obj_set_style_bg_color(shop_gift, lv_color_hex(accent_soft), 0);
    lv_obj_add_event_cb(shop_gift, [](lv_event_t *event) {
        lv_area_t area;
        lv_obj_get_coords(lv_event_get_current_target_obj(event), &area);
        icons::draw(lv_event_get_layer(event), icons::Icon::gift, (area.x1 + area.x2 + 1) / 2.0f,
                    (area.y1 + area.y2 + 1) / 2.0f, 34, accent_soft);
    }, LV_EVENT_DRAW_POST, nullptr);
}

// ------------------------------------------------------- proposal, wedding

void draw_rings(lv_event_t *event) {
    lv_obj_t *object = lv_event_get_current_target_obj(event);
    lv_area_t area;
    lv_obj_get_coords(object, &area);
    const float cx = (area.x1 + area.x2 + 1) / 2.0f, cy = (area.y1 + area.y2 + 1) / 2.0f;
    auto *layer = lv_event_get_layer(event);
    icons::draw(layer, icons::Icon::ring, cx - 16, cy + 2, 52, background);
    icons::draw(layer, icons::Icon::ring, cx + 16, cy - 2, 52, background);
    icons::draw(layer, icons::Icon::heart, cx - 92, cy + 10, 26, background, 200);
    icons::draw(layer, icons::Icon::heart, cx + 92, cy + 4, 22, background, 160);
}

lv_obj_t *rings(lv_obj_t *parent, int y) {
    lv_obj_t *object = box(parent);
    lv_obj_set_size(object, 240, 60);
    lv_obj_align(object, LV_ALIGN_CENTER, 0, y);
    lv_obj_add_event_cb(object, draw_rings, LV_EVENT_DRAW_POST, nullptr);
    return object;
}

void build_wedding(lv_obj_t *screen) {
    proposal_panel = panel(screen);
    rings(proposal_panel, -172);
    label(proposal_panel, "Предложение!", &bibi_font_26, text, -128);
    proposal_text = label(proposal_panel, "", &bibi_font_16, muted, -96);
    pill_button(proposal_panel, "Позже", -76, 150, 140, surface_high, text, Action::proposal_no);
    pill_button(proposal_panel, "Да!", 76, 150, 140, love, 0x2A0A14, Action::proposal_yes);

    wedding_panel = panel(screen);
    action_on(wedding_panel, LV_EVENT_CLICKED, Action::wedding_close);
    rings(wedding_panel, -172);
    wedding_title = label(wedding_panel, "Свадьба!", &bibi_font_26, text, -128);
    wedding_text = label(wedding_panel, "", &bibi_font_16, muted, 124);
    label(wedding_panel, "Коснись, чтобы продолжить", &bibi_font_16, 0x6E625A, 176);
}

// ------------------------------------------------- species, name, passport

void build_species(lv_obj_t *screen) {
    species_panel = panel(screen);
    label(species_panel, "Кто вылупится?", &bibi_font_26, text, -150);
    label(species_panel, "Выбери, кого растить", &bibi_font_16, muted, -116);
    static const char *const names[] = {"Щенок", "Котёнок", "Лисёнок", "Зайчик", "Панда"};
    const int places[5][2] = {{-118, -34}, {0, -34}, {118, -34}, {-60, 92}, {60, 92}};
    for (int i = 0; i < 5; ++i) {
        lv_obj_t *button = round_button(species_panel, 96, places[i][0], places[i][1], species_action(i));
        lv_obj_set_user_data(button, reinterpret_cast<void *>(static_cast<intptr_t>(i)));
        lv_obj_add_event_cb(button, [](lv_event_t *event) {
            lv_obj_t *target = lv_event_get_current_target_obj(event);
            lv_area_t area;
            lv_obj_get_coords(target, &area);
            icons::draw(lv_event_get_layer(event),
                        icons::species_icon(static_cast<int>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(target)))),
                        (area.x1 + area.x2 + 1) / 2.0f, (area.y1 + area.y2 + 1) / 2.0f + 4, 74, surface_high);
        }, LV_EVENT_DRAW_POST, nullptr);
        lv_obj_t *caption = label(species_panel, names[i], &bibi_font_16, text, 0);
        lv_obj_align(caption, LV_ALIGN_CENTER, places[i][0], places[i][1] + 62);
    }
}

void build_name(lv_obj_t *screen) {
    name_panel = panel(screen);
    label(name_panel, "Как назовём?", &bibi_font_26, text, -150);
    lv_obj_t *plate = box(name_panel);
    lv_obj_set_size(plate, 300, 76);
    lv_obj_align(plate, LV_ALIGN_CENTER, 0, -66);
    lv_obj_set_style_radius(plate, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(plate, lv_color_hex(accent_soft), 0);
    lv_obj_set_style_bg_opa(plate, LV_OPA_COVER, 0);
    name_label = label(plate, "", &bibi_font_26, text, 0);
    lv_obj_center(name_label);
    lv_obj_t *gender = pill_button(name_panel, "Мальчик", 0, 16, 200, surface_high, text, Action::name_gender);
    name_gender = lv_obj_get_child(gender, 0);
    pill_button(name_panel, "Другое", -76, 86, 140, surface_high, text, Action::name_next);
    pill_button(name_panel, "Своё", 76, 86, 140, surface_high, text, Action::name_edit);
    pill_button(name_panel, "Готово", 0, 156, 200, accent, 0x1A0F0A, Action::name_done);

    letters_panel = panel(screen);
    action_on(letters_panel, LV_EVENT_GESTURE_LEFT, Action::letter_next);
    action_on(letters_panel, LV_EVENT_GESTURE_RIGHT, Action::letter_prev);
    letters_name = label(letters_panel, "", &bibi_font_26, text, -148);
    label(letters_panel, "Листай буквы стрелками", &bibi_font_16, muted, -114);
    lv_obj_t *letter = disk(letters_panel, 120, surface_high);
    lv_obj_align(letter, LV_ALIGN_CENTER, 0, -24);
    letters_letter = label(letter, "А", &bibi_font_26, text, 0);
    lv_obj_center(letters_letter);
    arrow_button(letters_panel, LV_SYMBOL_LEFT, -132, -24, Action::letter_prev);
    arrow_button(letters_panel, LV_SYMBOL_RIGHT, 132, -24, Action::letter_next);
    pill_button(letters_panel, "Стереть", -76, 82, 140, surface_high, text, Action::letter_erase);
    pill_button(letters_panel, "Добавить", 76, 82, 140, surface_high, text, Action::letter_add);
    pill_button(letters_panel, "Готово", 0, 152, 200, accent, 0x1A0F0A, Action::name_done);
}

lv_obj_t *passport_title, *passport_rarity, *passport_keys[10], *passport_values[10];

void build_passport(lv_obj_t *screen) {
    passport_panel = panel(screen);
    action_on(passport_panel, LV_EVENT_CLICKED, Action::passport_close);
    passport_title = label(passport_panel, "", &bibi_font_26, text, -170);
    passport_rarity = label(passport_panel, "", &bibi_font_16, good, -138);
    for (int i = 0; i < 10; ++i) {
        const int y = -110 + i * 27;
        passport_keys[i] = label(passport_panel, "", &bibi_font_16, muted, y);
        lv_obj_set_width(passport_keys[i], 150);
        lv_obj_set_style_text_align(passport_keys[i], LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_align(passport_keys[i], LV_ALIGN_CENTER, -82, y);
        passport_values[i] = label(passport_panel, "", &bibi_font_16, text, y);
        lv_obj_set_width(passport_values[i], 170);
        lv_obj_set_style_text_align(passport_values[i], LV_TEXT_ALIGN_LEFT, 0);
        lv_label_set_long_mode(passport_values[i], LV_LABEL_LONG_MODE_DOTS);
        lv_obj_align(passport_values[i], LV_ALIGN_CENTER, 96, y);
    }
    pill_button(passport_panel, "Альбом", -68, 184, 128, surface_high, text, Action::album_open);
    pill_button(passport_panel, "Семья", 68, 184, 128, surface_high, text, Action::tree_open);
}

// The family tree: grandparents and parents above, the pet below; the app
// places the portraits.
bool tree_ancestors_shown;
lv_obj_t *tree_lines;

void build_tree(lv_obj_t *screen) {
    tree_panel = panel(screen);
    action_on(tree_panel, LV_EVENT_CLICKED, Action::tree_close);
    label(tree_panel, "Семья", &bibi_font_26, text, -186);
    // Names under the parents and the pet.
    const int places[3][2] = {{tree_parent_x[0] - 233, tree_parent_ground - 233 + 14},
                              {tree_parent_x[1] - 233, tree_parent_ground - 233 + 14},
                              {0, tree_pet_ground - 233 + 26}};
    for (int i = 0; i < 3; ++i) {
        tree_names[i] = label(tree_panel, "", &bibi_font_16, i == 2 ? text : muted, 0);
        lv_obj_set_width(tree_names[i], i == 2 ? 180 : 118);
        lv_label_set_long_mode(tree_names[i], LV_LABEL_LONG_MODE_DOTS);
        lv_obj_align(tree_names[i], LV_ALIGN_CENTER, places[i][0], places[i][1]);
    }
    // Branches from the parents to the pet.
    lv_obj_t *lines = box(tree_panel);
    lv_obj_set_size(lines, 466, 466);
    lv_obj_center(lines);
    lv_obj_add_event_cb(lines, [](lv_event_t *event) {
        lv_draw_line_dsc_t dsc;
        lv_draw_line_dsc_init(&dsc);
        dsc.color = lv_color_hex(0x5A4238);
        dsc.width = 3;
        dsc.round_start = dsc.round_end = 1;
        auto branch = [&](float x1, float y1, float x2, float y2) {
            dsc.p1 = {static_cast<lv_value_precise_t>(x1), static_cast<lv_value_precise_t>(y1)};
            dsc.p2 = {static_cast<lv_value_precise_t>(x2), static_cast<lv_value_precise_t>(y2)};
            lv_draw_line(lv_event_get_layer(event), &dsc);
        };
        for (int side = 0; side < 2; ++side) {
            branch(tree_parent_x[side], tree_parent_ground + 30, 233, tree_parent_ground + 52);
            if (tree_ancestors_shown)
                for (int i = 0; i < 2; ++i)
                    branch(tree_grand_x[side * 2 + i], tree_grand_ground + 4, tree_parent_x[side], tree_grand_ground + 22);
        }
    }, LV_EVENT_DRAW_MAIN, nullptr);
    tree_lines = lines;
    lv_obj_move_background(lines);
    tree_text = label(tree_panel, "", &bibi_font_16, 0x6E625A, 172);
}

// ------------------------------------------------------------------ album

uint32_t album_colors;
lv_obj_t *album_title, *album_progress, *album_page, *album_swatches, *album_text;

void draw_swatches(lv_event_t *event) {
    lv_area_t area;
    lv_obj_get_coords(album_swatches, &area);
    auto *layer = lv_event_get_layer(event);
    constexpr int columns = 7, step = 44;
    for (int i = 0; i < genes::color_count; ++i) {
        const int cx = (area.x1 + area.x2) / 2 + (i % columns - 3) * step, cy = area.y1 + 26 + i / columns * step;
        const bool found = album_colors >> i & 1;
        lv_draw_rect_dsc_t dot;
        lv_draw_rect_dsc_init(&dot);
        dot.radius = LV_RADIUS_CIRCLE;
        dot.bg_color = lv_color_hex(found ? genes::color_rgb(i) : surface_high);
        if (found && i == genes::rainbow) {
            dot.bg_grad.dir = LV_GRAD_DIR_VER;
            dot.bg_grad.stops_count = 2;
            dot.bg_grad.stops[0].color = lv_color_hex(0xFF8A8A);
            dot.bg_grad.stops[0].opa = LV_OPA_COVER;
            dot.bg_grad.stops[1].color = lv_color_hex(0x8FB8FF);
            dot.bg_grad.stops[1].opa = LV_OPA_COVER;
            dot.bg_grad.stops[1].frac = 255;
        }
        if (found && i == genes::ghost) dot.bg_opa = LV_OPA_60;
        const lv_area_t box = {cx - 16, cy - 16, cx + 15, cy + 15};
        lv_draw_rect(layer, &dot, &box);
        if (!found) {
            lv_draw_label_dsc_t mark;
            lv_draw_label_dsc_init(&mark);
            mark.text = "?";
            mark.font = &bibi_font_16;
            mark.color = lv_color_hex(muted);
            mark.align = LV_TEXT_ALIGN_CENTER;
            const lv_area_t place = {cx - 16, cy - 9, cx + 15, cy + 10};
            lv_draw_label(layer, &mark, &place);
        }
    }
}

void build_album(lv_obj_t *screen) {
    album_panel = panel(screen);
    action_on(album_panel, LV_EVENT_GESTURE_LEFT, Action::album_next);
    action_on(album_panel, LV_EVENT_GESTURE_RIGHT, Action::album_prev);
    action_on(album_panel, LV_EVENT_GESTURE_DOWN, Action::album_close);
    album_title = label(album_panel, "", &bibi_font_26, text, -168);
    album_progress = label(album_panel, "", &bibi_font_16, icons::coin_color, -136);
    album_page = label(album_panel, "", &bibi_font_16, 0x6E625A, 176);
    album_swatches = box(album_panel);
    lv_obj_set_size(album_swatches, 320, 150);
    lv_obj_align(album_swatches, LV_ALIGN_CENTER, 0, -20);
    lv_obj_add_event_cb(album_swatches, draw_swatches, LV_EVENT_DRAW_MAIN, nullptr);
    album_text = label(album_panel, "", &bibi_font_16, text, 0);
    lv_obj_set_style_max_width(album_text, 330, 0);
    lv_obj_set_style_text_line_space(album_text, 4, 0);
    arrow_button(album_panel, LV_SYMBOL_LEFT, -186, 0, Action::album_prev);
    arrow_button(album_panel, LV_SYMBOL_RIGHT, 186, 0, Action::album_next);
}

void build_memorial(lv_obj_t *screen) {
    memorial_panel = panel(screen);
    // A small rainbow with a star.
    static constexpr uint32_t bands[] = {0xFF8A8A, 0xFFC27A, 0xFFE38A, 0x8FE3B0, 0x8FB8FF};
    for (int i = 0; i < 5; ++i) {
        lv_obj_t *band = lv_arc_create(memorial_panel);
        lv_obj_remove_style_all(band);
        const int size = 150 - i * 18;
        lv_obj_set_size(band, size, size);
        lv_obj_align(band, LV_ALIGN_CENTER, 0, -70);
        lv_arc_set_bg_angles(band, 180, 360);
        lv_obj_set_style_arc_width(band, 8, LV_PART_MAIN);
        lv_obj_set_style_arc_color(band, lv_color_hex(bands[i]), LV_PART_MAIN);
        lv_obj_set_style_arc_rounded(band, true, LV_PART_MAIN);
        lv_obj_set_clickable(band, false);
    }
    memorial_title = label(memorial_panel, "", &bibi_font_26, text, 0);
    memorial_text = label(memorial_panel, "", &bibi_font_16, muted, 44);
    pill_button(memorial_panel, "Новое яйцо", 0, 118, 200, accent, 0x1A0F0A, Action::new_egg);
}

}  // namespace

void show_games_page(int page) {
    games_page_shown = page < 0 ? 1 - games_page_shown : page;
    for (int i = 0; i < 2; ++i) lv_obj_set_hidden(games_pages[i], i != games_page_shown);
    if (page < 0) pop_in(games_pages[games_page_shown]);
}

void set_tree_ancestors(bool shown) {
    tree_ancestors_shown = shown;
    if (tree_lines) lv_obj_invalidate(tree_lines);
}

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

    needs_layer = box(screen);
    lv_obj_set_size(needs_layer, lv_pct(100), lv_pct(100));
    lv_obj_center(needs_layer);
    lv_obj_add_event_cb(needs_layer, draw_needs, LV_EVENT_DRAW_MAIN, nullptr);
    care_hint = symbol(screen, LV_SYMBOL_UP, &lv_font_montserrat_16, muted);
    lv_obj_align(care_hint, LV_ALIGN_CENTER, 0, 200);
    game_label = label(screen, "", &bibi_font_26, text, -190);
    lv_obj_set_hidden(game_label, true);
    game_arrows = label(screen, LV_SYMBOL_LEFT "                              " LV_SYMBOL_RIGHT,
                        &lv_font_montserrat_26, accent, 20);
    lv_obj_set_style_max_width(game_arrows, 440, 0);
    lv_obj_set_hidden(game_arrows, true);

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
    settings_row(settings_list, LV_SYMBOL_BELL, "Вибрация", &vibration_value, Action::vibration);
    settings_row(settings_list, LV_SYMBOL_IMAGE, "Фон", &background_value, Action::background);
    settings_row(settings_list, LV_SYMBOL_BLUETOOTH, "Рядом", &near_value, Action::near_toggle);
    settings_row(settings_list, LV_SYMBOL_WIFI, "Wi-Fi", &wifi_value, Action::wifi_setup);
    settings_row(settings_list, LV_SYMBOL_HOME, "Мой Биби", nullptr, Action::my_bibi);
    settings_row(settings_list, LV_SYMBOL_REFRESH, "Обновление", &update_value, Action::update_check);
    settings_row(settings_list, LV_SYMBOL_CLOSE, "Отвязать", nullptr, Action::reset_open, danger);
    lv_obj_add_event_cb(settings_list, settings_scrolled, LV_EVENT_SCROLL, nullptr);
    label(settings_panel, "PWR — назад", &bibi_font_16, muted, 192);

    build_care(screen);
    build_status(screen);
    build_games(screen);
    build_shop(screen);
    build_wedding(screen);
    build_species(screen);
    build_name(screen);
    build_passport(screen);
    build_album(screen);
    build_tree(screen);
    build_memorial(screen);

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
    pairing_steps = steps(pairing_panel, -186);
    pairing_title = label(pairing_panel, "", &bibi_font_26, text, -158);
    pairing_instruction = label(pairing_panel, "", &bibi_font_16, muted, -126);
    pairing_qr_card = qr_card(pairing_panel, &pairing_qr, web_url, -6);
    pairing_code_label = label(pairing_panel, "", &bibi_font_26, accent, 124);
    lv_obj_set_style_text_letter_space(pairing_code_label, 3, 0);
    pairing_hint = label(pairing_panel, "", &bibi_font_16, muted, 158);

    // Wi-Fi setup.
    wifi_panel = panel(screen);
    wifi_steps = steps(wifi_panel, -186);
    wifi_title = label(wifi_panel, "", &bibi_font_26, text, -158);
    wifi_instruction = label(wifi_panel, "", &bibi_font_16, muted, -126);
    wifi_qr_card = qr_card(wifi_panel, &wifi_qr, nullptr, -6);
    wifi_label = label(wifi_panel, "", &bibi_font_26, accent, 124);
    wifi_hint = label(wifi_panel, "", &bibi_font_16, text, 156);
    wifi_footer = label(wifi_panel, "", &bibi_font_16, muted, 184);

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
    // The pet in a hard hat with gears and falling data: update_fx.cpp.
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

void float_text(lv_obj_t *screen, const char *text, uint32_t color) {
    // A word that rises from above the pet and fades, like "+5" for coins.
    static lv_obj_t *word;
    if (!word) {
        word = label(screen, "", &bibi_font_26, color, -120);
        lv_obj_set_clickable(word, false);
    }
    lv_label_set_text(word, text);
    lv_obj_set_style_text_color(word, lv_color_hex(color), 0);
    lv_obj_set_hidden(word, false);
    lv_obj_move_foreground(word);
    lv_anim_t rise;
    lv_anim_init(&rise);
    lv_anim_set_var(&rise, word);
    lv_anim_set_values(&rise, 0, 1000);
    lv_anim_set_duration(&rise, 1300);
    lv_anim_set_path_cb(&rise, lv_anim_path_ease_out);
    lv_anim_set_exec_cb(&rise, [](void *object, int32_t value) {
        auto *label_object = static_cast<lv_obj_t *>(object);
        lv_obj_set_style_translate_y(label_object, -value * 40 / 1000, 0);
        lv_obj_set_style_text_opa(label_object, static_cast<lv_opa_t>(value < 600 ? 255 : 255 * (1000 - value) / 400), 0);
    });
    lv_anim_set_completed_cb(&rise, [](lv_anim_t *anim) { lv_obj_set_hidden(static_cast<lv_obj_t *>(anim->var), true); });
    lv_anim_start(&rise);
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

void set_needs(const int levels[5]) {
    bool changed = false;
    for (int i = 0; i < 5; ++i) {
        // Whole percent steps are invisible on the ring; redraw on 2 % changes.
        if (std::abs(levels[i] - need_levels[i]) >= 2 || (levels[i] < 20) != (need_levels[i] < 20) ||
            (levels[i] == 0) != (need_levels[i] == 0)) {
            need_levels[i] = levels[i];
            changed = true;
        }
    }
    if (changed && needs_layer) lv_obj_invalidate(needs_layer);
    if (changed && care_panel && !lv_obj_is_hidden(care_panel))
        for (lv_obj_t *button : care_buttons) lv_obj_invalidate(button);
}

void set_care(const CareView &view) {
    care_view = view;
    for (int i = 0; i < 5; ++i) need_levels[i] = view.levels[i];
    lv_label_set_text(care_labels[static_cast<int>(CareButton::light)],
                      !view.asleep ? "Спать" : view.light_on ? "Выкл. свет" : "Разбудить");
    for (int i = 0; i < care_button_count; ++i)
        lv_obj_set_style_text_color(care_labels[i],
                                    lv_color_hex(care_relevant(static_cast<CareButton>(i)) ? muted : 0x4A403A), 0);
    for (lv_obj_t *button : care_buttons) lv_obj_invalidate(button);
    if (needs_layer) lv_obj_invalidate(needs_layer);
}

void set_status(const StatusView &view) {
    lv_label_set_text(status_name, view.name);
    lv_label_set_text(status_age, view.age);
    lv_label_set_text(status_weight, view.weight);
    lv_label_set_text_fmt(status_generation, "%d", view.generation);
    lv_label_set_text_fmt(status_mistakes, "%d", view.mistakes);
    lv_label_set_text_fmt(status_coins, "%d", view.coins);
    lv_label_set_text(status_family, view.family ? view.family : "");
    lv_obj_set_hidden(status_family, !view.family);
    status_food = view.food;
    status_fun = view.fun;
    status_discipline = view.discipline;
    status_love = LV_CLAMP(0, view.love, 4);
    for (lv_obj_t *meter : status_meters) lv_obj_invalidate(meter);
}

void set_shop(const ShopView &view) {
    shop_view = view;
    const shop::Info &item = shop::info(static_cast<shop::Item>(view.item));
    lv_label_set_text_fmt(shop_coins, "%d", view.coins);
    lv_label_set_text_fmt(shop_page, "%s, %d из %d", view.category, view.page, view.pages);
    lv_label_set_text(shop_name, item.name);
    lv_label_set_text(shop_about, item.about);
    lv_label_set_text(shop_note, view.note ? view.note : "");
    lv_label_set_text_fmt(shop_buy_label, "Купить %d", item.price);
    lv_obj_set_hidden(shop_buy, !view.show_buy);
    lv_obj_set_style_bg_color(shop_buy, lv_color_hex(view.can_buy ? icons::coin_color : surface_high), 0);
    lv_obj_set_style_text_color(shop_buy_label, lv_color_hex(view.can_buy ? 0x1A0F0A : muted), 0);
    lv_obj_set_hidden(shop_use, !view.use);
    if (view.use) lv_label_set_text(shop_use_label, view.use);
    // One button sits in the middle.
    lv_obj_align(shop_buy, LV_ALIGN_CENTER, view.use ? -70 : 0, 156);
    lv_obj_align(shop_use, LV_ALIGN_CENTER, view.show_buy ? 70 : 0, 156);
    lv_obj_set_width(shop_use, view.show_buy ? 132 : 200);
    lv_obj_set_hidden(shop_gift, !view.can_gift);
    lv_obj_invalidate(shop_icon);
}

void set_passport(const PassportView &view) {
    lv_label_set_text(passport_title, view.name);
    lv_label_set_text(passport_rarity, view.rarity);
    lv_obj_set_style_text_color(passport_rarity, lv_color_hex(view.rarity_color), 0);
    for (int i = 0; i < 10; ++i) {
        const bool shown = i < view.count;
        lv_label_set_text(passport_keys[i], shown ? view.rows[i][0] : "");
        lv_label_set_text(passport_values[i], shown ? view.rows[i][1] : "");
    }
}

void set_album(const AlbumView &view) {
    lv_label_set_text(album_title, view.title);
    lv_label_set_text(album_progress, view.progress);
    lv_label_set_text_fmt(album_page, "%d из %d, свайп вниз — назад", view.page, view.pages);
    album_colors = view.colors;
    lv_obj_set_hidden(album_swatches, view.text != nullptr);
    lv_obj_set_hidden(album_text, view.text == nullptr);
    if (view.text) {
        lv_label_set_text(album_text, view.text);
        lv_obj_align(album_text, LV_ALIGN_CENTER, 0, 14);
    }
    lv_obj_invalidate(album_swatches);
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
