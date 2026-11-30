#pragma once
// BIBI's virtual pet: a puppy that hatches, grows up through five stages,
// turns into one of several adult forms depending on how it was raised, gets
// hungry, bored, tired, dirty and sick, poops, misbehaves, and dies of old age
// after two to three weeks (or sooner from neglect). Then a new egg starts the
// next generation.
//
// Two grown-up puppies can marry (see family.h): the couple then raises one
// shared puppy that both keychains compute from the same list of care actions.
// It inherits the looks of its parents, and only a shared puppy can become the
// rare Cupid.
//
// Pure logic without LVGL or ESP-IDF, so the desktop simulator and the host
// tests (tools/tama/test_tama.cpp) run exactly the rules of the keychain.
// Randomness comes from a seed in the state, so the same care gives the same
// pet everywhere. Times are Unix seconds.

#include <cstdint>

namespace tama {

enum class Need : uint8_t { food, fun, energy, clean, health };
constexpr int need_count = 5;

enum class Phase : uint8_t { egg, alive, dead };
enum class Stage : uint8_t { baby, child, teen, adult, senior };

// Looks of the puppy. Teens and adults come in variants chosen by the care.
enum class Form : uint8_t {
    baby,
    child,
    teen_good,    // well looked after as a child
    teen_rough,   // many care mistakes as a child
    adult_golden, // the best: few mistakes and well disciplined
    adult_spotty, // few mistakes
    adult_ginger, // average
    adult_choco,  // rough teen that got better
    adult_shaggy, // neglected
    adult_cupid,  // a shared puppy raised almost perfectly
};
constexpr int form_count = 10;
constexpr uint8_t no_parent = 0xFF;

// The numbers are stored in the shared puppy's action list on the server;
// never renumber them.
enum class Care : uint8_t {
    meal = 0,      // food and weight
    treat = 1,     // fun, more weight; too many in a row are refused
    sleep = 2,     // light off: puts a tired puppy to bed, or darkens the room of a sleeping one
    wake = 3,
    heal = 4,      // medicine, only when sick; a bad case needs two doses
    wash = 5,      // bath: clean
    flush = 6,     // removes the poops
    scold = 7,     // discipline when it misbehaves; unfair when it does not
    pet = 8,       // stroking, a little fun
    game_won = 9,  // a mini-game result: fun, burns weight, costs energy
    game_lost = 10,
    hatch = 11,    // egg -> puppy; after death, a new egg of the next generation
    // Shop food: bought with coins (shop.h).
    steak = 12,    // a big meal
    cake = 13,     // a lot of fun and a lot of weight
    ice_cream = 14,
    vitamins = 15, // health, also for a puppy that is not sick yet
    visit = 16,    // played with the partner's puppy
};
constexpr int care_count = 17;

enum class Result : uint8_t {
    done,
    not_hungry,   // food is full / too many treats
    too_tired,    // no energy to play
    not_tired,    // refuses to sleep while full of energy
    not_sick,     // medicine is only for a sick puppy
    still_sick,   // took the medicine, needs another dose
    asleep,       // wake it first
    awake,        // already awake
    nothing,      // no poop to clean / nothing to do
    naughty,      // misbehaving: refuses until scolded
    unfair,       // scolded without a reason
    unavailable,  // wrong phase (egg or dead)
    too_soon,     // petting is counted at most once in a while
};

enum class Death : uint8_t { none, hunger, sadness, dirt, sickness, old_age };

struct State {
    uint16_t version;
    Phase phase;
    Stage stage;
    Form form;
    bool asleep;
    bool light_on;      // the room light while it sleeps
    bool misbehaving;
    uint8_t poops;
    uint8_t generation;
    uint8_t mistakes;        // all care mistakes in this life
    uint8_t stage_mistakes;  // mistakes since the last stage change
    uint8_t flags;           // internal: which alarms already counted a mistake
    Death death;
    float need[need_count];  // 0..100
    float weight;            // kilograms
    float discipline;        // 0..100
    float snacks;            // recent treats, decays by one per hour
    int64_t updated;         // the moment the state describes
    int64_t born;            // hatch time
    int64_t died;
    int64_t lifespan;        // seconds from hatching to old-age death, set when it grows up
    int64_t next_poop;
    int64_t next_mischief;
    int64_t alarm_since[4];  // when food/fun empty, sickness, mischief started calling (0 = quiet)
    int64_t dark_since;      // asleep with the light on since
    int64_t last_pet;
    uint32_t seed;
    uint32_t cares;
    bool shared;             // the couple's puppy
    uint8_t parents[2];      // forms of the parents, no_parent for a puppy of its own
};

constexpr uint16_t state_version = 3;
constexpr float sick_below = 45;    // health under this: sick
constexpr float wants_below = 35;   // a need under this shows a thought bubble
constexpr float low_below = 20;     // a need under this is an alarm
constexpr int max_poops = 4;
constexpr int64_t answer_within_s = 15 * 60;  // an unanswered call becomes a care mistake

State new_egg(int64_t now, uint8_t generation = 1, uint32_t seed = 0);
// The egg of a married couple: shared, with the parents' forms.
State family_egg(int64_t now, uint8_t generation, uint32_t seed, Form mother, Form father);
// Moves time forward to now. Time that goes backwards is ignored.
void advance(State &state, int64_t now);
// Advances to now, then applies the care if the puppy accepts it.
Result care(State &state, Care action, int64_t now);

inline float level(const State &state, Need need) { return state.need[static_cast<int>(need)]; }
bool sick(const State &state);
// The most urgent need below `below`, or false when all are fine.
bool most_wanted(const State &state, Need &need, float below = wants_below);
// Something calls for attention that a need does not show: misbehaving, or
// asleep with the light still on.
bool calling(const State &state);
// Whole days since hatching (day 0 is the first day).
int age_days(const State &state, int64_t now);
// Healthy weight of the current stage, kilograms.
float ideal_weight(const State &state);
bool overweight(const State &state);
// Grown up and young enough to marry.
bool can_marry(const State &state);
// Checks a state loaded from flash; false means start over with a new egg.
bool valid(const State &state);

}  // namespace tama
