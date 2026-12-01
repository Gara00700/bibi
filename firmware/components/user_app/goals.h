#pragma once
// Achievements, walks and holidays of a keychain. Pure logic.
//
// Achievements give coins once. Walks: the accelerometer counts steps while
// the keychain is carried; every 300 steps the pet enjoys the walk and earns a
// coin, up to 20 a day. Holidays (New Year, Valentine's Day, Halloween) bring a
// gift once a year.

#include <cstdint>

namespace goals {

enum class Goal : uint8_t {
    first_egg, grown_up, golden, cupid, wedding, visitor, perfect_week, collector,
    rare, legend, rich, walker, trainer, gamer,
};
constexpr int goal_count = 14;

struct Progress {
    uint16_t version;
    uint32_t done;          // one bit per Goal
    uint16_t visits, games;
    uint32_t steps_total;
    int32_t steps_day;      // day of steps_today
    uint16_t steps_today;
    uint8_t step_coins_today;
    uint16_t step_rest;     // steps towards the next walk
    int16_t new_year, valentine, halloween;  // last year each holiday was celebrated
    uint8_t birthday;       // the age in days of the last birthday party
};
constexpr uint16_t progress_version = 1;

// What the keychain knows now, for checking the goals.
struct Facts {
    bool hatched, adult, golden, cupid, married, perfect_week, rare, legendary, all_tricks;
    int album_found;
    uint32_t earned;
};

Progress fresh();
bool valid(const Progress &progress);
const char *name(Goal goal);
const char *about(Goal goal);
int reward(Goal goal);
// Marks the goals reached; returns the new ones as a bit mask.
uint32_t check(Progress &progress, const Facts &facts);

constexpr int steps_per_walk = 300;
constexpr int walk_coins_a_day = 20;
// Adds counted steps (day: local days since 1970). Returns how many walks
// they completed; each walk earns a coin while today's limit lasts (coins).
int add_steps(Progress &progress, int steps, int32_t day, int &coins);

enum class Holiday : uint8_t { none, new_year, valentine, halloween };
Holiday holiday(int month, int day);
// True the first time a holiday is celebrated in a year.
bool celebrate(Progress &progress, Holiday holiday, int year);
int holiday_coins(Holiday holiday);

}  // namespace goals
