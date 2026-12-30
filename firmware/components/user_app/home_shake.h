#pragma once

#include <cstdint>

namespace home {

// BMI160 samples in +/-2 g mode (16384 counts/g), at 50 samples per second.
class ShakeDetector {
public:
    bool sample(uint32_t now, int16_t x, int16_t y, int16_t z);
    int32_t energy() const { return motion_energy; }
    uint32_t streak() const { return reversals ? last_motion - first_motion : 0; }
    unsigned turns() const { return reversals; }

private:
    int32_t gravity[3] = {};
    int32_t previous[3] = {};
    int32_t previous_energy = 0, motion_energy = 0;
    uint32_t first_motion = 0, last_motion = 0, last_turn = 0, last_reversal = 0, last_sample = 0;
    unsigned reversals = 0, strong_turns = 0;
    bool initialized = false, fired = false;
};

struct ShakeScene {
    static constexpr uint32_t spin_ms = 1320;
    static constexpr uint32_t line_ms = 1900;
    static constexpr uint32_t total_ms = spin_ms + 2 * line_ms;

    uint32_t started = 0;
    bool playing = false;
    void start(uint32_t now) { started = now; playing = true; }
    int age(uint32_t now) {
        if (!playing || now - started >= total_ms) {
            playing = false;
            return -1;
        }
        return static_cast<int>(now - started);
    }
};

} // namespace home
