// Host tests for the pet rules in components/user_app/tama.cpp.
//
//   python3 firmware/tools/tama/run_tests.py
#include <cmath>
#include <cstdio>

#include "tama.h"

using namespace tama;

static int failures;
#define CHECK(condition)                                                              \
    do {                                                                              \
        if (!(condition)) {                                                           \
            std::printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
            ++failures;                                                               \
        }                                                                             \
    } while (0)

constexpr int64_t t0 = 1'780'000'000;
constexpr int64_t minute = 60, hour = 3600, day = 86400;

static State hatched(uint32_t seed = 1234) {
    State s = new_egg(t0, 1, seed);
    CHECK(care(s, Care::hatch, t0) == Result::done);
    return s;
}

// A keeper who answers every call within a few minutes. Returns the state at `until`.
static void raise_well(State &s, int64_t until, bool discipline = true) {
    for (int64_t t = s.updated; t < until; t += 5 * minute) {
        advance(s, t);
        if (s.phase != Phase::alive) return;
        if (s.misbehaving && discipline) care(s, Care::scold, t);
        if (s.asleep && s.light_on) care(s, Care::sleep, t);
        if (s.asleep) continue;
        if (sick(s)) care(s, Care::heal, t);
        if (level(s, Need::food) < 50) care(s, Care::meal, t);
        if (level(s, Need::fun) < 50) care(s, Care::game_won, t);
        if (s.poops) care(s, Care::flush, t);
        if (level(s, Need::clean) < 50) care(s, Care::wash, t);
        if (level(s, Need::energy) < 25) care(s, Care::sleep, t);
    }
    advance(s, until);
}

static void egg_hatches_as_a_baby() {
    State s = new_egg(t0);
    CHECK(s.phase == Phase::egg && s.generation == 1);
    CHECK(care(s, Care::meal, t0) == Result::unavailable);
    advance(s, t0 + 100 * hour);  // an egg does not starve
    CHECK(s.phase == Phase::egg);
    CHECK(care(s, Care::hatch, t0 + 100 * hour) == Result::done);
    CHECK(s.phase == Phase::alive && s.stage == Stage::baby && s.form == Form::baby);
    CHECK(s.born == t0 + 100 * hour);
}

static void grows_through_stages() {
    State s = hatched();
    raise_well(s, t0 + 2 * hour);
    CHECK(s.stage == Stage::child && s.form == Form::child);
    raise_well(s, t0 + 25 * hour);
    CHECK(s.stage == Stage::teen);
    CHECK(s.form == Form::teen_good);
    raise_well(s, t0 + 73 * hour);
    CHECK(s.stage == Stage::adult);
    CHECK(s.form == Form::adult_golden || s.form == Form::adult_spotty);
    CHECK(s.lifespan >= 14 * day && s.lifespan <= 21 * day);
    CHECK(std::fabs(s.weight - ideal_weight(s)) < ideal_weight(s) * 0.35f);
}

static void good_care_lives_two_to_three_weeks() {
    State s = hatched(99);
    raise_well(s, t0 + 30 * day);
    CHECK(s.phase == Phase::dead);
    CHECK(s.death == Death::old_age);
    CHECK(s.died - s.born >= 14 * day && s.died - s.born <= 21 * day);
    CHECK(care(s, Care::hatch, t0 + 30 * day) == Result::done);
    CHECK(s.phase == Phase::egg && s.generation == 2);
}

static void no_discipline_grows_a_different_adult() {
    State s = hatched(77);
    raise_well(s, t0 + 74 * hour, false);
    CHECK(s.stage == Stage::adult);
    CHECK(s.discipline == 0);
    CHECK(s.form != Form::adult_golden);
    CHECK(s.mistakes > 0);  // ignored mischief counts as a mistake
}

static void neglect_kills_and_makes_mistakes() {
    State s = hatched();
    advance(s, t0 + 6 * hour);
    CHECK(s.phase == Phase::alive);
    CHECK(s.mistakes >= 1);  // the baby was left hungry for more than 15 minutes
    advance(s, t0 + 3 * day);
    CHECK(s.phase == Phase::dead);
    CHECK(s.death != Death::old_age && s.death != Death::none);
}

static void poops_appear_and_flush() {
    State s = hatched();
    CHECK(care(s, Care::flush, t0) == Result::nothing);
    advance(s, t0 + 45 * minute);
    CHECK(s.poops >= 1);
    CHECK(care(s, Care::flush, t0 + 45 * minute) == Result::done);
    CHECK(s.poops == 0);
}

static void treats_make_it_fat() {
    State s = hatched();
    raise_well(s, t0 + 26 * hour);
    const float before = s.weight;
    for (int i = 0; i < 6; ++i) {
        const int64_t t = t0 + 26 * hour + i * 4 * hour;
        advance(s, t);
        s.misbehaving = false;
        while (care(s, Care::treat, t) == Result::done) {}
    }
    CHECK(s.weight > before);
    State t = hatched();
    raise_well(t, t0 + 26 * hour);
    while (care(t, Care::treat, t0 + 26 * hour) == Result::done) {}
    CHECK(care(t, Care::treat, t0 + 26 * hour) == Result::not_hungry);
}

static void mischief_and_scolding() {
    State s = hatched();
    raise_well(s, t0 + 2 * hour);
    CHECK(care(s, Care::scold, t0 + 2 * hour) == Result::unfair);
    // Run until it misbehaves.
    int64_t t = t0 + 2 * hour;
    while (!s.misbehaving && t < t0 + 20 * hour) {
        t += 10 * minute;
        advance(s, t);
        if (s.asleep) care(s, Care::wake, t);
        if (level(s, Need::food) < 40) care(s, Care::meal, t);
    }
    CHECK(s.misbehaving);
    CHECK(calling(s));
    const float food = level(s, Need::food);
    if (food < 90) CHECK(care(s, Care::meal, t) == Result::naughty);
    CHECK(care(s, Care::scold, t) == Result::done);
    CHECK(s.discipline == 25);
    CHECK(!s.misbehaving);
}

static void sleep_and_the_light() {
    State s = hatched();
    raise_well(s, t0 + 5 * hour);
    CHECK(care(s, Care::sleep, t0 + 5 * hour) == Result::not_tired || s.asleep);
    // Let it tire itself out.
    State t = s;
    int64_t when = t0 + 5 * hour;
    if (t.asleep) care(t, Care::wake, when);
    while (!t.asleep && when < t0 + 40 * hour) {
        when += 10 * minute;
        advance(t, when);
        if (t.misbehaving) care(t, Care::scold, when);
        if (level(t, Need::food) < 40) care(t, Care::meal, when);
        if (level(t, Need::fun) < 40) care(t, Care::treat, when);
    }
    CHECK(t.asleep && t.light_on);
    CHECK(calling(t));
    const int mistakes = t.mistakes;
    advance(t, when + 20 * minute);  // nobody turned the light off
    CHECK(t.mistakes == mistakes + 1);
    CHECK(care(t, Care::sleep, when + 20 * minute) == Result::done);
    CHECK(!t.light_on && t.asleep);
    CHECK(!calling(t));
}

static void medicine_cures() {
    State s = hatched();
    raise_well(s, t0 + 30 * hour);
    s.need[static_cast<int>(Need::health)] = 10;
    CHECK(sick(s));
    CHECK(care(s, Care::heal, t0 + 30 * hour) == Result::still_sick);
    CHECK(care(s, Care::heal, t0 + 30 * hour) == Result::done);
    CHECK(!sick(s));
    CHECK(care(s, Care::heal, t0 + 30 * hour) == Result::not_sick);
}

static void same_seed_same_pet() {
    State a = hatched(5), b = hatched(5);
    raise_well(a, t0 + 80 * hour);
    raise_well(b, t0 + 80 * hour);
    CHECK(a.form == b.form && a.poops == b.poops && a.mistakes == b.mistakes);
    for (int i = 0; i < need_count; ++i) CHECK(a.need[i] == b.need[i]);
}

static void one_jump_equals_many_small_steps() {
    State a = hatched(), b = hatched();
    advance(a, t0 + 20 * hour);
    for (int64_t t = t0; t <= t0 + 20 * hour; t += 7) advance(b, t);
    for (int i = 0; i < need_count; ++i) CHECK(std::fabs(a.need[i] - b.need[i]) < 1.0f);
    CHECK(a.poops == b.poops);
}

static void petting_is_throttled() {
    State s = hatched();
    CHECK(care(s, Care::pet, t0 + 10) == Result::done);
    CHECK(care(s, Care::pet, t0 + 20) == Result::too_soon);
    CHECK(care(s, Care::pet, t0 + 41) == Result::done);
}

static void loaded_states_are_checked() {
    State s = hatched();
    CHECK(valid(s));
    s.need[0] = 140;
    CHECK(!valid(s));
    s = hatched();
    s.version = 1;
    CHECK(!valid(s));
    s = hatched();
    s.poops = 9;
    CHECK(!valid(s));
}

int main() {
    egg_hatches_as_a_baby();
    grows_through_stages();
    good_care_lives_two_to_three_weeks();
    no_discipline_grows_a_different_adult();
    neglect_kills_and_makes_mistakes();
    poops_appear_and_flush();
    treats_make_it_fat();
    mischief_and_scolding();
    sleep_and_the_light();
    medicine_cures();
    same_seed_same_pet();
    one_jump_equals_many_small_steps();
    petting_is_throttled();
    loaded_states_are_checked();
    std::printf(failures ? "%d check(s) failed\n" : "all pet rule tests passed\n", failures);
    return failures ? 1 : 0;
}
