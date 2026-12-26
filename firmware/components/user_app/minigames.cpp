#include "minigames.h"

#include <cmath>
#include <cstdlib>
#include <initializer_list>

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
PetLook game_look;
uint32_t started, last_tick, phase_at;
int score, tries;
bool waiting;   // for the player's tap
float tilt_x, tilt_y;

// Jump
float runner_y, runner_v;
float speed;
// Hide: three things in three places; the pet is under `hidden_at` (a thing).
constexpr int slot_x[3] = {103, 233, 363};
int hidden_at, round_number;
int place_of[3];             // which place each thing stands in
int swaps_left, swap_a, swap_b;
enum class HidePhase : uint8_t { show, swap, guess, reveal } hide_phase;
// Memory
uint8_t sequence[32];
int sequence_length, shown, entered;
bool playing_back;
int lit_pad = -1;
uint32_t unlight_at;
// Fishing
lv_obj_t *water, *line, *hook, *boat;
constexpr int fish_count = 4;
struct Fish {
    lv_obj_t *object, *body, *tail;
    float x, y, speed;
    bool boot, swimming;
    uint32_t back_at;
};
Fish fish[fish_count];
float hook_x = center, hook_y = 280;
// Maze: a grid of cells with walls, made fresh for each of three levels.
constexpr int maze_n = 7, maze_cell = 40, maze_origin = center - maze_n * maze_cell / 2, ball_r = 10;
lv_obj_t *maze_box, *ball;
bool wall_east[maze_n][maze_n], wall_south[maze_n][maze_n];
float ball_x, ball_y, ball_vx, ball_vy;
// Snake
constexpr int snake_n = 12, snake_cell = 24, snake_origin = center - snake_n * snake_cell / 2;
constexpr int snake_most = snake_n * snake_n;
lv_obj_t *snake_box;
uint8_t snake_x[snake_most], snake_y[snake_most];
int snake_len, snake_dx, snake_dy, want_dx, want_dy, food_x, food_y;
uint32_t next_step;

lv_obj_t *plain(lv_obj_t *parent) {
    lv_obj_t *object = lv_obj_create(parent);
    lv_obj_remove_style_all(object);
    lv_obj_set_clickable(object, false);
    lv_obj_set_scrollable(object, false);
    return object;
}

lv_obj_t *blob(lv_obj_t *parent, int w, int h, uint32_t color, int radius = LV_RADIUS_CIRCLE) {
    lv_obj_t *object = plain(parent);
    lv_obj_set_size(object, w, h);
    lv_obj_set_style_radius(object, radius, 0);
    lv_obj_set_style_bg_color(object, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(object, LV_OPA_COVER, 0);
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
        case MiniGame::fishing: won = score >= 8; break;
        case MiniGame::maze: won = score >= 2; break;
        case MiniGame::snake: won = score >= 8; break;
    }
    on_done(game, score, won);
}

void time_left(uint32_t elapsed, uint32_t length) {
    lv_arc_set_value(time_ring, static_cast<int32_t>(100 - LV_MIN(elapsed, length) * 100 / length));
}

// ---------------------------------------------------------- memory

void pad_lit(int pad, bool lit) {
    for (int i = 0; i < 4; ++i)
        lv_obj_set_style_arc_opa(pads[i], i == pad && lit ? LV_OPA_COVER : LV_OPA_40, LV_PART_MAIN);
    lit_pad = lit ? pad : -1;
}

void start_playback() {
    playing_back = true;
    shown = 0;
    entered = 0;
    phase_at = lv_tick_get() + 500;
    lv_label_set_text(hint_label, "Смотри и запоминай");
}

// ---------------------------------------------------------- hide

void place_things(float t) {
    for (int thing = 0; thing < 3; ++thing) {
        float x = slot_x[place_of[thing]], y = 250;
        if (hide_phase == HidePhase::swap && (thing == swap_a || thing == swap_b)) {
            // The two things trade places along little arcs, one over, one under.
            const int from = slot_x[place_of[thing]], to = slot_x[place_of[thing == swap_a ? swap_b : swap_a]];
            x = from + (to - from) * t;
            y += (thing == swap_a ? -1 : 1) * std::sin(t * 3.14159f) * 34;
        }
        lv_obj_set_pos(spots[thing], static_cast<int>(x) - 55, static_cast<int>(y));
    }
}

uint32_t swap_ms() { return static_cast<uint32_t>(LV_MAX(260, 520 - round_number * 60)); }

void next_swap() {
    swap_a = std::rand() % 3;
    swap_b = (swap_a + 1 + std::rand() % 2) % 3;
    phase_at = lv_tick_get();
}

void next_hide_round() {
    for (int i = 0; i < 3; ++i) place_of[i] = i;
    hidden_at = std::rand() % 3;
    hide_phase = HidePhase::show;
    waiting = false;
    phase_at = lv_tick_get();
    place_things(0);
    // The pet peeks out next to its hiding place first, then the things swap.
    pet_portrait_show(portrait_slot, panel_obj, game_look, slot_x[hidden_at], 250, 0.3f, false);
    lv_label_set_text_fmt(hint_label, "Раунд %d из 5: следи за питомцем", round_number + 1);
}

// ---------------------------------------------------------- fishing

void respawn_fish(Fish &f, uint32_t now) {
    f.boot = std::rand() % 5 == 0;
    f.y = 200 + std::rand() % 190;
    const bool from_left = std::rand() % 2;
    f.x = from_left ? -30.0f : side + 30.0f;
    f.speed = (f.boot ? 40 + std::rand() % 20 : 70 + std::rand() % 70 + (now - started) / 600.0f) * (from_left ? 1 : -1);
    f.swimming = true;
    static const uint32_t colors[] = {0xFFB45B, 0x8FB8FF, 0xFF8A8A, 0x7DDBA3, 0xC3A6EF};
    const uint32_t color = f.boot ? 0x6B5A50 : colors[std::rand() % 5];
    lv_obj_set_style_bg_color(f.body, lv_color_hex(color), 0);
    lv_obj_set_style_bg_color(f.tail, lv_color_hex(color), 0);
    lv_obj_set_style_radius(f.body, f.boot ? 8 : LV_RADIUS_CIRCLE, 0);
    lv_obj_set_size(f.body, f.boot ? 34 : 44, f.boot ? 30 : 24);
    lv_obj_set_hidden(f.tail, f.boot);
    // The tail trails behind.
    lv_obj_set_pos(f.body, 8, 2);
    lv_obj_set_pos(f.tail, f.speed > 0 ? 0 : 46, 6);
    lv_obj_set_hidden(f.object, false);
}

void tick_fishing(uint32_t now, uint32_t elapsed, float dt) {
    constexpr uint32_t length = 30000;
    time_left(elapsed, length);
    if (elapsed >= length) {
        finish(true);
        return;
    }
    // The hook follows the tilt and stays inside the round screen.
    float tx = center + tilt_x * 1.8f, ty = 285 + tilt_y * 1.4f;
    ty = LV_CLAMP(185.0f, ty, 410.0f);
    const float dx = tx - center, dy = ty - center, far = std::hypot(dx, dy);
    if (far > 196) {
        tx = center + dx * 196 / far;
        ty = center + dy * 196 / far;
    }
    const float follow = std::fmin(1.0f, dt * 6);
    hook_x += (tx - hook_x) * follow;
    hook_y += (ty - hook_y) * follow;
    const int hx = static_cast<int>(hook_x), hy = static_cast<int>(hook_y);
    lv_obj_set_pos(hook, hx - 9, hy - 9);
    lv_obj_set_pos(line, hx - 1, 148);
    lv_obj_set_height(line, LV_MAX(1, hy - 148));
    lv_obj_set_pos(boat, hx - 42, 140);
    pet_portrait_move(portrait_slot, hx, 146);
    for (Fish &f : fish) {
        if (!f.swimming) {
            if (static_cast<int32_t>(now - f.back_at) >= 0) respawn_fish(f, now);
            continue;
        }
        f.x += f.speed * dt;
        f.y += std::sin(now / 300.0f + f.speed) * 6 * dt;
        if (f.x < -60 || f.x > side + 60) {
            f.swimming = false;
            f.back_at = now + 300 + std::rand() % 900;
            lv_obj_set_hidden(f.object, true);
            continue;
        }
        if (std::hypot(f.x - hook_x, f.y - hook_y) < 26) {
            f.swimming = false;
            f.back_at = now + 700;
            lv_obj_set_hidden(f.object, true);
            if (f.boot) {
                score = LV_MAX(0, score - 1);
                lv_label_set_text(hint_label, "Ботинок! Минус одна");
            } else {
                ++score;
                lv_label_set_text(hint_label, "Поймали!");
            }
            show_score();
            continue;
        }
        lv_obj_set_pos(f.object, static_cast<int>(f.x) - 30, static_cast<int>(f.y) - 14);
    }
}

// ---------------------------------------------------------- maze

void make_maze() {
    // Depth-first carving from the top left: every cell is reachable.
    bool seen[maze_n][maze_n] = {};
    for (int r = 0; r < maze_n; ++r)
        for (int c = 0; c < maze_n; ++c) wall_east[r][c] = wall_south[r][c] = true;
    int stack_r[maze_n * maze_n], stack_c[maze_n * maze_n], depth = 0;
    stack_r[0] = stack_c[0] = 0;
    seen[0][0] = true;
    depth = 1;
    while (depth) {
        const int r = stack_r[depth - 1], c = stack_c[depth - 1];
        int options[4], count = 0;
        if (r > 0 && !seen[r - 1][c]) options[count++] = 0;
        if (c < maze_n - 1 && !seen[r][c + 1]) options[count++] = 1;
        if (r < maze_n - 1 && !seen[r + 1][c]) options[count++] = 2;
        if (c > 0 && !seen[r][c - 1]) options[count++] = 3;
        if (!count) {
            --depth;
            continue;
        }
        const int way = options[std::rand() % count];
        const int nr = r + (way == 2) - (way == 0), nc = c + (way == 1) - (way == 3);
        if (way == 0) wall_south[nr][c] = false;
        if (way == 1) wall_east[r][c] = false;
        if (way == 2) wall_south[r][c] = false;
        if (way == 3) wall_east[r][nc] = false;
        seen[nr][nc] = true;
        stack_r[depth] = nr;
        stack_c[depth] = nc;
        ++depth;
    }
    ball_x = ball_y = maze_origin + maze_cell / 2.0f;
    ball_vx = ball_vy = 0;
    lv_obj_invalidate(maze_box);
}

bool blocks_x(int r, int c, int towards) {
    // A wall on the east (towards > 0) or west side of cell (r, c).
    if (r < 0 || r >= maze_n) return false;
    if (towards > 0) return c >= maze_n - 1 || wall_east[r][c];
    return c <= 0 || wall_east[r][c - 1];
}

bool blocks_y(int r, int c, int towards) {
    if (c < 0 || c >= maze_n) return false;
    if (towards > 0) return r >= maze_n - 1 || wall_south[r][c];
    return r <= 0 || wall_south[r - 1][c];
}

int cell_of(float v) { return LV_CLAMP(0, static_cast<int>((v - maze_origin) / maze_cell), maze_n - 1); }

void roll_ball(float dt) {
    constexpr float accel = 900, most = 260;
    ball_vx += tilt_x / 100.0f * accel * dt;
    ball_vy += tilt_y / 100.0f * accel * dt;
    const float drag = std::fmax(0.0f, 1 - 2.2f * dt);
    ball_vx = LV_CLAMP(-most, ball_vx * drag, most);
    ball_vy = LV_CLAMP(-most, ball_vy * drag, most);
    // Small steps, so the ball never jumps through a wall.
    const int steps = 1 + static_cast<int>(std::fmax(std::fabs(ball_vx), std::fabs(ball_vy)) * dt / 3);
    const float ds = dt / steps;
    for (int i = 0; i < steps; ++i) {
        const int c = cell_of(ball_x), r1 = cell_of(ball_y - ball_r + 1), r2 = cell_of(ball_y + ball_r - 1);
        float nx = ball_x + ball_vx * ds;
        const float right = maze_origin + (c + 1) * maze_cell, left = maze_origin + c * maze_cell;
        if (ball_vx > 0 && nx + ball_r > right && (blocks_x(r1, c, 1) || blocks_x(r2, c, 1))) {
            nx = right - ball_r;
            ball_vx *= -0.2f;
        } else if (ball_vx < 0 && nx - ball_r < left && (blocks_x(r1, c, -1) || blocks_x(r2, c, -1))) {
            nx = left + ball_r;
            ball_vx *= -0.2f;
        }
        ball_x = nx;
        const int r = cell_of(ball_y), c1 = cell_of(ball_x - ball_r + 1), c2 = cell_of(ball_x + ball_r - 1);
        float ny = ball_y + ball_vy * ds;
        const float bottom = maze_origin + (r + 1) * maze_cell, top = maze_origin + r * maze_cell;
        if (ball_vy > 0 && ny + ball_r > bottom && (blocks_y(r, c1, 1) || blocks_y(r, c2, 1))) {
            ny = bottom - ball_r;
            ball_vy *= -0.2f;
        } else if (ball_vy < 0 && ny - ball_r < top && (blocks_y(r, c1, -1) || blocks_y(r, c2, -1))) {
            ny = top + ball_r;
            ball_vy *= -0.2f;
        }
        ball_y = ny;
    }
    lv_obj_set_pos(ball, static_cast<int>(ball_x) - ball_r - 1, static_cast<int>(ball_y) - ball_r - 1);
}

void tick_maze(uint32_t elapsed, float dt) {
    constexpr uint32_t length = 60000;
    time_left(elapsed, length);
    if (elapsed >= length) {
        finish(true);
        return;
    }
    roll_ball(dt);
    const float goal = maze_origin + (maze_n - 0.5f) * maze_cell;
    if (std::hypot(ball_x - goal, ball_y - goal) < 16) {
        ++score;
        show_score();
        if (score >= 3) {
            finish(true);
            return;
        }
        lv_label_set_text_fmt(hint_label, "Лабиринт %d из 3", score + 1);
        make_maze();
    }
}

void draw_maze(lv_event_t *event) {
    lv_layer_t *layer = lv_event_get_layer(event);
    lv_draw_line_dsc_t dsc;
    lv_draw_line_dsc_init(&dsc);
    dsc.color = lv_color_hex(0xC9935E);
    dsc.width = 4;
    dsc.round_start = dsc.round_end = 1;
    auto wall = [&](int x1, int y1, int x2, int y2) {
        dsc.p1 = {static_cast<lv_value_precise_t>(x1), static_cast<lv_value_precise_t>(y1)};
        dsc.p2 = {static_cast<lv_value_precise_t>(x2), static_cast<lv_value_precise_t>(y2)};
        lv_draw_line(layer, &dsc);
    };
    const int o = maze_origin, e = maze_origin + maze_n * maze_cell;
    wall(o, o, e, o);
    wall(o, o, o, e);
    for (int r = 0; r < maze_n; ++r)
        for (int c = 0; c < maze_n; ++c) {
            const int x = o + c * maze_cell, y = o + r * maze_cell;
            if (wall_east[r][c]) wall(x + maze_cell, y, x + maze_cell, y + maze_cell);
            if (wall_south[r][c]) wall(x, y + maze_cell, x + maze_cell, y + maze_cell);
        }
    const float goal = o + (maze_n - 0.5f) * maze_cell;
    icons::draw(layer, icons::Icon::bone, goal, goal, 30, ui::background);
}

// ---------------------------------------------------------- snake

void place_food() {
    for (int tries_left = 400; tries_left > 0; --tries_left) {
        const int x = std::rand() % snake_n, y = std::rand() % snake_n;
        bool taken = false;
        for (int i = 0; i < snake_len && !taken; ++i) taken = snake_x[i] == x && snake_y[i] == y;
        if (!taken) {
            food_x = x;
            food_y = y;
            return;
        }
    }
}

void steer(int dx, int dy) {
    // Never straight back into itself.
    if (dx == -snake_dx && dy == -snake_dy) return;
    want_dx = dx;
    want_dy = dy;
}

void tick_snake(uint32_t now) {
    if (std::fabs(tilt_x) > std::fabs(tilt_y) && std::fabs(tilt_x) > 28) steer(tilt_x > 0 ? 1 : -1, 0);
    else if (std::fabs(tilt_y) > 28) steer(0, tilt_y > 0 ? 1 : -1);
    if (static_cast<int32_t>(now - next_step) < 0) return;
    next_step = now + static_cast<uint32_t>(LV_MAX(110, 260 - score * 10));
    snake_dx = want_dx;
    snake_dy = want_dy;
    const int hx = snake_x[0] + snake_dx, hy = snake_y[0] + snake_dy;
    bool crash = hx < 0 || hy < 0 || hx >= snake_n || hy >= snake_n;
    const bool eats = hx == food_x && hy == food_y;
    // The tail moves away this step unless the snake grows.
    for (int i = 0; i < snake_len - (eats ? 0 : 1) && !crash; ++i) crash = snake_x[i] == hx && snake_y[i] == hy;
    if (crash) {
        lv_label_set_text(hint_label, "Ой! Врезалась");
        finish(true);
        return;
    }
    if (eats && snake_len < snake_most) ++snake_len;
    for (int i = snake_len - 1; i > 0; --i) {
        snake_x[i] = snake_x[i - 1];
        snake_y[i] = snake_y[i - 1];
    }
    snake_x[0] = static_cast<uint8_t>(hx);
    snake_y[0] = static_cast<uint8_t>(hy);
    if (eats) {
        ++score;
        show_score();
        place_food();
    }
    lv_obj_invalidate(snake_box);
}

void draw_snake(lv_event_t *event) {
    lv_layer_t *layer = lv_event_get_layer(event);
    lv_draw_rect_dsc_t rect;
    lv_draw_rect_dsc_init(&rect);
    const int o = snake_origin, e = snake_origin + snake_n * snake_cell;
    // The field.
    rect.bg_color = lv_color_hex(ui::surface);
    rect.bg_opa = LV_OPA_COVER;
    rect.radius = 14;
    rect.border_color = lv_color_hex(ui::surface_high);
    rect.border_width = 3;
    lv_area_t area = {o - 4, o - 4, e + 3, e + 3};
    lv_draw_rect(layer, &rect, &area);
    rect.border_width = 0;
    for (int i = snake_len - 1; i >= 0; --i) {
        const int x = o + snake_x[i] * snake_cell, y = o + snake_y[i] * snake_cell;
        rect.bg_color = lv_color_hex(i == 0 ? ui::accent : 0xFFE3C9);
        rect.radius = i == 0 ? 9 : 7;
        area = {x + 2, y + 2, x + snake_cell - 3, y + snake_cell - 3};
        lv_draw_rect(layer, &rect, &area);
    }
    // Eyes on the head, looking where it goes.
    rect.bg_color = lv_color_hex(0x2A1C24);
    rect.radius = LV_RADIUS_CIRCLE;
    const int hx = o + snake_x[0] * snake_cell + snake_cell / 2 + snake_dx * 4,
              hy = o + snake_y[0] * snake_cell + snake_cell / 2 + snake_dy * 4;
    for (int s = -1; s <= 1; s += 2) {
        const int ex = hx + (snake_dy ? s * 5 : 0), ey = hy + (snake_dx ? s * 5 : 0);
        area = {ex - 2, ey - 2, ex + 2, ey + 2};
        lv_draw_rect(layer, &rect, &area);
    }
    icons::draw(layer, icons::Icon::bone, o + food_x * snake_cell + snake_cell / 2.0f,
                o + food_y * snake_cell + snake_cell / 2.0f, snake_cell + 4, ui::surface);
}

// ---------------------------------------------------------- the games

void tick(lv_timer_t *) {
    const uint32_t now = lv_tick_get();
    // A slow frame must not let things jump through each other.
    const float dt = LV_MIN(60u, now - last_tick) / 1000.0f;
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
                    waiting = true;
                    phase_at = now;
                }
                break;
            }
            if (t >= 1) {
                waiting = false;
                ++tries;
                phase_at = now;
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
                // Bumping is checked before the point, so a crash never scores.
                if (std::fabs(log_x[i] - 140) < 34 && runner_y > -44) {
                    lv_label_set_text(hint_label, "Бум! Споткнулся о бревно");
                    finish(true);
                    return;
                }
                if (before >= 140 && log_x[i] < 140) {
                    ++score;
                    show_score();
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
            switch (hide_phase) {
                case HidePhase::show:
                    if (now - phase_at > 1100) {
                        pet_portrait_hide(portrait_slot);
                        hide_phase = HidePhase::swap;
                        swaps_left = 2 + round_number;
                        lv_label_set_text(hint_label, "Следи, где питомец!");
                        next_swap();
                    }
                    break;
                case HidePhase::swap: {
                    const float t = LV_MIN(1.0f, (now - phase_at) / static_cast<float>(swap_ms()));
                    place_things(t);
                    if (t >= 1) {
                        const int a = place_of[swap_a];
                        place_of[swap_a] = place_of[swap_b];
                        place_of[swap_b] = a;
                        if (--swaps_left > 0) {
                            next_swap();
                        } else {
                            hide_phase = HidePhase::guess;
                            place_things(0);
                            waiting = true;
                            lv_label_set_text(hint_label, "Где спрятался? Коснись");
                        }
                    }
                    break;
                }
                case HidePhase::guess:
                    break;
                case HidePhase::reveal:
                    if (now - phase_at > 1200) {
                        if (++round_number >= 5) {
                            finish(true);
                            return;
                        }
                        next_hide_round();
                    }
                    break;
            }
            break;
        case MiniGame::memory:
            // A pad pressed by the player goes dark again after a moment.
            if (!playing_back && lit_pad >= 0 && static_cast<int32_t>(now - unlight_at) >= 0) pad_lit(-1, false);
            if (!playing_back || static_cast<int32_t>(now - phase_at) < 0) break;
            if (shown < sequence_length * 2) {
                // Even steps light a pad, odd ones turn it off.
                const int pad = sequence[shown / 2];
                const bool on = shown % 2 == 0;
                pad_lit(pad, on);
                phase_at = now + (on ? 450 : 200);
                ++shown;
            } else {
                playing_back = false;
                pad_lit(-1, false);
                lv_label_set_text(hint_label, "Повтори!");
            }
            break;
        case MiniGame::fishing:
            tick_fishing(now, elapsed, dt);
            break;
        case MiniGame::maze:
            tick_maze(elapsed, dt);
            break;
        case MiniGame::snake:
            tick_snake(now);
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
                    break;
                }
            }
            break;
        case MiniGame::jump:
            if (runner_y >= 0) runner_v = -640;
            break;
        case MiniGame::hide: {
            if (!waiting || hide_phase != HidePhase::guess) break;
            const int place = point.x < 168 ? 0 : point.x < 298 ? 1 : 2;
            waiting = false;
            hide_phase = HidePhase::reveal;
            phase_at = now;
            const bool found = place_of[hidden_at] == place;
            if (found) ++score;
            show_score();
            lv_label_set_text(hint_label, found ? "Нашёлся!" : "Не тут!");
            pet_portrait_show(portrait_slot, panel_obj, game_look, slot_x[place_of[hidden_at]], 250, 0.3f, found);
            break;
        }
        case MiniGame::memory: {
            if (playing_back) break;
            const float dx = point.x - center, dy = point.y - center;
            if (std::hypot(dx, dy) < 80) break;
            // Pads: 0 top right, 1 bottom right, 2 bottom left, 3 top left.
            const int pad = dx >= 0 ? (dy < 0 ? 0 : 1) : (dy >= 0 ? 2 : 3);
            pad_lit(pad, true);
            unlight_at = now + 250;
            if (pad != sequence[entered]) {
                lv_label_set_text(hint_label, "Ошибка!");
                finish(true);
                return;
            }
            if (++entered >= sequence_length) {
                score = sequence_length;
                show_score();
                if (sequence_length < static_cast<int>(sizeof(sequence))) sequence[sequence_length++] = std::rand() % 4;
                start_playback();
                phase_at = now + 700;
            }
            break;
        }
        case MiniGame::snake: {
            // A tap steers too: towards the tap, along the longer way.
            const int hx = snake_origin + snake_x[0] * snake_cell + snake_cell / 2;
            const int hy = snake_origin + snake_y[0] * snake_cell + snake_cell / 2;
            const int dx = point.x - hx, dy = point.y - hy;
            if (std::abs(dx) > std::abs(dy)) steer(dx > 0 ? 1 : -1, 0);
            else steer(0, dy > 0 ? 1 : -1);
            break;
        }
        case MiniGame::fishing:
        case MiniGame::maze:
            break;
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

    // Fishing: the pond under everything else.
    water = blob(panel_obj, side, side - 150, 0x173A57, 0);
    lv_obj_set_pos(water, 0, 150);
    line = blob(panel_obj, 2, 100, 0xE6EEFF, 0);
    boat = blob(panel_obj, 84, 16, 0x9A6440, 8);
    hook = plain(panel_obj);
    lv_obj_set_size(hook, 18, 18);
    lv_obj_set_style_radius(hook, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_color(hook, lv_color_hex(ui::accent), 0);
    lv_obj_set_style_border_width(hook, 4, 0);
    lv_obj_set_style_border_opa(hook, LV_OPA_COVER, 0);
    for (Fish &f : fish) {
        f.object = plain(panel_obj);
        lv_obj_set_size(f.object, 62, 30);
        f.tail = blob(f.object, 16, 18, 0xFFB45B);
        f.body = blob(f.object, 44, 24, 0xFFB45B);
    }
    // Maze and snake draw themselves.
    maze_box = plain(panel_obj);
    lv_obj_set_size(maze_box, side, side);
    lv_obj_add_event_cb(maze_box, draw_maze, LV_EVENT_DRAW_MAIN, nullptr);
    ball = blob(panel_obj, ball_r * 2 + 2, ball_r * 2 + 2, ui::accent);
    lv_obj_set_style_border_color(ball, lv_color_hex(0xFFE3C9), 0);
    lv_obj_set_style_border_width(ball, 3, 0);
    snake_box = plain(panel_obj);
    lv_obj_set_size(snake_box, side, side);
    lv_obj_add_event_cb(snake_box, draw_snake, LV_EVENT_DRAW_MAIN, nullptr);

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
    for (int i = 0; i < 3; ++i) spots[i] = sprite(hiding[i], 110);
    timer = lv_timer_create(tick, 30, nullptr);
    lv_timer_pause(timer);
}

const char *minigame_name(MiniGame which) {
    static const char *const names[minigame_count] = {"Дрессировка", "Пузыри", "Прыжки", "Прятки",
                                                      "Память",      "Рыбалка", "Лабиринт", "Змейка"};
    return names[static_cast<int>(which) % minigame_count];
}

void minigame_start(MiniGame which, const PetLook &look, const char *subtitle, minigame_done_cb done) {
    game = which;
    game_look = look;
    on_done = done;
    score = tries = round_number = 0;
    waiting = playing_back = false;
    tilt_x = tilt_y = 0;
    started = last_tick = phase_at = lv_tick_get();
    lv_label_set_text(title_label, subtitle && subtitle[0] ? subtitle : minigame_name(which));
    const bool timed = which == MiniGame::bubbles || which == MiniGame::jump || which == MiniGame::fishing ||
                       which == MiniGame::maze;
    lv_obj_set_hidden(time_ring, !timed);
    lv_arc_set_value(time_ring, 100);
    for (lv_obj_t *pad : pads) lv_obj_set_hidden(pad, which != MiniGame::memory);
    lv_obj_set_hidden(ground, which != MiniGame::jump);
    // "Память" keeps its words inside the ring of pads; the maze and the snake
    // keep theirs above and below the field.
    const bool inside = which == MiniGame::memory;
    const bool field = which == MiniGame::maze || which == MiniGame::snake;
    lv_obj_align(title_label, LV_ALIGN_CENTER, 0, inside ? -44 : field ? -196 : -186);
    lv_obj_align(score_label, LV_ALIGN_CENTER, 0, inside ? -6 : field ? -168 : -150);
    lv_obj_align(hint_label, LV_ALIGN_CENTER, 0, inside ? 40 : field ? 174 : 150);
    lv_obj_set_style_max_width(hint_label, inside ? 220 : 300, 0);
    lv_obj_set_hidden(target_ring, which != MiniGame::train);
    lv_obj_set_hidden(moving_ring, which != MiniGame::train);
    for (lv_obj_t *bubble : bubbles) lv_obj_set_hidden(bubble, true);
    for (int i = 0; i < log_count; ++i) {
        lv_obj_set_hidden(logs[i], which != MiniGame::jump);
        log_x[i] = side + 60 + i * 280;
    }
    for (lv_obj_t *spot : spots) lv_obj_set_hidden(spot, which != MiniGame::hide);
    const bool fishing = which == MiniGame::fishing;
    for (lv_obj_t *part : {water, line, hook, boat}) lv_obj_set_hidden(part, !fishing);
    for (Fish &f : fish) {
        f.swimming = false;
        f.back_at = started + 400 + std::rand() % 1600;
        lv_obj_set_hidden(f.object, true);
    }
    lv_obj_set_hidden(maze_box, which != MiniGame::maze);
    lv_obj_set_hidden(ball, which != MiniGame::maze);
    lv_obj_set_hidden(snake_box, which != MiniGame::snake);
    pet_portrait_hide(portrait_slot);
    switch (which) {
        case MiniGame::train:
            lv_label_set_text(hint_label, "Жми, когда круги совпадут");
            pet_portrait_show(portrait_slot, panel_obj, look, center, 300, 0.42f, false);
            waiting = true;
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
        case MiniGame::fishing:
            hook_x = center;
            hook_y = 285;
            lv_label_set_text(hint_label, "Наклоняй брелок к рыбкам");
            pet_portrait_show(portrait_slot, panel_obj, look, center, 146, 0.2f, false);
            break;
        case MiniGame::maze:
            lv_label_set_text(hint_label, "Кати шарик к косточке");
            make_maze();
            break;
        case MiniGame::snake:
            snake_len = 3;
            for (int i = 0; i < snake_len; ++i) {
                snake_x[i] = static_cast<uint8_t>(snake_n / 2 - i);
                snake_y[i] = snake_n / 2;
            }
            snake_dx = want_dx = 1;
            snake_dy = want_dy = 0;
            next_step = started + 700;
            place_food();
            lv_label_set_text(hint_label, "Наклоняй или касайся");
            lv_obj_invalidate(snake_box);
            break;
    }
    show_score();
    lv_obj_set_hidden(panel_obj, false);
    lv_obj_move_foreground(panel_obj);
    lv_timer_reset(timer);
    lv_timer_resume(timer);
}

bool minigame_running() { return panel_obj && !lv_obj_is_hidden(panel_obj); }

void minigame_tilt(int x, int y) {
    tilt_x = LV_CLAMP(-100, x, 100);
    tilt_y = LV_CLAMP(-100, y, 100);
}

bool minigame_uses_tilt() {
    return minigame_running() && (game == MiniGame::fishing || game == MiniGame::maze || game == MiniGame::snake);
}

void minigame_stop() {
    if (minigame_running()) finish(false);
}
