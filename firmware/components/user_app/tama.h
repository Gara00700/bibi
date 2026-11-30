#pragma once
// BIBI's virtual pet: needs that fall in real time, care that refills them,
// health that suffers from neglect, death and a new egg.
//
// Pure logic without LVGL or ESP-IDF, so the desktop simulator and the host
// tests (tools/tama/test_tama.cpp) run exactly the rules of the keychain.
// Times are Unix seconds.

#include <cstdint>

namespace tama {

enum class Need : uint8_t { food, fun, energy, clean, health };
constexpr int need_count = 5;

enum class Phase : uint8_t { egg, alive, dead };

enum class Care : uint8_t {
    meal,    // food
    treat,   // a little food and fun; too many in a row are refused
    play,    // fun, costs energy
    wash,    // clean
    sleep,   // lights off; energy recovers
    wake,
    heal,    // medicine, only when sick
    pet,     // stroking, a little fun
    hatch,   // egg -> puppy; after death, a new egg
};

enum class Result : uint8_t {
    done,
    not_hungry,   // food is nearly full / too many treats
    too_tired,    // no energy to play
    not_tired,    // refuses to sleep while full of energy
    not_sick,     // medicine is only for a sick puppy
    asleep,       // wake it first
    awake,        // already awake
    unavailable,  // wrong phase (egg or dead)
    too_soon,     // petting is counted at most once in a while
};

struct State {
    uint16_t version;
    Phase phase;
    bool asleep;
    int64_t updated;   // the moment `need` describes
    int64_t born;      // hatch time, 0 while an egg
    int64_t died;
    float need[need_count];  // 0..100
    float snacks;      // recent treats, decays by one per hour
    int64_t last_pet;
    uint32_t cares;    // all accepted care actions, for growing up later
    Need cause;        // what was empty when it died
};

constexpr uint16_t state_version = 1;
constexpr float sick_below = 45;    // health under this: sick
constexpr float wants_below = 35;   // a need under this shows a thought bubble
constexpr float low_below = 20;     // a need under this is an alarm

State new_egg(int64_t now);
// Moves time forward to now. Time that goes backwards is ignored.
void advance(State &state, int64_t now);
// Advances to now, then applies the care if the puppy accepts it.
Result care(State &state, Care action, int64_t now);

inline float level(const State &state, Need need) { return state.need[static_cast<int>(need)]; }
bool sick(const State &state);
// The most urgent need below `below`, or false when all are fine.
bool most_wanted(const State &state, Need &need, float below = wants_below);
// Whole days since hatching (day 0 is the first day).
int age_days(const State &state, int64_t now);
// Checks a state loaded from flash; false means start over with a new egg.
bool valid(const State &state);

}  // namespace tama
