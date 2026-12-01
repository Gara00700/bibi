#include "minigames.h"

#include <cmath>
#include <cstdlib>

#include "bibi_fonts.h"
#include "icons.h"
#include "ui.h"

namespace {

constexpr int side = 466, center = side / 2;
constexpr int portrait_slot = 2;

lv_obj_t *panel_obj, *title_label, *score_label, *hint_label, *time_ring, *target_ring, *moving_ring, *ground;
constexpr int bubble_count = 7;
lv_obj_t *bubbles[bubble_count];
float bubble_x[bubble_count], bubble_y[bubble_count], bubble_speed[bubble_count];
constexpr int log_count = 2;
lv_obj_t *logs[log_count];
float log_x[log_count];
lv_obj_t *spots[3];
lv_obj_t *pads[4];
lv_timer_t *timer;

MiniGame game;
minigame_done_cb on_done;
minigame_sound_cb on_sound;
PetLook game_look;
uint32_t started, last_tick, phase_at;
int score, tries;
bool waiting;   // for the player's tap

// Jump
float runner_y, runner_v;
float speed;
// Hide
int hidden_at, round_number;
// Memory
uint8_t sequence[32];
int sequence_length, shown, entered;
bool playing_back;

void sound(GameSound kind) {
    if (on_sound) on_sound(kind);
}

lv_obj_t *plain(lv_obj_t *parent) {
    lv_obj_t *object = lv_obj_create(parent);
    lv_obj_remove_style_all(object);
    lv_obj_set_clickable(object, false);
    lv_obj_set_scrollable(object, false);
    return object;
}

lv_obj_t *ring(int size, uint32_t color, int width) {
    lv_obj_t *object = plain(panel_obj);
    lv_obj_set_size(object, size, size);
    lv_obj_set_style_radius(object, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_color(object, lv_color_hex(color), 0);
    lv_obj_set_style_border_width(object, width, 0);
    lv_obj_set_style_border_opa(object, LV_OPA_COVER, 0);
    lv_obj_center(object);
    return object;
}

void draw_icon(lv_event_t *event) {
    lv_obj_t *object = lv_event_get_current_target_obj(event);
    lv_area_t area;
    lv_obj_get_coords(object, &area);
    icons::draw(lv_event_get_layer(event),
                static_cast<icons::Icon>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(object))),
                (area.x1 + area.x2 + 1) / 2.0f, (area.y1 + area.y2 + 1) / 2.0f, lv_area_get_width(&area),
                ui::background);
}

lv_obj_t *sprite(icons::Icon icon, int size) {
    lv_obj_t *object = plain(panel_obj);
    lv_obj_set_size(object, size, size);
    lv_obj_set_user_data(object, reinterpret_cast<void *>(static_cast<intptr_t>(icon)));
    lv_obj_add_event_cb(object, draw_icon, LV_EVENT_DRAW_MAIN, nullptr);
    return object;
}

void show_score() { lv_label_set_text_fmt(score_label, "%d", score); }

void finish(bool counted) {
    lv_timer_pause(timer);
    pet_portrait_hide(portrait_slot);
    lv_obj_set_hidden(panel_obj, true);
    if (!counted || !on_done) return;
    bool won = false;
    switch (game) {
        case MiniGame::train: won = score >= 3; break;
        case MiniGame::bubbles: won = score >= 15; break;
        case MiniGame::jump: won = score >= 8; break;
        case MiniGame::hide: won = score >= 3; break;
        case MiniGame::memory: won = score >= 5; break;
    }
    on_done(game, score, won);
}

uint32_t last_second;

// Also ticks once a second through the last three seconds.
void time_left(uint32_t elapsed, uint32_t length) {
    lv_arc_set_value(time_ring, static_cast<int32_t>(100 - LV_MIN(elapsed, length) * 100 / length));
    const uint32_t left = elapsed < length ? (length - elapsed + 999) / 1000 : 0;
    if (left >= 1 && left <= 3 && left != last_second) sound(GameSound::tick);
    last_second = left;
}

// ---------------------------------------------------------- the games

void pad_lit(int pad, bool lit) {
    for (int i = 0; i < 4; ++i)
        lv_obj_set_style_arc_opa(pads[i], i == pad && lit ? LV_OPA_COVER : LV_OPA_40, LV_PART_MAIN);
}

void next_hide_round() {
    hidden_at = std::rand() % 3;
    waiting = true;
    pet_portrait_hide(portrait_slot);
    lv_label_set_text_fmt(hint_label, "Раунд %d из 5: где спрятался?", round_number + 1);
}

void next_train_try() {
    waiting = true;
    phase_at = lv_tick_get();
}

void start_playback() {
    playing_back = true;
    shown = 0;
    entered = 0;
    phase_at = lv_tick_get() + 500;
    lv_label_set_text(hint_label, "Смотри и запоминай");
}

void tick(lv_timer_t *) {
    const uint32_t now = lv_tick_get();
    const float dt = LV_MIN(100u, now - last_tick) / 1000.0f;
    last_tick = now;
    const uint32_t elapsed = now - started;
    switch (game) {
        case MiniGame::train: {
            // The ring shrinks from the edge to the middle in 1.4 s.
            const float t = (now - phase_at) / 1400.0f;
            if (!waiting) {
                if (now - phase_at > 700) {
                    if (tries >= 5) {
                        finish(true);
                        return;
                    }
                    next_train_try();
                }
                break;
            }
            if (t >= 1) {
                waiting = false;
                ++tries;
                phase_at = now;
                sound(GameSound::miss);
                lv_label_set_text(hint_label, "Мимо! Жми, когда круги совпадут");
                break;
            }
            const int size = static_cast<int>(420 - 360 * t);
            lv_obj_set_size(moving_ring, size, size);
            lv_obj_center(moving_ring);
            break;
        }
        case MiniGame::bubbles: {
            constexpr uint32_t length = 20000;
            time_left(elapsed, length);
            if (elapsed >= length) {
                finish(true);
                return;
            }
            for (int i = 0; i < bubble_count; ++i) {
                if (lv_obj_is_hidden(bubbles[i])) {
                    if (std::rand() % 40 == 0) {
                        bubble_x[i] = 90 + std::rand() % (side - 180);
                        bubble_y[i] = side + 30;
                        bubble_speed[i] = 70 + std::rand() % 60 + elapsed / 200.0f;
                        lv_obj_set_hidden(bubbles[i], false);
                    }
                    continue;
                }
                bubble_y[i] -= bubble_speed[i] * dt;
                bubble_x[i] += std::sin(now / 400.0f + i) * 20 * dt;
                if (bubble_y[i] < -40) lv_obj_set_hidden(bubbles[i], true);
                lv_obj_set_pos(bubbles[i], static_cast<int>(bubble_x[i]) - 28, static_cast<int>(bubble_y[i]) - 28);
            }
            break;
        }
        case MiniGame::jump: {
            constexpr uint32_t length = 30000;
            time_left(elapsed, length);
            if (elapsed >= length) {
                finish(true);
                return;
            }
            speed = 230 + elapsed / 120.0f;
            runner_v += 1800 * dt;
            runner_y += runner_v * dt;
            if (runner_y > 0) {
                runner_y = 0;
                runner_v = 0;
            }
            pet_portrait_move(portrait_slot, 140, 338 + static_cast<int>(runner_y));
            for (int i = 0; i < log_count; ++i) {
                const float before = log_x[i];
                log_x[i] -= speed * dt;
                if (before >= 140 && log_x[i] < 140) {
                    ++score;
                    show_score();
                    sound(GameSound::point);
                }
                if (std::fabs(log_x[i] - 140) < 34 && runner_y > -44) {
                    sound(GameSound::crash);
                    finish(true);  // bumped into a log
                    return;
                }
                if (log_x[i] < -40) {
                    const float other = log_x[1 - i];
                    log_x[i] = LV_MAX(side + 40.0f, other + 220 + std::rand() % 200);
                }
                lv_obj_set_pos(logs[i], static_cast<int>(log_x[i]) - 26, 306);
            }
            break;
        }
        case MiniGame::hide:
            if (!waiting && now - phase_at > 1100) {
                if (++round_number >= 5) {
                    finish(true);
                    return;
                }
                next_hide_round();
            }
            break;
        case MiniGame::memory:
            if (!playing_back || static_cast<int32_t>(now - phase_at) < 0) break;
            if (shown < sequence_length * 2) {
                // Even steps light a pad, odd ones turn it off.
                const int pad = sequence[shown / 2];
                const bool on = shown % 2 == 0;
                pad_lit(pad, on);
                if (on) sound(static_cast<GameSound>(static_cast<int>(GameSound::pad0) + pad));
                phase_at = now + (on ? 450 : 200);
                ++shown;
            } else {
                playing_back = false;
                pad_lit(-1, false);
                lv_label_set_text(hint_label, "Повтори!");
            }
            break;
    }
}

void pressed(lv_event_t *) {
    if (lv_obj_is_hidden(panel_obj)) return;
    lv_point_t point;
    lv_indev_get_point(lv_indev_active(), &point);
    const uint32_t now = lv_tick_get();
    switch (game) {
        case MiniGame::train: {
            if (!waiting) break;
            waiting = false;
            ++tries;
            phase_at = now;
            const int size = lv_obj_get_width(moving_ring);
            const bool hit = std::abs(size - lv_obj_get_width(target_ring)) <= 28;
            if (hit) ++score;
            show_score();
            sound(hit ? GameSound::point : GameSound::miss);
            lv_label_set_text(hint_label, hit ? "Умница!" : "Чуть-чуть не так");
            break;
        }
        case MiniGame::bubbles:
            for (int i = 0; i < bubble_count; ++i) {
                if (lv_obj_is_hidden(bubbles[i])) continue;
                if (std::hypot(point.x - bubble_x[i], point.y - bubble_y[i]) < 40) {
                    lv_obj_set_hidden(bubbles[i], true);
                    ++score;
                    show_score();
                    sound(GameSound::pop);
                    break;
                }
            }
            break;
        case MiniGame::jump:
            if (runner_y >= 0) {
                runner_v = -640;
                sound(GameSound::jump);
            }
            break;
        case MiniGame::hide: {
            if (!waiting) break;
            const int chosen = point.x < 168 ? 0 : point.x < 298 ? 1 : 2;
            waiting = false;
            phase_at = now;
            const bool found = chosen == hidden_at;
            if (found) ++score;
            show_score();
            sound(found ? GameSound::found : GameSound::miss);
            lv_label_set_text(hint_label, found ? "Нашёлся!" : "Не тут!");
            pet_portrait_show(portrait_slot, panel_obj, game_look, 103 + hidden_at * 130, 270, 0.32f, found);
            break;
        }
        case MiniGame::memory: {
            if (playing_back) break;
            const float dx = point.x - center, dy = point.y - center;
            const float distance = std::hypot(dx, dy);
            if (distance < 80) break;
            // Pads: 0 top right, 1 bottom right, 2 bottom left, 3 top left.
            const int pad = dx >= 0 ? (dy < 0 ? 0 : 1) : (dy >= 0 ? 2 : 3);
            pad_lit(pad, true);
            if (pad != sequence[entered]) {
                sound(GameSound::crash);
                finish(true);
                return;
            }
            sound(static_cast<GameSound>(static_cast<int>(GameSound::pad0) + pad));
            if (++entered >= sequence_length) {
                score = sequence_length;
                show_score();
                if (sequence_length < static_cast<int>(sizeof(sequence))) sequence[sequence_length++] = std::rand() % 4;
                start_playback();
                phase_at = now + 700;
            }
            break;
        }
    }
}

}  // namespace

void minigames_init(lv_obj_t *screen) {
    panel_obj = lv_obj_create(screen);
    lv_obj_remove_style_all(panel_obj);
    lv_obj_set_size(panel_obj, side, side);
    lv_obj_center(panel_obj);
    lv_obj_set_scrollable(panel_obj, false);
    lv_obj_set_clickable(panel_obj, true);
    lv_obj_set_style_bg_color(panel_obj, lv_color_hex(ui::background), 0);
    lv_obj_set_style_bg_opa(panel_obj, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(panel_obj, pressed, LV_EVENT_PRESSED, nullptr);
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

    // Memory pads: four quarter arcs.
    static const uint32_t pad_colors[] = {0xFF6B6B, 0xFFD95A, 0x7DDBA3, 0x8FB8FF};
    for (int i = 0; i < 4; ++i) {
        lv_obj_t *arc = lv_arc_create(panel_obj);
        lv_obj_remove_style_all(arc);
        lv_obj_set_size(arc, 410, 410);
        lv_obj_center(arc);
        lv_arc_set_bg_angles(arc, 270 + i * 90 + 4, 270 + i * 90 + 86);
        lv_obj_set_style_arc_width(arc, 64, LV_PART_MAIN);
        lv_obj_set_style_arc_color(arc, lv_color_hex(pad_colors[i]), LV_PART_MAIN);
        lv_obj_set_style_arc_opa(arc, LV_OPA_40, LV_PART_MAIN);
        lv_obj_set_clickable(arc, false);
        pads[i] = arc;
    }
    ground = plain(panel_obj);
    lv_obj_set_size(ground, 400, 4);
    lv_obj_set_pos(ground, 33, 340);
    lv_obj_set_style_bg_color(ground, lv_color_hex(0x5A4238), 0);
    lv_obj_set_style_bg_opa(ground, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(ground, 2, 0);
    target_ring = ring(130, ui::surface_high, 8);
    moving_ring = ring(420, ui::accent, 6);
    title_label = ui::label(panel_obj, "", &bibi_font_20, ui::text, -186);
    score_label = ui::label(panel_obj, "0", &bibi_font_26, ui::text, -150);
    hint_label = ui::label(panel_obj, "", &bibi_font_16, ui::muted, 150);
    for (lv_obj_t *&bubble : bubbles) {
        bubble = plain(panel_obj);
        lv_obj_set_size(bubble, 56, 56);
        lv_obj_set_style_radius(bubble, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(bubble, lv_color_hex(icons::clean_color), 0);
        lv_obj_set_style_bg_opa(bubble, LV_OPA_20, 0);
        lv_obj_set_style_border_color(bubble, lv_color_hex(0xBFF3EA), 0);
        lv_obj_set_style_border_width(bubble, 3, 0);
        lv_obj_set_style_border_opa(bubble, LV_OPA_COVER, 0);
        lv_obj_t *shine = plain(bubble);
        lv_obj_set_size(shine, 12, 9);
        lv_obj_set_pos(shine, 13, 12);
        lv_obj_set_style_radius(shine, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(shine, lv_color_white(), 0);
        lv_obj_set_style_bg_opa(shine, LV_OPA_80, 0);
    }
    for (lv_obj_t *&log : logs) {
        log = plain(panel_obj);
        lv_obj_set_size(log, 52, 34);
        lv_obj_set_style_radius(log, 12, 0);
        lv_obj_set_style_bg_color(log, lv_color_hex(0x9A6440), 0);
        lv_obj_set_style_bg_opa(log, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(log, lv_color_hex(0xC9935E), 0);
        lv_obj_set_style_border_width(log, 4, 0);
    }
    static const icons::Icon hiding[] = {icons::Icon::plant, icons::Icon::toys, icons::Icon::bed};
    for (int i = 0; i < 3; ++i) {
        spots[i] = sprite(hiding[i], 110);
        lv_obj_set_pos(spots[i], 103 + i * 130 - 55, 250);
    }
    timer = lv_timer_create(tick, 30, nullptr);
    lv_timer_pause(timer);
}

void minigame_start(MiniGame which, const PetLook &look, const char *subtitle, minigame_done_cb done,
                    minigame_sound_cb sound_cb) {
    game = which;
    game_look = look;
    on_done = done;
    on_sound = sound_cb;
    score = tries = round_number = 0;
    last_second = 0;
    waiting = playing_back = false;
    started = last_tick = phase_at = lv_tick_get();
    static const char *const titles[] = {"Дрессировка", "Пузыри", "Прыжки", "Прятки", "Память"};
    lv_label_set_text(title_label, subtitle && subtitle[0] ? subtitle : titles[static_cast<int>(which)]);
    const bool timed = which == MiniGame::bubbles || which == MiniGame::jump;
    lv_obj_set_hidden(time_ring, !timed);
    lv_arc_set_value(time_ring, 100);
    for (lv_obj_t *pad : pads) lv_obj_set_hidden(pad, which != MiniGame::memory);
    lv_obj_set_hidden(ground, which != MiniGame::jump);
    // "Память" keeps its words inside the ring of pads.
    const bool inside = which == MiniGame::memory;
    lv_obj_align(title_label, LV_ALIGN_CENTER, 0, inside ? -44 : -186);
    lv_obj_align(score_label, LV_ALIGN_CENTER, 0, inside ? -6 : -150);
    lv_obj_align(hint_label, LV_ALIGN_CENTER, 0, inside ? 40 : 150);
    lv_obj_set_style_max_width(hint_label, inside ? 220 : 300, 0);
    lv_obj_set_hidden(target_ring, which != MiniGame::train);
    lv_obj_set_hidden(moving_ring, which != MiniGame::train);
    for (lv_obj_t *bubble : bubbles) lv_obj_set_hidden(bubble, true);
    for (int i = 0; i < log_count; ++i) {
        lv_obj_set_hidden(logs[i], which != MiniGame::jump);
        log_x[i] = side + 60 + i * 280;
    }
    for (lv_obj_t *spot : spots) lv_obj_set_hidden(spot, which != MiniGame::hide);
    pet_portrait_hide(portrait_slot);
    switch (which) {
        case MiniGame::train:
            lv_label_set_text(hint_label, "Жми, когда круги совпадут");
            pet_portrait_show(portrait_slot, panel_obj, look, center, 300, 0.42f, false);
            next_train_try();
            break;
        case MiniGame::bubbles:
            lv_label_set_text(hint_label, "Лопай пузыри!");
            break;
        case MiniGame::jump:
            runner_y = runner_v = 0;
            lv_label_set_text(hint_label, "Касание — прыжок");
            pet_portrait_show(portrait_slot, panel_obj, look, 140, 338, 0.34f, false);
            break;
        case MiniGame::hide:
            next_hide_round();
            break;
        case MiniGame::memory:
            sequence_length = 1;
            sequence[0] = std::rand() % 4;
            pad_lit(-1, false);
            start_playback();
            break;
    }
    show_score();
    lv_obj_set_hidden(panel_obj, false);
    lv_obj_move_foreground(panel_obj);
    lv_timer_reset(timer);
    lv_timer_resume(timer);
}

bool minigame_running() { return panel_obj && !lv_obj_is_hidden(panel_obj); }

void minigame_stop() {
    if (minigame_running()) finish(false);
}
