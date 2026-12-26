#include "tama.h"

#include <cmath>
#include <initializer_list>

namespace tama {
namespace {

constexpr int64_t minute = 60, hour = 3600, day = 86400;
constexpr int64_t step_s = 60;
constexpr int64_t longest_gap_s = 30 * day;
constexpr int64_t pet_every_s = 30;

// Ages (since hatching) at which the puppy grows into the next stage.
constexpr int64_t child_at = 1 * hour;
constexpr int64_t teen_at = 24 * hour;
constexpr int64_t adult_at = 72 * hour;
constexpr int64_t senior_for = 4 * day;  // the last days of its life
// Old age: three weeks with perfect care, half a day less per mistake, two weeks at least.
constexpr int64_t longest_life = 21 * day, shortest_life = 14 * day, life_per_mistake = 12 * hour;
// Raised by two keepers: a few days more.
constexpr int64_t family_bonus = 3 * day;

// Change per hour while awake, and energy gained per hour asleep. Babies need
// care often, like the first hour of a real toy.
struct Rates { float food, fun, energy, rest; };
constexpr Rates rates[] = {
    /* baby   */ {-24.0f, -24.0f, -8.0f, 40.0f},
    /* child  */ {-8.0f, -7.0f, -6.0f, 25.0f},
    /* teen   */ {-6.0f, -5.0f, -5.0f, 20.0f},
    /* adult  */ {-5.0f, -4.5f, -4.5f, 20.0f},
    /* senior */ {-5.0f, -4.0f, -6.0f, 16.0f},
};
constexpr float asleep_food = 0.4f, asleep_fun = 0.2f;
constexpr float grime_per_hour = 0.5f, grime_per_poop = 3.0f, poop_mess = 10.0f;
// Health lost per hour for each problem, and regained when all are cared for.
constexpr float starving = 3, bored = 2, filthy = 2, poopy = 1.5f, heavy = 1;
constexpr float recovery = 2, recovery_asleep = 3, recovery_needs = 30;
constexpr float ideal_weights[] = {0.5f, 2.0f, 5.0f, 10.0f, 9.0f};

// Bits of State::flags: which calls already counted a care mistake.
constexpr uint8_t flag_food = 1, flag_fun = 2, flag_sick = 4, flag_dark = 8;

float &at(State &state, Need need) { return state.need[static_cast<int>(need)]; }
float clamp(float value, float low = 0, float high = 100) { return value < low ? low : value > high ? high : value; }
void add(State &state, Need need, float delta) { at(state, need) = clamp(at(state, need) + delta); }

uint32_t next_random(State &state) {
    // xorshift32: small, and the same on every platform.
    uint32_t x = state.seed ? state.seed : 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    state.seed = x;
    return x;
}

int64_t random_between(State &state, int64_t low, int64_t high) {
    return low + static_cast<int64_t>(next_random(state) % static_cast<uint32_t>(high - low + 1));
}

void mistake(State &state) {
    if (state.mistakes < 255) ++state.mistakes;
    if (state.stage_mistakes < 255) ++state.stage_mistakes;
}

void schedule_poop(State &state, int64_t now) {
    state.next_poop = state.stage == Stage::baby ? now + random_between(state, 20 * minute, 40 * minute)
                                                 : now + random_between(state, 2 * hour, 4 * hour);
}

void schedule_mischief(State &state, int64_t now) {
    state.next_mischief = now + random_between(state, 3 * hour, 8 * hour);
}

void change_weight(State &state, float share) {
    const float ideal = ideal_weight(state);
    state.weight = clamp(state.weight + ideal * share, ideal * 0.6f, ideal * 2.0f);
}

void grow(State &state, Stage stage, int64_t now) {
    const float before = ideal_weight(state);
    state.stage = stage;
    state.weight *= ideal_weight(state) / before;
    switch (stage) {
        case Stage::child:
            state.form = Form::child;
            schedule_mischief(state, now);
            break;
        case Stage::teen:
            state.form = state.stage_mistakes <= 2 ? Form::teen_good : Form::teen_rough;
            break;
        case Stage::adult: {
            const int m = state.stage_mistakes;
            if (m <= 1) {
                // Raised almost perfectly: the colours may come out rarer.
                genes::Genes g = genes::unpack(state.genes);
                if (genes::glow_up(g, state.seed)) {
                    state.genes = genes::pack(g);
                    state.glowed = true;
                }
            }
            if (state.shared && m <= 1 && state.discipline >= 60) {
                state.form = Form::adult_cupid;  // only a couple can raise one
            } else if (state.form == Form::teen_good)
                state.form = m <= 1 && state.discipline >= 75 ? Form::adult_golden :
                             m <= 3 ? Form::adult_spotty : Form::adult_ginger;
            else
                state.form = m <= 2 && state.discipline >= 50 ? Form::adult_choco :
                             m <= 4 ? Form::adult_ginger : Form::adult_shaggy;
            const int64_t life = longest_life - state.mistakes * life_per_mistake;
            state.lifespan = (life < shortest_life ? shortest_life : life) + (state.shared ? family_bonus : 0);
            break;
        }
        default:
            break;
    }
    state.stage_mistakes = 0;
}

void die(State &state, int64_t when, Death cause) {
    state.phase = Phase::dead;
    state.asleep = false;
    state.misbehaving = false;
    state.died = when;
    state.death = cause;
    if (cause != Death::old_age) at(state, Need::health) = 0;
}

Death neglect_cause(const State &state) {
    // The emptiest need is what the memorial screen talks about.
    Death cause = Death::sickness;
    float lowest = recovery_needs;
    const struct { Need need; Death death; } candidates[] = {
        {Need::food, Death::hunger}, {Need::fun, Death::sadness}, {Need::clean, Death::dirt}};
    for (const auto &c : candidates)
        if (level(state, c.need) < lowest) {
            lowest = level(state, c.need);
            cause = c.death;
        }
    return cause;
}

// An alarm that turns into a care mistake when nobody answers it in time.
void watch(State &state, int slot, uint8_t flag, bool active, bool settled, int64_t now) {
    if (active) {
        if (!state.alarm_since[slot]) state.alarm_since[slot] = now;
        if (now - state.alarm_since[slot] >= answer_within_s && !(state.flags & flag)) {
            state.flags |= flag;
            mistake(state);
        }
    } else if (settled) {
        state.alarm_since[slot] = 0;
        state.flags &= ~flag;
    }
}

void step(State &state, int64_t now, float hours) {
    Rates r = rates[static_cast<int>(state.stage)];
    switch (state.personality) {
        case Personality::playful: r.fun *= 1.25f; break;
        case Personality::lazy: r.energy *= 0.75f; break;
        case Personality::glutton: r.food *= 1.3f; break;
        case Personality::sleepy: r.energy *= 1.3f; r.rest *= 0.85f; break;
        case Personality::cuddly: r.fun *= 1.1f; break;
    }
    if (state.asleep) {
        add(state, Need::food, r.food * asleep_food * hours);
        add(state, Need::fun, r.fun * asleep_fun * hours);
        add(state, Need::energy, r.rest * hours);
    } else {
        add(state, Need::food, r.food * hours);
        add(state, Need::fun, r.fun * hours);
        add(state, Need::energy, r.energy * hours);
    }
    add(state, Need::clean, -(grime_per_hour + grime_per_poop * state.poops) * hours);
    state.snacks = state.snacks > hours ? state.snacks - hours : 0;
    // Weight slowly settles back towards healthy.
    const float ideal = ideal_weight(state);
    state.weight += (ideal - state.weight) * 0.01f * hours;

    // Poops and mischief come when they are due, but never in its sleep.
    if (now >= state.next_poop) {
        if (state.asleep) state.next_poop = now + 30 * minute;
        else {
            if (state.poops < max_poops) ++state.poops;
            add(state, Need::clean, -poop_mess);
            schedule_poop(state, now);
        }
    }
    if (state.stage != Stage::baby && state.next_mischief && now >= state.next_mischief) {
        if (state.asleep || state.misbehaving) state.next_mischief = now + hour;
        else {
            state.misbehaving = true;
            state.alarm_since[3] = now;
            schedule_mischief(state, now);
        }
    }

    float damage = 0;
    if (level(state, Need::food) <= 0) damage += starving;
    if (level(state, Need::fun) <= 0) damage += bored;
    if (level(state, Need::clean) <= 0) damage += filthy;
    if (state.poops >= 3) damage += poopy;
    if (overweight(state)) damage += heavy;
    const bool cared = level(state, Need::food) >= recovery_needs && level(state, Need::fun) >= recovery_needs &&
                       level(state, Need::clean) >= recovery_needs;
    if (damage > 0) add(state, Need::health, -damage * hours);
    else if (cared) add(state, Need::health, (state.asleep ? recovery_asleep : recovery) * hours);

    // An exhausted puppy falls asleep by itself, with the light still on, and
    // wakes up rested.
    if (!state.asleep && level(state, Need::energy) <= 0) {
        state.asleep = true;
        state.light_on = true;
    } else if (state.asleep && level(state, Need::energy) >= 100) {
        state.asleep = false;
        state.light_on = true;
    }

    // Calls nobody answers become care mistakes.
    watch(state, 0, flag_food, level(state, Need::food) <= 0, level(state, Need::food) > low_below, now);
    watch(state, 1, flag_fun, level(state, Need::fun) <= 0, level(state, Need::fun) > low_below, now);
    watch(state, 2, flag_sick, sick(state), !sick(state), now);
    const bool dark_wanted = state.asleep && state.light_on;
    if (dark_wanted) {
        if (!state.dark_since) state.dark_since = now;
        if (now - state.dark_since >= answer_within_s && !(state.flags & flag_dark)) {
            state.flags |= flag_dark;
            mistake(state);
        }
    } else {
        state.dark_since = 0;
        state.flags &= ~flag_dark;
    }
    if (state.misbehaving && state.alarm_since[3] && now - state.alarm_since[3] >= answer_within_s) {
        // Ignored mischief: it gives up, and the chance to teach it is lost.
        state.misbehaving = false;
        state.alarm_since[3] = 0;
        mistake(state);
    }

    // Growing up.
    const int64_t age = now - state.born;
    if (state.stage == Stage::baby && age >= child_at) grow(state, Stage::child, now);
    else if (state.stage == Stage::child && age >= teen_at) grow(state, Stage::teen, now);
    else if (state.stage == Stage::teen && age >= adult_at) grow(state, Stage::adult, now);
    else if (state.stage == Stage::adult && state.lifespan && age >= state.lifespan - senior_for)
        grow(state, Stage::senior, now);
}

}  // namespace

State new_egg(int64_t now, uint8_t generation, uint32_t seed, genes::Species species) {
    State state = {};
    state.version = state_version;
    state.phase = Phase::egg;
    state.stage = Stage::baby;
    state.form = Form::baby;
    state.light_on = true;
    state.generation = generation ? generation : 1;
    state.updated = now;
    state.seed = seed ? seed : static_cast<uint32_t>(now) ^ 0xB1B1B1B1u;
    for (float &value : state.need) value = 100;
    state.weight = ideal_weights[0];
    state.genes = genes::pack(genes::random(species, state.seed));
    state.gender = next_random(state) % 2 ? Gender::girl : Gender::boy;
    state.personality = static_cast<Personality>(next_random(state) % personality_count);
    return state;
}

State family_egg(int64_t now, uint8_t generation, uint32_t seed, uint32_t mother, uint32_t father) {
    State state = new_egg(now, generation, seed);
    state.shared = true;
    state.chosen = true;
    state.parent_genes[0] = mother;
    state.parent_genes[1] = father;
    if (genes::valid(mother) && genes::valid(father))
        state.genes = genes::pack(genes::inherit(genes::unpack(mother), genes::unpack(father), state.seed));
    return state;
}

void choose_species(State &state, genes::Species species) {
    if (state.phase != Phase::egg || state.shared) return;
    state.genes = genes::pack(genes::random(species, state.seed));
    state.chosen = true;
}

namespace {

// The genes a special egg gives: rare or better, and never worse than the egg
// it replaces. A shared egg takes them from its parents again.
void lucky_genes(State &state, uint32_t seed, bool heart) {
    const genes::Genes before = looks(state);
    uint32_t roll = seed ? seed : state.seed ^ 0x5EEDu;
    const bool family = state.shared && genes::valid(state.parent_genes[0]) && genes::valid(state.parent_genes[1]);
    auto draw = [&] {
        return family ? genes::inherit(genes::unpack(state.parent_genes[0]), genes::unpack(state.parent_genes[1]), roll, 220)
                      : genes::random(before.species, roll, 220);
    };
    genes::Genes g = draw();
    for (int tries = 0; tries < 40 && genes::rarity(g) < genes::Rarity::rare; ++tries) g = draw();
    if (genes::rarity(g) < genes::rarity(before)) g = before;
    if (heart) {
        g.pattern = genes::Pattern::heart;
        if (g.marking == g.base || g.marking >= genes::rainbow) g.marking = g.base == 13 ? 16 : 13;  // pink or cherry
    }
    state.genes = genes::pack(g);
    state.chosen = true;
}

}  // namespace

bool special_egg(State &state, uint32_t seed, bool heart) {
    if (state.phase != Phase::egg || state.shared) return false;
    lucky_genes(state, seed, heart);
    return true;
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
        state.updated += dt;
        step(state, state.updated, dt / 3600.0f);
        if (level(state, Need::health) <= 0) die(state, state.updated, neglect_cause(state));
        else if (state.lifespan && state.updated - state.born >= state.lifespan)
            die(state, state.updated, Death::old_age);
        if (state.phase == Phase::dead) {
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
            // The family goes on: the next egg keeps the parents.
            const State before = state;
            const uint32_t seed = next_random(state);
            if (before.shared)
                state = family_egg(now, static_cast<uint8_t>(before.generation + 1), seed, before.parent_genes[0],
                                   before.parent_genes[1]);
            else  // the same species again until the keeper picks another
                state = new_egg(now, static_cast<uint8_t>(before.generation + 1), seed, looks(before).species);
            return Result::done;
        }
        state.phase = Phase::alive;
        state.born = now;
        at(state, Need::food) = 60;
        at(state, Need::fun) = 70;
        at(state, Need::energy) = 90;
        state.next_poop = now + 25 * minute;
        state.next_mischief = 0;  // babies do not misbehave yet
        ++state.cares;
        return Result::done;
    }
    if (action == Care::rare_egg || action == Care::heart_egg) {
        // Both keychains replay this from the same state, so the seed is the pet's own.
        if (state.phase != Phase::egg) return Result::unavailable;
        lucky_genes(state, next_random(state), action == Care::heart_egg);
        return Result::done;
    }
    if (state.phase != Phase::alive) return Result::unavailable;

    switch (action) {
        case Care::meal:
        case Care::treat:
            if (state.asleep) return Result::asleep;
            if (state.misbehaving) return Result::naughty;
            if (action == Care::meal) {
                if (level(state, Need::food) >= 90) return Result::not_hungry;
                add(state, Need::food, state.stage == Stage::baby ? 50 : 35);
                change_weight(state, 0.04f);
                // Breakfast comes out again within an hour or so.
                if (state.next_poop - now > 75 * minute) state.next_poop = now + random_between(state, 40 * minute, 75 * minute);
            } else {
                const float most = state.personality == Personality::glutton ? 5 : 3;
                if (state.snacks >= most || level(state, Need::food) >= 97) return Result::not_hungry;
                add(state, Need::food, 5);
                add(state, Need::fun, 12);
                change_weight(state, 0.08f);
                state.snacks += 1;
            }
            break;
        case Care::steak:
            if (state.asleep) return Result::asleep;
            if (state.misbehaving) return Result::naughty;
            if (level(state, Need::food) >= 95) return Result::not_hungry;
            add(state, Need::food, state.stage == Stage::baby ? 100 : 70);
            add(state, Need::fun, 5);
            change_weight(state, 0.06f);
            if (state.next_poop - now > 75 * minute) state.next_poop = now + random_between(state, 40 * minute, 75 * minute);
            break;
        case Care::cake:
        case Care::ice_cream:
            if (state.asleep) return Result::asleep;
            if (state.misbehaving) return Result::naughty;
            if (state.snacks >= 4 || level(state, Need::food) >= 97) return Result::not_hungry;
            add(state, Need::food, action == Care::cake ? 15 : 5);
            add(state, Need::fun, action == Care::cake ? 35 : 20);
            change_weight(state, action == Care::cake ? 0.12f : 0.05f);
            state.snacks += 1;
            break;
        case Care::vitamins:
            if (level(state, Need::health) >= 95) return Result::not_sick;
            add(state, Need::health, 25);
            break;
        case Care::walk:
            add(state, Need::fun, 6);
            add(state, Need::energy, -3);
            change_weight(state, -0.02f);
            break;
        case Care::train_sit:
        case Care::train_paw:
        case Care::train_spin:
        case Care::train_voice: {
            if (state.asleep) return Result::asleep;
            if (state.misbehaving) return Result::naughty;
            if (level(state, Need::energy) < 12) return Result::too_tired;
            uint8_t &lessons = state.tricks[static_cast<int>(action) - static_cast<int>(Care::train_sit)];
            if (lessons < lessons_per_trick) ++lessons;
            add(state, Need::fun, 8);
            add(state, Need::energy, -6);
            state.discipline = clamp(state.discipline + 5);
            break;
        }
        case Care::visit:
            if (state.asleep) return Result::asleep;
            add(state, Need::fun, 15);
            add(state, Need::energy, -4);
            break;
        case Care::game_won:
        case Care::game_lost:
            if (state.asleep) return Result::asleep;
            if (state.misbehaving) return Result::naughty;
            if (level(state, Need::energy) < 12) return Result::too_tired;
            add(state, Need::fun, (action == Care::game_won ? 22 : 8) * (state.personality == Personality::playful ? 1.3f : 1));
            if (state.personality == Personality::lazy) add(state, Need::energy, -4);
            add(state, Need::energy, -8);
            add(state, Need::food, -3);
            change_weight(state, -0.03f);
            break;
        case Care::sleep:
            if (state.asleep) {
                if (!state.light_on) return Result::asleep;
                state.light_on = false;
                break;
            }
            if (level(state, Need::energy) > 85) return Result::not_tired;
            state.asleep = true;
            state.light_on = false;
            break;
        case Care::wake:
            if (!state.asleep) return Result::awake;
            state.asleep = false;
            state.light_on = true;
            if (level(state, Need::energy) < 30) add(state, Need::fun, -5);  // grumpy
            break;
        case Care::heal: {
            if (!sick(state)) return Result::not_sick;
            add(state, Need::health, 30);
            add(state, Need::fun, -5);
            ++state.cares;
            return sick(state) ? Result::still_sick : Result::done;
        }
        case Care::wash:
            if (state.asleep) return Result::asleep;
            at(state, Need::clean) = 100;
            add(state, Need::fun, -4);
            break;
        case Care::flush:
            if (!state.poops) return Result::nothing;
            state.poops = 0;
            add(state, Need::clean, 5);
            break;
        case Care::scold:
            if (state.asleep) return Result::asleep;
            if (!state.misbehaving) {
                add(state, Need::fun, -15);
                return Result::unfair;
            }
            state.misbehaving = false;
            state.alarm_since[3] = 0;
            state.discipline = clamp(state.discipline + 25);
            add(state, Need::fun, -5);
            break;
        case Care::pet:
            if (state.asleep) return Result::asleep;
            if (now - state.last_pet < pet_every_s) return Result::too_soon;
            state.last_pet = now;
            add(state, Need::fun, state.personality == Personality::cuddly ? 8 : 4);
            break;
        case Care::hatch:
        case Care::rare_egg:
        case Care::heart_egg:
            break;  // handled above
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

bool calling(const State &state) {
    return state.phase == Phase::alive && (state.misbehaving || (state.asleep && state.light_on));
}

int age_days(const State &state, int64_t now) {
    if (state.phase == Phase::egg || !state.born) return 0;
    const int64_t end = state.phase == Phase::dead ? state.died : now;
    return end > state.born ? static_cast<int>((end - state.born) / day) : 0;
}

float ideal_weight(const State &state) { return ideal_weights[static_cast<int>(state.stage)]; }

bool overweight(const State &state) { return state.weight > ideal_weight(state) * 1.35f; }

bool can_marry(const State &state) {
    return state.phase == Phase::alive && state.stage == Stage::adult && !state.shared;
}

bool valid(const State &state) {
    if (state.version != state_version) return false;
    if (static_cast<int>(state.phase) > 2 || static_cast<int>(state.stage) > 4 ||
        static_cast<int>(state.form) >= form_count || static_cast<int>(state.death) > 5)
        return false;
    if (!genes::valid(state.genes) || static_cast<int>(state.personality) >= personality_count ||
        static_cast<int>(state.gender) > 1)
        return false;
    for (float value : state.need)
        if (!(value >= 0 && value <= 100)) return false;
    return state.updated > 0 && std::isfinite(state.snacks) && state.weight > 0 && state.weight < 100 &&
           state.discipline >= 0 && state.discipline <= 100 && state.poops <= max_poops;
}

}  // namespace tama
