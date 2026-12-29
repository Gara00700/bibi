#pragma once

#include <cstdint>

namespace home {

// BMI160 samples in +/-2 g mode (16384 counts/g), at 50 samples per second.
class ShakeDetector {
public:
    bool sample(uint32_t now, int16_t x, int16_t y, int16_t z);

private:
    struct Axis {
        int32_t gravity = 0;
        uint32_t first_peak = 0;
        uint32_t last_peak = 0;
        int8_t direction = 0;
    };
    Axis axes[3];
    uint32_t last_sample = 0;
    bool initialized = false;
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
