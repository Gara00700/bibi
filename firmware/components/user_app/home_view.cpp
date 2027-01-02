#include "home_view.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "home_gfx.h"
#include "home_life.h"
#include "home_prologue.h"
#include "home_scene.h"
#include "home_shop.h"
#include "home_shake.h"

#ifdef BIBI_SIMULATOR
#include "home_gift.h"
static GiftState sim_gift = GiftState::normal;
GiftState gift_state() { return sim_gift; }
void gift_set_state(GiftState s) { sim_gift = s; }
GiftCommand gift_take_command() { return GiftCommand::none; }
static void *big_alloc(size_t n) { return std::malloc(n); }
static uint32_t micros() { return lv_tick_get() * 1000u; }
static size_t free_internal() { return 0; }
#else
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "home_gift.h"
static void *big_alloc(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
static uint32_t micros() { return static_cast<uint32_t>(esp_timer_get_time()); }
static size_t free_internal() { return heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }
#endif

LV_FONT_DECLARE(bibi_font_16);
LV_FONT_DECLARE(bibi_font_20);

using namespace home;

namespace {

constexpr int side = W * scale;  // 465
constexpr uint32_t ink = 0x2A1C22;
constexpr uint32_t cream = 0xFFF8EE;

HomeHooks hooks;
lv_obj_t *canvas;
uint16_t *pixels;       // side x side RGB565
Frame *cur, *prev;
uint16_t lut[256];
Light shown_light;
bool full_redraw = true;
bool visible;
lv_timer_t *timer;

// Overlay.
lv_obj_t *bubble, *bubble_label, *bubble_tail[3];
lv_obj_t *chip, *chip_label;
lv_obj_t *dots[3], *faces[2];
lv_obj_t *status, *status_label;
lv_obj_t *note_text, *note_sign;
lv_obj_t *hint, *skip_arc;
lv_obj_t *home_label;

// The flat.
Config config;
World world;
Room room = hall;
bool manual_room = false;
uint32_t chip_until;
uint32_t status_until;
const char *bubble_text;
uint32_t bubble_started;
bool bubble_done;
Room fade_to = hall;
uint32_t fade_started;
bool fading;
Frame *slide_old;
uint16_t slide_lut[256];
int slide_direction;
constexpr uint32_t slide_ms = 420;

struct Override {
    int who = -1;
    uint32_t until = 0;
    Pose pose = Pose::wave;
    Emote emote = Emote::none;
    uint32_t started = 0;
};
Override overrides[2];
const char *local_line;   // a line from a tap («Вообще-то наш.»)
int local_line_who = -1;
uint32_t local_line_until;

// Commands to the heroes.
Interrupt command;
char command_text[100];
uint32_t command_until;          // lv tick: after this the command is forgotten
int pending_command = -1, pending_hero = 0;
uint32_t pending_at;
lv_obj_t *ring, *ring_title, *ring_buttons[ring_commands];
int ring_hero = 1;
// Invitations: the ring on the partner's hero, the question that came here.
lv_obj_t *invite_ring, *invite_title;
lv_obj_t *question, *question_text, *question_yes, *question_yes_label, *question_later;
int question_kind;               // 0 none
bool question_pending;           // came while the screen was dark

const Interrupt *active_command() {
    if (command.command < 0) return nullptr;
    if (static_cast<int32_t>(command_until - lv_tick_get()) <= 0) {
        command.command = -1;
        return nullptr;
    }
    return &command;
}

// Moments to feel: emotes that just appeared, a command's line, the prologue.
Emote felt_emote[2];
uint32_t last_feel;
bool command_felt;

void feel(Feel f) {
    const uint32_t now = lv_tick_get();
    if (now - last_feel < 650 || !hooks.feel) return;
    last_feel = now;
    hooks.feel(f);
}

void feel_world(uint32_t now) {
    (void)now;
    // A command: the sound comes with the hero's line.
    const Interrupt *cmd = active_command();
    if (!cmd) command_felt = false;
    if (cmd && !command_felt && world.bubble.who == cmd->actor && world.bubble.text && world.bubble.text[0]) {
        command_felt = true;
        static const Feel by_command[] = {Feel::kiss, Feel::hug, Feel::hello, Feel::sparkle, Feel::tune, Feel::laugh};
        feel(by_command[cmd->command]);
    }
    for (int who = 0; who < 2; ++who) {
        const Hero &h = world.hero[who];
        const Emote e = h.room == room ? h.emote : Emote::none;
        if (e != felt_emote[who] && e != Emote::none) {
            switch (e) {
                case Emote::heart:
                case Emote::hearts: feel(cmd && cmd->command == 0 ? Feel::kiss : Feel::hug); break;
                case Emote::bang: feel(Feel::surprise); break;
                case Emote::note: if (!cmd) feel(Feel::tune); break;
                case Emote::spark: feel(Feel::sparkle); break;
                default: break;
            }
        }
        felt_emote[who] = e;
    }
}

// Touch.
uint32_t pressed_at;
bool pressing;
bool moved;
uint32_t last_tap;
uint32_t last_bed_tap;
bool bed_tap_pending;
BedVisit bed_visit;
ApartmentLights room_lights;
BathroomVisit bathroom_visit;
lv_obj_t *shower_prompt;
lv_obj_t *shower_solo_label, *shower_shared_label;
uint32_t shower_started[2];
bool shower_has_started[2];
ShakeScene apartment_shake;
lv_obj_t *bed_prompt;
int press_x, press_y;

// Prologue.
enum class Mode : uint8_t { flat, star, prologue, welcome };
Mode mode = Mode::flat;
bool preview;
uint32_t pro_t;
uint32_t pro_last;
bool pro_auto;
bool pro_key;
bool touch_armed;
uint8_t saved_chapter;
void (*welcome_done)();
uint32_t welcome_started;

// Timings for the acceptance table.
struct Perf {
    uint32_t frames = 0;
    uint32_t interval_hist[16] = {};   // 5 ms buckets
    uint32_t interval_max = 0;
    uint32_t touch_hist[16] = {};      // 10 ms buckets
    uint32_t touch_max = 0;
    uint32_t touches = 0;
    uint32_t render_us_max = 0;
    uint32_t render_us_sum = 0;
    uint32_t renders = 0;
    uint32_t wake_ms_max = 0;
    uint32_t swipe_ms_max = 0;
    uint32_t last_frame_at = 0;
    uint32_t touch_at = 0;             // a touch waiting for its frame
    uint32_t wake_at = 0;
    uint32_t swipe_at = 0;
    bool frame_pending = false;
};
Perf perf;

void hist_add(uint32_t *h, uint32_t v, uint32_t bucket) {
    uint32_t i = v / bucket;
    if (i > 15) i = 15;
    ++h[i];
}

uint32_t hist_p95(const uint32_t *h, uint32_t bucket) {
    uint32_t total = 0;
    for (int i = 0; i < 16; ++i) total += h[i];
    if (!total) return 0;
    uint32_t acc = 0;
    for (int i = 0; i < 16; ++i) {
        acc += h[i];
        if (acc * 100 >= total * 95) return (i + 1) * bucket;
    }
    return 16 * bucket;
}

void on_refr_ready(lv_event_t *) {
    if (!perf.frame_pending) return;
    perf.frame_pending = false;
    const uint32_t now = lv_tick_get();
    if (perf.last_frame_at) {
        const uint32_t d = now - perf.last_frame_at;
        if (d < 1000) {
            hist_add(perf.interval_hist, d, 5);
            if (d > perf.interval_max) perf.interval_max = d;
        }
    }
    perf.last_frame_at = now;
    ++perf.frames;
    if (perf.touch_at) {
        const uint32_t d = now - perf.touch_at;
        hist_add(perf.touch_hist, d, 10);
        if (d > perf.touch_max) perf.touch_max = d;
        ++perf.touches;
        perf.touch_at = 0;
    }
    if (perf.wake_at) {
        const uint32_t d = now - perf.wake_at;
        if (d > perf.wake_ms_max) perf.wake_ms_max = d;
        perf.wake_at = 0;
    }
    if (perf.swipe_at && !fading) {
        const uint32_t d = now - perf.swipe_at;
        if (d > perf.swipe_ms_max) perf.swipe_ms_max = d;
        perf.swipe_at = 0;
    }
}

// ------------------------------------------------------------------------
lv_obj_t *box(lv_obj_t *parent, uint32_t bg, int radius) {
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_style_bg_color(o, lv_color_hex(bg), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_set_scrollable(o, false);
    lv_obj_set_clickable(o, false);
    lv_obj_set_hidden(o, true);
    return o;
}

lv_obj_t *text(lv_obj_t *parent, const lv_font_t *font, uint32_t color) {
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_set_clickable(l, false);
    return l;
}

int isqrt(int v) {
    int r = 0;
    while ((r + 1) * (r + 1) <= v) ++r;
    return r;
}

// Horizontal room inside the round panel at physical row y, with a margin.
void chord(int y, int margin, int &x0, int &x1) {
    const int dy = y - 233;
    const int r = 233 - margin;
    const int half = dy * dy < r * r ? isqrt(r * r - dy * dy) : 0;
    x0 = 233 - half;
    x1 = 233 + half;
}

int utf8_chars(const char *s) {
    int n = 0;
    for (; *s; ++s)
        if ((*s & 0xC0) != 0x80) ++n;
    return n;
}

void utf8_prefix(const char *s, int chars, char *out, int cap) {
    int n = 0, i = 0;
    for (; s[i] && i < cap - 1; ++i) {
        if ((s[i] & 0xC0) != 0x80) {
            if (n == chars) break;
            ++n;
        }
        out[i] = s[i];
    }
    out[i] = 0;
}

// Shows a line in the bubble above (x, y) in world pixels, typing it out.
void show_bubble(const char *line, int wx, int wy, uint32_t age) {
    if (!line || !line[0]) {
        lv_obj_set_hidden(bubble, true);
        for (auto *t : bubble_tail) lv_obj_set_hidden(t, true);
        bubble_text = nullptr;
        return;
    }
    if (line != bubble_text) {
        bubble_text = line;
        bubble_started = lv_tick_get() - age;
        bubble_done = false;
    }
    const int total = utf8_chars(line);
    int chars = bubble_done ? total : static_cast<int>((lv_tick_get() - bubble_started) / 40);
    if (chars >= total) {
        chars = total;
        bubble_done = true;
    }
    if (chars == 0) {
        lv_obj_set_hidden(bubble, true);
        for (auto *t : bubble_tail) lv_obj_set_hidden(t, true);
        return;
    }
    // Size the bubble for the whole line so it does not grow while typing.
    lv_point_t size;
    lv_text_get_size(&size, line, &bibi_font_20, 0, 0, 340, LV_TEXT_FLAG_NONE);
    const int w = size.x + 28, h = size.y + 16;
    const int px = wx * scale, py = wy * scale;
    int by = py - 14 - h;
    if (by < 40) by = 40;
    int x0, x1, cx0, cx1;
    chord(by, 14, x0, x1);
    chord(by + h, 14, cx0, cx1);
    if (cx0 > x0) x0 = cx0;
    if (cx1 < x1) x1 = cx1;
    int bx = px - w / 2;
    if (bx < x0) bx = x0;
    if (bx + w > x1) bx = x1 - w;
    char typed[128];
    utf8_prefix(line, chars, typed, sizeof(typed));
    lv_label_set_text(bubble_label, typed);
    lv_obj_set_size(bubble, w, h);
    lv_obj_set_pos(bubble, bx, by);
    lv_obj_set_hidden(bubble, false);
    // A little stepped tail pointing at the speaker.
    int tx = px < bx + 18 ? bx + 18 : px > bx + w - 18 ? bx + w - 18 : px;
    const int widths[3] = {14, 9, 4};
    for (int i = 0; i < 3; ++i) {
        lv_obj_set_size(bubble_tail[i], widths[i], 3);
        lv_obj_set_pos(bubble_tail[i], tx - widths[i] / 2, by + h - 1 + i * 3);
        lv_obj_set_hidden(bubble_tail[i], by + h + 10 > py);
    }
}

void hide_overlay() {
    show_bubble(nullptr, 0, 0, 0);
    lv_obj_set_hidden(chip, true);
    for (auto *d : dots) lv_obj_set_hidden(d, true);
    for (auto *f : faces) lv_obj_set_hidden(f, true);
    lv_obj_set_hidden(status, true);
    lv_obj_set_hidden(note_text, true);
    lv_obj_set_hidden(note_sign, true);
    lv_obj_set_hidden(hint, true);
    lv_obj_set_hidden(skip_arc, true);
    lv_obj_set_hidden(home_label, true);
}

void show_chip(uint32_t now) {
    chip_until = now + 1400;
}

void update_chip(uint32_t now) {
    const bool on = static_cast<int32_t>(chip_until - now) > 0;
    lv_obj_set_hidden(chip, !on);
    for (auto *d : dots) lv_obj_set_hidden(d, !on);
    if (!on) {
        for (auto *f : faces) lv_obj_set_hidden(f, true);
        return;
    }
    lv_label_set_text(chip_label, room_title(room));
    for (int i = 0; i < 3; ++i) {
        lv_obj_set_style_bg_color(dots[i], lv_color_hex(i == room ? cream : 0x6B5B60), 0);
    }
    // Little portraits under the dots show where each hero is.
    for (int who = 0; who < 2; ++who) {
        const Room r = world.hero[who].room;
        const bool show = r != outside && (world.hero[0].room != world.hero[1].room || r != room);
        lv_obj_set_hidden(faces[who], !show);
        if (show) lv_obj_set_pos(faces[who], 233 - 40 + r * 40 - 9 + (who ? 7 : -7), 96);
    }
}

void enlarge_full() {
    const Rect all{0, 0, W - 1, H - 1};
    enlarge(*cur, lut, all, pixels, side);
    lv_obj_invalidate(canvas);
}

void push(uint32_t now) {
    if (full_redraw) {
        enlarge_full();
        full_redraw = false;
    } else {
        Rect rects[10];
        const int n = diff(*cur, *prev, rects, 10);
        const lv_area_t base = {0, 0, 0, 0};
        (void)base;
        lv_area_t coords;
        lv_obj_get_coords(canvas, &coords);
        for (int i = 0; i < n; ++i) {
            enlarge(*cur, lut, rects[i], pixels, side);
            lv_area_t a = {static_cast<int32_t>(coords.x1 + rects[i].x0 * scale),
                           static_cast<int32_t>(coords.y1 + rects[i].y0 * scale),
                           static_cast<int32_t>(coords.x1 + rects[i].x1 * scale + scale - 1),
                           static_cast<int32_t>(coords.y1 + rects[i].y1 * scale + scale - 1)};
            lv_obj_invalidate_area(canvas, &a);
        }
        if (n == 0) {
            (void)now;
            return;
        }
    }
    perf.frame_pending = true;
    Frame *t = prev;
    prev = cur;
    cur = t;
}

bool palette_dirty;   // the shop changed a colour: relight even under the same light

void set_light(const Light &l) {
    if (l != shown_light || palette_dirty) {
        palette_dirty = false;
        shown_light = l;
        relight(l, lut);
        full_redraw = true;
    }
}

bool get_clock(Clock &c) {
    int64_t s = 0;
    int ms = 0;
    const bool known = hooks.local_time && hooks.local_time(s, ms);
    if (!known) {
        // Until the network clock is known: an evening hour plus uptime, so the
        // flat still lives. Nothing is counted for this time.
        const uint32_t up = lv_tick_get();
        s = 1798502400LL + 19 * 3600 + up / 1000;
        ms = static_cast<int>(up % 1000);
    }
    c = clock_from_local(s);
    c.ms = ms;
    return known;
}

void apply_overrides(uint32_t now) {
    for (auto &o : overrides) {
        if (o.who < 0) continue;
        if (static_cast<int32_t>(o.until - now) <= 0) {
            o.who = -1;
            continue;
        }
        Hero &h = world.hero[o.who];
        if (!h.visible || h.room != room) continue;
        if (h.draw.pose == Pose::lie) {
            h.emote = Emote::zzz;
            h.emote_age = now - o.started;
            continue;
        }
        const bool seated = pose_seated(h.draw.pose) && h.draw.pose != Pose::sit_side && h.draw.pose != Pose::sit_eat;
        if (o.pose == Pose::hand_out && !h.busy && !seated) {
            h.draw.pose = Pose::hand_out;
            h.draw.face = Face::front;
            h.draw.item = Item::none;
        }
        if (o.pose == Pose::wave && !h.busy) {
            if (!seated) {
                h.draw.pose = Pose::wave;
                h.draw.face = Face::front;
            }
            h.draw.frame = static_cast<int>((now - o.started) / 220);
            h.draw.eyes = Eyes::happy;
            h.draw.mouth = Mouth::open;
        }
        if (o.emote != Emote::none) {
            h.emote = o.emote;
            h.emote_age = now - o.started;
        }
    }
}

void say_status(const char *text, uint32_t now);
void draw_shop_fitting(Frame &frame, uint32_t now);

void flat_tick(uint32_t now) {
    Clock clock;
    get_clock(clock);
    const uint32_t t0 = micros();
    const Interrupt *command = active_command();
    life_at(clock, config, world, command);
    if (!command && hooks.wall_photo && hooks.wall_photo()) evening_wall_photo(world, clock);
    apply_overrides(now);
    const auto bathroom_phase = bathroom_visit.render(world, now);
    const auto bed_phase = bed_visit.render(world, now);
    const int shake_age = apartment_shake.age(now);
    const bool spinning = shake_age >= 0 && shake_age < static_cast<int>(ShakeScene::spin_ms);
    const Bubble shake_reply = shake_age >= 0 ? react_to_shake(world, room, shake_age) : Bubble{};

    static char noticed_note[97];
    static bool noticed_heart;
    const int me = hooks.me ? hooks.me() : 0;
    if (room == kitchen && me >= 0 && me <= 1 && world.hero[me].room == kitchen &&
        world.hero[me].visible && hooks.fridge_note) {
        bool heart = false;
        const char *message = hooks.fridge_note(heart);
        if (message && (std::strcmp(noticed_note, message) != 0 || heart != noticed_heart)) {
            std::snprintf(noticed_note, sizeof(noticed_note), "%s", message);
            noticed_heart = heart;
            if (*message || heart) say_status("На холодильнике новая записка", now);
        }
    }
    const Bubble light_reply = room_lights.apply(room, world, now);
    set_light(world.light[room]);
    render_room(*cur, world, room, static_cast<uint32_t>(clock.seconds % 100000) * 1000u + clock.ms);
    if (room == hall && hooks.wall_photo) {
        if (const auto *photo = hooks.wall_photo()) draw_wall_photo(*cur, photo);
    } else if (room == kitchen && hooks.fridge_note) {
        bool heart = false;
        const char *message = hooks.fridge_note(heart);
        if (heart || (message && *message)) draw_fridge_note(*cur, heart);
    }
    room_lights.draw(*cur, room);
    // A surprise box from the partner waits on the rug.
    if (room == hall && hooks.box_waiting) cur->blit(HS_GIFT_BOX, 96, 117 - ((now / 600) % 2 ? 1 : 0));
    draw_shop_fitting(*cur, now);
    if (spinning) spin_room(*cur, *prev, shake_age);
    const uint32_t spent = micros() - t0;
    perf.render_us_sum += spent;
    ++perf.renders;
    if (spent > perf.render_us_max) perf.render_us_max = spent;
    if (spinning) {
        constexpr Rect all = {0, 0, W - 1, H - 1};
        enlarge(*prev, lut, all, pixels, side);
        lv_obj_invalidate(canvas);
        fading = false;
        full_redraw = true;
        perf.frame_pending = true;
    } else if (fading && slide_old) {
        const uint32_t elapsed = now - fade_started;
        if (elapsed < slide_ms) {
            // Fixed-point smoothstep, with zero velocity at both ends.
            const int t = static_cast<int>(elapsed * 1000 / slide_ms);
            const int eased = t * t / 1000 * (3000 - 2 * t) / 1000;
            const int offset = (W * eased + 500) / 1000;
            for (int y = 0; y < H; ++y) {
                for (int x = 0; x < W; ++x) {
                    const int sx = x + slide_direction * offset;
                    const bool old = sx >= 0 && sx < W;
                    const int source_x = old ? sx : sx - slide_direction * W;
                    const uint8_t index = old ? slide_old->px[y * W + source_x] : cur->px[y * W + source_x];
                    const uint16_t color = old ? slide_lut[index] : lut[index];
                    for (int dy = 0; dy < scale; ++dy) {
                        uint16_t *dst = pixels + (y * scale + dy) * side + x * scale;
                        for (int dx = 0; dx < scale; ++dx) dst[dx] = color;
                    }
                }
            }
            lv_obj_invalidate(canvas);
            perf.frame_pending = true;
        } else {
            fading = false;
            full_redraw = true;
            push(now);
        }
    } else {
        fading = false;
        push(now);
    }

    // The line someone says, if they are in this room.
    if (shake_reply.who >= 0) {
        const Hero &hero = world.hero[shake_reply.who];
        show_bubble(shake_reply.text, hero.draw.x, actor_top(hero.draw), shake_reply.age);
    } else if (shake_age >= 0) {
        show_bubble(nullptr, 0, 0, 0);
    } else if (bed_phase == BedVisit::reply && room == hall) {
        show_bubble("Оба: «Я всё!»", 38, 79, now - bed_visit.started -
                    bed_visit.approach_ms - BedVisit::covered_ms - 2 * BedVisit::transition_ms);
    } else if (bed_phase != BedVisit::idle) {
        show_bubble(nullptr, 0, 0, 0);
    } else if (light_reply.who >= 0) {
        const Hero &h = world.hero[light_reply.who];
        show_bubble(light_reply.text, h.draw.x, actor_top(h.draw), light_reply.age);
    } else if (bathroom_phase != BathroomVisit::idle) {
        show_bubble(nullptr, 0, 0, 0);
    } else if (local_line && static_cast<int32_t>(local_line_until - now) > 0) {
        const Hero &h = world.hero[local_line_who];
        show_bubble(local_line, h.draw.x, actor_top(h.draw), 0);
    } else if (world.bubble.who >= 0 && world.bubble.text && world.bubble.text[0] &&
               world.hero[world.bubble.who].room == room) {
        const Hero &h = world.hero[world.bubble.who];
        show_bubble(world.bubble.text, h.draw.x, actor_top(h.draw), world.bubble.age);
    } else {
        local_line = nullptr;
        show_bubble(nullptr, 0, 0, 0);
    }
    update_chip(now);
    lv_obj_set_hidden(status, static_cast<int32_t>(status_until - now) <= 0);
    feel_world(now);
}

void go_room(Room r, uint32_t now) {
    if (fading || r == room) {
        show_chip(now);
        return;
    }
    slide_direction = static_cast<int>(r) > static_cast<int>(room) ? 1 : -1;
    if (slide_old && prev) {
        std::memcpy(slide_old, prev, sizeof(Frame));
        std::memcpy(slide_lut, lut, sizeof(lut));
        fade_started = now;
        fading = true;
    } else {
        full_redraw = true;
    }
    room = fade_to = r;
    manual_room = true;
    perf.swipe_at = now;
    show_chip(now);
}

// ------------------------------------------------------------------------
// Prologue.
void finish_prologue(bool skipped) {
    const bool was_preview = preview;
    mode = Mode::flat;
    hide_overlay();
    lv_obj_move_to_index(canvas, 0);
    full_redraw = true;
    if (!was_preview) gift_set_state(skipped ? GiftState::skipped : GiftState::finished);
    room = hall;
    manual_room = false;
    if (hooks.prologue_done) hooks.prologue_done(skipped);
}

void prologue_tick(uint32_t now) {
    const uint32_t dt = now - pro_last;
    pro_last = now;
    pro_t += dt > 100 ? 100 : dt;
    // Hold to skip, from the third second, with a ring that fills.
    const bool hold_ok = pro_t >= 3000 || saved_chapter > 1;
    lv_obj_set_hidden(hint, !hold_ok);
    if (pressing && touch_armed && hold_ok && !moved) {
        const uint32_t held = now - pressed_at;
        if (held >= 250) {
            lv_obj_set_hidden(skip_arc, false);
            lv_arc_set_value(skip_arc, static_cast<int32_t>(held > 1200 ? 100 : held * 100 / 1200));
        }
        if (held >= 1200) {
            pressing = false;
            finish_prologue(true);
            return;
        }
    } else {
        lv_obj_set_hidden(skip_arc, true);
    }
    if (pro_t >= prologue::t_reach && pro_t < prologue::t_light) pro_auto = true;
    const uint32_t end = pro_key ? prologue::t_key_end : prologue::t_end;
    if (pro_t >= end) {
        finish_prologue(false);
        return;
    }
    // Save the chapter when it begins.
    const auto chapter = prologue::chapter_at(pro_t);
    if (!preview && chapter != saved_chapter) {
        saved_chapter = chapter;
        gift_set_state(static_cast<GiftState>(static_cast<uint8_t>(GiftState::greeting) + chapter - 1));
    }
    // Knocks on the glass, the light switch, the hello.
    {
        static uint32_t last_t;
        auto crossed = [&](uint32_t mark) { return last_t < mark && pro_t >= mark; };
        if (crossed(2400) || crossed(2950)) feel(Feel::knock);
        if (crossed(prologue::t_hello + 100)) feel(Feel::hello);
        if (crossed(prologue::t_light)) feel(Feel::light);
        if (crossed(prologue::t_note)) feel(Feel::hug);
        last_t = pro_t;
    }
    PrologueView v;
    prologue_render(*cur, pro_t, pro_auto, pro_key, now, v);
    set_light(v.light);
    push(now);
    if (v.text && v.bubble_who >= 0) show_bubble(v.text, v.bubble_x, v.bubble_y, v.text_age);
    else show_bubble(nullptr, 0, 0, 0);
    lv_obj_set_hidden(note_text, !v.note);
    lv_obj_set_hidden(note_sign, !v.note);
    if (v.note) {
        lv_obj_set_pos(note_text, v.note_x * scale, v.note_y * scale + 18);
        lv_obj_set_width(note_text, v.note_w * scale);
        lv_obj_set_pos(note_sign, v.note_x * scale, v.note_y * scale + 56);
        lv_obj_set_width(note_sign, v.note_w * scale - 22);
    }
}

void prologue_touch(lv_event_code_t code, uint32_t now) {
    if (code == LV_EVENT_PRESSED) {
        pressing = true;
        moved = false;
        pressed_at = now;
        return;
    }
    if (code != LV_EVENT_RELEASED && code != LV_EVENT_PRESS_LOST) return;
    const bool was_armed = touch_armed;
    touch_armed = true;  // only touches that begin after the start count
    const bool was_pressing = pressing;
    pressing = false;
    lv_obj_set_hidden(skip_arc, true);
    if (!was_armed || !was_pressing || now - pressed_at > 600 || code == LV_EVENT_PRESS_LOST) return;
    perf.touch_at = now;
    // A tap at the switch turns the light on and does nothing else.
    if (pro_t >= prologue::t_switch && pro_t < prologue::t_reach) {
        pro_t = prologue::t_light;
        pro_auto = false;
        return;
    }
    if (pro_t >= prologue::t_reach && pro_t < prologue::t_light + 300) return;
    // First reveal the whole line, then go on to the next scene.
    if (bubble_text && !bubble_done) {
        bubble_done = true;
        return;
    }
    const uint32_t next = prologue::next_beat(pro_t);
    if (next == prologue::t_end && pro_t >= prologue::t_note) return;  // the note stays its time
    pro_t = next;
}

void star_tick(uint32_t now) {
    Light l;
    l.day = 0;
    set_light(l);
    cur->clear(0);
    // A small warm star that breathes.
    const int r = (now / 500) % 2 ? 2 : 1;
    cur->rect(77 - r, 77, 77 + r, 77, HC_FLAME);
    cur->rect(77, 77 - r, 77, 77 + r, HC_FLAME);
    cur->put(77, 77, HC_BULB);
    push(now);
}

// ------------------------------------------------------------------------
void tick(lv_timer_t *) {
    const uint32_t now = lv_tick_get();
    if (mode == Mode::prologue) {
        prologue_tick(now);
        return;
    }
    if (mode == Mode::star) {
        if (visible) star_tick(now);
        return;
    }
    if (mode == Mode::welcome) {
        if (now - welcome_started >= 1800) {
            mode = Mode::flat;
            lv_obj_set_hidden(home_label, true);
            lv_obj_move_to_index(canvas, 0);
            if (welcome_done) welcome_done();
            welcome_done = nullptr;
        }
    }
    if (!visible) return;
    flat_tick(now);
}

void close_ring() {
    if (ring) lv_obj_set_hidden(ring, true);
}

void say_status(const char *text, uint32_t now) {
    lv_label_set_text(status_label, text);
    status_until = now + 2600;
}

void start_command(int which, int hero, bool remote) {
    close_ring();
    const uint32_t now = lv_tick_get();
    Clock clock;
    get_clock(clock);
    World w;
    life_at(clock, config, w);
    if (!command_possible(w, which, hero)) {
        if (!remote) {
            const Hero &other = w.hero[1 - hero];
            say_status(w.hero[hero].draw.pose == Pose::lie ? "Тсс, спит" :
                       other.room == outside ? (hero ? "Софы нет дома" : "Игоря нет дома") :
                       "Сейчас не выйдет", now);
        }
        return;
    }
    command = Interrupt();
    command.command = static_cast<int8_t>(which);
    command.actor = static_cast<uint8_t>(hero);
    command.start = clock.seconds;
    command.start_ms = static_cast<int16_t>(clock.ms);
    command_text[0] = 0;
    command_until = now + command_length(clock, config, command) + 60000;
    // Watch it where it happens.
    if (w.hero[hero].room != outside && w.hero[hero].room != room) go_room(w.hero[hero].room, now);
    if (!remote && hooks.command) hooks.command(which, hero);
}

void open_ring(int hero, uint32_t now) {
    if (!ring) return;
    ring_hero = hero;
    lv_label_set_text(ring_title, hero ? "Что сделать\nИгорю?" : "Что сделать\nСофе?");
    lv_obj_set_hidden(ring, false);
    lv_obj_move_foreground(ring);
    (void)now;
}

void build_ring(lv_obj_t *screen) {
    ring = lv_obj_create(screen);
    lv_obj_remove_style_all(ring);
    lv_obj_set_size(ring, side + 1, side + 1);
    lv_obj_set_pos(ring, 0, 0);
    lv_obj_set_style_bg_color(ring, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(ring, LV_OPA_60, 0);
    lv_obj_set_scrollable(ring, false);
    lv_obj_add_event_cb(ring, [](lv_event_t *) { close_ring(); }, LV_EVENT_CLICKED, nullptr);
    ring_title = text(ring, &bibi_font_20, cream);
    lv_obj_set_style_text_align(ring_title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(ring_title, LV_ALIGN_CENTER, 0, 0);
    for (int i = 0; i < ring_commands; ++i) {
        // Eight places around the hero, every 45 degrees from the top.
        const int16_t deg = static_cast<int16_t>(-90 + 360 / ring_commands * i);
        lv_obj_t *b = lv_button_create(ring);
        lv_obj_remove_style_all(b);
        lv_obj_set_size(b, 114, 46);
        lv_obj_align(b, LV_ALIGN_CENTER, static_cast<int>(lv_trigo_cos(deg) * 168 / 32767),
                     static_cast<int>(lv_trigo_sin(deg) * 168 / 32767));
        lv_obj_set_style_radius(b, 23, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(0x251D19), 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(0x3B2219), LV_STATE_PRESSED);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(b, lv_color_hex(0xFF8A5B), 0);
        lv_obj_set_style_border_width(b, 2, 0);
        lv_obj_t *l = text(b, &bibi_font_16, cream);
        lv_label_set_text(l, command_title(ring_order[i]));
        lv_obj_center(l);
        lv_obj_add_event_cb(b, [](lv_event_t *e) {
            const int which = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
            close_ring();
            start_command(which, ring_hero, false);
            lv_event_stop_bubbling(e);
        }, LV_EVENT_CLICKED, reinterpret_cast<void *>(static_cast<intptr_t>(ring_order[i])));
        ring_buttons[i] = b;
    }
    lv_obj_set_hidden(ring, true);
}

lv_obj_t *pill(lv_obj_t *parent, const char *caption, int x, int y, int w, lv_event_cb_t cb, intptr_t data) {
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, w, 52);
    lv_obj_align(b, LV_ALIGN_CENTER, x, y);
    lv_obj_set_style_radius(b, 26, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x251D19), 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x3B2219), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(0xFF8A5B), 0);
    lv_obj_set_style_border_width(b, 2, 0);
    lv_obj_t *l = text(b, &bibi_font_16, cream);
    lv_label_set_text(l, caption);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, reinterpret_cast<void *>(data));
    return b;
}

lv_obj_t *dim_panel(lv_obj_t *screen) {
    lv_obj_t *p = lv_obj_create(screen);
    lv_obj_remove_style_all(p);
    lv_obj_set_size(p, side + 1, side + 1);
    lv_obj_set_pos(p, 0, 0);
    lv_obj_set_style_bg_color(p, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(p, LV_OPA_60, 0);
    lv_obj_set_scrollable(p, false);
    lv_obj_set_hidden(p, true);
    return p;
}

int shower_remaining(int who, uint32_t now, bool clock_known, int64_t wall_time) {
    constexpr uint32_t seconds = BathroomVisit::shower_cooldown_seconds;
    uint32_t wait = 0;
    if (shower_has_started[who]) {
        const uint32_t elapsed = now - shower_started[who];
        if (elapsed < seconds * 1000)
            wait = seconds - elapsed / 1000;
        else
            shower_has_started[who] = false;
    }
    if (clock_known) {
        const int64_t until = hooks.shower_until[who] - wall_time;
        if (until > wait && until <= seconds) wait = static_cast<uint32_t>(until);
    }
    return static_cast<int>(wait);
}

int local_hero() {
    return hooks.me && hooks.me() == 0 ? 0 : 1;
}

void start_bathroom(bool is_shower, bool together, uint32_t now) {
    if (bathroom_visit.phase(now) != BathroomVisit::idle || bed_visit.phase(now) != BedVisit::idle) {
        say_status("Сценка уже идёт", now);
        return;
    }
    Clock clock;
    const bool known = get_clock(clock);
    const int who = local_hero();
    if (is_shower) {
        int wait = shower_remaining(who, now, known, clock.seconds);
        if (together) {
            const int other = shower_remaining(1 - who, now, known, clock.seconds);
            if (other > wait) wait = other;
        }
        if (wait > 0) {
            char line[80];
            std::snprintf(line, sizeof(line), "Душ снова через %02d:%02d", wait / 60, wait % 60);
            say_status(line, now);
            return;
        }
    } else {
        together = world.hero[1 - who].room != outside;
    }
    if (!bathroom_visit.start(world, config, clock, now, who, together,
                              is_shower ? BathroomVisit::shower : BathroomVisit::brush)) {
        say_status(together ? "Кто-то ещё не дома" : "Твой герой ещё не дома", now);
        return;
    }
    close_ring();
    if (!is_shower) return;
    for (int i = 0; i < 2; ++i) {
        if (i != who && !together) continue;
        shower_has_started[i] = true;
        shower_started[i] = now;
        if (known) hooks.shower_until[i] = clock.seconds + BathroomVisit::shower_cooldown_seconds;
    }
    if (known && hooks.save_shower) hooks.save_shower(hooks.shower_until);
}

void build_shower_prompt(lv_obj_t *screen) {
    shower_prompt = dim_panel(screen);
    lv_obj_t *title = text(shower_prompt, &bibi_font_20, cream);
    lv_label_set_text(title, "Кто пойдёт в душ?");
    lv_obj_align(title, LV_ALIGN_CENTER, 0, -94);
    auto answer = [](lv_event_t *event) {
        lv_obj_set_hidden(shower_prompt, true);
        const auto choice = reinterpret_cast<intptr_t>(lv_event_get_user_data(event));
        if (choice) start_bathroom(true, choice == 2, lv_tick_get());
        lv_event_stop_bubbling(event);
    };
    shower_solo_label = lv_obj_get_child(pill(shower_prompt, "", 0, -27, 245, answer, 1), 0);
    shower_shared_label = lv_obj_get_child(pill(shower_prompt, "", 0, 34, 245, answer, 2), 0);
    pill(shower_prompt, "Отмена", 0, 95, 190, answer, 0);
}

void open_shower_prompt() {
    const int who = local_hero();
    lv_label_set_text(shower_solo_label, who == 0 ? "Пойти одной" : "Пойти одному");
    lv_label_set_text(shower_shared_label, who == 0 ? "Пригласить Игоря" : "Пригласить Софу");
    close_ring();
    lv_obj_set_hidden(shower_prompt, false);
    lv_obj_move_foreground(shower_prompt);
}

void build_bed_prompt(lv_obj_t *screen) {
    bed_prompt = dim_panel(screen);
    lv_obj_t *title = text(bed_prompt, &bibi_font_20, cream);
    lv_label_set_text(title, "Пошалить вместе?");
    lv_obj_align(title, LV_ALIGN_CENTER, 0, -60);
    auto answer = [](lv_event_t *event) {
        lv_obj_set_hidden(bed_prompt, true);
        if (lv_event_get_user_data(event)) {
            const uint32_t now = lv_tick_get();
            if (!bed_visit.start(world, now)) say_status("Нужно, чтобы оба были дома", now);
        }
        lv_event_stop_bubbling(event);
    };
    pill(bed_prompt, "Пошалить", 0, 12, 220, answer, 1);
    pill(bed_prompt, "Позже", 0, 76, 220, answer, 0);
}

void build_invites(lv_obj_t *screen) {
    invite_ring = dim_panel(screen);
    lv_obj_add_event_cb(invite_ring, [](lv_event_t *) { lv_obj_set_hidden(invite_ring, true); }, LV_EVENT_CLICKED,
                        nullptr);
    invite_title = text(invite_ring, &bibi_font_20, cream);
    lv_obj_align(invite_title, LV_ALIGN_CENTER, 0, 0);
    static const char *const names[] = {"Прилипнуть", "Гулять?", "Чай и созвон", "Сюрприз"};
    const int xs[] = {0, 140, 0, -140}, ys[] = {-140, 0, 140, 0};
    for (int i = 0; i < 4; ++i)
        pill(invite_ring, names[i], xs[i], ys[i], 140, [](lv_event_t *e) {
            const int which = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
            lv_obj_set_hidden(invite_ring, true);
            if (which == 4) {
                if (hooks.box_leave) hooks.box_leave();
                say_status("Сюрприз ждёт половинку", lv_tick_get());
            } else {
                if (hooks.invite) hooks.invite(which);
                say_status(which == 1 ? "Тянемся обнять…" : "Зовём… ждём ответа", lv_tick_get());
            }
            lv_event_stop_bubbling(e);
        }, i + 1);

    question = dim_panel(screen);
    lv_obj_set_style_bg_opa(question, LV_OPA_80, 0);
    question_text = text(question, &bibi_font_20, cream);
    lv_obj_set_width(question_text, 330);
    lv_obj_set_style_text_align(question_text, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(question_text, LV_ALIGN_CENTER, 0, -60);
    auto answer = [](lv_event_t *e) {
        const int a = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
        const int kind = question_kind;
        lv_obj_set_hidden(question, true);
        question_kind = 0;
        overrides[0].who = overrides[1].who = -1;
        if (hooks.reply) hooks.reply(a);
        const int me = hooks.me ? hooks.me() : 1;
        if (a == 1) {
            // Yes: the scene plays here at once (the partner's keychain hears the answer).
            if (kind == 1) start_command(static_cast<int>(Command::hug), 1 - me, true);
            else start_command(static_cast<int>(kind == 2 ? Command::walk : Command::tea_call), me, true);
            feel(Feel::hug);
        } else {
            overrides[me].who = me;
            overrides[me].pose = Pose::stand;
            overrides[me].emote = Emote::hearts;
            overrides[me].started = lv_tick_get();
            overrides[me].until = lv_tick_get() + 2000;
        }
        lv_event_stop_bubbling(e);
    };
    question_yes = pill(question, "", 0, 40, 220, answer, 1);
    question_yes_label = lv_obj_get_child(question_yes, 0);
    question_later = pill(question, "Позже, но обними", 0, 106, 220, answer, 2);
}

void show_question() {
    if (!question || !question_kind) return;
    const int me = hooks.me ? hooks.me() : 1;
    const char *name = me ? "Софа" : "Игорь";
    static char line[96];
    static const char *const asks[] = {"", "тянется тебя обнять", "зовёт гулять на 15 минут", "зовёт на чай и созвон"};
    static const char *const yes[] = {"", "Прилипай", "Уже в кроссах", "Ставлю чайник"};
    std::snprintf(line, sizeof(line), "%s %s", name, asks[question_kind]);
    lv_label_set_text(question_text, line);
    lv_label_set_text(question_yes_label, yes[question_kind]);
    lv_obj_set_hidden(question, false);
    lv_obj_move_foreground(question);
    question_pending = false;
    // The partner's hero reaches out until it is answered.
    const int other = 1 - me;
    overrides[other].who = other;
    overrides[other].pose = Pose::hand_out;
    overrides[other].emote = question_kind == 1 ? Emote::heart : Emote::question;
    overrides[other].started = lv_tick_get();
    overrides[other].until = lv_tick_get() + 30 * 60 * 1000;
    feel(Feel::hello);
}


// ------------------------------------------------------------------------
// The shop: one thing at a time on a card, the room behind it already wearing it.
int shop_coins = -1;              // unknown until the server answers
uint64_t shop_owned;              // bit per item
int8_t shop_worn[shop_slots] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
int shop_index;
int shop_category = -1;
lv_obj_t *shop_tabs[3];
bool shop_busy;                   // a request is on its way
lv_obj_t *shop, *shop_name, *shop_price, *shop_count, *shop_button, *shop_button_label;

void draw_shop_fitting(Frame &frame, uint32_t now) {
    if (shop_category < 0 || !home_view_shop_open()) return;
    frame.rect(56, 49, 98, 84, HC_INK);
    frame.rect(57, 50, 97, 83, HC_CREAM);
    ActorDraw actor;
    actor.who = shop_category == 0 ? Who::sofa : Who::igor;
    const auto &item = shop_item(shop_index);
    actor.pyjamas = item.cut == Cut::pajama;
    actor.fit_bottom = item.slot == sofa_bottom || item.slot == igor_bottom;
    actor.x = 77;
    actor.y = 82;
    actor.face = Face::front;
    actor.pose = Pose::stand;
    actor.eyes = Eyes::open;
    actor.mouth = Mouth::smile;
    draw_actor(frame, actor, now);
}

const char *coin_word(int n) {
    const int d = n % 10, h = n % 100;
    if (d == 1 && h != 11) return "монета";
    if (d >= 2 && d <= 4 && (h < 12 || h > 14)) return "монеты";
    return "монет";
}

void shop_repaint() {
    shop_apply(shop_worn, shop && !lv_obj_is_hidden(shop) ? shop_index : -1);
    palette_dirty = true;
}

void shop_show() {
    if (!shop) return;
    static char price[48], count[48];
    const ShopItem &item = shop_item(shop_index);
    lv_label_set_text(shop_name, item.name);
    const bool owned = shop_owned >> shop_index & 1;
    const bool worn = shop_worn[item.slot] == shop_index;
    if (worn) std::snprintf(price, sizeof(price), "%s", item.cut == Cut::pajama ? "Выбрано для сна" :
                            shop_category >= 0 ? "На персонаже" : "Уже в комнате");
    else if (owned) std::snprintf(price, sizeof(price), "Уже куплено");
    else std::snprintf(price, sizeof(price), "%d %s", item.price, coin_word(item.price));
    lv_label_set_text(shop_price, price);
    int position = 0, total = 0;
    for (int i = 0; i < shop_items; ++i)
        if (shop_owner(i) == shop_category) {
            ++total;
            if (i == shop_index) position = total;
        }
    if (shop_coins < 0) std::snprintf(count, sizeof(count), "%d/%d", position, total);
    else std::snprintf(count, sizeof(count), "%d/%d    %d %s", position, total, shop_coins,
                       coin_word(shop_coins));
    lv_label_set_text(shop_count, count);
    lv_label_set_text(shop_button_label, shop_busy ? "Секунду…" : worn ? (shop_category >= 0 ? "Снять" : "Вернуть") :
                                         owned ? (shop_category >= 0 ? "Надеть" : "Применить") :
                                         shop_coins >= 0 && shop_coins < item.price ? "Копим" : "Купить");
    for (int i = 0; i < 3; ++i)
        lv_obj_set_style_bg_color(shop_tabs[i], lv_color_hex(i - 1 == shop_category ? 0x604034 : 0x251D19), 0);
    shop_repaint();
    if (item.room != room) go_room(static_cast<Room>(item.room), lv_tick_get());
}

void shop_step(int step) {
    do {
        shop_index = (shop_index + step + shop_items) % shop_items;
    } while (shop_owner(shop_index) != shop_category);
    feel(Feel::tap);
    shop_show();
}

void select_shop_category(int category) {
    if (category == shop_category) return;
    shop_category = category;
    for (int i = 0; i < shop_items; ++i) {
        if (shop_owner(i) == shop_category) {
            shop_index = i;
            break;
        }
    }
    feel(Feel::tap);
    shop_show();
}

void close_shop() {
    if (!shop || lv_obj_is_hidden(shop)) return;
    lv_obj_set_hidden(shop, true);
    shop_repaint();
}

void shop_press(lv_event_t *e) {
    lv_event_stop_bubbling(e);
    if (shop_busy) return;
    const ShopItem &item = shop_item(shop_index);
    const uint32_t now = lv_tick_get();
    const bool owned = shop_owned >> shop_index & 1;
    if (!owned) {
        if (shop_coins < 0) {
            say_status("Нет связи с сервером", now);
            return;
        }
        if (shop_coins < item.price) {
            say_status("Монеты капают за встречи и сюрпризы", now);
            return;
        }
        if (!hooks.shop_buy || !hooks.shop_buy(shop_index)) return;
    } else {
        const bool on = shop_worn[item.slot] != shop_index;
        if (!hooks.shop_wear || !hooks.shop_wear(shop_index, on)) return;
    }
    shop_busy = true;
    shop_show();
}

void build_shop(lv_obj_t *screen) {
    shop = lv_obj_create(screen);
    lv_obj_remove_style_all(shop);
    lv_obj_set_size(shop, side + 1, side + 1);
    lv_obj_set_pos(shop, 0, 0);
    lv_obj_set_scrollable(shop, false);
    lv_obj_set_gesture_bubble(shop, false);
    lv_obj_add_event_cb(shop, [](lv_event_t *) { close_shop(); }, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(shop, [](lv_event_t *e) {
        const lv_event_code_t c = lv_event_get_code(e);
        if (c == LV_EVENT_GESTURE_LEFT) shop_step(1);
        else if (c == LV_EVENT_GESTURE_RIGHT) shop_step(-1);
        else if (c == LV_EVENT_GESTURE_DOWN || c == LV_EVENT_GESTURE_UP) close_shop();
        else return;
        lv_indev_wait_release(lv_indev_active());
    }, LV_EVENT_ALL, nullptr);

    lv_obj_t *card = box(shop, 0x251D19, 28);
    lv_obj_set_style_bg_opa(card, LV_OPA_90, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(0xFF8A5B), 0);
    lv_obj_set_style_border_width(card, 2, 0);
    lv_obj_set_size(card, 312, 176);
    lv_obj_align(card, LV_ALIGN_CENTER, 0, 100);
    lv_obj_set_hidden(card, false);
    lv_obj_set_clickable(card, true);
    lv_obj_add_event_cb(card, [](lv_event_t *e) { lv_event_stop_bubbling(e); }, LV_EVENT_CLICKED, nullptr);
    shop_name = text(card, &bibi_font_20, cream);
    lv_obj_set_width(shop_name, 290);
    lv_obj_set_style_text_align(shop_name, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(shop_name, LV_ALIGN_TOP_MID, 0, 12);
    shop_price = text(card, &bibi_font_16, 0xFFD27A);
    lv_obj_align(shop_price, LV_ALIGN_TOP_MID, 0, 46);
    shop_button = pill(card, "", 0, 26, 180, shop_press, 0);
    shop_button_label = lv_obj_get_child(shop_button, 0);
    shop_count = text(card, &bibi_font_16, 0xC9B8AC);
    lv_obj_align(shop_count, LV_ALIGN_BOTTOM_MID, 0, -6);

    auto category = [](lv_event_t *e) {
        lv_event_stop_bubbling(e);
        select_shop_category(static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e))) - 1);
    };
    shop_tabs[0] = pill(shop, "Интерьер", -89, -117, 104, category, 0);
    shop_tabs[1] = pill(shop, "Софа", 5, -117, 76, category, 1);
    shop_tabs[2] = pill(shop, "Игорь", 87, -117, 76, category, 2);

    auto arrow = [](lv_event_t *e) {
        lv_event_stop_bubbling(e);
        shop_step(static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e))));
    };
    pill(shop, "<", -188, 0, 52, arrow, -1);
    pill(shop, ">", 188, 0, 52, arrow, 1);
    lv_obj_set_hidden(shop, true);
}
}  // namespace

void home_view_init(lv_obj_t *screen, const HomeHooks &h) {
    hooks = h;
    pixels = static_cast<uint16_t *>(big_alloc(side * side * 2));
    cur = static_cast<Frame *>(big_alloc(sizeof(Frame)));
    prev = static_cast<Frame *>(big_alloc(sizeof(Frame)));
    slide_old = static_cast<Frame *>(big_alloc(sizeof(Frame)));
    if (!pixels || !cur || !prev) return;
    std::memset(pixels, 0, side * side * 2);
    cur->clear(0);
    prev->clear(0);
    canvas = lv_canvas_create(screen);
    lv_canvas_set_buffer(canvas, pixels, side, side, LV_COLOR_FORMAT_RGB565);
    lv_obj_set_pos(canvas, 0, 0);
    lv_obj_set_clickable(canvas, false);
    lv_obj_move_to_index(canvas, 0);
    relight(shown_light, lut);

    bubble = box(screen, cream, 16);
    lv_obj_set_style_border_color(bubble, lv_color_hex(ink), 0);
    lv_obj_set_style_border_width(bubble, 3, 0);
    bubble_label = text(bubble, &bibi_font_20, ink);
    lv_obj_center(bubble_label);
    for (auto *&t : bubble_tail) t = box(screen, cream, 0);

    chip = box(screen, 0x140F14, 14);
    lv_obj_set_size(chip, 132, 30);
    lv_obj_set_pos(chip, 233 - 66, 52);
    lv_obj_set_style_bg_opa(chip, LV_OPA_80, 0);
    chip_label = text(chip, &bibi_font_16, cream);
    lv_obj_center(chip_label);
    for (int i = 0; i < 3; ++i) {
        dots[i] = box(screen, 0x6B5B60, 5);
        lv_obj_set_size(dots[i], 10, 10);
        lv_obj_set_pos(dots[i], 233 - 40 + i * 40 - 5, 86);
    }
    const uint32_t face_colors[2] = {0xF6CD62, 0x8C5634};
    for (int i = 0; i < 2; ++i) {
        faces[i] = box(screen, face_colors[i], 9);
        lv_obj_set_size(faces[i], 18, 18);
        lv_obj_set_style_border_color(faces[i], lv_color_hex(ink), 0);
        lv_obj_set_style_border_width(faces[i], 2, 0);
    }
    status = box(screen, 0x140F14, 16);
    lv_obj_set_style_bg_opa(status, LV_OPA_80, 0);
    lv_obj_set_size(status, 248, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_ver(status, 8, 0);
    lv_obj_align(status, LV_ALIGN_BOTTOM_MID, 0, -54);
    status_label = text(status, &bibi_font_16, cream);
    lv_obj_set_width(status_label, 228);
    lv_label_set_long_mode(status_label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(status_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(status_label);

    note_text = text(screen, &bibi_font_20, 0x542834);
    lv_obj_set_style_text_align(note_text, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(note_text, "Всё для тебя, любимая");
    lv_obj_set_hidden(note_text, true);
    note_sign = text(screen, &bibi_font_16, 0x96465A);
    lv_obj_set_style_text_align(note_sign, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_text(note_sign, "Твой Игорь");
    lv_obj_set_hidden(note_sign, true);

    hint = text(screen, &bibi_font_16, 0x9C8E85);
    lv_label_set_text(hint, "Удержи, чтобы пропустить");
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -40);
    lv_obj_set_hidden(hint, true);
    skip_arc = lv_arc_create(screen);
    lv_obj_remove_style(skip_arc, nullptr, LV_PART_KNOB);
    lv_obj_set_size(skip_arc, 54, 54);
    lv_obj_align(skip_arc, LV_ALIGN_BOTTOM_MID, 0, -72);
    lv_arc_set_rotation(skip_arc, 270);
    lv_arc_set_bg_angles(skip_arc, 0, 360);
    lv_arc_set_range(skip_arc, 0, 100);
    lv_obj_set_style_arc_width(skip_arc, 5, LV_PART_MAIN);
    lv_obj_set_style_arc_width(skip_arc, 5, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(skip_arc, lv_color_hex(0x3B2F33), LV_PART_MAIN);
    lv_obj_set_style_arc_color(skip_arc, lv_color_hex(0xFFCB63), LV_PART_INDICATOR);
    lv_obj_set_clickable(skip_arc, false);
    lv_obj_set_hidden(skip_arc, true);

    home_label = box(screen, 0x140F14, 18);
    lv_obj_set_style_bg_opa(home_label, LV_OPA_80, 0);
    lv_obj_set_size(home_label, 190, 44);
    lv_obj_set_pos(home_label, 233 - 95, 70);
    lv_obj_t *hl = text(home_label, &bibi_font_20, cream);
    lv_label_set_text(hl, "Мы дома!");
    lv_obj_center(hl);

    build_ring(screen);
    build_invites(screen);
    build_bed_prompt(screen);
    build_shower_prompt(screen);
    build_shop(screen);
    lv_display_add_event_cb(lv_display_get_default(), on_refr_ready, LV_EVENT_REFR_READY, nullptr);
    timer = lv_timer_create(tick, 33, nullptr);
}

void home_view_set_visible(bool v) {
    if (!canvas) return;
    if (v == visible) return;
    visible = v;
    lv_obj_set_hidden(canvas, !v && mode == Mode::flat);
    if (!v && mode == Mode::flat) {
        hide_overlay();
        close_ring();
        lv_obj_set_hidden(bed_prompt, true);
        lv_obj_set_hidden(shower_prompt, true);
        bed_tap_pending = false;
        apartment_shake.playing = false;
        if (invite_ring) lv_obj_set_hidden(invite_ring, true);
        close_shop();
        if (question && question_kind) {
            lv_obj_set_hidden(question, true);
            question_pending = true;
        }
    }
    if (v) full_redraw = true;
}

bool home_view_visible() { return visible; }

bool home_view_can_shake() {
    return visible && mode == Mode::flat && !fading && !home_view_shop_open() &&
           !home_view_commands_open() && lv_obj_is_hidden(bed_prompt) &&
           lv_obj_is_hidden(shower_prompt);
}

void home_view_shake(uint32_t now) {
    const int age = apartment_shake.age(now);
    if (age >= 0 && age < static_cast<int>(ShakeScene::spin_ms)) return;
    apartment_shake.start(now);
    bed_tap_pending = false;
    last_tap = 0;
}

void home_view_wake() {
    if (mode != Mode::flat || !canvas) return;
    Clock clock;
    get_clock(clock);
    life_at(clock, config, world, active_command());
    room = world.focus;
    manual_room = false;
    fading = false;
    full_redraw = true;
    perf.wake_at = lv_tick_get();
    if (question_pending && question_kind) show_question();
    // A command the partner gave while the screen was dark.
    if (pending_command >= 0 && lv_tick_get() - pending_at < 30 * 60 * 1000) {
        const int which = pending_command;
        pending_command = -1;
        start_command(which, pending_hero, true);
        if (command.command >= 0) room = world.hero[pending_hero].room == outside ? room : world.hero[pending_hero].room;
    }
}

bool home_view_touch(lv_event_t *event) {
    if (!canvas) return false;
    const lv_event_code_t code = lv_event_get_code(event);
    const uint32_t now = lv_tick_get();
    if (mode == Mode::prologue) {
        prologue_touch(code, now);
        return true;
    }
    if (mode == Mode::star) {
        // A tap right on the star starts the gift (a new touch, not a brush).
        if (code == LV_EVENT_PRESSED) {
            lv_point_t p;
            lv_indev_get_point(lv_indev_active(), &p);
            pressing = std::abs(p.x - 233) < 48 && std::abs(p.y - 233) < 48;
            pressed_at = now;
        } else if (code == LV_EVENT_RELEASED && pressing && now - pressed_at < 800) {
            lv_point_t p;
            lv_indev_get_point(lv_indev_active(), &p);
            if (std::abs(p.x - 233) < 48 && std::abs(p.y - 233) < 48) home_view_pwr();
            pressing = false;
        }
        return true;
    }
    const int shake_age = apartment_shake.age(now);
    if (shake_age >= 0 && shake_age < static_cast<int>(ShakeScene::spin_ms)) return true;
    if (code == LV_EVENT_GESTURE_LEFT || code == LV_EVENT_GESTURE_RIGHT) {
        moved = true;
        const int step = code == LV_EVENT_GESTURE_LEFT ? 1 : -1;
        const int next = static_cast<int>(room) + step;
        if (next >= 0 && next < room_count) go_room(static_cast<Room>(next), now);
        else show_chip(now);
        return true;
    }
    if (code == LV_EVENT_PRESSED) {
        lv_point_t p;
        lv_indev_get_point(lv_indev_active(), &p);
        press_x = p.x;
        press_y = p.y;
        pressed_at = now;
        pressing = true;
        moved = false;
        return false;
    }
    if (code != LV_EVENT_RELEASED) return false;
    pressing = false;
    if (moved || now - pressed_at > 600) return false;
    perf.touch_at = now;
    const int wx = press_x / scale, wy = press_y / scale;
    // A tap on a portrait under the dots goes to that hero.
    if (static_cast<int32_t>(chip_until - now) > 0 && press_y > 80 && press_y < 124) {
        for (int who = 0; who < 2; ++who) {
            if (lv_obj_is_hidden(faces[who])) continue;
            const int fx = lv_obj_get_x(faces[who]) + 9;
            if (std::abs(press_x - fx) < 24) {
                go_room(world.hero[who].room, now);
                return true;
            }
        }
    }
    if (ApartmentLights::hit(room, wx, wy)) {
        room_lights.toggle(room, world, now);
        last_tap = 0;
        bed_tap_pending = false;
        return true;
    }
    if (bathroom_fixture_hit(room, true, wx, wy) || bathroom_fixture_hit(room, false, wx, wy)) {
        last_tap = 0;
        bed_tap_pending = false;
        if (bathroom_visit.phase(now) != BathroomVisit::idle || bed_visit.phase(now) != BedVisit::idle)
            say_status("Сценка уже идёт", now);
        else if (bathroom_fixture_hit(room, true, wx, wy))
            open_shower_prompt();
        else
            start_bathroom(false, false, now);
        return true;
    }
    if (bed_hit(room, wx, wy)) {
        if (bathroom_visit.phase(now) != BathroomVisit::idle) {
            last_tap = 0;
            bed_tap_pending = false;
            say_status("Сценка уже идёт", now);
            return true;
        }
        last_tap = 0;
        if (bed_visit.phase(now) != BedVisit::idle) {
            bed_visit.tap(now);
            return true;
        }
        if (bed_tap_pending && now - last_bed_tap <= 430) {
            bed_tap_pending = false;
            close_ring();
            lv_obj_set_hidden(bed_prompt, false);
            lv_obj_move_foreground(bed_prompt);
        } else {
            bed_tap_pending = true;
            last_bed_tap = now;
        }
        return true;
    }
    bed_tap_pending = false;
    if (wall_photo_hit(room, wx, wy) && hooks.open_wall_photo) {
        last_tap = 0;
        if (!hooks.open_wall_photo()) say_status("В рамке пока нет фото", now);
        return true;
    }
    if (fridge_note_hit(room, wx, wy) && hooks.fridge_note) {
        last_tap = 0;
        bool heart = false;
        const char *message = hooks.fridge_note(heart);
        say_status(message && *message ? message : heart ? "Сердечко от половинки" : "Записок пока нет", now);
        return true;
    }
    // Double tap: a heart above both, and «думаю о тебе» to the partner.
    if (now - last_tap < 430) {
        last_tap = 0;
        for (int who = 0; who < 2; ++who) {
            overrides[who].who = who;
            overrides[who].pose = Pose::stand;
            overrides[who].emote = Emote::hearts;
            overrides[who].started = now;
            overrides[who].until = now + 1600;
        }
        if (hooks.heart) hooks.heart();
        return true;
    }
    last_tap = now;
    // Tap on a hero: they wave and the chip says what they are doing.
    for (int who = 0; who < 2; ++who) {
        Rect b;
        if (!hero_bounds(world, who, room, b)) continue;
        if (wx >= b.x0 - 3 && wx <= b.x1 + 3 && wy >= b.y0 - 3 && wy <= b.y1 + 3) {
            feel(Feel::tap);
            // Your own hero takes commands; the other one waves.
            const int me = hooks.me ? hooks.me() : 1;
            if (who == me && world.hero[who].draw.pose != Pose::lie && !active_command()) {
                open_ring(who, now);
                return true;
            }
            // The partner's hero: invite them (a hug, a walk, tea) or leave a surprise.
            if (who != me && invite_ring && world.hero[who].room != outside) {
                lv_label_set_text(invite_title, who ? "Позвать Игоря" : "Позвать Софу");
                lv_obj_set_hidden(invite_ring, false);
                lv_obj_move_foreground(invite_ring);
                return true;
            }
            overrides[who].who = who;
            overrides[who].pose = Pose::wave;
            overrides[who].emote = world.hero[who].draw.pose == Pose::lie ? Emote::zzz : Emote::none;
            overrides[who].started = now;
            overrides[who].until = now + 1500;
            static char line[64];
            std::snprintf(line, sizeof(line), "%s %s", who ? "Игорь" : "Софа", world.hero[who].doing);
            lv_label_set_text(status_label, line);
            status_until = now + 2200;
            return true;
        }
    }
    // The surprise box: open it.
    if (room == hall && hooks.box_waiting && wx >= 93 && wx <= 109 && wy >= 113 && wy <= 130) {
        hooks.box_waiting = false;
        if (hooks.box_saved) hooks.box_saved(false);
        if (hooks.box_open) hooks.box_open();
        for (int w2 = 0; w2 < 2; ++w2) {
            overrides[w2].who = w2;
            overrides[w2].pose = Pose::stand;
            overrides[w2].emote = Emote::hearts;
            overrides[w2].started = now;
            overrides[w2].until = now + 2600;
        }
        say_status("Сюрприз! С любовью", now);
        feel(Feel::sparkle);
        return true;
    }
    // The New Year tree: a tap makes everyone in the hall look at it, sparks and a chime.
    if (room == hall && world.props.tree && wx >= 115 && wx <= 134 && wy >= 103 && wy <= 132) {
        for (int w2 = 0; w2 < 2; ++w2) {
            if (world.hero[w2].room != hall || !world.hero[w2].visible) continue;
            overrides[w2].who = w2;
            overrides[w2].pose = Pose::stand;
            overrides[w2].emote = Emote::spark;
            overrides[w2].started = now;
            overrides[w2].until = now + 1800;
        }
        Clock c;
        get_clock(c);
        say_status(c.day_of_year >= 300 ? "С наступающим!" : "С Новым годом!", now);
        feel(Feel::sparkle);
        return true;
    }
    // The pillow from the first evening.
    if (pillow_hit(room, wx, wy) && !hooks.pillow_said && world.hero[0].room == room && world.hero[0].visible) {
        hooks.pillow_said = true;
        if (hooks.pillow_seen) hooks.pillow_seen();
        local_line = "Вообще-то наш.";
        local_line_who = 0;
        local_line_until = now + 2200;
        return true;
    }
    // Elsewhere: say where everyone is.
    show_chip(now);
    return true;
}

bool home_view_prologue_active() { return mode == Mode::prologue || mode == Mode::star; }
bool home_view_star_waiting() { return mode == Mode::star; }

void home_view_show_star() {
    if (!canvas) return;
    mode = Mode::star;
    hide_overlay();
    lv_obj_set_hidden(canvas, false);
    full_redraw = true;
}

void home_view_start_prologue(bool is_preview, uint8_t resume_chapter) {
    if (!canvas) return;
    preview = is_preview;
    mode = Mode::prologue;
    hide_overlay();
    lv_obj_set_hidden(canvas, false);
    lv_obj_move_to_index(canvas, -1);
    saved_chapter = resume_chapter ? resume_chapter : 0;
    pro_t = resume_chapter ? prologue::chapter_start(static_cast<prologue::Chapter>(resume_chapter)) : 0;
    pro_last = lv_tick_get();
    pro_auto = false;
    pro_key = hooks.needs_wifi && hooks.needs_wifi();
    // A finger already on the glass (or PWR held at power-on) does not count.
    touch_armed = false;
    pressing = false;
    full_redraw = true;
    // Above everything else while it plays, overlays on top of the canvas.
    lv_obj_move_foreground(bubble);
    for (auto *t : bubble_tail) lv_obj_move_foreground(t);
    lv_obj_move_foreground(note_text);
    lv_obj_move_foreground(note_sign);
    lv_obj_move_foreground(hint);
    lv_obj_move_foreground(skip_arc);
    if (!touch_armed) {
        lv_indev_t *indev = lv_indev_get_next(nullptr);
        if (indev && lv_indev_get_state(indev) == LV_INDEV_STATE_RELEASED) touch_armed = true;
    }
}

void home_view_stop_preview() {
    if (mode == Mode::prologue && preview) finish_prologue(true);
}

void home_view_pwr() {
    if (mode != Mode::star) return;
    gift_set_state(GiftState::greeting);
    home_view_start_prologue(false, 1);
}

void home_view_service() {
#ifndef BIBI_SIMULATOR
    switch (gift_take_command()) {
        case GiftCommand::preview:
        case GiftCommand::preview_key:
            if (mode == Mode::flat) home_view_start_prologue(true, 0);
            break;
        case GiftCommand::stop:
            home_view_stop_preview();
            break;
        default:
            break;
    }
#endif
}

void home_view_welcome_home(void (*done)()) {
    if (!canvas) {
        if (done) done();
        return;
    }
    // The heroes come in: the flat with «Мы дома!» for under two seconds.
    mode = Mode::welcome;
    welcome_done = done;
    welcome_started = lv_tick_get();
    visible = true;
    lv_obj_set_hidden(canvas, false);
    lv_obj_move_to_index(canvas, -1);
    lv_obj_set_hidden(home_label, false);
    lv_obj_move_foreground(home_label);
    room = hall;
    full_redraw = true;
}

void home_view_paint_hero(uint16_t *dst, int w, int h, int who, bool happy) {
    static Frame *tmp;
    if (!tmp) tmp = static_cast<Frame *>(big_alloc(sizeof(Frame)));
    if (!tmp || !dst) return;
    tmp->clear(0);
    ActorDraw a;
    a.who = who ? Who::igor : Who::sofa;
    a.x = 77;
    a.y = 112;
    a.face = Face::front;
    a.pose = happy ? Pose::cheer : Pose::stand;
    a.frame = 1;
    a.eyes = happy ? Eyes::happy : Eyes::open;
    a.mouth = happy ? Mouth::open : Mouth::smile;
    a.shadow = false;
    draw_actor(*tmp, a, 0);
    uint16_t colors[256];
    Light light;
    relight(light, colors);
    const int ww = w / scale, wh = h / scale;
    const int x0 = 77 - ww / 2, y0 = 113 - wh;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) dst[y * w + x] = colors[tmp->at(x0 + x / scale, y0 + y / scale)];
}

void home_view_command_line(const char *line) {
    if (command.command < 0 || !line) return;
    std::snprintf(command_text, sizeof(command_text), "%s", line);
    command.line = command_text;
}

void home_view_remote_command(int which, int hero) {
    if (which < 0 || which >= command_count || hero < 0 || hero > 1) return;
    if (visible && mode == Mode::flat) {
        start_command(which, hero, true);
    } else {
        pending_command = which;
        pending_hero = hero;
        pending_at = lv_tick_get();
    }
}

bool home_view_commands_open() {
    return (ring && !lv_obj_is_hidden(ring)) || (invite_ring && !lv_obj_is_hidden(invite_ring)) ||
           (question && !lv_obj_is_hidden(question));
}

void home_view_invitation(int kind) {
    if (kind < 1 || kind > 3) return;
    question_kind = kind;
    if (visible && mode == Mode::flat) show_question();
    else question_pending = true;
}

void home_view_answered(int kind, int answer) {
    const int me = hooks.me ? hooks.me() : 1;
    const uint32_t now = lv_tick_get();
    if (answer == 1) {
        if (kind == 1) start_command(static_cast<int>(Command::hug), me, true);
        else if (kind == 2 || kind == 3)
            start_command(static_cast<int>(kind == 2 ? Command::walk : Command::tea_call), me, true);
        say_status(kind == 1 ? "Прилипает!" : kind == 2 ? "Уже в кроссах!" : "Ставит чайник!", now);
        feel(Feel::hug);
    } else {
        const int other = 1 - me;
        overrides[other].who = other;
        overrides[other].pose = Pose::stand;
        overrides[other].emote = Emote::hearts;
        overrides[other].started = now;
        overrides[other].until = now + 2600;
        say_status("Позже, но обнимает", now);
    }
}

void home_view_box_arrived() {
    hooks.box_waiting = true;
    if (hooks.box_saved) hooks.box_saved(true);
}

void home_view_hint_rooms() { say_status("Листай комнаты влево и вправо", lv_tick_get()); }

void home_view_open_commands(int hero) { open_ring(hero, lv_tick_get()); }

void home_view_give_command(int which, int hero) { start_command(which, hero, false); }

int home_view_plan_text(char *out, int capacity) {
    Clock clock;
    get_clock(clock);
    return life_plan_text(clock, config, out, capacity);
}

int home_view_perf_text(char *out, int capacity) {
    const uint32_t avg = perf.renders ? perf.render_us_sum / perf.renders : 0;
    return std::snprintf(out, static_cast<size_t>(capacity),
                         "frames=%u interval_p95=%ums interval_max=%ums touch_n=%u touch_p95=%ums touch_max=%ums "
                         "wake_max=%ums swipe_max=%ums render_avg=%uus render_max=%uus free_internal=%u",
                         static_cast<unsigned>(perf.frames), static_cast<unsigned>(hist_p95(perf.interval_hist, 5)),
                         static_cast<unsigned>(perf.interval_max), static_cast<unsigned>(perf.touches),
                         static_cast<unsigned>(hist_p95(perf.touch_hist, 10)), static_cast<unsigned>(perf.touch_max),
                         static_cast<unsigned>(perf.wake_ms_max), static_cast<unsigned>(perf.swipe_ms_max),
                         static_cast<unsigned>(avg), static_cast<unsigned>(perf.render_us_max),
                         static_cast<unsigned>(free_internal()));
}

bool home_view_shop_sync(const ShopStyle &style, bool completed) {
    const bool changed = std::memcmp(shop_worn, style.worn, sizeof(shop_worn)) != 0;
    const bool wallet_changed = shop_coins != style.coins || shop_owned != style.owned;
    if (changed) std::memcpy(shop_worn, style.worn, sizeof(shop_worn));
    shop_coins = style.coins;
    shop_owned = style.owned;
    if (completed) shop_busy = false;
    if (home_view_shop_open()) {
        if (changed || wallet_changed || completed) shop_show();
    } else if (changed) {
        shop_repaint();
    }
    return changed;
}

void home_view_shop_reply(const char *reply) {
    shop_busy = false;
    const uint32_t now = lv_tick_get();
    if (!reply) say_status("Нет связи, попробуем ещё", now);
    else if (std::strncmp(reply, "BOUGHT", 6) == 0) {
        say_status("Купили! Уже дома", now);
        feel(Feel::sparkle);
    } else if (std::strncmp(reply, "POOR", 4) == 0) say_status("Монет пока не хватает", now);
    if (shop && !lv_obj_is_hidden(shop)) shop_show();
}

void home_view_open_shop() {
    if (!shop || mode != Mode::flat) return;
    close_ring();
    if (invite_ring) lv_obj_set_hidden(invite_ring, true);
    // Start with something for the room on screen.
    shop_category = -1;
    for (int i = 0; i < shop_items; ++i)
        if (!shop_is_clothing(i) && shop_item(i).room == room) {
            shop_index = i;
            break;
        }
    lv_obj_set_hidden(shop, false);
    lv_obj_move_foreground(shop);
    shop_show();
    if (hooks.shop_open) hooks.shop_open();
}

bool home_view_shop_open() { return shop && !lv_obj_is_hidden(shop); }
void home_view_close_shop() { close_shop(); }
void home_view_shop_step_for_preview(int step) { shop_step(step); }
void home_view_shop_category_for_preview(int category) { select_shop_category(category); }
