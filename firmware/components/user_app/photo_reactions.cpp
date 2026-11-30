#include "bibi_fonts.h"
#include "photo_reactions.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>

namespace {
constexpr int icon_side = 13;
using Icon = std::array<uint32_t, icon_side * icon_side>;

constexpr uint32_t pixel(char symbol) {
    switch (symbol) {
        case 'o': return 0xFF49243E;
        case 'r': return 0xFFF54D83;
        case 'y': return 0xFFFFCB56;
        case 'p': return 0xFFFFA2AB;
        case 'b': return 0xFF6FCDF8;
        case 'w': return 0xFFFFF8EA;
        case 'g': return 0xFFFFA838;
        case 'l': return 0xFFFFEB93;
        case 's': return 0xFFE53B59;
        default: return 0;
    }
}

constexpr Icon make_icon(const std::array<const char *, icon_side> &rows) {
    Icon result = {};
    for (int y = 0; y < icon_side; ++y)
        for (int x = 0; x < icon_side && rows[y][x]; ++x)
            result[y * icon_side + x] = pixel(rows[y][x]);
    return result;
}

constexpr Icon icons[] = {
    make_icon({"", "..ooo...ooo", ".oppro.orrro", "opwprrorrrrro", "opprrrrrrrrso",
               "oprrrrrrrrsso", ".orrrrrrrsso", "..orrrrrsso", "...orrrsso", "....orrso", ".....oso", "......o", ""}),
    make_icon({"", "....ooooo", "..oolllyoo", "..olylyyygo", ".oyoyyyoygo", ".ooyoyoyogo",
               ".byyyyyyybo", ".byowwwogbo", "..oyoooygo", "..ooygggoo", "....ooooo", "", ""}),
    make_icon({"", "....ooooo", "..oolllyoo", "..olyyyyygo", ".oyooyyyygo", ".oyyyyyoygo",
               ".oyoyyyoogo", ".oyyyyyyygo", "..oyyooogo", "..ooyywwgo", "....oowwo", "......o", ""}),
    make_icon({"", "....ooooo", "..oopprroo", "..oprrrrrso", ".oorrrrrsoo", ".oroorrooso",
               ".orrororrso", ".orrrrrrrso", "..orroorso", "..oorsssoo", "....ooooo", "", ""}),
    make_icon({"", "....ooooo", "..oolllyoo", "..olyyyyygo", ".oyoyyyoygo", ".ooyoyyyygo",
               ".oyyyyyooogo", ".opyyyyyogo", "..oyyyyygo.r", "..ooygggo.rrr", "....ooooo..r", "", ""}),
};
constexpr const char *names[] = {"heart", "laugh", "think", "angry", "kiss"};
constexpr const char *labels[] = {"Лайк", "Смех", "Хм…", "Злюсь", "Поцелуй"};
constexpr unsigned echo_count = 6;
constexpr unsigned sparkle_count = 10;
constexpr unsigned wave_count = 2;
constexpr unsigned burst_duration = 1580;
constexpr unsigned choice_count = 4;
constexpr int choice_stride = 118;
constexpr int swipe_min = 38;
constexpr int swipe_time_ms = 145;
struct Position { int16_t x, y; };
constexpr Position echo_positions[echo_count] = {
    {-120,-72}, {0,-141}, {125,-67}, {115,77}, {0,135}, {-119,76}
};
constexpr Position sparkle_positions[sparkle_count] = {
    {-145,-19}, {-104,-119}, {-48,-101}, {51,-125}, {108,-104},
    {151,6}, {121,114}, {55,121}, {-56,113}, {-134,89}
};
constexpr uint32_t colors[][3] = {
    {0xFF4D89, 0xFFB4CE, 0xFFDD79}, {0xFFCD46, 0x5CCEFF, 0xFF956F},
    {0xFFC34D, 0x9A87FF, 0x78E3D8}, {0xFF5A76, 0xFF903D, 0xFFDD77},
    {0xFF7CA8, 0xFFC65E, 0xC79CFF},
};
lv_image_dsc_t images[5];
lv_obj_t *layer;
lv_obj_t *picker;
lv_obj_t *choices[3];
lv_obj_t *indicators[choice_count];
lv_obj_t *label;
lv_obj_t *feedback;
lv_obj_t *hero;
lv_obj_t *waves[wave_count];
lv_obj_t *echoes[echo_count];
lv_obj_t *sparkles[sparkle_count];
lv_timer_t *animation;
void (*on_send)(PhotoReaction);
void (*on_done)();
unsigned selection;
enum class Mode { hidden, choosing, sending, sent, failed };
Mode mode;
bool dragging;
bool sliding;
lv_point_t press_at;
uint32_t started;

unsigned wrapped_choice(int offset) {
    return 1 + (static_cast<int>(selection) - 1 + offset + choice_count) % choice_count;
}

void position_choices(void *, int32_t offset) {
    for (int i = 0; i < 3; ++i) {
        const int x = (i - 1) * choice_stride + offset;
        const int distance = std::min(std::abs(x), choice_stride);
        auto *icon = choices[i];
        lv_obj_align(icon, LV_ALIGN_CENTER, x, -19);
        lv_image_set_scale(icon, 2300 - 1220 * distance / choice_stride);
        lv_obj_set_style_image_opa(icon, LV_OPA_COVER - 150 * distance / choice_stride, 0);
    }
}

void set_selection(unsigned index) {
    selection = index;
    for (int i = 0; i < 3; ++i) lv_image_set_src(choices[i], &images[wrapped_choice(i - 1)]);
    for (unsigned i = 0; i < choice_count; ++i) {
        lv_obj_set_style_bg_color(indicators[i], lv_color_hex(i + 1 == selection ?
                                  colors[selection][0] : 0x9C8E85), 0);
        lv_obj_set_style_bg_opa(indicators[i], i + 1 == selection ? LV_OPA_COVER : LV_OPA_50, 0);
    }
    lv_label_set_text(label, labels[index]);
}

void settle_choices(int offset) {
    position_choices(nullptr, offset);
    if (!offset) return;
    sliding = true;
    lv_anim_t slide;
    lv_anim_init(&slide);
    lv_anim_set_var(&slide, picker);
    lv_anim_set_exec_cb(&slide, position_choices);
    lv_anim_set_values(&slide, offset, 0);
    lv_anim_set_duration(&slide, swipe_time_ms);
    lv_anim_set_path_cb(&slide, lv_anim_path_ease_out);
    lv_anim_set_completed_cb(&slide, [](lv_anim_t *) { sliding = false; });
    lv_anim_start(&slide);
}

void picker_input(lv_event_t *event) {
    if (mode != Mode::choosing) return;
    const auto code = lv_event_get_code(event);
    if (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING &&
        code != LV_EVENT_RELEASED && code != LV_EVENT_PRESS_LOST) return;
    if (code == LV_EVENT_PRESS_LOST) {
        if (dragging) position_choices(nullptr, 0);
        dragging = false;
        return;
    }
    auto *input = lv_indev_active();
    if (!input) return;
    lv_point_t point;
    lv_indev_get_point(input, &point);
    if (code == LV_EVENT_PRESSED) {
        dragging = !sliding;
        press_at = point;
        return;
    }
    if (!dragging) return;
    const int dx = point.x - press_at.x;
    const int dy = point.y - press_at.y;
    const int offset = std::clamp(dx, -choice_stride, choice_stride);
    if (code == LV_EVENT_PRESSING) {
        if (std::abs(dx) > 6 && std::abs(dx) > std::abs(dy)) position_choices(nullptr, offset);
        return;
    }
    dragging = false;
    if (std::abs(dx) >= swipe_min && std::abs(dx) > std::abs(dy)) {
        const int direction = dx < 0 ? 1 : -1;
        set_selection(wrapped_choice(direction));
        settle_choices(offset + direction * choice_stride);
    } else if (std::abs(dx) < 12 && std::abs(dy) < 12) {
        lv_area_t bounds;
        lv_obj_get_coords(layer, &bounds);
        const int x = point.x - (bounds.x1 + bounds.x2) / 2;
        const int y = point.y - (bounds.y1 + bounds.y2) / 2;
        if (std::abs(x) <= 62 && y >= -81 && y <= 76) {
            on_send(static_cast<PhotoReaction>(selection));
        } else if (y < -99 || y > 119) {
            photo_reactions_hide();
            on_done();
        } else {
            position_choices(nullptr, 0);
        }
    } else {
        settle_choices(offset);
    }
}

lv_obj_t *message(lv_obj_t *parent, const char *text, int y, const lv_font_t *font) {
    auto *node = lv_label_create(parent);
    lv_label_set_text(node, text);
    lv_obj_set_style_text_font(node, font, 0);
    lv_obj_set_style_text_color(node, lv_color_white(), 0);
    lv_obj_align(node, LV_ALIGN_CENTER, 0, y);
    return node;
}

lv_obj_t *dot(lv_obj_t *parent, int side, int x, int y) {
    auto *node = lv_obj_create(parent);
    lv_obj_remove_style_all(node);
    lv_obj_set_size(node, side, side);
    lv_obj_align(node, LV_ALIGN_CENTER, x, y);
    lv_obj_set_scrollable(node, false);
    lv_obj_set_clickable(node, false);
    lv_obj_set_style_radius(node, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(node, LV_OPA_COVER, 0);
    return node;
}

unsigned ease_out(unsigned age, unsigned duration) {
    const unsigned t = std::min(age * 256 / duration, 256u);
    return 256 - (256 - t) * (256 - t) / 256;
}

unsigned smooth_step(unsigned age, unsigned duration) {
    const unsigned t = std::min(age * 256 / duration, 256u);
    return t * t * (768 - 2 * t) / (256 * 256);
}

uint8_t fade(uint32_t elapsed, unsigned start, unsigned duration) {
    if (elapsed <= start) return LV_OPA_COVER;
    return LV_OPA_COVER - std::min<uint32_t>((elapsed - start) * LV_OPA_COVER / duration, LV_OPA_COVER);
}

void update_waves(unsigned elapsed) {
    for (unsigned i = 0; i < wave_count; ++i) {
        const unsigned delay = 135 + i * 150;
        if (elapsed < delay) continue;
        const unsigned age = elapsed - delay;
        if (age >= 560) {
            lv_obj_set_hidden(waves[i], true);
            continue;
        }
        const unsigned diameter = 75 + (260 + i * 40) * ease_out(age, 560) / 256;
        lv_obj_set_size(waves[i], diameter, diameter);
        lv_obj_set_style_border_opa(waves[i], (i == 0 ? 232 : 176) * fade(age, 50, 510) / 255, 0);
        lv_obj_set_hidden(waves[i], false);
    }
}

void update_echoes(unsigned elapsed) {
    for (unsigned i = 0; i < echo_count; ++i) {
        const unsigned delay = 180 + i * 32;
        if (elapsed < delay) continue;
        const unsigned age = elapsed - delay;
        const int drift = ease_out(age, 620);
        const auto &target = echo_positions[i];
        const int x = target.x * drift / 256;
        const int y = -15 + target.y * drift / 256 - static_cast<int>(age) / 54;
        const unsigned scale = 370 + (520 + i % 2 * 135) * ease_out(age, 220) / 256;
        const unsigned opacity = smooth_step(age, 155) * fade(elapsed, 990 + i * 28, 335) / 256;
        lv_obj_align(echoes[i], LV_ALIGN_CENTER, x, y);
        if (lv_image_get_scale(echoes[i]) != scale) lv_image_set_scale(echoes[i], scale);
        lv_obj_set_style_image_opa(echoes[i], opacity, 0);
        lv_obj_set_hidden(echoes[i], opacity == 0);
    }
}

void update_sparkles(unsigned elapsed) {
    for (unsigned i = 0; i < sparkle_count; ++i) {
        const unsigned delay = 265 + (i % 5) * 43;
        if (elapsed < delay) continue;
        const unsigned age = elapsed - delay;
        const unsigned opacity = smooth_step(age, 140) * fade(age, 215 + (i % 3) * 65, 320) / 256;
        const int drift = 164 + ease_out(age, 505) * 95 / 256;
        const auto &target = sparkle_positions[i];
        lv_obj_align(sparkles[i], LV_ALIGN_CENTER, target.x * drift / 256, target.y * drift / 256);
        lv_obj_set_style_bg_opa(sparkles[i], opacity, 0);
        lv_obj_set_hidden(sparkles[i], opacity == 0);
    }
}

void animate(lv_timer_t *) {
    const uint32_t elapsed = lv_tick_elaps(started);
    if (elapsed >= (mode == Mode::sent ? burst_duration : 1400u)) {
        photo_reactions_hide();
        on_done();
        return;
    }
    if (mode != Mode::sent) return;
    update_waves(elapsed);
    update_echoes(elapsed);
    update_sparkles(elapsed);

    const unsigned rise = smooth_step(elapsed, 285);
    const unsigned settle = elapsed < 285 ? 0 : smooth_step(elapsed - 285, 245);
    const unsigned departure = elapsed < 1090 ? 0 : smooth_step(elapsed - 1090, 445);
    const unsigned scale = 740 + 2100 * rise / 256 - 340 * settle / 256 - 430 * departure / 256;
    if (lv_image_get_scale(hero) != scale) lv_image_set_scale(hero, scale);
    lv_obj_align(hero, LV_ALIGN_CENTER, 0, -12 - static_cast<int>(departure) / 10);
    lv_obj_set_style_image_opa(hero, fade(elapsed, 1120, 400), 0);
    lv_obj_set_hidden(feedback, elapsed < 435 || elapsed > 1390);
}
}

const char *photo_reaction_name(PhotoReaction reaction) {
    return names[static_cast<unsigned>(reaction)];
}

const lv_image_dsc_t *photo_reaction_icon(PhotoReaction reaction) {
    return &images[static_cast<unsigned>(reaction)];
}

bool photo_reactions_visible() { return layer && !lv_obj_is_hidden(layer); }

void photo_reactions_hide() {
    if (!layer) return;
    if (animation) lv_timer_pause(animation);
    lv_anim_delete(picker, position_choices);
    dragging = sliding = false;
    mode = Mode::hidden;
    lv_obj_set_hidden(layer, true);
    lv_obj_set_hidden(hero, true);
    for (auto *wave : waves) lv_obj_set_hidden(wave, true);
    for (auto *echo : echoes) lv_obj_set_hidden(echo, true);
    for (auto *sparkle : sparkles) lv_obj_set_hidden(sparkle, true);
}

void photo_reactions_open() {
    photo_reactions_hide();
    set_selection(1);
    position_choices(nullptr, 0);
    mode = Mode::choosing;
    lv_obj_set_style_bg_color(layer, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(layer, LV_OPA_70, 0);
    lv_obj_set_hidden(layer, false);
    lv_obj_set_hidden(picker, false);
    lv_obj_set_hidden(feedback, true);
}

void photo_reactions_pending() {
    photo_reactions_hide();
    mode = Mode::sending;
    lv_obj_set_style_bg_opa(layer, LV_OPA_TRANSP, 0);
    lv_obj_set_hidden(layer, false);
    lv_obj_set_hidden(picker, true);
    lv_obj_set_hidden(feedback, false);
    lv_label_set_text(feedback, "Отправляем…");
}

void photo_reactions_result(PhotoReaction reaction, bool sent) {
    photo_reactions_pending();
    mode = sent ? Mode::sent : Mode::failed;
    lv_label_set_text(feedback, sent ? "Реакция отправлена" : "Не удалось отправить");
    if (sent) {
        const unsigned kind = static_cast<unsigned>(reaction);
        lv_image_set_src(hero, &images[kind]);
        lv_image_set_scale(hero, 740);
        lv_obj_set_style_image_opa(hero, LV_OPA_COVER, 0);
        lv_obj_align(hero, LV_ALIGN_CENTER, 0, -12);
        lv_obj_set_hidden(hero, false);
        lv_obj_set_hidden(feedback, true);
        for (unsigned i = 0; i < wave_count; ++i)
            lv_obj_set_style_border_color(waves[i], lv_color_hex(colors[kind][i]), 0);
        for (unsigned i = 0; i < echo_count; ++i) {
            lv_image_set_src(echoes[i], &images[kind]);
            lv_image_set_rotation(echoes[i], (i % 2 ? 1 : -1) * (65 + static_cast<int>(i) * 21));
        }
        for (unsigned i = 0; i < sparkle_count; ++i)
            lv_obj_set_style_bg_color(sparkles[i], lv_color_hex(colors[kind][i % 3]), 0);
    }
    started = lv_tick_get();
    if (animation) {
        lv_timer_reset(animation);
        lv_timer_resume(animation);
    } else {
        photo_reactions_hide();
        on_done();
    }
}

void photo_reactions_init(lv_obj_t *parent, void (*send)(PhotoReaction), void (*done)()) {
    on_send = send;
    on_done = done;
    for (unsigned i = 0; i < 5; ++i) {
        images[i].header.magic = LV_IMAGE_HEADER_MAGIC;
        images[i].header.cf = LV_COLOR_FORMAT_ARGB8888;
        images[i].header.w = images[i].header.h = icon_side;
        images[i].header.stride = icon_side * sizeof(uint32_t);
        images[i].data_size = icon_side * icon_side * sizeof(uint32_t);
        images[i].data = reinterpret_cast<const uint8_t *>(icons[i].data());
    }
    layer = lv_obj_create(parent);
    lv_obj_remove_style_all(layer);
    lv_obj_set_size(layer, lv_pct(100), lv_pct(100));
    lv_obj_center(layer);
    lv_obj_set_scrollable(layer, false);
    lv_obj_set_clickable(layer, true);
    lv_obj_set_gesture_bubble(layer, false);
    lv_obj_add_event_cb(layer, picker_input, LV_EVENT_ALL, nullptr);
    picker = lv_obj_create(layer);
    lv_obj_remove_style_all(picker);
    lv_obj_set_size(picker, lv_pct(100), lv_pct(100));
    lv_obj_center(picker);
    lv_obj_set_scrollable(picker, false);
    lv_obj_set_clickable(picker, false);
    message(picker, "Выбери реакцию", -133, &bibi_font_20);
    for (auto *&choice : choices) {
        choice = lv_image_create(picker);
        lv_obj_set_clickable(choice, false);
    }
    label = message(picker, "", 57, &bibi_font_26);
    for (unsigned i = 0; i < choice_count; ++i)
        indicators[i] = dot(picker, 7, static_cast<int>(i) * 17 - 26, 94);
    message(picker, "Свайп — листать, тап — отправить", 135, &bibi_font_16);
    for (unsigned i = 0; i < wave_count; ++i) {
        waves[i] = dot(layer, 75, 0, -12);
        lv_obj_set_style_bg_opa(waves[i], LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(waves[i], i == 0 ? 4 : 2, 0);
    }
    for (unsigned i = 0; i < sparkle_count; ++i)
        sparkles[i] = dot(layer, 3 + (i % 3) * 2, 0, 0);
    for (auto *&echo : echoes) {
        echo = lv_image_create(layer);
        lv_obj_set_clickable(echo, false);
    }
    hero = lv_image_create(layer);
    lv_obj_set_clickable(hero, false);
    feedback = message(layer, "", 174, &bibi_font_16);
    lv_obj_set_style_bg_color(feedback, lv_color_hex(0x251D19), 0);
    lv_obj_set_style_bg_opa(feedback, LV_OPA_90, 0);
    lv_obj_set_style_pad_all(feedback, 9, 0);
    lv_obj_set_style_radius(feedback, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_hor(feedback, 16, 0);
    animation = lv_timer_create(animate, 33, nullptr);
    photo_reactions_hide();
}
