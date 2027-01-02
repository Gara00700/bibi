#pragma once

#include <cstdint>

// USB-armed discharge test. The caller already samples the battery once a
// second; persist only major transitions and one checkpoint every five minutes.
class BatteryTrial {
public:
    enum class Stage : uint8_t { idle, charging, ready, measuring, complete, interrupted };
    struct Result {
        uint32_t version = 1;
        uint32_t elapsed_ms = 0, awake_ms = 0;
        uint16_t start_mv = 0, last_mv = 0;
        uint8_t last_percent = 0;
        Stage stage = Stage::idle;
    };

    const Result &result() const { return data; }

    void arm() {
        *this = {};
        data.stage = Stage::charging;
    }

    bool restore(const Result &saved) {
        if (saved.version != Result{}.version || saved.stage > Stage::interrupted) return false;
        data = saved;
        if (data.stage != Stage::measuring) return false;
        // The monotonic counter starts over after a reboot.
        data.stage = Stage::interrupted;
        return true;
    }

    bool sample(uint32_t now, bool usb, bool full, int mv, int percent, bool awake) {
        bool just_started = false;
        switch (data.stage) {
            case Stage::charging:
                if (usb && full) {
                    data.stage = Stage::ready;
                    data.start_mv = static_cast<uint16_t>(mv);
                    return true;
                }
                return false;
            case Stage::ready:
                if (usb) {
                    usb_missing = false;
                    return false;
                }
                if (!usb_missing) {
                    usb_missing = true;
                    started_at = now;
                }
                if (now - started_at < 3000) return false;
                data.stage = Stage::measuring;
                previous_sample = now;
                previous_awake = awake;
                just_started = true;
                break;
            case Stage::measuring:
                if (usb) {
                    data.stage = Stage::interrupted;
                    return true;
                }
                if (previous_awake) data.awake_ms += now - previous_sample;
                previous_awake = awake;
                previous_sample = now;
                break;
            default:
                return false;
        }

        data.elapsed_ms = now - started_at;
        data.last_mv = static_cast<uint16_t>(mv);
        data.last_percent = static_cast<uint8_t>(percent);
        if (percent > 5) low = false;
        else if (!low) {
            low = true;
            low_since = now;
        } else if (now - low_since >= 25000) {
            data.stage = Stage::complete;
            return true;
        }

        if (!just_started && now - saved_at < 5 * 60 * 1000) return false;
        saved_at = now;
        return true;
    }

    static const char *name(Stage stage) {
        switch (stage) {
            case Stage::idle: return "idle";
            case Stage::charging: return "waiting_for_full";
            case Stage::ready: return "ready_to_unplug";
            case Stage::measuring: return "measuring";
            case Stage::complete: return "complete";
            case Stage::interrupted: return "interrupted";
        }
        return "?";
    }

private:
    Result data;
    uint32_t started_at = 0, previous_sample = 0, saved_at = 0, low_since = 0;
    bool previous_awake = false, usb_missing = false, low = false;
};
