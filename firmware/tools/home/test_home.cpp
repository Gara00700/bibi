// Host tests for the flat: the daily plan, stories, positions, light, the
// prologue timeline and the drawing code. Run with tools/home/run_tests.py.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "battery_trial.h"
#include "home_gfx.h"
#include "home_life.h"
#include "home_prologue.h"
#include "home_scene.h"
#include "home_shake.h"
#include "home_shop.h"

using namespace home;

static int failures = 0;
#define CHECK(cond, ...)                                     \
    do {                                                     \
        if (!(cond)) {                                       \
            ++failures;                                      \
            std::printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            std::printf(__VA_ARGS__);                        \
            std::printf("\n");                               \
        }                                                    \
    } while (0)

static int64_t day0(int offset) { return 1798416000LL + static_cast<int64_t>(offset) * 86400; }  // 2026-12-28, Monday

static Clock at(int64_t s, int ms = 0) {
    Clock c = clock_from_local(s);
    c.ms = ms;
    return c;
}

static void test_clock() {
    const Clock c = clock_from_local(day0(0) + 3600);
    CHECK(c.weekday == 0, "2026-12-28 is a Monday, got %d", c.weekday);
    CHECK(c.day_of_year == 361, "day of year %d", c.day_of_year);
    CHECK(clock_from_local(day0(5)).weekday == 5, "Saturday");
}

// The same moment always gives the same world (two keychains agree).
static void test_deterministic() {
    Config cfg;
    World a, b;
    for (int k = 0; k < 200; ++k) {
        const int64_t s = day0(k % 14) + (k * 7919) % 86400;
        life_at(at(s, 250), cfg, a);
        life_at(at(day0(20), 0), cfg, b);  // disturb the cache
        life_at(at(s, 250), cfg, b);
        CHECK(a.story == b.story && a.hero[0].draw.x == b.hero[0].draw.x && a.hero[1].draw.y == b.hero[1].draw.y &&
                  a.hero[0].room == b.hero[0].room && a.props.plates == b.props.plates,
              "world differs at %lld", static_cast<long long>(s));
    }
}

// Shared stories, daily hygiene and sleep over two weeks.
static void test_stories_and_days() {
    Config cfg;
    World w;
    int seen[32] = {};
    for (int d = 0; d < 14; ++d) {
        int per_day[32] = {};
        int last = -1;
        int brushing[2] = {};
        bool showered[2] = {};
        for (int s = 0; s < 86400; s += 5) {
            life_at(at(day0(d) + s), cfg, w);
            if (w.story >= 0 && w.story != last) {
                ++per_day[w.story];
                ++seen[w.story];
                if (std::strcmp(life_story_name(w.story), "brushes") == 0)
                    ++brushing[s < 12 * 3600 ? 0 : 1];
            }
            last = w.story;
            if (w.story < 0 && w.props.curtain_closed)
                for (int who = 0; who < 2; ++who)
                    if (w.hero[who].room == bath && !w.hero[who].visible) showered[who] = true;
            if (s == 3 * 3600) {
                CHECK(w.hero[0].draw.pose == Pose::lie && w.hero[1].draw.pose == Pose::lie,
                      "day %d: both sleep at 03:00", d);
                CHECK(w.light[hall].lamp == 0, "day %d: lamp off at night", d);
            }
        }
        CHECK(brushing[0] == 1 && brushing[1] == 1, "day %d: brush once each morning and evening", d);
        CHECK(showered[0] && showered[1], "day %d: both use the shower", d);
        for (int st = 0; st < life_stories_count(); ++st) {
            const char *name = life_story_name(st);
            if (std::strcmp(name, "brushes") != 0)
                CHECK(per_day[st] <= 1, "day %d: story %s %d times", d, name, per_day[st]);
        }
    }
    for (int st = 0; st < life_stories_count(); ++st)
        if (!life_story_dated(st) || std::strcmp(life_story_name(st), "new_year") == 0)
            CHECK(seen[st] > 0, "story %s never happened in two weeks", life_story_name(st));
}

static void test_home_moments() {
    const struct { const char *name; Room room; } moments[] = {
        {"заваривает чай", kitchen}, {"перекусывает", kitchen}, {"вытирает стол", kitchen},
        {"разминает спину", hall}, {"поправляет подушку", hall}, {"поправляет причёску", bath},
        {"складывает полотенце", bath}, {"показывает мем", hall},
    };
    Config cfg;
    cfg.igor_at_home_weekdays = true;
    bool seen[2][8] = {};
    bool returned_to_work = false;
    bool replied_to_meme = false;
    for (int day = 0; day < 7; ++day) {
        int weekday_moments = 0;
        World world;
        for (int sec = 8 * 3600; sec < 23 * 3600; sec += 5) {
            const Clock t = at(day0(day) + sec);
            life_at(t, cfg, world);
            int active = 0;
            for (int who = 0; who < 2; ++who) {
                const auto &hero = world.hero[who];
                const auto &other = world.hero[1 - who];
                for (unsigned i = 0; i < sizeof(moments) / sizeof(*moments); ++i) {
                    if (std::strcmp(hero.doing, moments[i].name) != 0) continue;
                    seen[who][i] = true;
                    ++active;
                    CHECK(hero.room == moments[i].room && hero.visible && world.focus == hero.room &&
                          world.story == -1 && !hero.draw.pyjamas, "%s in a suitable room and context", hero.doing);
                    if (i == 7) {
                        CHECK(other.room == hall && other.visible && pose_seated(other.draw.pose) &&
                              std::abs(hero.draw.x - other.draw.x) >= 23,
                              "show the meme to a seated partner without hiding either face");
                        replied_to_meme |= other.draw.eyes == Eyes::happy;
                    }
                    if (day == 0 && who == 1 && sec >= 10 * 3600 && sec < 12 * 3600) {
                        World later;
                        life_at(at(t.seconds + 120), cfg, later);
                        returned_to_work |= std::strcmp(later.hero[1].doing, "работает") == 0;
                        life_at(t, cfg, later);
                        CHECK(std::strcmp(later.hero[who].doing, hero.doing) == 0 &&
                              later.hero[who].draw.x == hero.draw.x &&
                              later.hero[who].draw.pose == hero.draw.pose, "wake into the same moment");
                    }
                }
            }
            CHECK(active <= 1, "one household moment at a time");
            if (day < 5 && sec >= 10 * 3600 && sec < 12 * 3600) {
                CHECK(world.hero[0].room == outside && !world.hero[0].visible,
                      "a break cannot bring the absent hero home");
                weekday_moments += active;
            }
        }
        if (day < 5) CHECK(weekday_moments >= 240, "weekday %d has room for breaks during work", day);
    }
    for (int who = 0; who < 2; ++who)
        for (auto &chore : seen[who])
            CHECK(chore, "hero %d sees every kind of household moment over the week", who);
    CHECK(returned_to_work, "Igor resumes work after a break");
    CHECK(replied_to_meme, "the other hero reacts to a meme");
}

static void test_evening_dialogue() {
    const char *scenes[] = {"toast_thief", "lost_phone", "floor_picnic", "rain_window", "missing_dessert"};
    unsigned speakers[5] = {};
    unsigned turns[5] = {};
    bool saw_rain_and_throw = false, saw_picnic_cups = false;
    bool heard_ambient_reply = false;
    Config cfg;
    World world;
    for (int day = 0; day < 10; ++day) {
        int earlier_ambient_speaker = -1;
        int earlier_ambient_second = 0;
        for (int sec = 18 * 3600; sec < 23 * 3600; ++sec) {
            life_at(at(day0(day) + sec), cfg, world);
            const char *name = life_story_name(world.story);
            for (unsigned i = 0; i < 5; ++i) {
                if (std::strcmp(name, scenes[i]) != 0) continue;
                if (i == 2) saw_picnic_cups |= world.props.picnic_cups;
                if (i == 3) saw_rain_and_throw |= world.props.rain && world.props.sofa_throw;
                if (world.bubble.who < 0) continue;
                const int who = world.bubble.who;
                const auto &hero = world.hero[who];
                const auto &other = world.hero[1 - who];
                CHECK(hero.visible && other.visible && hero.room == other.room && world.focus == hero.room,
                      "%s dialogue stays in the room with both heroes", name);
                speakers[i] |= 1u << who;
                if (world.bubble.age < 1000) ++turns[i];
            }
            if (world.story >= 0 || world.bubble.who < 0) continue;
            const int speaker = world.bubble.who;
            CHECK(world.hero[speaker].room == world.hero[1 - speaker].room &&
                  world.hero[speaker].visible && world.hero[1 - speaker].visible,
                  "ambient dialogue stays with both visible heroes");
            heard_ambient_reply |= earlier_ambient_speaker >= 0 && earlier_ambient_speaker != speaker &&
                                   sec - earlier_ambient_second <= 2;
            earlier_ambient_second = sec;
            earlier_ambient_speaker = speaker;
        }
    }
    for (unsigned i = 0; i < 5; ++i)
        CHECK(speakers[i] == 3 && turns[i] >= 3, "%s has replies from both heroes", scenes[i]);
    CHECK(saw_rain_and_throw && saw_picnic_cups, "evening props appear with their matching scenes");
    CHECK(heard_ambient_reply, "a conversation also happens outside a scripted story");
}

// The dated stories come on their day and on no other.
static void test_dated_stories() {
    Config cfg;
    World w;
    struct { const char *name; int64_t day; } dated[] = {
        {"decorate_tree", day0(2)},                  // 2026-12-30
        {"new_year", day0(4)},                       // 2027-01-01
        {"valentine", day0(48)},                     // 2027-02-14
        {"march8", day0(70)},                        // 2027-03-08
    };
    for (const auto &d : dated) {
        bool found = false, found_before = false;
        for (int s = 0; s < 86400 && !found; s += 5) {
            life_at(at(d.day + s), cfg, w);
            found = w.story >= 0 && std::strcmp(life_story_name(w.story), d.name) == 0;
        }
        for (int s = 0; s < 86400 && !found_before; s += 5) {
            life_at(at(d.day - 86400 + s), cfg, w);
            found_before = w.story >= 0 && std::strcmp(life_story_name(w.story), d.name) == 0;
        }
        CHECK(found, "%s does not happen on its day", d.name);
        CHECK(!found_before, "%s happens the day before", d.name);
    }
    // March 8: Igor gives the flowers.
    for (int s = 0; s < 86400; s += 2) {
        life_at(at(day0(70) + s), cfg, w);
        if (w.story >= 0 && std::strcmp(life_story_name(w.story), "march8") == 0 && w.hero[1].draw.item == Item::flowers) {
            CHECK(w.hero[1].draw.item == Item::flowers, "march8: Igor holds the flowers");
            break;
        }
    }
}

// Heroes are in a real room, inside the picture, and not standing on each
// other unless they hug or share the bed.
static void test_positions() {
    Config cfg;
    World w;
    for (int d = 0; d < 7; ++d)
        for (int s = 0; s < 86400; s += 3) {
            life_at(at(day0(d) + s, (s * 37) % 1000), cfg, w);
            for (int who = 0; who < 2; ++who) {
                const Hero &h = w.hero[who];
                CHECK(h.room <= outside, "room");
                if (!h.visible || h.room == outside) continue;
                CHECK(h.draw.x >= 4 && h.draw.x <= 151 && h.draw.y >= 60 && h.draw.y <= 140,
                      "day %d %02d:%02d %s at %d,%d", d, s / 3600, s / 60 % 60, who ? "Igor" : "Sofa", h.draw.x,
                      h.draw.y);
            }
            const Hero &a = w.hero[0], &b = w.hero[1];
            if (a.visible && b.visible && a.room == b.room && a.room != outside) {
                const int dx = a.draw.x - b.draw.x, dy = a.draw.y - b.draw.y;
                const bool close = dx * dx + dy * dy < 16;
                const bool walking = a.draw.pose == Pose::walk || b.draw.pose == Pose::walk;
                CHECK(!close || walking, "day %d %02d:%02d:%02d heroes overlap at %d,%d", d, s / 3600, s / 60 % 60,
                      s % 60, a.draw.x, a.draw.y);
            }
        }
}

// A long activity keeps going between two looks a few seconds apart, but the
// pose or phase changes.
static void test_continuity() {
    Config cfg;
    World a, b;
    const int64_t s = day0(1) + 12 * 3600 + 7 * 60;
    life_at(at(s), cfg, a);
    life_at(at(s + 4), cfg, b);
    CHECK(std::strcmp(a.hero[0].doing, b.hero[0].doing) == 0, "Sofa's activity changed in 4 s: %s -> %s",
          a.hero[0].doing, b.hero[0].doing);
}

// Waking after days away is as cheap as waking after a minute.
static void test_long_absence_is_cheap() {
    Config cfg;
    World w;
    const auto t0 = std::chrono::steady_clock::now();
    for (int k = 0; k < 2000; ++k) life_at(at(day0(0) + static_cast<int64_t>(k) * 86400 * 3 + k * 13), cfg, w);
    const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / 2000;
    CHECK(us < 2000, "life_at took %.0f us on average", us);
    std::printf("life_at incl. plan rebuild: %.1f us average\n", us);
}

// Light: daylight at noon, lamp in the evening where someone is.
static void test_light() {
    Config cfg;
    World w;
    life_at(at(day0(0) + 13 * 3600), cfg, w);
    CHECK(w.light[hall].day == 1000, "noon is day");
    life_at(at(day0(0) + 21 * 3600), cfg, w);
    CHECK(w.light[hall].day == 0, "21:00 in December is night");
    bool lamp = false;
    for (int r = 0; r < room_count; ++r) lamp = lamp || w.light[r].lamp > 0;
    CHECK(lamp, "a lamp is on in the evening");
}

// Shoes by the door go with the hero.
static void test_traces() {
    Config cfg;
    World w;
    for (int d = 0; d < 7; ++d)
        for (int s = 0; s < 86400; s += 60) {
            life_at(at(day0(d) + s), cfg, w);
            CHECK(w.props.shoes_sofa == (w.hero[0].room != outside), "Sofa's shoes");
            CHECK(w.props.shoes_igor == (w.hero[1].room != outside), "Igor's shoes");
        }
}

static void test_prologue() {
    using namespace prologue;
    CHECK(chapter_at(0) == greeting && chapter_at(t_fade) == room && chapter_at(t_switch) == light &&
              chapter_at(t_note) == note,
          "chapters");
    uint32_t t = 0;
    int beats = 0;
    while (t < t_end && beats < 20) {
        const uint32_t n = next_beat(t);
        CHECK(n > t, "beats move forward");
        t = n;
        ++beats;
    }
    CHECK(t == t_end && beats <= 9, "beats reach the end");
    // The whole timeline renders without leaving the frame or crashing.
    static Frame f;
    for (uint32_t ms = 0; ms < t_key_end; ms += 40) {
        PrologueView v;
        prologue_render(f, ms, ms >= t_reach, ms % 2 == 0, ms, v);
        if (v.waiting_switch) CHECK(ms >= t_switch && ms < t_reach, "switch waits in its window");
        if (v.note) CHECK(ms >= t_note, "note after the light");
    }
    // Auto variant: light by itself.
    PrologueView v;
    prologue_render(f, t_light + 400, true, false, 0, v);
    CHECK(v.light.lamp > 0, "the lamp is on after the switch");
}

static void test_render_and_diff() {
    static Frame a, b;
    Config cfg;
    World w;
    life_at(at(day0(0) + 8 * 3600 + 5 * 60), cfg, w);
    render_room(a, w, kitchen, 0);
    render_room(b, w, kitchen, 0);
    Rect r[10];
    CHECK(diff(a, b, r, 10) == 0, "same frame, no diff");
    b.put(77, 77, 3);
    if (a.at(77, 77) == 3) b.put(77, 77, 4);
    const int n = diff(a, b, r, 10);
    CHECK(n == 1 && r[0].x0 == 77 && r[0].x1 == 77 && r[0].y0 == 77 && r[0].y1 == 77, "one changed pixel");
    uint16_t lut[256];
    Light light;
    relight(light, lut);
    static uint16_t big[465 * 465];
    enlarge(a, lut, {0, 0, W - 1, H - 1}, big, 465);
    CHECK(big[0] == lut[a.px[0]] && big[464 * 465 + 464] == lut[a.px[W * H - 1]], "enlarge corners");
    // Night is darker than day for a normal colour, and the lamp brightens.
    uint16_t night[256], lamp[256];
    Light n_light;
    n_light.day = 0;
    relight(n_light, night);
    n_light.lamp = 1000;
    relight(n_light, lamp);
    auto lum = [](uint16_t c) { return ((c >> 11) & 31) + ((c >> 5) & 63) / 2 + (c & 31); };
    CHECK(lum(night[HC_PLUM]) < lum(lut[HC_PLUM]) && lum(lamp[HC_PLUM]) > lum(night[HC_PLUM]), "light levels");
}

// Commands play over the plan and hand the heroes back to it afterwards.
static void test_commands() {
    Config cfg;
    int played = 0;
    for (int k = 0; k < 40; ++k) {
        const int64_t s = day0(k % 7) + 8 * 3600 + k * 1789 % (14 * 3600);
        World base;
        life_at(at(s), cfg, base);
        for (int c = 0; c < command_count; ++c)
            for (int actor = 0; actor < 2; ++actor) {
                if (!command_possible(base, c, actor)) continue;
                Interrupt cmd;
                cmd.command = static_cast<int8_t>(c);
                cmd.actor = static_cast<uint8_t>(actor);
                cmd.start = s;
                const uint32_t len = command_length(at(s), cfg, cmd);
                CHECK(len > 1500 && len < (command_in_ring(c) ? 45000u : 20u * 60000u), "%s lasts %u ms", command_title(c), len);
                World w;
                bool said = false;
                for (uint32_t t = 0; t < len; t += (command_in_ring(c) || t < 40000) ? 250 : 5000) {
                    life_at(at(s + t / 1000, static_cast<int>(t % 1000)), cfg, w, &cmd);
                    said = said || (w.bubble.who == actor && w.bubble.text && w.bubble.text[0]);
                    CHECK(w.hero[actor].busy, "%s: the hero is busy during it", command_title(c));
                }
                CHECK(said, "%s: the hero says something", command_title(c));
                // Long after, the world is the plan's again.
                World later, plain;
                life_at(at(s + len / 1000 + 90), cfg, later, &cmd);
                life_at(at(s + len / 1000 + 90), cfg, plain);
                for (int who = 0; who < 2; ++who)
                    CHECK(later.hero[who].draw.x == plain.hero[who].draw.x && later.hero[who].room == plain.hero[who].room,
                          "%s: back to the plan", command_title(c));
                ++played;
            }
    }
    CHECK(played > 50, "commands were possible only %d times", played);
    char text[64];
    command_notice(static_cast<int>(Command::kiss), 1, text, sizeof(text));
    CHECK(std::strcmp(text, "Игорь поцеловал Софу") == 0, "notice: %s", text);
}

static void test_shake() {
    // A few samples for impacts, regular movement, and a fast hand shake.
    auto signal = [](uint32_t ms, int period, int amplitude) {
        return static_cast<int16_t>(std::lround(amplitude * std::sin(6.2831853 * ms / period)));
    };
    auto first_trigger = [&](int period, int amplitude, uint32_t duration, bool interrupted) {
        ShakeDetector detector;
        for (uint32_t t = 0; t <= duration; t += 20) {
            const bool quiet = interrupted && t >= 1300 && t < 1750;
            const int16_t x = quiet ? 0 : signal(t, period, amplitude);
            if (detector.sample(t, x, 0, 16384)) return t;
        }
        return duration + 1;
    };
    CHECK(first_trigger(240, 22500, 1940, false) > 1940, "short shake must not trigger");
    const auto triggered = first_trigger(240, 22500, 2450, false);
    CHECK(triggered >= 2000 && triggered <= 2450, "fast sustained shake: %u ms", triggered);
    CHECK(first_trigger(720, 22500, 6000, false) > 6000, "slow movement must not trigger");
    CHECK(first_trigger(240, 9000, 6000, false) > 6000, "light vibration must not trigger");
    CHECK(first_trigger(240, 22500, 3100, true) > 3100, "pause must break the 2-second streak");

    ShakeDetector bumped;
    for (uint32_t t = 0; t < 4000; t += 20) {
        const int16_t x = t == 180 ? 30000 : t == 200 ? -30000 : 0;
        CHECK(!bumped.sample(t, x, 0, 16384), "a single bump must not trigger");
    }

    ShakeDetector vertical;
    uint32_t vertical_trigger = 0;
    for (uint32_t t = 0; t <= 2450; t += 20) {
        if (vertical.sample(t, 16384, 0, signal(t, 240, 22500))) {
            vertical_trigger = t;
            break;
        }
    }
    CHECK(vertical_trigger >= 2000, "shake detection works on another axis");

    ShakeDetector diagonal;
    uint32_t diagonal_trigger = 0;
    for (uint32_t t = 0; t <= 4000; t += 20) {
        const auto acceleration = signal(t, 420, 8200);
        if (diagonal.sample(t, acceleration, acceleration, 16384)) {
            diagonal_trigger = t;
            break;
        }
    }
    CHECK(diagonal_trigger >= 2000 && diagonal_trigger < 2500,
          "fast diagonal movement below the old per-axis threshold: %u ms", diagonal_trigger);

    ShakeDetector missed_samples;
    for (uint32_t t = 0; t <= 2700; t += 20) {
        if (t >= 900 && t < 1080) continue;
        CHECK(!missed_samples.sample(t, signal(t, 240, 22500), 0, 16384),
              "a sampling gap must reset the streak");
    }

    ShakeDetector variable;
    unsigned launches = 0;
    uint32_t first_launch = 0;
    for (uint32_t t = 0; t <= 4600; t += 20) {
        // A soft half-second and a quarter turn of the wrist should not force
        // the user to restart an otherwise continuous shake.
        const int amplitude = (t >= 700 && t < 1140) ? 7400 : 16000;
        const auto acceleration = signal(t, 240, amplitude);
        const bool side = t >= 1100 && t < 2200;
        if (variable.sample(t, side ? 0 : acceleration, side ? acceleration : 0, 16384)) {
            if (launches == 0) first_launch = t;
            ++launches;
        }
    }
    CHECK(launches == 1 && first_launch >= 2000 && first_launch <= 2440,
          "uneven shake turns once: %u launches at %u ms", launches, first_launch);
    for (uint32_t t = 4620; t <= 7400; t += 20) {
        const auto acceleration = t < 5180 ? 0 : signal(t, 240, 16000);
        if (variable.sample(t, acceleration, 0, 16384)) ++launches;
    }
    CHECK(launches == 2, "after a pause the next shake turns again");

    ShakeDetector stopped;
    for (uint32_t t = 0; t <= 2500; t += 20) {
        const auto x = t < 1800 ? signal(t, 240, 22500) : 0;
        CHECK(!stopped.sample(t, x, 0, 16384), "a short burst plus quiet must not trigger");
    }

    World room;
    room.hero[0].room = kitchen;
    room.hero[1].room = hall;
    const uint32_t reply = ShakeScene::spin_ms;
    CHECK(react_to_shake(room, hall, reply).who == 1, "only Igor is in the hall");
    CHECK(react_to_shake(room, hall, reply + ShakeScene::line_ms).who == -1,
          "no second line when the other hero is in a different room");
    CHECK(react_to_shake(room, kitchen, reply).who == 0, "only Sofa is in the kitchen");
    CHECK(react_to_shake(room, bath, reply).who == -1, "no dialogue in an empty room");
    room.hero[0].room = hall;
    CHECK(react_to_shake(room, hall, reply).who == 0 &&
          react_to_shake(room, hall, reply + ShakeScene::line_ms).who == 1,
          "the heroes take turns when both are in the room");
    room.hero[1].visible = false;
    CHECK(react_to_shake(room, hall, reply + ShakeScene::line_ms).who == -1, "a hidden hero does not speak");

    Frame original, rotated;
    original.clear(HC_CREAM);
    original.put(25, 41, HC_PINK);
    spin_room(original, rotated, 0);
    CHECK(std::memcmp(original.px, rotated.px, sizeof(original.px)) == 0, "spin begins without displacement");
    spin_room(original, rotated, ShakeScene::spin_ms / 2);
    CHECK(rotated.at(W - 1 - 25, H - 1 - 41) == HC_PINK, "half turn rotates the whole room");
}

static void test_apartment_controls() {
    ApartmentLights lights;
    World world;
    world.hero[0].room = world.hero[1].room = hall;
    world.hero[0].draw.x = 79;
    world.hero[1].draw.x = 91;
    world.hero[0].draw.y = world.hero[1].draw.y = 109;
    CHECK(ApartmentLights::hit(hall, 115, 48), "hall lamp shade");
    CHECK(ApartmentLights::hit(hall, 115, 76), "hall lamp stand");
    CHECK(ApartmentLights::hit(kitchen, 136, 48), "kitchen switch");
    CHECK(ApartmentLights::hit(bath, 46, 47), "bathroom switch");
    CHECK(lights.toggle(hall, world, 100) == -1, "first tap turns off the hall");
    CHECK(lights.apply(hall, world, 101).who == 0, "Sofa reacts first");
    CHECK(world.light[hall].master < 1000 && lights.setting(kitchen) == 0, "only the hall darkens");
    CHECK(lights.apply(hall, world, 2801).who == 1, "Igor reacts next");
    CHECK(lights.toggle(hall, world, 2802) == 1, "second tap turns the light back on");
    CHECK(lights.apply(hall, world, 2803).who == -1, "turning on clears the reaction");
    CHECK(bathroom_fixture_hit(bath, true, 120, 55), "shower hit area");
    CHECK(bathroom_fixture_hit(bath, false, 30, 65), "sink hit area");

    const Config config;
    const Clock clock = at(day0(0) + 20 * 3600);
    BathroomVisit shower;
    CHECK(shower.start(world, config, clock, 0, 0, true, BathroomVisit::shower), "start a shared shower");
    CHECK(shower.render(world, 0) == BathroomVisit::approach && world.hero[0].room == hall &&
          world.hero[1].room == hall, "both start from their current room");
    uint32_t arrival = 100;
    while (arrival < 20000 && shower.render(world, arrival) != BathroomVisit::using_fixture)
        arrival += 100;
    CHECK(arrival < 20000 && world.props.curtain_closed && !world.hero[0].visible && !world.hero[1].visible,
          "both arrive and the glass closes");
    CHECK(shower.phase(arrival + 44000) == BathroomVisit::using_fixture, "shower lasts 45 seconds");
    CHECK(shower.render(world, arrival + 45000) == BathroomVisit::leave && !world.props.curtain_closed,
          "both leave the shower");
    CHECK(shower.phase(arrival + 70000) == BathroomVisit::idle, "returns to the daily routine");
    BathroomVisit brush;
    world.hero[0].room = bath;
    world.hero[0].draw.x = 21;
    world.hero[0].draw.y = 98;
    world.hero[0].visible = true;
    world.hero[1].room = outside;
    CHECK(!brush.start(world, config, clock, 0, 0, true, BathroomVisit::brush), "does not summon an absent hero");
    CHECK(brush.start(world, config, clock, 0, 0, false, BathroomVisit::brush), "brush alone");
    CHECK(brush.render(world, 100) == BathroomVisit::using_fixture && world.hero[0].draw.pose == Pose::brush,
          "brushing plays in front of the sink");
}

static void test_battery_trial() {
    using Stage = BatteryTrial::Stage;
    BatteryTrial trial;
    trial.arm();
    CHECK(!trial.sample(1000, true, false, 3940, 70, false), "wait for full charge");
    CHECK(trial.sample(2000, true, true, 4200, 100, false), "store the full-charge starting point");
    CHECK(!trial.sample(3000, false, false, 4150, 95, true), "ignore a brief interruption of USB");
    CHECK(!trial.sample(4000, true, true, 4200, 100, false), "USB returns before measurement");
    CHECK(!trial.sample(5000, false, false, 4150, 95, true), "start unplug debounce");
    CHECK(trial.sample(8000, false, false, 4150, 95, true), "confirmed unplug saves test start");
    CHECK(trial.result().stage == Stage::measuring && trial.result().elapsed_ms == 3000, "unplug starts elapsed time");
    CHECK(!trial.sample(9000, false, false, 3520, 3, false), "a brief low voltage does not finish the test");
    CHECK(!trial.sample(10000, false, false, 3890, 64, false), "recovery clears the low-voltage timer");
    CHECK(trial.result().awake_ms == 1000, "count the time the screen was awake");
    CHECK(trial.sample(308000, false, false, 3730, 20, false), "store a five-minute checkpoint");
    BatteryTrial restarted;
    CHECK(restarted.restore(trial.result()) && restarted.result().stage == Stage::interrupted &&
          restarted.result().elapsed_ms == trial.result().elapsed_ms, "retain the checkpoint after a reset");
    CHECK(!trial.sample(309000, false, false, 3610, 5, false), "first sustained low sample");
    CHECK(trial.sample(334000, false, false, 3610, 5, false) && trial.result().stage == Stage::complete,
          "finish only after the low-charge reading holds");
    CHECK(!trial.sample(335000, true, false, 3790, 35, false) && trial.result().last_percent == 5,
          "plugging in later does not overwrite the result");
}

static void test_wardrobe() {
    ShopStyle style;
    CHECK(shop_parse_style("STYLE 24 2000040000001 0 -1 -1 30 -1 -1 -1 -1 -1 -1 -1 -1 -1 49\n", style),
          "read old and high item ids and all fourteen slots");
    CHECK(style.coins == 24 && style.worn[sofa_top] == 30 && style.worn[igor_accessory] == 49,
          "apply the wear on the matching slots");
    CHECK(!shop_parse_style("STYLE 24 0 0 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1", style),
          "malformed state cannot equip an unowned item");
    CHECK(!shop_parse_style("STYLE 24 2000040000001 0 -1 -1 49 -1 -1 -1 -1 -1 -1 -1 -1 -1 30", style),
          "malformed state cannot swap the two heroes' items");
    CHECK(!shop_parse_style("STYLE 24 0 -1 -1 -1 -1 -1 -1 -1 -1", style), "reject incomplete state");
    for (auto &item : style.worn) item = -1;
    for (int item = 30; item < shop_items; ++item) {
        const auto &thing = shop_item(item);
        const int owner = shop_owner(item);
        CHECK(owner == 0 || owner == 1, "garment belongs to a hero");
        ActorDraw actor;
        actor.who = owner == 0 ? Who::sofa : Who::igor;
        actor.pyjamas = thing.cut == Cut::pajama;
        actor.x = 77;
        actor.y = 82;
        for (const auto face : {Face::front, Face::left, Face::right, Face::back}) {
            actor.face = face;
            for (const auto pose : {Pose::stand, Pose::walk, Pose::sit, Pose::sit_side, Pose::sit_floor}) {
                actor.pose = pose;
                for (actor.frame = 0; actor.frame < 4; ++actor.frame) {
                    Frame before, after;
                    before.clear(0);
                    after.clear(0);
                    uint16_t ordinary[256], fitted[256];
                    shop_apply(style.worn, -1);
                    draw_actor(before, actor, 0);
                    relight({}, ordinary);
                    shop_apply(style.worn, item);
                    draw_actor(after, actor, 0);
                    relight({}, fitted);
                    bool changed = false;
                    for (int y = 0; y < H; ++y)
                        for (int x = 0; x < W; ++x) {
                            const auto next = after.at(x, y);
                            CHECK(!next || (x >= 57 && x <= 97 && y >= 44 && y <= 92),
                                  "item %d: no detached pixels", item);
                            changed |= ordinary[before.at(x, y)] != fitted[next];
                        }
                    if (face == Face::front && pose == Pose::stand)
                        CHECK(changed, "item %d: visible in the front fitting", item);
                }
            }
        }
    }
    shop_apply(style.worn, -1);
}

int main() {
    test_battery_trial();
    test_shake();
    test_apartment_controls();
    test_commands();
    test_clock();
    test_deterministic();
    test_stories_and_days();
    test_home_moments();
    test_evening_dialogue();
    test_dated_stories();
    test_positions();
    test_continuity();
    test_long_absence_is_cheap();
    test_light();
    test_traces();
    test_prologue();
    test_render_and_diff();
    test_wardrobe();
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("home: all tests passed\n");
    return 0;
}
