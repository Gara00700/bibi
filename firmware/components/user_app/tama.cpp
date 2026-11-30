#include "tama.h"

#include <cmath>
#include <initializer_list>

namespace tama {
namespace {

// Change per hour. Without any care a fed, rested puppy gets hungry after
// about 16 hours, falls ill after about a day and dies after a day and a half.
struct Rates { float food, fun, energy, clean; };
constexpr Rates awake_rates = {-6.0f, -5.0f, -5.0f, -3.0f};
constexpr Rates asleep_rates = {-2.5f, -1.0f, 20.0f, -1.5f};
// Health lost per hour for each empty need, and regained when all are cared for.
constexpr float starving = 3, bored = 2, filthy = 2;
constexpr float recovery = 2, recovery_asleep = 3, recovery_needs = 30;
constexpr int64_t step_s = 60;
constexpr int64_t longest_gap_s = 30 * 24 * 3600;
constexpr int64_t pet_every_s = 30;

float &at(State &state, Need need) { return state.need[static_cast<int>(need)]; }

float clamp(float value) { return value < 0 ? 0 : value > 100 ? 100 : value; }

void add(State &state, Need need, float delta) { at(state, need) = clamp(at(state, need) + delta); }

void die(State &state, int64_t when) {
    state.phase = Phase::dead;
    state.asleep = false;
    state.died = when;
    at(state, Need::health) = 0;
    // The emptiest need is what the death screen talks about.
    Need cause = Need::food;
    for (Need need : {Need::fun, Need::clean})
        if (level(state, need) < level(state, cause)) cause = need;
    state.cause = cause;
}

void step(State &state, float hours) {
    const Rates &r = state.asleep ? asleep_rates : awake_rates;
    add(state, Need::food, r.food * hours);
    add(state, Need::fun, r.fun * hours);
    add(state, Need::energy, r.energy * hours);
    add(state, Need::clean, r.clean * hours);
    state.snacks = std::fmax(0.0f, state.snacks - hours);

    float damage = 0;
    if (level(state, Need::food) <= 0) damage += starving;
    if (level(state, Need::fun) <= 0) damage += bored;
    if (level(state, Need::clean) <= 0) damage += filthy;
    const bool cared = level(state, Need::food) >= recovery_needs && level(state, Need::fun) >= recovery_needs &&
                       level(state, Need::clean) >= recovery_needs;
    if (damage > 0) add(state, Need::health, -damage * hours);
    else if (cared) add(state, Need::health, (state.asleep ? recovery_asleep : recovery) * hours);

    // An exhausted puppy falls asleep by itself and wakes up rested.
    if (!state.asleep && level(state, Need::energy) <= 0) state.asleep = true;
    else if (state.asleep && level(state, Need::energy) >= 100) state.asleep = false;
}

}  // namespace

State new_egg(int64_t now) {
    State state = {};
    state.version = state_version;
    state.phase = Phase::egg;
    state.updated = now;
    for (float &value : state.need) value = 100;
    return state;
}

void advance(State &state, int64_t now) {
    if (now <= state.updated) return;
    if (state.phase != Phase::alive) {
        state.updated = now;
        return;
    }
    // A keychain that was off for months does not replay all of it.
    if (now - state.updated > longest_gap_s) state.updated = now - longest_gap_s;
    while (state.updated < now) {
        const int64_t dt = now - state.updated < step_s ? now - state.updated : step_s;
        step(state, dt / 3600.0f);
        state.updated += dt;
        if (level(state, Need::health) <= 0) {
            die(state, state.updated);
            state.updated = now;
            return;
        }
    }
}

Result care(State &state, Care action, int64_t now) {
    advance(state, now);
    if (action == Care::hatch) {
        if (state.phase == Phase::alive) return Result::unavailable;
        if (state.phase == Phase::dead) {
            state = new_egg(now);
            return Result::done;
        }
        const uint32_t cares = state.cares;
        state = new_egg(now);
        state.phase = Phase::alive;
        state.born = now;
        state.cares = cares;
        at(state, Need::food) = 70;
        at(state, Need::fun) = 80;
        at(state, Need::energy) = 90;
        return Result::done;
    }
    if (state.phase != Phase::alive) return Result::unavailable;

    switch (action) {
        case Care::meal:
            if (state.asleep) return Result::asleep;
            if (level(state, Need::food) >= 90) return Result::not_hungry;
            add(state, Need::food, 40);
            add(state, Need::clean, -3);
            break;
        case Care::treat:
            if (state.asleep) return Result::asleep;
            if (state.snacks >= 3 || level(state, Need::food) >= 97) return Result::not_hungry;
            add(state, Need::food, 8);
            add(state, Need::fun, 12);
            state.snacks += 1;
            break;
        case Care::play:
            if (state.asleep) return Result::asleep;
            if (level(state, Need::energy) < 12) return Result::too_tired;
            add(state, Need::fun, 25);
            add(state, Need::energy, -10);
            add(state, Need::food, -4);
            add(state, Need::clean, -4);
            break;
        case Care::wash:
            if (state.asleep) return Result::asleep;
            at(state, Need::clean) = 100;
            add(state, Need::fun, -4);
            break;
        case Care::sleep:
            if (state.asleep) return Result::asleep;
            if (level(state, Need::energy) > 85) return Result::not_tired;
            state.asleep = true;
            break;
        case Care::wake:
            if (!state.asleep) return Result::awake;
            state.asleep = false;
            break;
        case Care::heal:
            if (!sick(state)) return Result::not_sick;
            add(state, Need::health, 35);
            add(state, Need::fun, -5);
            break;
        case Care::pet:
            if (state.asleep) return Result::asleep;
            if (now - state.last_pet < pet_every_s) return Result::too_soon;
            state.last_pet = now;
            add(state, Need::fun, 4);
            break;
        case Care::hatch:
            break;
    }
    ++state.cares;
    return Result::done;
}

bool sick(const State &state) { return state.phase == Phase::alive && level(state, Need::health) < sick_below; }

bool most_wanted(const State &state, Need &need, float below) {
    if (state.phase != Phase::alive) return false;
    if (sick(state)) {
        need = Need::health;
        return true;
    }
    bool found = false;
    float lowest = below;
    for (Need candidate : {Need::food, Need::clean, Need::fun, Need::energy}) {
        // A sleeping puppy is already getting its rest.
        if (candidate == Need::energy && state.asleep) continue;
        if (level(state, candidate) < lowest) {
            lowest = level(state, candidate);
            need = candidate;
            found = true;
        }
    }
    return found;
}

int age_days(const State &state, int64_t now) {
    if (state.phase == Phase::egg || !state.born) return 0;
    const int64_t end = state.phase == Phase::dead ? state.died : now;
    return end > state.born ? static_cast<int>((end - state.born) / 86400) : 0;
}

bool valid(const State &state) {
    if (state.version != state_version) return false;
    if (state.phase != Phase::egg && state.phase != Phase::alive && state.phase != Phase::dead) return false;
    for (float value : state.need)
        if (!(value >= 0 && value <= 100)) return false;
    return state.updated > 0 && std::isfinite(state.snacks);
}

}  // namespace tama
