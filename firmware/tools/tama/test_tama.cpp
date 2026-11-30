// Host tests for the pet rules in components/user_app/tama.cpp.
//
//   python3 firmware/tools/tama/run_tests.py
#include <cstdio>
#include <cstdlib>

#include "tama.h"

using namespace tama;

static int failures;
#define CHECK(condition)                                                          \
    do {                                                                          \
        if (!(condition)) {                                                       \
            std::printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
            ++failures;                                                           \
        }                                                                         \
    } while (0)

constexpr int64_t t0 = 1'780'000'000;
constexpr int64_t hour = 3600;

static State hatched() {
    State s = new_egg(t0);
    CHECK(care(s, Care::hatch, t0) == Result::done);
    return s;
}

static void egg_hatches() {
    State s = new_egg(t0);
    CHECK(s.phase == Phase::egg);
    CHECK(care(s, Care::meal, t0) == Result::unavailable);
    advance(s, t0 + 100 * hour);  // an egg does not starve
    CHECK(s.phase == Phase::egg);
    CHECK(care(s, Care::hatch, t0 + 100 * hour) == Result::done);
    CHECK(s.phase == Phase::alive);
    CHECK(s.born == t0 + 100 * hour);
    CHECK(age_days(s, s.born + 47 * hour) == 1);
}

static void needs_fall_and_care_refills() {
    State s = hatched();
    advance(s, t0 + 5 * hour);
    CHECK(level(s, Need::food) < 45 && level(s, Need::food) > 35);
    CHECK(care(s, Care::meal, t0 + 5 * hour) == Result::done);
    CHECK(level(s, Need::food) > 75);
    CHECK(care(s, Care::meal, t0 + 5 * hour) == Result::done);
    CHECK(care(s, Care::meal, t0 + 5 * hour) == Result::not_hungry);
    CHECK(care(s, Care::wash, t0 + 5 * hour) == Result::done);
    CHECK(level(s, Need::clean) == 100);
}

static void treats_are_limited() {
    State s = hatched();
    advance(s, t0 + 6 * hour);
    int given = 0;
    while (care(s, Care::treat, t0 + 6 * hour) == Result::done) ++given;
    CHECK(given == 3);
    CHECK(care(s, Care::treat, t0 + 9 * hour) == Result::done);  // snacks wore off
}

static void sleep_restores_energy() {
    State s = hatched();
    CHECK(care(s, Care::sleep, t0) == Result::not_tired);
    advance(s, t0 + 12 * hour);
    CHECK(!s.asleep);
    advance(s, t0 + 19 * hour);
    CHECK(s.asleep);  // ran out of energy after 18 hours and fell asleep alone
    CHECK(care(s, Care::play, t0 + 19 * hour) == Result::asleep);
    CHECK(care(s, Care::wake, t0 + 19 * hour) == Result::done);
    CHECK(care(s, Care::sleep, t0 + 19 * hour) == Result::done);
    advance(s, t0 + 24 * hour);
    CHECK(!s.asleep);  // woke up rested after about four hours
    CHECK(level(s, Need::energy) >= 90);
}

static void neglect_kills_in_about_a_day_and_a_half() {
    State s = hatched();
    for (int h = 1; h <= 30; ++h) advance(s, t0 + h * hour);
    CHECK(s.phase == Phase::alive);
    CHECK(sick(s));
    Need need;
    CHECK(most_wanted(s, need) && need == Need::health);
    advance(s, t0 + 60 * hour);
    CHECK(s.phase == Phase::dead);
    CHECK(s.died > t0 + 30 * hour && s.died < t0 + 48 * hour);
    CHECK(care(s, Care::meal, t0 + 60 * hour) == Result::unavailable);
    CHECK(care(s, Care::hatch, t0 + 60 * hour) == Result::done);
    CHECK(s.phase == Phase::egg);
}

static void one_jump_equals_many_small_steps() {
    State a = hatched(), b = hatched();
    advance(a, t0 + 20 * hour);
    for (int64_t t = t0; t <= t0 + 20 * hour; t += 7) advance(b, t);
    for (int i = 0; i < need_count; ++i) CHECK(std::abs(a.need[i] - b.need[i]) < 0.6f);
}

static void good_care_heals() {
    State s = hatched();
    advance(s, t0 + 30 * hour);
    CHECK(sick(s));
    CHECK(care(s, Care::heal, t0 + 30 * hour) == Result::done);
    care(s, Care::meal, t0 + 30 * hour);
    care(s, Care::meal, t0 + 30 * hour);
    care(s, Care::wash, t0 + 30 * hour);
    care(s, Care::play, t0 + 30 * hour);
    care(s, Care::play, t0 + 30 * hour);
    const float health = level(s, Need::health);
    advance(s, t0 + 33 * hour);
    CHECK(level(s, Need::health) > health);
    CHECK(care(s, Care::heal, t0 + 40 * hour) == Result::not_sick);
}

static void petting_is_throttled() {
    State s = hatched();
    advance(s, t0 + 4 * hour);
    CHECK(care(s, Care::pet, t0 + 4 * hour) == Result::done);
    CHECK(care(s, Care::pet, t0 + 4 * hour + 10) == Result::too_soon);
    CHECK(care(s, Care::pet, t0 + 4 * hour + 31) == Result::done);
}

static void loaded_states_are_checked() {
    State s = hatched();
    CHECK(valid(s));
    s.need[0] = 140;
    CHECK(!valid(s));
    s = hatched();
    s.version = 99;
    CHECK(!valid(s));
}

int main() {
    egg_hatches();
    needs_fall_and_care_refills();
    treats_are_limited();
    sleep_restores_energy();
    neglect_kills_in_about_a_day_and_a_half();
    one_jump_equals_many_small_steps();
    good_care_heals();
    petting_is_throttled();
    loaded_states_are_checked();
    std::printf(failures ? "%d check(s) failed\n" : "all pet rule tests passed\n", failures);
    return failures ? 1 : 0;
}
