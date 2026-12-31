// BIBI's screens and keys: the flat of Sofa and Igor on the home screen
// (home_view.cpp), the photos, «Вместе» (heart, drawing, mood, «скучаю»),
// «Рядом», the settings, Wi-Fi setup, pairing, power and over-the-air updates.
#include <atomic>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <initializer_list>
#include <sys/time.h>

#include "battery_trial.h"
#include "bibi_ota.h"
#include "bmi160_motion.h"
#include "bibi_server.h"
#include "bibi_wifi.h"
#include "couple_link.h"
#include "driver/gpio.h"
#include "driver/usb_serial_jtag.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "haptics.h"
#include "speaker.h"
#include "home_gift.h"
#include "home_life.h"
#include "home_shop.h"
#include "home_view.h"
#include "i2c_bsp.h"
#include "lcd_touch_bsp.h"
#include "lvgl.h"
#include "lvgl_port_bsp.h"
#include "near.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "photo_reactions.h"
#include "photo_sync.h"
#include "power_fx.h"
#include "together.h"
#include "ui.h"
#include "update_fx.h"
#include "user_app.h"
#include "user_config.h"

I2cMasterBus i2c_dev(ESP32_SCL_NUM,ESP32_SDA_NUM,0);
LcdTouchPanel touch_dev(i2c_dev,TOUCH_ADDR);

LcdTouchPanel Custom_GetLcdTouchPanel(void) {
	return touch_dev;
}

static constexpr uint32_t idle_timeout_ms = 20000;
static constexpr uint32_t sleep_fade_ms = 2500;
static constexpr uint32_t sleep_start_ms = idle_timeout_ms - sleep_fade_ms;
static constexpr uint32_t battery_interval_ms = 10000;
static adc_oneshot_unit_handle_t battery_adc;
static adc_cali_handle_t battery_cali;
static uint32_t last_activity;
static uint32_t last_battery_read;
static bool tracking_touch;
static bool screen_asleep;
// Manual sleep is latched separately from idle dimming.
// PWR is polled via GPIO, so it remains available with touch disabled.
static bool manual_sleep;

static void set_manual_sleep(bool locked) {
    if (manual_sleep == locked) return;
    manual_sleep = locked;
    lv_indev_enable(nullptr, !locked);
    ESP_LOGI("BIBI", "Manual sleep %s", locked ? "on" : "off");
}

static uint8_t screen_brightness = 255;
static bool waking_up;
static uint32_t wake_started;
static uint8_t wake_brightness;
static int battery_shown = -1;
static bool gesture_used;
static uint32_t last_wave;
static uint32_t handled_event;
// Whose keychain this is: 0 Sofa, 1 Igor. Commands go to this hero.
static int8_t me_hero = -1;

static int me() {
    if (me_hero < 0) me_hero = gift_state() == GiftState::normal ? 1 : 0;  // the gift is Sofa's
    return me_hero;
}
static lv_timer_t *couple_notice_timer;

static void start_awake_cycle(uint32_t) {}  // the old pet's idle moments; nothing now
static uint8_t awake_brightness() { return 205; }

static esp_pm_lock_handle_t screen_clock;
static bool screen_clock_held;
static void screen_clock_awake(bool awake) {
    if (!screen_clock || awake == screen_clock_held) return;
    const auto result = awake ? esp_pm_lock_acquire(screen_clock) : esp_pm_lock_release(screen_clock);
    if (result == ESP_OK) screen_clock_held = awake;
    else ESP_LOGW("BIBI_POWER", "CPU frequency lock: %s", esp_err_to_name(result));
}

static void configure_power_saving() {
    // Keep the CPU at the normal speed while drawing or handling touch.
    // Wi-Fi and BLE remain connected while the display is off.
    const esp_pm_config_t config = {240, 80, false};
    if (esp_pm_configure(&config) == ESP_OK &&
        esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "bibi_screen", &screen_clock) == ESP_OK) {
        screen_clock_awake(true);
        ESP_LOGI("BIBI_POWER", "CPU scaling configured: 80–240 MHz");
    }
}

static void init_storage() {
    esp_err_t init = nvs_flash_init();
    if (init == ESP_ERR_NVS_NO_FREE_PAGES || init == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        init = nvs_flash_init();
    }
    if (init != ESP_OK) ESP_LOGE("BIBI", "NVS: %s", esp_err_to_name(init));
}

// Small settings of the app live in their own namespace. The old pet kept its
// things under "tama": they are moved or dropped once.
static void save_blob(const char *key, const void *data, size_t size) {
    nvs_handle_t handle;
    if (nvs_open("bibi_home", NVS_READWRITE, &handle) != ESP_OK) return;
    if (nvs_set_blob(handle, key, data, size) == ESP_OK) nvs_commit(handle);
    nvs_close(handle);
}

static bool load_blob(const char *key, void *data, size_t size) {
    nvs_handle_t handle;
    if (nvs_open("bibi_home", NVS_READONLY, &handle) != ESP_OK) return false;
    size_t stored = size;
    const bool ok = nvs_get_blob(handle, key, data, &stored) == ESP_OK && stored == size;
    nvs_close(handle);
    return ok;
}

static void forget_old_pet() {
    nvs_handle_t old;
    if (nvs_open("tama", NVS_READWRITE, &old) != ESP_OK) return;
    for (const char *key : {"nearoff", "pillow"}) {
        uint8_t value = 0;
        size_t size = sizeof(value);
        if (nvs_get_blob(old, key, &value, &size) == ESP_OK && size == sizeof(value)) save_blob(key, &value, sizeof(value));
    }
    nvs_erase_all(old);
    nvs_commit(old);
    nvs_close(old);
    ESP_LOGI("BIBI", "The old pet's saved data is removed");
}

// A short message in the notice pill.
static void say(const char *text) {
    if (!couple_notice_timer) return;
    ui::show_notice(text, nullptr, false);
    lv_timer_set_period(couple_notice_timer, 2200);
    lv_timer_reset(couple_notice_timer);
    lv_timer_resume(couple_notice_timer);
}

// Resting voltage of a single LiPo cell against remaining charge. A LiPo stays
// near 3.7-3.9 V for most of its capacity, so a straight 3.2-4.2 V line showed
// about 60 % when the cell was half empty and dropped quickly at the end.
static int lipo_percent(int millivolts) {
    static constexpr int16_t curve[][2] = {
        {3300, 0}, {3610, 5}, {3690, 10}, {3710, 15}, {3730, 20}, {3750, 25},
        {3770, 30}, {3790, 35}, {3800, 40}, {3820, 45}, {3840, 50}, {3850, 55},
        {3870, 60}, {3910, 65}, {3950, 70}, {3980, 75}, {4020, 80}, {4080, 85},
        {4110, 90}, {4150, 95}, {4200, 100},
    };
    if (millivolts <= curve[0][0]) return 0;
    for (size_t i = 1; i < sizeof(curve) / sizeof(curve[0]); ++i) {
        if (millivolts <= curve[i][0]) {
            const int v0 = curve[i - 1][0], p0 = curve[i - 1][1];
            const int v1 = curve[i][0], p1 = curve[i][1];
            return p0 + (millivolts - v0) * (p1 - p0) / (v1 - v0);
        }
    }
    return 100;
}

// The cell voltage in millivolts, -1 when the ADC fails.
static int battery_millivolts() {
    int total_mv = 0;
    for (int i = 0; i < 8; ++i) {
        int raw = 0;
        int millivolts = 0;
        if (adc_oneshot_read(battery_adc, ADC_CHANNEL_3, &raw) != ESP_OK ||
            adc_cali_raw_to_voltage(battery_cali, raw, &millivolts) != ESP_OK) return -1;
        total_mv += millivolts;
    }
    // The ADC sees half of the cell voltage through the board divider.
    return (total_mv / 8) * 2;
}

static int battery_percent() {
    const int millivolts = battery_millivolts();
    return millivolts < 0 ? -1 : lipo_percent(millivolts);
}

static void update_battery(uint32_t now) {
    last_battery_read = now;
    const int percent = battery_percent();
    if (percent >= 0 && (battery_shown < 0 || percent - battery_shown >= 2 || battery_shown - percent >= 2)) {
        battery_shown = percent;
        ui::set_battery(percent);
    }
}

static uint32_t brightness_changed_at;  // the screen's draw moves the cell voltage

static void set_brightness(uint8_t brightness) {
    if (manual_sleep && brightness) return;
    if (brightness == screen_brightness) return;
    if (brightness) screen_clock_awake(true);
    if (!Lcd_SetBacklight(brightness)) return;
    brightness_changed_at = lv_tick_get();
    screen_brightness = brightness;
    if (!brightness) screen_clock_awake(false);
}

// Smoothstep with a fixed-point range of 0–1000.
static int smooth_progress(uint32_t elapsed, uint32_t duration) {
    if (elapsed >= duration) return 1000;
    const int progress = static_cast<int>(elapsed * 1000 / duration);
    return progress * progress * (3000 - 2 * progress) / 1000000;
}

static int blend(int from, int to, int progress) {
    return from + (to - from) * progress / 1000;
}


static lv_obj_t *&settings_panel = ui::settings_panel;
static lv_obj_t *&pairing_panel = ui::pairing_panel;
static lv_obj_t *&pairing_qr = ui::pairing_qr;
static lv_obj_t *&pairing_title = ui::pairing_title;
static lv_obj_t *&pairing_instruction = ui::pairing_instruction;
static lv_obj_t *&pairing_code_label = ui::pairing_code_label;
static lv_obj_t *&pairing_hint = ui::pairing_hint;
static lv_obj_t *&pairing_qr_card = ui::pairing_qr_card;
static lv_obj_t *&reset_panel = ui::reset_panel;
static lv_obj_t *&reset_hint = ui::reset_hint;
static lv_obj_t *&wifi_setup_panel = ui::wifi_panel;
static lv_obj_t *&wifi_setup_label = ui::wifi_label;
static lv_obj_t *&wifi_setup_qr = ui::wifi_qr;
static lv_obj_t *&wifi_setup_qr_card = ui::wifi_qr_card;
static lv_obj_t *&wifi_setup_title = ui::wifi_title;
static lv_obj_t *&wifi_setup_instruction = ui::wifi_instruction;
static lv_obj_t *&wifi_setup_hint = ui::wifi_hint;
static lv_obj_t *&wifi_setup_footer = ui::wifi_footer;
static lv_obj_t *&couple_notice = ui::notice;
static lv_obj_t *&update_panel = ui::update_panel;
static bool settings_open;
static bool reset_open;
static char shown_pairing_code[9];
static bool pairing_open;
// D24168 permits local use only. Network features still require real activation.
static bool local_home;
static bool guided_setup;
static bool activation_required() {
    return photo_pairing_locked() && (!local_home || photo_pairing_reset_pending());
}
static bool pairing_unlocking;
static uint32_t pairing_wait_started;
static bool pairing_wait_notified;
static bool wifi_setup_open;
static bool wifi_startup_wait;
static uint32_t wifi_startup_time;
static char wifi_setup_password[9];
static bool wifi_qr_is_url;
static bool wifi_qr_visible;
static bool update_open;
static bool update_asked;  // «Обновление» tapped: say what the check found
static std::atomic_bool ui_resting{false};
static constexpr gpio_num_t settings_key = GPIO_NUM_17; // PWR sense; GPIO18 holds power.

bool bibi_ui_resting() { return ui_resting.load(); }

// Anything that covers the flat.
static bool covered() {
    return photo_sync_is_open() || settings_open || pairing_open || wifi_setup_open || wifi_startup_wait ||
           update_open || reset_open || together_open_now() || pairing_unlocking;
}

// ------------------------------------------------------------------ power
// The board tells nothing about the charger, so charging shows in the cell
// voltage: plugging in lifts it by 100 mV or more within a second or two, and
// it stays up; unplugging drops it the same way. A step right after the screen
// changed brightness is ignored, and a step must last 4 s to count. A keychain
// on a computer's USB port is also seen through the USB serial link.
constexpr int charge_step_mv = 70;    // a jump within 3 s that starts a check
constexpr int charge_hold_mv = 50;    // still this far after 4 s: confirmed
constexpr int charge_full_mv = 4180;
constexpr uint32_t charge_full_confirm_ms = 20000;
static bool charging;
static int mv_history[4], mv_samples;
static int step_dir, step_base;
static uint32_t step_at;
static bool low_warned, critical_warned, full_confirmed, pending_full;
static uint32_t full_since;
static int pending_low = -1;
static BatteryTrial battery_trial;
static std::atomic_uint battery_command{0};

void bibi_battery_test_request(bool start) {
    battery_command.fetch_or(start ? 2u : 1u);
}

static void report_battery_test(bool usb, int mv, int percent) {
    const auto &result = battery_trial.result();
    ESP_LOGI("BIBI_BATTERY", "test=%s elapsed_s=%u awake_s=%u start_mv=%u last_mv=%u last_percent=%u usb=%d mv=%d percent=%d",
             BatteryTrial::name(result.stage), static_cast<unsigned>(result.elapsed_ms / 1000),
             static_cast<unsigned>(result.awake_ms / 1000), result.start_mv, result.last_mv,
             result.last_percent, usb, mv, percent);
}

static void save_battery_test() {
    const auto &result = battery_trial.result();
    save_blob("battery_test", &result, sizeof(result));
}

static bool fx_allowed() {
    return !home_view_prologue_active() && !covered();
}

static void wake_for(uint32_t now) {
    last_activity = now;
    if (screen_asleep) {
        screen_asleep = false;
        waking_up = true;
        wake_started = now;
        wake_brightness = 0;
    }
}

static void set_charging(bool on, int percent) {
    if (on == charging) return;
    charging = on;
    ESP_LOGI("BIBI_POWER", "Charging %s at %d%%", on ? "started" : "stopped", percent);
    const uint32_t now = lv_tick_get();
    full_since = 0;
    full_confirmed = pending_full = false;
    if (on) {
        low_warned = critical_warned = false;
        pending_low = -1;
        if (manual_sleep || home_view_prologue_active()) return;
        if (fx_allowed()) {
            wake_for(now);
            power_fx_plugged(percent, me());
            haptics_pulse();
        } else {
            say("Заряжаемся!");
        }
    } else if (!screen_asleep && fx_allowed()) {
        power_fx_unplugged(percent);
    }
}

static void near_ui_tick();

static void power_tick(lv_timer_t *) {
    near_ui_tick();
    const uint32_t now = lv_tick_get();
    const int mv = battery_millivolts();
    if (mv < 0) {
        full_since = 0;
        return;
    }
    for (int i = 0; i < 3; ++i) mv_history[i] = mv_history[i + 1];
    mv_history[3] = mv;
    if (mv_samples < 4) ++mv_samples;
    const int oldest = mv_history[0];
    const bool usb = usb_serial_jtag_is_connected();
    const bool quiet = now - brightness_changed_at > 3000;
    if (!step_dir && quiet && mv_samples >= 4) {
        if (!charging && mv - oldest >= charge_step_mv) step_dir = 1;
        else if (charging && !usb && oldest - mv >= charge_step_mv) step_dir = -1;
        if (step_dir) {
            step_base = oldest;
            step_at = now;
        }
    }
    const int percent = lipo_percent(mv);
    if (step_dir && now - step_at >= 4000) {
        if (step_dir > 0 && mv - step_base >= charge_hold_mv) set_charging(true, percent);
        if (step_dir < 0 && step_base - mv >= charge_hold_mv) set_charging(false, percent);
        step_dir = 0;
    }
    if (usb && !charging) set_charging(true, percent);
    if (charging && !full_confirmed) {
        if (mv < charge_full_mv) full_since = 0;
        else if (!full_since) full_since = now;
        else if (now - full_since >= charge_full_confirm_ms) {
            full_confirmed = true;
            pending_full = true;
            ESP_LOGI("BIBI_POWER", "Full charge confirmed at %d mV", mv);
        }
    }
    const unsigned battery_request = battery_command.exchange(0);
    if ((battery_request & 2u) && usb) {
        battery_trial.arm();
        save_battery_test();
    }
    const auto old_stage = battery_trial.result().stage;
    if (battery_trial.sample(now, usb, full_confirmed, mv, percent, !screen_asleep))
        save_battery_test();
    if (battery_request || old_stage != battery_trial.result().stage)
        report_battery_test(usb, mv, percent);

    if (pending_full && !manual_sleep && fx_allowed() && !power_fx_showing()) {
        pending_full = false;
        wake_for(now);
        power_fx_full();
    }
    if (!charging) {
        // A warning at 15 % and again at 5 %, shown when the screen is on.
        if (percent >= 25) low_warned = critical_warned = false;
        if (percent <= 15 && !low_warned) {
            low_warned = true;
            pending_low = percent;
        }
        if (percent <= 5 && !critical_warned) {
            critical_warned = low_warned = true;
            pending_low = percent;
        }
    }
    if (pending_low >= 0 && !screen_asleep && fx_allowed() && !power_fx_showing()) {
        power_fx_low(pending_low);
        pending_low = -1;
    }
    power_fx_home(charging && !full_confirmed, battery_shown, !screen_asleep && fx_allowed() && !power_fx_showing());
}


// Brightness: fade out after a quiet while, wake up softly. The flat draws only
// while it is visible.
static void screen_tick(lv_timer_t *) {
    if (home_view_prologue_active()) {
        // No fading out in the middle of the gift.
        last_activity = lv_tick_get();
        if (screen_asleep && !home_view_star_waiting()) screen_asleep = false;
    }
    home_view_set_visible(!screen_asleep && !covered());
    ui_resting = screen_asleep && !covered();
    const uint32_t now = lv_tick_get();
    const bool listen = !screen_asleep && !covered() && !power_fx_showing() && home_view_can_shake();
    bmi160_motion_enable(listen);
    if (listen && bmi160_motion_in_progress()) last_activity = now;
    if (bmi160_motion_take_shake() && listen) {
        ESP_LOGI("BMI160", "Sustained shake triggered the apartment scene");
        last_activity = now;
        home_view_shake(now);
    }
    if (covered()) return;
    if (screen_asleep) return;
    constexpr uint32_t home_sleep_ms = 12000;
    constexpr uint32_t home_fade_ms = 1200;
    constexpr uint32_t home_dim_at = home_sleep_ms - home_fade_ms;
    const bool menu_open = home_view_commands_open() || home_view_shop_open();
    const uint32_t sleep_at = menu_open ? idle_timeout_ms : home_sleep_ms;
    const uint32_t dim_at = menu_open ? sleep_start_ms : home_dim_at;
    const uint32_t fade_ms = menu_open ? sleep_fade_ms : home_fade_ms;
    const uint32_t idle_ms = tracking_touch || power_fx_showing() ? 0 : now - last_activity;
    if (idle_ms >= sleep_at) {
        set_brightness(0);
        screen_asleep = screen_brightness == 0;
        return;
    }
    if (now - last_battery_read >= battery_interval_ms) update_battery(now);
    if (idle_ms >= dim_at) {
        const int fade = smooth_progress(idle_ms - dim_at, fade_ms);
        set_brightness(1 + (awake_brightness() - 1) * (1000 - fade) / 1000);
    } else if (waking_up) {
        const int progress = smooth_progress(now - wake_started, 320);
        set_brightness(blend(wake_brightness, awake_brightness(), progress));
        waking_up = progress < 1000;
    } else {
        set_brightness(awake_brightness());
    }
}

static void open_together();
static void wake_now(uint32_t now);

// A moment on screen: a sound and a rhythm of the motor.
static void feel(Feel f) {
    struct Way { Cue sound; unsigned short rhythm[6]; int steps; };
    static const Way ways[] = {
        {Cue::kiss, {40, 70, 40}, 3},            // kiss
        {Cue::hug, {380}, 1},                     // hug: one long soft buzz
        {Cue::laugh, {40, 60, 40, 60, 40}, 5},    // laugh
        {Cue::tune, {60, 120, 60}, 3},            // tune
        {Cue::surprise, {90}, 1},                 // surprise
        {Cue::knock, {50, 110, 50}, 3},           // knock
        {Cue::light, {30}, 1},                    // light
        {Cue::sparkle, {30, 60, 30}, 3},          // sparkle
        {Cue::hello, {60, 80, 60}, 3},            // hello
        {Cue::heartbeat, {70, 120, 90}, 3},       // heartbeat
        {Cue::tap, {0}, 0},                       // tap: a sound only
    };
    const Way &way = ways[static_cast<int>(f)];
    if (manual_sleep) return;
    speaker_play(way.sound);
    if (way.steps) haptics_pattern(way.rhythm, way.steps);
}

static void bibi_touch(lv_event_t *event) {
    if (update_open) {
        if (lv_event_get_code(event) == LV_EVENT_PRESSED) {
            screen_asleep = false;
            set_brightness(255);
            update_fx_active(true);
        }
        return;
    }
    if (home_view_prologue_active()) {
        last_activity = lv_tick_get();
        if (screen_asleep) wake_now(last_activity);
        home_view_touch(event);
        return;
    }
    if (pairing_open || wifi_setup_open || wifi_startup_wait || activation_required()) return;
    const auto code = lv_event_get_code(event);
    if (code == LV_EVENT_GESTURE_DOWN) {
        // Swipe down opens «Вместе»: heart, drawing, mood, «скучаю».
        if (!screen_asleep) {
            gesture_used = true;
            open_together();
        }
        return;
    }
    if (code == LV_EVENT_GESTURE_UP) {
        // Swipe up opens the shop over the flat.
        if (!screen_asleep && home_view_visible()) {
            gesture_used = true;
            last_activity = lv_tick_get();
            home_view_open_shop();
        }
        return;
    }
    if (code == LV_EVENT_GESTURE_LEFT || code == LV_EVENT_GESTURE_RIGHT) {
        if (!screen_asleep) {
            gesture_used = true;
            last_activity = lv_tick_get();
            home_view_touch(event);
        }
        return;
    }
    if (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING &&
        code != LV_EVENT_RELEASED && code != LV_EVENT_PRESS_LOST) return;
    const uint32_t now = lv_tick_get();
    if (code == LV_EVENT_PRESSED) gesture_used = false;
    last_activity = now;
    tracking_touch = code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING;
    const bool waking = screen_asleep || screen_brightness < awake_brightness() || waking_up;
    if (waking && !waking_up) {
        waking_up = true;
        wake_started = last_activity;
        wake_brightness = screen_brightness;
    }
    if (screen_asleep) {
        screen_asleep = false;
        update_battery(last_activity);
        home_view_wake();
        return;  // the touch that wakes the screen does nothing else
    }
    if (!gesture_used) home_view_touch(event);
}

static void log_memory(lv_timer_t *) {
    const uint32_t internal = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    ESP_LOGI("BIBI", "Free heap: internal=%zu bytes, PSRAM=%zu bytes",
             heap_caps_get_free_size(internal), heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}


// ---------------------------------------------------------- together

static void call_attention(const char *text) {
    if (manual_sleep) return;
    const uint32_t now = lv_tick_get();
    last_activity = now;
    if (screen_asleep) {
        screen_asleep = false;
        waking_up = true;
        wake_started = now;
        wake_brightness = 0;
        home_view_wake();
    }
    feel(Feel::hello);
    say(text);
}

// «Думаю о тебе» to the partner, at most every two minutes.
static void send_wave(bool loud) {
    const uint32_t now = lv_tick_get();
    if (last_wave && now - last_wave < 120000) {
        if (loud) say("Скучаю уже летит. Чуть позже");
        return;
    }
    if (couple_link_request(CoupleRequest::wave, 0)) last_wave = now;
}

static lv_timer_t *heartbeat_timer;

static void heartbeat(bool on) {
    if (!heartbeat_timer) {
        // Two quick pulses a second, like a heartbeat.
        heartbeat_timer = lv_timer_create([](lv_timer_t *) {
            // Lub-dub on the motor, once a second while both hold.
            static const unsigned short beat[] = {130, 120, 130};
            haptics_pattern(beat, 3);
        }, 1000, nullptr);
    }
    if (on) {
        lv_timer_reset(heartbeat_timer);
        lv_timer_resume(heartbeat_timer);
    } else {
        lv_timer_pause(heartbeat_timer);
    }
}


static bool partner_holds;

void bibi_hand_partner(bool holding) {
    partner_holds = holding;
    together_hand_partner(holding);
    heartbeat(holding && together_holding());
}

// The partner's taps, played in their rhythm: one pulse and one beat each.
static uint16_t tap_gaps[8];
static int tap_total, tap_next;
static lv_timer_t *tap_timer;

static void play_next_tap(lv_timer_t *) {
    if (tap_next >= tap_total) {
        lv_timer_pause(tap_timer);
        return;
    }
    feel(Feel::heartbeat);
    together_heart_beat();
    ++tap_next;
    if (tap_next < tap_total) {
        lv_timer_set_period(tap_timer, tap_gaps[tap_next] < 60 ? 60 : tap_gaps[tap_next]);
        lv_timer_reset(tap_timer);
    } else {
        lv_timer_pause(tap_timer);
    }
}

void bibi_hand_taps(const uint16_t *gaps, int count) {
    if (count <= 0) return;
    if (count > 8) count = 8;
    std::memcpy(tap_gaps, gaps, sizeof(uint16_t) * count);
    tap_total = count;
    tap_next = 0;
    if (!tap_timer) tap_timer = lv_timer_create(play_next_tap, 100, nullptr);
    last_activity = lv_tick_get();
    play_next_tap(nullptr);
    if (tap_next < tap_total) lv_timer_resume(tap_timer);
}

static void open_hand() {
    together_open_hand();
    partner_holds = false;
    couple_link_hand_start();
    set_brightness(255);
}

static void close_together() {
    together_close();
    couple_link_hand_stop();
    heartbeat(false);
}

void bibi_drawing_sent(bool ok) {
    if (!together_open_now()) {
        say(ok ? "Рисунок доставлен половинке" : "Рисунок не ушёл. Нет связи");
        return;
    }
    together_say(ok ? "Рисунок летит к половинке!" : "Не получилось. Попробуй ещё");
    if (ok) {
        lv_timer_t *later = lv_timer_create([](lv_timer_t *) {
            if (together_open_now()) close_together();
        }, 1400, nullptr);
        lv_timer_set_repeat_count(later, 1);
    }
}


static void open_together() {
    TogetherHooks hooks = {};
    static bool ready;
    if (!ready) {
        ready = true;
        hooks.hand = [](bool holding) {
            couple_link_hand_set(holding);
            heartbeat(holding && partner_holds);
        };
        hooks.tap = [] { couple_link_hand_tap(); };
        hooks.send_drawing = [](const uint8_t *data, size_t size) {
            together_say(couple_link_send_drawing(data, size) ? "Отправляем..." : "Прошлый рисунок ещё летит");
        };
        hooks.mood = [](int mood) {
            if (couple_link_request(CoupleRequest::mood, static_cast<uint32_t>(mood))) {
                close_together();
                char text[64];
                std::snprintf(text, sizeof(text), "Половинка узнает: %s", mood_word(mood));
                say(text);
            } else {
                together_say("Подожди секунду");
            }
        };
        hooks.wave = [] {
            close_together();
            send_wave(true);
        };
        hooks.open_hand = open_hand;
        hooks.touched = [] { last_activity = lv_tick_get(); };
        together_init(lv_screen_active(), hooks);
    }
    together_open();
    set_brightness(255);
}

// ----------------------------------------------------------- «Рядом»

static bool near_here;
static uint32_t near_left_at;
static bool near_met, meet_pending;
constexpr uint32_t near_again_ms = 20 * 60 * 1000;   // apart this long: the next one is a new meeting

static void near_ui_tick() {
    if (photo_pairing_locked() || wifi_setup_open) return;
    const uint32_t now = lv_tick_get();
    const bool here = near_partner_here();
    if (here && !near_here) {
        near_here = true;
        if (!near_met || now - near_left_at >= near_again_ms) {
            near_met = true;
            meet_pending = true;
            if (!screen_asleep && !home_view_prologue_active()) say("Половинка рядом!");
        }
    } else if (!here && near_here) {
        near_here = false;
        near_left_at = now;
    }
    if (meet_pending && couple_link_request(CoupleRequest::meet, 0)) meet_pending = false;
}

// ------------------------------------------------- the partner's events

void bibi_couple_event(const CoupleStatus &status) {
    if (!status.event || status.event == handled_event) return;
    if (home_view_prologue_active()) return;  // after the gift prologue
    const bool ready = !settings_open && !photo_sync_is_open() && !pairing_open && !wifi_setup_open &&
                       !wifi_startup_wait && !reset_open && !update_open;
    const char *kind = status.kind;
    const bool known = std::strcmp(kind, "hand") == 0 || std::strcmp(kind, "tap") == 0 ||
                       std::strcmp(kind, "mood") == 0 || std::strcmp(kind, "wave") == 0 ||
                       std::strcmp(kind, "cmd") == 0 || std::strcmp(kind, "inv") == 0 ||
                       std::strcmp(kind, "ans") == 0 || std::strcmp(kind, "box") == 0 ||
                       std::strcmp(kind, "opened") == 0;
    if (known && !ready) return;  // the same event comes again with the next poll
    if ((std::strcmp(kind, "hand") == 0 || std::strcmp(kind, "tap") == 0) && together_open_now()) {
        // Already together on screen: the live task shows it.
    } else if (std::strcmp(kind, "hand") == 0 || std::strcmp(kind, "tap") == 0) {
        call_attention(kind[0] == 'h' ? "Половинка держит тебя за руку" : "Половинка стучит тебе");
        open_together();
        open_hand();
    } else if (std::strcmp(kind, "mood") == 0 && status.arg >= 1 && status.arg <= mood_count) {
        char text[64];
        std::snprintf(text, sizeof(text), "Настроение половинки: %s", mood_word(static_cast<int>(status.arg)));
        call_attention(text);
    } else if (std::strcmp(kind, "wave") == 0) {
        call_attention("Половинка думает о тебе");
    } else if (std::strcmp(kind, "cmd") == 0 && status.arg < 2u * home::command_count) {
        // The partner gave their hero a command: the same scene plays here. It
        // does not light up the screen; it waits for the next look.
        const int which = static_cast<int>(status.arg / 2), hero = static_cast<int>(status.arg % 2);
        home_view_remote_command(which, hero);
        if (!screen_asleep && !together_open_now()) {
            char text[80];
            home::command_notice(which, hero, text, sizeof(text));
            say(text);
        }
    } else if (std::strcmp(kind, "inv") == 0 && status.arg >= 1 && status.arg <= 3) {
        // An invitation from the partner: it waits up to half an hour for an answer.
        call_attention(status.arg == 1 ? "Половинка тянется обнять" : "Половинка зовёт тебя");
        home_view_invitation(static_cast<int>(status.arg));
    } else if (std::strcmp(kind, "ans") == 0) {
        home_view_answered(static_cast<int>(status.arg / 4), static_cast<int>(status.arg % 4));
        if (screen_asleep) call_attention(status.arg % 4 == 1 ? "Половинка согласна!" : "Половинка обнимает");
    } else if (std::strcmp(kind, "box") == 0) {
        home_view_box_arrived();
        if (!screen_asleep) say("Тебе оставили сюрприз в зале");
    } else if (std::strcmp(kind, "opened") == 0) {
        call_attention("Половинка открыла твой сюрприз");
    }
    // Anything else was for the old pet: drop it.
    handled_event = status.event;
    couple_link_seen(status.event);
}

void bibi_hero_lines_reset() { home::command_forget_lines(); }
void bibi_hero_line(int command, int hero, const char *line) { home::command_learn_line(command, hero, line); }

void bibi_couple_reply(CoupleRequest request, const char *reply) {
    if (request == CoupleRequest::wave) {
        if (!reply) say("Не получилось. Нет связи");
        else if (std::strncmp(reply, "NO", 2) == 0) say("Сначала нужен брелок половинки");
        else say("Скучаю летит к половинке");
    } else if (request == CoupleRequest::command) {
        // CMD <hex of UTF-8>: the hero's line from the server; CMD -: our own.
        char hex[200] = "";
        if (reply && std::sscanf(reply, "CMD %199s", hex) == 1 && std::strcmp(hex, "-") != 0) {
            char line[100];
            size_t n = 0;
            for (const char *c = hex; c[0] && c[1] && n + 1 < sizeof(line); c += 2) {
                auto v = [](char d) { return d >= '0' && d <= '9' ? d - '0' : d >= 'a' && d <= 'f' ? d - 'a' + 10 : -1; };
                if (v(c[0]) < 0 || v(c[1]) < 0) return;
                line[n++] = static_cast<char>(v(c[0]) << 4 | v(c[1]));
            }
            line[n] = 0;
            home_view_command_line(line);
        }
    } else if (request == CoupleRequest::invite) {
        if (!reply) say("Не получилось. Нет связи");
        else if (std::strncmp(reply, "NO", 2) == 0) say("Сначала нужен брелок половинки");
        else if (std::strncmp(reply, "WAIT", 4) == 0) say("Уже позвали, ждём ответа");
    } else if (request == CoupleRequest::reply) {
        if (reply && std::strncmp(reply, "GONE", 4) == 0) say("Приглашение уже устарело");
    } else if (request == CoupleRequest::box_leave) {
        if (!reply) say("Сюрприз не ушёл. Нет связи");
        else if (std::strncmp(reply, "NO", 2) == 0) say("Сначала нужен брелок половинки");
    } else if (request == CoupleRequest::buy || request == CoupleRequest::wear ||
               request == CoupleRequest::wear_off) {
        home_view_shop_reply(reply);
    } else if (request == CoupleRequest::meet) {
        unsigned long value = 0;
        if (reply && std::sscanf(reply, "MET %lu", &value) == 1 && !screen_asleep) say("Встреча! Вы рядом");
    }
}

void bibi_shop_style(const home::ShopStyle &style, bool completed) {
    if (home_view_shop_sync(style, completed)) save_blob("home_style", style.worn, sizeof(style.worn));
}

void bibi_shop_state(const char *state) {
    home::ShopStyle style;
    if (state && home::shop_parse_style(state, style)) {
        bibi_shop_style(style, true);
        return;
    }
    if (!state || std::strncmp(state, "WALLET ", 7) != 0) {
        home_view_shop_reply(nullptr);
        return;
    }

    // Older servers send only the original wallet and slots.
    for (auto &item : style.worn) item = -1;
    for (const char *line = state; line && *line;) {
        int used = 0, a = 0, b = 0;
        if (std::sscanf(line, "WALLET %d", &a) == 1) style.coins = a;
        else if (std::strncmp(line, "OWN ", 4) == 0) {
            for (const char *p = line + 4; std::sscanf(p, "%d%n", &a, &used) == 1; p += used)
                if (a >= 0 && a < home::shop_items) style.owned |= UINT64_C(1) << a;
        } else if (std::strncmp(line, "WORN ", 5) == 0) {
            for (const char *p = line + 5; std::sscanf(p, " %d:%d%n", &a, &b, &used) == 2; p += used)
                if (a >= 0 && a < home::legacy_shop_slots && b >= 0 && b < home::shop_items &&
                    home::shop_item(b).slot == a) style.worn[a] = static_cast<int8_t>(b);
        }
        line = std::strchr(line, '\n');
        if (line) ++line;
    }
    bibi_shop_style(style, true);
}

// ------------------------------------------------------------- startup

void user_app_init(void) {
    init_storage();
    forget_old_pet();
    haptics_init();
    speaker_init();  // after NVS, on the I2C bus made above; before the first events
    photo_sync_init();
    local_home = std::strcmp(bibi_device_code(), "BIBI-D24168") == 0;
    gpio_config_t power_cfg = {};
    power_cfg.pin_bit_mask = 1ULL << SYS_POWER_IO_PIN;
    power_cfg.mode = GPIO_MODE_OUTPUT;
    ESP_ERROR_CHECK(gpio_config(&power_cfg));
    ESP_ERROR_CHECK(gpio_set_level((gpio_num_t)SYS_POWER_IO_PIN, 1));
    adc_oneshot_unit_init_cfg_t unit_cfg = {};
    unit_cfg.unit_id = ADC_UNIT_1;
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&unit_cfg, &battery_adc));
    adc_oneshot_chan_cfg_t channel_cfg = {};
    channel_cfg.bitwidth = ADC_BITWIDTH_12;
    channel_cfg.atten = ADC_ATTEN_DB_12;
    ESP_ERROR_CHECK(adc_oneshot_config_channel(battery_adc, ADC_CHANNEL_3, &channel_cfg));
    adc_cali_curve_fitting_config_t cal_cfg = {};
    cal_cfg.unit_id = ADC_UNIT_1;
    cal_cfg.atten = ADC_ATTEN_DB_12;
    cal_cfg.bitwidth = ADC_BITWIDTH_12;
    ESP_ERROR_CHECK(adc_cali_create_scheme_curve_fitting(&cal_cfg, &battery_cali));
    gpio_config_t boot_cfg = {};
    boot_cfg.pin_bit_mask = 1ULL << GPIO_NUM_0;
    boot_cfg.mode = GPIO_MODE_INPUT;
    boot_cfg.pull_up_en = GPIO_PULLUP_ENABLE;
    ESP_ERROR_CHECK(gpio_config(&boot_cfg));
    boot_cfg.pin_bit_mask = 1ULL << settings_key;
    ESP_ERROR_CHECK(gpio_config(&boot_cfg));
}

static void show_activation_screen();
static void refresh_settings_values();

static void close_pairing_screen() {
    if (!pairing_open || activation_required() || pairing_unlocking) return;
    pairing_open = false;
    lv_obj_set_hidden(pairing_panel, true);
    start_awake_cycle(lv_tick_get());
}

static void close_wifi_setup() {
    if (!wifi_setup_open) return;
    bibi_wifi_end_setup();
    wifi_setup_open = false;
    lv_obj_set_hidden(wifi_setup_panel, true);
    last_activity = lv_tick_get();
    start_awake_cycle(last_activity);
}

static void refresh_wifi_setup() {
    const auto state = bibi_wifi_setup_state();
    const bool joined = bibi_wifi_setup_phone_joined();
    const bool waiting = state == BibiWifiSetup::waiting;
    const bool error = state == BibiWifiSetup::bad_network || state == BibiWifiSetup::save_failed;
    const bool show_qr = waiting || error;
    const bool address_qr = joined && show_qr;
    if (show_qr && (!wifi_qr_visible || wifi_qr_is_url != address_qr)) {
        char uri[64];
        std::snprintf(uri, sizeof(uri), "WIFI:T:WPA;S:BIBI-Setup;P:%s;;", wifi_setup_password);
        lv_qrcode_set_data(wifi_setup_qr, address_qr ? "http://192.168.4.1/" : uri);
    }
    wifi_qr_is_url = address_qr;
    wifi_qr_visible = show_qr;
    lv_obj_set_hidden(wifi_setup_qr_card, !show_qr);
    const bool saved = state == BibiWifiSetup::connected;
    const bool choosing = joined || state == BibiWifiSetup::connecting || saved;
    ui::set_steps(ui::wifi_steps, choosing ? 2 : 1, photo_pairing_locked() ? 3 : 2);
    lv_label_set_text(wifi_setup_title, choosing ? "Игорь" : "Софа");
    lv_label_set_text(wifi_setup_instruction,
        state == BibiWifiSetup::starting ? "Сейчас покажу код!" :
        state == BibiWifiSetup::connecting ? "Проверяю сеть…" :
        saved ? "Ура! Wi-Fi подключён!" :
        state == BibiWifiSetup::bad_network ? "Проверь сеть и пароль" :
        state == BibiWifiSetup::save_failed ? "Попробуем ещё раз?" :
        joined ? "Выбери Wi-Fi на телефоне" : "Наведи камеру на код");
    lv_label_set_text(wifi_setup_label, show_qr ? (joined ? "192.168.4.1" : "BIBI-Setup") :
                      saved ? "Готово!" : "");
    char password_line[40];
    std::snprintf(password_line, sizeof(password_line), "Пароль %s", wifi_setup_password);
    lv_label_set_text(wifi_setup_hint, show_qr ? (joined ? "Нет окна? Сканируй этот QR" : password_line) :
                      saved ? "Верни интернет на телефоне" : "Оставь телефон рядом");
    ESP_LOGI("BIBI_SETUP", "Wi-Fi stage=%d QR=%s", int(state), !show_qr ? "off" : joined ? "portal" : "network");
}

static void open_wifi_setup() {
    wifi_startup_wait = false;
    screen_asleep = false;
    waking_up = false;
    guided_setup = photo_pairing_locked();
    if (pairing_open) {
        pairing_open = false;
        lv_obj_set_hidden(pairing_panel, true);
    }
    bibi_wifi_begin_setup(wifi_setup_password);
    settings_open = false;
    wifi_setup_open = true;
    wifi_qr_visible = false;
    lv_obj_set_hidden(settings_panel, true);
    lv_obj_set_hidden(wifi_setup_panel, false);
    lv_obj_move_foreground(wifi_setup_panel);
    lv_label_set_text(wifi_setup_footer, activation_required() || (!local_home && !bibi_wifi_has_profiles()) ?
                      "Подключись к сети" : "PWR — позже");
    refresh_wifi_setup();
    set_brightness(255);
}

static void close_reset_screen() {
    reset_open = false;
    lv_obj_set_hidden(reset_panel, true);
    last_activity = lv_tick_get();
}


// PWR on the home screen: a short press puts BIBI to sleep or wakes it, a
// hold of about a second opens the settings. Elsewhere PWR goes back at once.
static constexpr uint32_t settings_hold_ms = 520;

static void sleep_now() {
    set_manual_sleep(true);
    screen_asleep = true;
    waking_up = false;
    tracking_touch = false;
    set_brightness(0);
}

static void wake_now(uint32_t now) {
    last_activity = now;
    tracking_touch = false;
    if (screen_asleep) home_view_wake();
    if (screen_asleep || screen_brightness < awake_brightness()) {
        screen_asleep = false;
        waking_up = true;
        wake_started = now;
        wake_brightness = screen_brightness;
        update_battery(now);
    }
}

static void settings_tick(lv_timer_t *) {
    static bool raw = false, stable = false;
    static uint32_t edge = 0;
    const uint32_t now = lv_tick_get();
    const bool pressed = gpio_get_level(settings_key) == 0;
    bool toggle = false, release = false;
    if (raw != pressed) {
        raw = pressed;
        edge = now;
    } else if (stable != raw && now - edge >= 40) {
        stable = raw;
        toggle = stable;
        release = !stable;
    }
    if (home_view_prologue_active()) {
        // The prepared gift starts only with a new press after a release, so a
        // key held at power-on or pressed while packing does not spend it.
        static bool released_once = false;
        if (release || (!stable && !raw)) released_once = true;
        if (home_view_star_waiting()) {
            if (toggle && released_once) {
                wake_now(now);
                set_brightness(255);
                home_view_pwr();
            }
        }
        return;  // PWR does not put the screen to sleep during the prologue
    }
    if (manual_sleep) {
        if (!toggle) return;
        set_manual_sleep(false);
        wake_now(now);
        if (!update_open) return;
    }
    if (update_open) {
        if (toggle) {
            screen_asleep = false;
            set_brightness(255);
            update_fx_active(true);
        }
        return;
    }
    if (wifi_setup_open) {
        static auto shown_state = BibiWifiSetup::save_failed;
        static bool shown_joined = false;
        const auto state = bibi_wifi_setup_state();
        const bool joined = bibi_wifi_setup_phone_joined();
        if (state != shown_state || shown_joined != joined) {
            shown_state = state;
            shown_joined = joined;
            refresh_wifi_setup();
        }
        if (state == BibiWifiSetup::connected && !bibi_wifi_setup_active()) {
            close_wifi_setup();
            if (photo_pairing_locked() && (guided_setup || activation_required())) show_activation_screen();
        } else if (toggle && !activation_required() && (local_home || bibi_wifi_has_profiles())) {
            close_wifi_setup();
        }
        return;
    }
    if (wifi_startup_wait) {
        if (toggle && local_home && !activation_required()) {
            wifi_startup_wait = false;
            lv_obj_set_hidden(wifi_setup_panel, true);
            start_awake_cycle(now);
            return;
        }
        if (bibi_wifi_ready()) {
            wifi_startup_wait = false;
            lv_obj_set_hidden(wifi_setup_panel, true);
            if (photo_pairing_locked() && !pairing_open) show_activation_screen();
        } else if (toggle || now - wifi_startup_time >= 26000) {
            open_wifi_setup();
        }
        return;
    }
    if (pairing_unlocking) return;
    if (reset_open) {
        if (toggle) close_reset_screen();
        return;
    }
    if (activation_required() || (pairing_open && photo_pairing_locked())) {
        if (toggle && !activation_required()) {
            close_pairing_screen();
        } else if (toggle) {
            open_wifi_setup();
        } else if (pairing_open && !shown_pairing_code[0] && !pairing_wait_notified &&
                   now - pairing_wait_started >= 16000) {
            pairing_wait_notified = true;
            lv_label_set_text(pairing_instruction, bibi_wifi_ready() ?
                              "Жду ответ сервера…" : "Проверь Wi-Fi");
        }
        return;
    }
    if (photo_sync_is_open()) return;
    if (together_open_now()) {
        // PWR closes; a quiet while too, unless a finger is on the heart.
        if (toggle) close_together();
        else if (now - last_activity >= idle_timeout_ms && !together_holding()) {
            close_together();
            screen_asleep = true;
            set_brightness(0);
        }
        return;
    }
    // The home screen: sleep, wake, or a hold for the settings.
    static bool home_press, home_held;
    static uint32_t home_press_at;
    if (!settings_open && !pairing_open && !power_fx_showing()) {
        if (toggle) {
            home_press = true;
            home_held = false;
            home_press_at = now;
            return;
        }
        if (home_press && stable && !home_held && now - home_press_at >= settings_hold_ms) {
            home_held = true;
            home_press = false;
            haptics_pulse();
            toggle = true;  // falls through to open the settings below
        } else if (home_press && release) {
            home_press = false;
            if (screen_asleep || screen_brightness == 0) wake_now(now);
            else sleep_now();
            return;
        }
    } else if (power_fx_showing() && toggle) {
        power_fx_hide();
        return;
    }
    if (!toggle && !settings_open && !pairing_open) return;
    if (toggle && pairing_open) {
        close_pairing_screen();
        return;
    }
    const bool timeout = !toggle && now - last_activity >= idle_timeout_ms;
    if (!toggle && !timeout) {
        const auto age = now - last_activity;
        const int target = age < sleep_start_ms ? 255 :
            1 + 254 * (idle_timeout_ms - age) / sleep_fade_ms;
        if (target != screen_brightness) set_brightness(target);
        return;
    }
    settings_open = !settings_open;
    lv_obj_set_hidden(settings_panel, !settings_open);
    last_activity = now;
    tracking_touch = false;
    waking_up = false;
    screen_asleep = timeout;
    set_brightness(timeout ? 0 : 255);
    if (settings_open) {
        refresh_settings_values();
        lv_obj_update_layout(settings_panel);
        ui::scroll_settings_to(0, false);
    }
    if (!settings_open) start_awake_cycle(now);
}

void bibi_photo_visibility_changed(bool open) {
    if (open) set_manual_sleep(false);
    const uint32_t now = lv_tick_get();
    if (open) {
        if (together_open_now()) close_together();
        if (reset_open) close_reset_screen();
        close_wifi_setup();
        if (settings_open) lv_obj_set_hidden(settings_panel, true);
        if (pairing_open) lv_obj_set_hidden(pairing_panel, true);
        settings_open = false;
        pairing_open = false;
    } else {
        start_awake_cycle(now);
    }
    last_activity = now;
    tracking_touch = false;
    waking_up = false;
    screen_asleep = false;
    set_brightness(255);
}




static void refresh_settings_values() {
    static const char *const motor[] = {"Выкл", "В сценках", "Тест 2/3"};
    static const char *const volumes[] = {"Выкл", "Тихо", "Средне", "Громко"};
    lv_label_set_text(ui::volume_value, volumes[speaker_level()]);
    lv_label_set_text(ui::vibration_value, haptics_available() ? motor[haptics_level()] : "Выход отключён");
    lv_label_set_text(ui::me_value, me() ? "Игорь" : "Софа");
    char network[64];
    bibi_wifi_describe(network, sizeof(network));
    lv_label_set_text(ui::wifi_value, network);
    lv_label_set_text(ui::near_value, !near_enabled() ? "Выкл, бережёт батарею" :
                                      near_partner_here() ? "Половинка рядом" : "Ищем половинку");
    if (!update_asked) lv_label_set_text_fmt(ui::update_value, "Сборка %d, проверить", BIBI_FIRMWARE_BUILD);
}

static void show_activation_screen() {
    shown_pairing_code[0] = '\0';
    pairing_open = true;
    pairing_wait_started = lv_tick_get();
    pairing_wait_notified = false;
    ui::set_steps(ui::pairing_steps, 3, 3);
    lv_label_set_text(pairing_title, "Софа");
    lv_label_set_text(pairing_instruction, photo_pairing_reset_pending() ?
                      "Отвязываем Биби…" : "Получаю код для тебя…");
    lv_obj_set_hidden(pairing_qr_card, true);
    lv_label_set_text(pairing_code_label, "");
    lv_label_set_text(pairing_hint, activation_required() ? "PWR — настроить Wi-Fi" : "PWR — назад");
    lv_obj_set_hidden(pairing_panel, false);
    lv_obj_move_foreground(pairing_panel);
    set_brightness(255);
}

void ui::action(ui::Action id) {
    last_activity = lv_tick_get();
    switch (id) {
        case ui::Action::vibration:
            // Выкл -> В сценках -> Тест 2/3 -> Выкл (the pin drops to LOW at once).
            if (!haptics_available()) break;
            if (!haptics_set_level((haptics_level() + 1) % 3)) {
                lv_label_set_text(ui::vibration_value, "Ошибка записи");
                break;
            }
            refresh_settings_values();
            break;
        case ui::Action::volume:
            if (!speaker_set_level((speaker_level() + 1) % 4)) {
                lv_label_set_text(ui::volume_value, "Ошибка записи");
                break;
            }
            refresh_settings_values();
            speaker_play(Cue::test);  // silent at level 0
            break;
        case ui::Action::speaker_test:
            if (!speaker_level()) lv_label_set_text(ui::volume_value, "Звук выключен");
            else speaker_play(Cue::test);
            break;
        case ui::Action::introduction:
            settings_open = false;
            lv_obj_set_hidden(settings_panel, true);
            wake_now(last_activity);
            set_brightness(255);
            home_view_set_visible(true);
            home_view_start_prologue(true, 0);
            break;
        case ui::Action::wifi_setup:
            open_wifi_setup();
            break;
        case ui::Action::my_bibi:
            settings_open = false;
            if (local_home && photo_pairing_locked()) {
                lv_obj_set_hidden(settings_panel, true);
                if (!bibi_wifi_has_profiles()) open_wifi_setup();
                else show_activation_screen();
                break;
            }
            pairing_open = true;
            ui::set_steps(ui::pairing_steps, 0, 0);
            lv_label_set_text(pairing_title, "Мой Биби");
            lv_label_set_text(pairing_instruction, "Открой сайт по QR");
            lv_qrcode_set_data(pairing_qr, BIBI_WEB_URL);
            lv_obj_set_hidden(pairing_qr_card, false);
            lv_label_set_text(pairing_code_label, bibi_device_code());
            lv_label_set_text(pairing_hint, "Коснись, чтобы закрыть");
            lv_obj_set_hidden(settings_panel, true);
            lv_obj_set_hidden(pairing_panel, false);
            lv_obj_move_foreground(pairing_panel);
            set_brightness(255);
            break;
        case ui::Action::reset_open:
            reset_open = true;
            lv_label_set_text(reset_hint, "");
            lv_obj_set_hidden(reset_panel, false);
            lv_obj_move_foreground(reset_panel);
            set_brightness(255);
            break;
        case ui::Action::reset_cancel:
            close_reset_screen();
            break;
        case ui::Action::reset_confirm:
            if (!photo_pairing_request_reset()) {
                lv_label_set_text(reset_hint, "Не получилось. Попробуй ещё");
                break;
            }
            close_reset_screen();
            settings_open = false;
            lv_obj_set_hidden(settings_panel, true);
            show_activation_screen();
            break;
        case ui::Action::pairing_close:
            close_pairing_screen();
            break;
        case ui::Action::update_check:
            update_asked = true;
            bibi_ota_check_now();
            lv_label_set_text(ui::update_value, "Проверяем…");
            break;
        case ui::Action::me_toggle: {
            me_hero = static_cast<int8_t>(1 - me());
            const uint8_t value = static_cast<uint8_t>(me_hero);
            save_blob("me", &value, sizeof(value));
            refresh_settings_values();
            break;
        }
        case ui::Action::near_toggle: {
            near_enable(!near_enabled());
            const uint8_t near_off = near_enabled() ? 0 : 1;
            save_blob("nearoff", &near_off, sizeof(near_off));
            refresh_settings_values();
            break;
        }
        default:
            break;
    }
}

static const char *days_word(int n) {
    const int tens = n % 100, ones = n % 10;
    if (tens >= 11 && tens <= 14) return "дней";
    if (ones == 1) return "день";
    if (ones >= 2 && ones <= 4) return "дня";
    return "дней";
}

static const char *years_word(int n) {
    const int tens = n % 100, ones = n % 10;
    if (tens >= 11 && tens <= 14) return "лет";
    if (ones == 1) return "год";
    if (ones >= 2 && ones <= 4) return "года";
    return "лет";
}


// The line under the flat takes turns between "together", the next date and a
// waiting surprise, so none of them hides the others.
static unsigned couple_surprises;
static int couple_days = -1;
static int couple_together = -1;
static unsigned couple_turn;
static lv_timer_t *couple_rotation;

static void show_couple_line() {
    enum Item { together, surprise, date };
    Item items[3];
    unsigned count = 0;
    if (couple_together >= 0) items[count++] = together;
    if (couple_surprises) items[count++] = surprise;
    if (couple_days >= 0) items[count++] = date;
    char text[64] = "";
    int icon = 1;
    if (count) {
        switch (items[couple_turn % count]) {
            case together:
                if (couple_together == 0) std::snprintf(text, sizeof(text), "Наш первый день вместе");
                else std::snprintf(text, sizeof(text), "Мы вместе %d %s", couple_together, days_word(couple_together));
                break;
            case surprise:
                std::snprintf(text, sizeof(text), "Ждёт сюрприз");
                icon = 2;
                break;
            case date:
                if (couple_days == 0) std::snprintf(text, sizeof(text), "Сегодня наш день!");
                else std::snprintf(text, sizeof(text), "До нашей даты %d %s", couple_days, days_word(couple_days));
                break;
        }
    }
    if (std::strcmp(lv_label_get_text(ui::couple_label), text) != 0) {
        ui::set_couple_line(text, icon);
        // A short fade makes the change of topic visible without a jump.
        if (text[0]) lv_obj_fade_in(ui::couple_label, 400, 0);
    }
}

void bibi_couple_status(unsigned surprises, int days, int together) {
    couple_surprises = surprises;
    couple_days = days;
    couple_together = together;
    if (!couple_rotation) {
        couple_rotation = lv_timer_create([](lv_timer_t *) {
            ++couple_turn;
            show_couple_line();
        }, 6000, nullptr);
    }
    show_couple_line();
}


bool bibi_photo_auto_ready() {
    if (home_view_prologue_active()) return false;
    return couple_notice && !settings_open && !together_open_now() && !wifi_setup_open && !wifi_startup_wait &&
           !pairing_open && !reset_open && !update_open && !photo_sync_is_open() && lv_obj_is_hidden(couple_notice);
}

void bibi_update_checked(bool newer) {
    if (!update_asked) return;
    update_asked = false;
    if (!newer) lv_label_set_text(ui::update_value, "Новее нет");
}

bool bibi_update_may_start(bool asked) {
    if (home_view_prologue_active()) return false;
    if (asked && settings_open && !update_open) {
        // Asked from the settings: close them and install right away.
        settings_open = false;
        lv_obj_set_hidden(settings_panel, true);
        update_asked = false;
        return true;
    }
    if (!update_panel || update_open || settings_open || together_open_now() || wifi_setup_open || wifi_startup_wait ||
        reset_open || pairing_unlocking || photo_sync_is_open() || !lv_obj_is_hidden(couple_notice))
        return false;
    // Install while nobody is looking, or while BIBI waits for activation.
    return screen_asleep || photo_pairing_locked();
}

void bibi_update_progress(int percent) {
    if (!update_panel) return;
    if (percent < 0) {
        update_open = false;
        update_fx_stop();
        lv_obj_set_hidden(update_panel, true);
        last_activity = lv_tick_get();
        if (!pairing_open) start_awake_cycle(last_activity);
        return;
    }
    if (!update_open) {
        update_open = true;
        lv_obj_set_hidden(update_panel, false);
        lv_obj_move_foreground(update_panel);
        update_fx_start();
        update_fx_active(!screen_asleep);
        // Keep a sleeping screen dark; a touch or PWR lights it up.
        if (!screen_asleep) set_brightness(255);
    }
    ui::set_update_progress(percent);
    update_fx_progress(percent);
}

bool bibi_couple_notify(const char *kind, int together) {
    if (home_view_prologue_active()) return false;
    if (manual_sleep || !couple_notice_timer || !bibi_photo_auto_ready()) return false;
    // "r-<reaction>": the partner reacted to a photo from this keychain's holder.
    const lv_image_dsc_t *icon = nullptr;
    bool heart = false;
    char title[48];
    if (std::strncmp(kind, "r-", 2) == 0) {
        for (auto reaction : {PhotoReaction::heart, PhotoReaction::laugh, PhotoReaction::think,
                              PhotoReaction::angry, PhotoReaction::kiss})
            if (std::strcmp(kind + 2, photo_reaction_name(reaction)) == 0) icon = photo_reaction_icon(reaction);
        if (!icon) return true;  // Unknown reaction from a newer server: drop it.
        if (icon == photo_reaction_icon(PhotoReaction::heart)) {
            icon = nullptr;
            heart = true;
        }
        std::snprintf(title, sizeof(title), "Реакция на твоё фото");
    } else if (std::strcmp(kind, "together") == 0) {
        const int years = (together + 182) / 365;
        if (together > 0 && together % 100 == 0)
            std::snprintf(title, sizeof(title), "Нам %d %s!", together, days_word(together));
        else
            std::snprintf(title, sizeof(title), "Нам %d %s!", years, years_word(years));
        heart = true;
    } else {
        heart = true;
        std::snprintf(title, sizeof(title), "%s", std::strcmp(kind, "date") == 0 ? "Сегодня наш день!" : "Думаю о тебе");
    }
    const auto now = lv_tick_get();
    last_activity = now;
    screen_asleep = false;
    set_brightness(255);
    start_awake_cycle(now);
    home_view_wake();
    ui::show_notice(title, icon, heart);
    lv_timer_reset(couple_notice_timer);
    lv_timer_resume(couple_notice_timer);
    return true;
}


static bool pairing_lost_later;

void bibi_pairing_lost() {
    if (home_view_prologue_active()) {
        pairing_lost_later = true;
        return;
    }
    if (reset_open) close_reset_screen();
    if (wifi_setup_open || wifi_startup_wait) return;  // Activation follows Wi-Fi setup.
    settings_open = false;
    lv_obj_set_hidden(settings_panel, true);
    lv_obj_set_hidden(couple_notice, true);
    show_activation_screen();
}

bool bibi_pairing_code_changed(const char *code) {
    if (home_view_prologue_active()) return false;
    if (local_home && !pairing_open) return false;
    if (!pairing_qr || wifi_startup_wait || wifi_setup_open) return false;
    if (std::strcmp(shown_pairing_code, code) == 0) return true;
    std::memcpy(shown_pairing_code, code, sizeof(shown_pairing_code));
    char url[sizeof(BIBI_WEB_URL) + sizeof("#pair=") + 8];
    std::snprintf(url, sizeof(url), "%s#pair=%s", BIBI_WEB_URL, code);
    lv_qrcode_set_data(pairing_qr, url);
    lv_obj_set_hidden(pairing_qr_card, false);
    lv_label_set_text(pairing_instruction, "Сканируй и войди на сайт");
    lv_label_set_text_fmt(pairing_code_label, "%.4s-%.4s", code, code + 4);
    lv_label_set_text(pairing_hint, "Привяжи Биби к аккаунту");
    ESP_LOGI("BIBI_PAIR", "QR and activation code shown");
    return true;
}

bool bibi_pairing_confirmed(void) {
    if (home_view_prologue_active()) return false;
    if (wifi_startup_wait || wifi_setup_open) return false;
    if (local_home && !pairing_open && (manual_sleep || covered())) return false;
    close_wifi_setup();
    pairing_unlocking = true;
    lv_obj_set_hidden(pairing_panel, true);
    // The heroes come home: one short scene, then the flat.
    set_brightness(255);
    home_view_welcome_home([] {
        pairing_unlocking = false;
        close_pairing_screen();
        home_view_wake();
        home_view_hint_rooms();
    });
    return true;
}

static void after_prologue(bool skipped);
static void start_setup_steps();

static bool home_local_time(int64_t &seconds, int &ms) {
    timeval tv;
    gettimeofday(&tv, nullptr);
    if (tv.tv_sec < 1700000000) return false;
    tm local;
    const time_t now = tv.tv_sec;
    localtime_r(&now, &local);
    // Days from the civil date (Howard Hinnant's algorithm), in local time.
    int y = local.tm_year + 1900;
    const unsigned m = static_cast<unsigned>(local.tm_mon + 1), d = static_cast<unsigned>(local.tm_mday);
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    const int64_t days = static_cast<int64_t>(era) * 146097 + static_cast<int64_t>(doe) - 719468;
    seconds = days * 86400 + local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec;
    ms = static_cast<int>(tv.tv_usec / 1000);
    return true;
}

static void after_prologue(bool) {
    last_activity = lv_tick_get();
    start_awake_cycle(last_activity);
    if (pairing_lost_later) {
        pairing_lost_later = false;
        bibi_pairing_lost();
        return;
    }
    guided_setup = true;
    start_setup_steps();
    home_view_wake();
}

// Wi-Fi first (only if nothing is saved), then the QR for the account.
static void start_setup_steps() {
    if (local_home && !guided_setup && !activation_required()) {
        ESP_LOGI("BIBI", "Local apartment ready, paired=%d", !photo_pairing_locked());
        return;
    }
    if (!bibi_wifi_has_profiles()) {
        open_wifi_setup();
    } else if (photo_pairing_locked()) {
        if (bibi_wifi_ready()) {
            show_activation_screen();
            return;
        }
        screen_asleep = false;
        waking_up = false;
        set_brightness(255);
        wifi_startup_wait = true;
        wifi_startup_time = lv_tick_get();
        ui::set_steps(ui::wifi_steps, 2, 3);
        lv_label_set_text(wifi_setup_title, "Игорь");
        lv_label_set_text(wifi_setup_instruction, "Подключаюсь к Wi-Fi…");
        lv_label_set_text(wifi_setup_footer, local_home && !activation_required() ? "PWR — позже" : "PWR — сменить сеть");
        lv_obj_set_hidden(wifi_setup_qr_card, true);
        lv_obj_set_hidden(wifi_setup_panel, false);
        lv_obj_move_foreground(wifi_setup_panel);
    }
}


void user_ui_init(void) {
    configure_power_saving();
    lv_obj_t *screen = lv_screen_active();
    lv_obj_set_scrollable(screen, false);
    lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);

    HomeHooks hooks;
    hooks.local_time = home_local_time;
    hooks.open_wall_photo = photo_sync_open_wall;
    hooks.wall_photo = photo_sync_wall_thumb;
    hooks.fridge_note = photo_sync_fridge_note;
    hooks.heart = [] { send_wave(false); };
    hooks.prologue_done = after_prologue;
    hooks.needs_wifi = [] { return !bibi_wifi_has_profiles(); };
    uint8_t said = 0;
    load_blob("pillow", &said, sizeof(said));
    hooks.pillow_said = said != 0;
    uint8_t me_saved = 0;
    if (load_blob("me", &me_saved, sizeof(me_saved))) me_hero = static_cast<int8_t>(me_saved ? 1 : 0);
    hooks.me = [] { return me(); };
    hooks.feel = feel;
    // Requests go one at a time; if one is waiting, say so instead of losing it silently.
    hooks.invite = [](int kind) {
        if (!couple_link_request(CoupleRequest::invite, static_cast<uint32_t>(kind))) say("Подожди секунду");
    };
    hooks.reply = [](int answer) {
        if (!couple_link_request(CoupleRequest::reply, static_cast<uint32_t>(answer))) say("Подожди секунду");
    };
    hooks.box_leave = [] {
        if (!couple_link_request(CoupleRequest::box_leave, 0)) say("Подожди секунду");
    };
    hooks.box_open = [] { couple_link_request(CoupleRequest::box_open, 0); };
    uint8_t box = 0;
    load_blob("box", &box, sizeof(box));
    hooks.box_waiting = box != 0;
    hooks.box_saved = [](bool waiting) {
        const uint8_t value = waiting ? 1 : 0;
        save_blob("box", &value, sizeof(value));
    };
    hooks.command = [](int which, int hero) {
        if (!couple_link_request(CoupleRequest::command, static_cast<uint32_t>(which * 2 + hero)))
            ESP_LOGW("BIBI", "A request is waiting; the command stays on this keychain");
    };
    hooks.pillow_seen = [] {
        uint8_t one = 1;
        save_blob("pillow", &one, sizeof(one));
    };
    hooks.shop_open = [] { couple_link_request(CoupleRequest::shop, 0); };
    hooks.shop_buy = [](int item) {
        const uint32_t op = (esp_random() & 0xFFFFFF) | 1;
        if (couple_link_request(CoupleRequest::buy, static_cast<uint32_t>(item) | op << 8)) return true;
        say("Подожди секунду");
        return false;
    };
    hooks.shop_wear = [](int item, bool on) {
        const bool sent = on ? couple_link_request(CoupleRequest::wear, static_cast<uint32_t>(item))
                             : couple_link_request(CoupleRequest::wear_off, item);
        if (!sent) say("Подожди секунду");
        return sent;
    };
    load_blob("shower", hooks.shower_until, sizeof(hooks.shower_until));
    hooks.save_shower = [](const int64_t *until) {
        save_blob("shower", until, 2 * sizeof(*until));
    };
    home_view_init(screen, hooks);
    bmi160_motion_init(i2c_dev.Get_I2cBusHandle());
    // What the flat wore last time, until the server tells.
    home::ShopStyle saved_style;
    for (auto &item : saved_style.worn) item = -1;
    if (load_blob("home_style", saved_style.worn, sizeof(saved_style.worn)) ||
        load_blob("worn", saved_style.worn, home::legacy_shop_slots))
        home_view_shop_sync(saved_style, false);
    gift_init();
    gift_set_reporters(home_view_plan_text, home_view_perf_text);
    lv_timer_create([](lv_timer_t *) { home_view_service(); }, 200, nullptr);
    uint8_t near_off = 0;
    load_blob("nearoff", &near_off, sizeof(near_off));
    near_enable(!near_off);

    ui::build_home(screen);
    couple_notice_timer = lv_timer_create([](lv_timer_t *timer) {
        ui::hide_notice();
        lv_timer_pause(timer);
        lv_timer_set_period(timer, 3600);
    }, 3600, nullptr);
    if (couple_notice_timer) lv_timer_pause(couple_notice_timer);
    // Wall clock from the network (SNTP); shown once the time is known.
    lv_timer_create([](lv_timer_t *) {
        const time_t now = time(nullptr);
        char text[8] = "";
        if (now > 1700000000) {
            tm local;
            localtime_r(&now, &local);
            std::strftime(text, sizeof(text), "%H:%M", &local);
        }
        if (std::strcmp(lv_label_get_text(ui::clock_label), text) != 0) lv_label_set_text(ui::clock_label, text);
    }, 1000, nullptr);

    // One transparent touch target covers the whole screen.
    lv_obj_t *touch_area = lv_obj_create(screen);
    lv_obj_remove_style_all(touch_area);
    lv_obj_set_size(touch_area, lv_pct(100), lv_pct(100));
    lv_obj_center(touch_area);
    lv_obj_set_scrollable(touch_area, false);
    lv_obj_set_clickable(touch_area, true);
    // Keep swipes here instead of passing them to the screen.
    lv_obj_set_gesture_bubble(touch_area, false);
    lv_obj_add_event_cb(touch_area, bibi_touch, LV_EVENT_ALL, nullptr);

    ui::build_panels(screen, BIBI_WEB_URL);
    power_fx_init(screen);
    update_fx_init(ui::update_panel);
    BatteryTrial::Result saved_battery_test;
    if (load_blob("battery_test", &saved_battery_test, sizeof(saved_battery_test)) &&
        battery_trial.restore(saved_battery_test))
        save_battery_test();
    lv_timer_create(power_tick, 1000, nullptr);
    lv_obj_add_event_cb(ui::settings_list, [](lv_event_t *) { last_activity = lv_tick_get(); },
                        LV_EVENT_SCROLL, nullptr);
    lv_obj_add_event_cb(update_panel, bibi_touch, LV_EVENT_PRESSED, nullptr);
    refresh_settings_values();
    lv_timer_create(settings_tick, 20, nullptr);

    last_activity = lv_tick_get();
    update_battery(last_activity);
    lv_timer_create(screen_tick, 25, nullptr);
    lv_timer_t *memory_timer = lv_timer_create(log_memory, 1800, nullptr);
    lv_timer_set_repeat_count(memory_timer, 1);
    photo_sync_ui_init();
    const GiftState gift = gift_state();
    if (gift == GiftState::armed) {
        home_view_show_star();               // waits for the recipient
    } else if (gift_in_progress()) {
        // Interrupted: continue from the chapter it reached.
        home_view_start_prologue(false, static_cast<uint8_t>(gift) - static_cast<uint8_t>(GiftState::greeting) + 1);
    } else {
        start_setup_steps();
        home_view_wake();
    }
}
