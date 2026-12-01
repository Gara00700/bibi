#include "bibi_fonts.h"
#include "photo_reactions.h"
#include <cstdio>
#include <cstring>
#include <cmath>
#include "freertos/FreeRTOS.h"
#include "i2c_bsp.h"
#include "lcd_touch_bsp.h"
#include "driver/gpio.h"
#include "user_config.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "user_app.h"
#include "lvgl_port_bsp.h"
#include "lvgl.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali_scheme.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "photo_sync.h"
#include "bibi_wifi.h"
#include "pet.h"
#include "tama.h"
#include "icons.h"
#include "esp_timer.h"
#include "catch_game.h"
#include "ui.h"
#include <ctime>
#include "haptics.h"
#include "bibi_ota.h"
#include <atomic>
#include <initializer_list>

I2cMasterBus i2c_dev(ESP32_SCL_NUM,ESP32_SDA_NUM,0);
LcdTouchPanel touch_dev(i2c_dev,TOUCH_ADDR);

LcdTouchPanel Custom_GetLcdTouchPanel(void) {
	return touch_dev;
}

static constexpr uint32_t idle_timeout_ms = 20000;
static constexpr uint32_t sleep_fade_ms = 2500;
static constexpr uint32_t sleep_start_ms = idle_timeout_ms - sleep_fade_ms;
static constexpr uint32_t eyelid_close_ms = 1950;
static constexpr uint32_t battery_interval_ms = 10000;
static adc_oneshot_unit_handle_t battery_adc;
static adc_cali_handle_t battery_cali;
static uint32_t last_activity;
static uint32_t last_battery_read;
static uint32_t next_moment;
static bool tracking_touch;
static bool screen_asleep;
static uint8_t screen_brightness = 255;
static bool waking_up;
static uint32_t wake_started;
static uint8_t wake_brightness;
static int sleep_amount;
static int battery_shown = -1;
static i2c_master_dev_handle_t bmi160_device;
static bool bmi160_ok;
static uint32_t shake_until;
static int inertial_x;
static int inertial_y;
static int tilt_x;
static int tilt_y;
static uint32_t last_environment_read;
static uint32_t last_environment_reaction;
static double ambient_temperature = 23.0;
static double ambient_humidity = 45.0;
static bool environment_ok;
static uint32_t touch_pressed_at;
static uint32_t last_tap_at;
static bool hold_handled;
static bool gesture_used;
static int secret_step;
static uint32_t secret_step_at;
static bool face_down;
static uint32_t face_down_since;

enum BibiSound {
    SOUND_TOUCH = 0,
    SOUND_HAPPY,
    SOUND_SURPRISE,
    SOUND_ANGRY,
    SOUND_SLEEP,
    SOUND_SECRET,
    SOUND_CURIOUS,
    SOUND_TEST,
    SOUND_EAT,
    SOUND_REFUSE,
    SOUND_SAD,
    SOUND_SPLASH,
};

void start_bibi_sound(int sound);

static void force_emotion(PetMood mood, uint32_t duration_ms, int sound = -1) {
    pet_show(mood, duration_ms);
    next_moment = lv_tick_get() + duration_ms + lv_rand(4000, 8000);
    if (sound >= 0) start_bibi_sound(sound);
}

// ------------------------------------------------------------------ the pet
// The rules live in tama.cpp; this file stores the state, shows it and turns
// touches and care buttons into care actions.

static tama::State tama_state;
static int64_t clock_base;   // wall time at boot, used until SNTP knows the time
static uint32_t last_tama_save;
static int egg_taps;
static bool care_open;     // the care screen
static bool status_open;   // the status screen
static bool games_open;    // the game picker
static bool alarmed[tama::need_count];

// "Угадайка": five rounds of guessing which way the puppy will look.
struct GuessGame {
    bool active;
    bool waiting;   // for the player's tap
    int round;
    int wins;
    uint32_t next_at;
};
static GuessGame guess;

// Any pet screen or game that covers the puppy.
static bool pet_panel_open() { return care_open || status_open || games_open || catch_game_running(); }
static lv_timer_t *couple_notice_timer;
static void tama_refresh();

// Unix time. Before the network clock is known, continue from the last saved
// moment, so the needs keep falling while BIBI runs without Wi-Fi.
static int64_t wall_now() {
    const time_t now = time(nullptr);
    if (now > 1700000000) return now;
    return clock_base + esp_timer_get_time() / 1000000;
}

static void init_storage() {
    esp_err_t init = nvs_flash_init();
    if (init == ESP_ERR_NVS_NO_FREE_PAGES || init == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        init = nvs_flash_init();
    }
    if (init != ESP_OK) ESP_LOGE("BIBI", "NVS: %s", esp_err_to_name(init));
}

static void save_tama() {
    nvs_handle_t handle;
    if (nvs_open("tama", NVS_READWRITE, &handle) != ESP_OK) return;
    if (nvs_set_blob(handle, "state", &tama_state, sizeof(tama_state)) == ESP_OK) nvs_commit(handle);
    nvs_close(handle);
    last_tama_save = lv_tick_get();
}

static void load_tama() {
    bool loaded = false;
    nvs_handle_t handle;
    if (nvs_open("tama", NVS_READONLY, &handle) == ESP_OK) {
        size_t size = sizeof(tama_state);
        loaded = nvs_get_blob(handle, "state", &tama_state, &size) == ESP_OK && size == sizeof(tama_state) &&
                 tama::valid(tama_state);
        nvs_close(handle);
    }
    // 2026-01-01 when nothing is known; a new egg does not age anyway.
    clock_base = loaded ? tama_state.updated : 1767225600;
    if (!loaded) {
        tama_state = tama::new_egg(wall_now());
        save_tama();
    }
    ESP_LOGI("TAMA", "Pet %s, phase %d", loaded ? "loaded" : "created", static_cast<int>(tama_state.phase));
}

static bool pet_alive() { return tama_state.phase == tama::Phase::alive; }
static bool pet_sleeping() { return pet_alive() && tama_state.asleep; }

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

static int battery_percent() {
    int total_mv = 0;
    for (int i = 0; i < 8; ++i) {
        int raw = 0;
        int millivolts = 0;
        if (adc_oneshot_read(battery_adc, ADC_CHANNEL_3, &raw) != ESP_OK ||
            adc_cali_raw_to_voltage(battery_cali, raw, &millivolts) != ESP_OK) return -1;
        total_mv += millivolts;
    }
    // The ADC sees half of the cell voltage through the board divider.
    return lipo_percent((total_mv / 8) * 2);
}

static void update_battery(uint32_t now) {
    last_battery_read = now;
    const int percent = battery_percent();
    if (percent >= 0 && (battery_shown < 0 || percent - battery_shown >= 2 || battery_shown - percent >= 2)) {
        battery_shown = percent;
        ui::set_battery(percent);
    }
}

static void set_brightness(uint8_t brightness) {
    if (brightness == screen_brightness) return;
    Lcd_SetBacklight(brightness);
    screen_brightness = brightness;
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

static void start_awake_cycle(uint32_t now) {
    next_moment = now + lv_rand(2500, 5000);
}

// Now and then the idle puppy shows a small feeling of its own.
static void update_moment(uint32_t now, uint32_t idle_ms) {
    if (static_cast<int32_t>(now - next_moment) < 0 || idle_ms + 2500 >= sleep_start_ms) return;
    next_moment = now + lv_rand(6000, 12000);
    tama::Need need;
    if (!pet_alive() || tama_state.asleep || tama::most_wanted(tama_state, need)) return;
    const uint32_t choice = lv_rand(0, 99);
    if (choice < 40) pet_show(PetMood::curious, 1800);
    else if (choice < 75) pet_show(PetMood::happy, 1500);
    else if (choice < 90) pet_show(PetMood::excited, 1300);
}

static lv_obj_t *&settings_panel = ui::settings_panel;
static lv_obj_t *&pairing_panel = ui::pairing_panel;
static lv_obj_t *&pairing_qr = ui::pairing_qr;
static lv_obj_t *&pairing_title = ui::pairing_title;
static lv_obj_t *&pairing_instruction = ui::pairing_instruction;
static lv_obj_t *&pairing_code_label = ui::pairing_code_label;
static lv_obj_t *&pairing_hint = ui::pairing_hint;
static lv_obj_t *&pairing_qr_card = ui::pairing_qr_card;
static lv_obj_t *&pairing_success_panel = ui::welcome_panel;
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
static bool pairing_unlocking;
static uint32_t pairing_wait_started;
static bool pairing_wait_notified;
static bool wifi_setup_open;
static bool wifi_startup_wait;
static uint32_t wifi_startup_time;
static char wifi_setup_password[9];
static bool wifi_qr_is_url;
static bool wifi_qr_visible;
static int volume = 65;
static bool update_open;
static std::atomic_bool ui_resting{false};
static constexpr gpio_num_t settings_key = GPIO_NUM_17; // PWR sense; GPIO18 holds power.

bool bibi_ui_resting() { return ui_resting.load(); }

static uint8_t awake_brightness() {
    // A sleeping puppy dims the screen; with the light off it is nearly dark.
    if (!pet_sleeping()) return 255;
    return tama_state.light_on ? 170 : 35;
}

static void animate_pet(lv_timer_t *) {
    ui_resting = screen_asleep && !photo_sync_is_open() && !settings_open && !pairing_open &&
                 !wifi_setup_open && !wifi_startup_wait && !reset_open && !update_open && !pet_panel_open();
    if (photo_sync_is_open() || settings_open || pairing_open || wifi_setup_open || wifi_startup_wait ||
        update_open || pet_panel_open()) return;
    const uint32_t now = lv_tick_get();
    if (screen_asleep) return;
    const uint32_t idle_ms = tracking_touch ? 0 : now - last_activity;
    if (idle_ms >= idle_timeout_ms) {
        set_brightness(0);
        sleep_amount = 1000;
        screen_asleep = true;
        return;
    }
    if (now - last_battery_read >= battery_interval_ms) update_battery(now);

    int sleep = 0;
    if (idle_ms >= sleep_start_ms) {
        // Drowsiness first lowers the eyelids, then the eyes close.
        const uint32_t elapsed = idle_ms - sleep_start_ms;
        const int lower = smooth_progress(elapsed, 900);
        const int close = elapsed > 900 ? smooth_progress(elapsed - 900, eyelid_close_ms - 900) : 0;
        sleep = LV_MAX(lower * 4 / 10, close);
        sleep_amount = sleep;
        const int fade = smooth_progress(elapsed, sleep_fade_ms);
        set_brightness(1 + (awake_brightness() - 1) * (1000 - fade) / 1000);
    } else if (waking_up) {
        const int progress = smooth_progress(now - wake_started, 320);
        sleep = blend(sleep_amount, 0, progress);
        set_brightness(blend(wake_brightness, awake_brightness(), progress));
        waking_up = progress < 1000;
    } else {
        set_brightness(awake_brightness());
        if (static_cast<int32_t>(shake_until - now) <= 0 && !guess.active) update_moment(now, idle_ms);
    }
    if (pet_sleeping()) sleep = 1000;
    pet_update(now, sleep);
}

void start_speaker_test();

static void open_care();
static void hatch_egg();
static void guess_tap(int x);
static void end_guess(bool counted);

static void bibi_touch(lv_event_t *event) {
    if (update_open) {
        if (lv_event_get_code(event) == LV_EVENT_PRESSED) {
            screen_asleep = false;
            set_brightness(255);
        }
        return;
    }
    if (pairing_open || wifi_setup_open || wifi_startup_wait || photo_pairing_locked()) return;
    const auto code = lv_event_get_code(event);
    if (code == LV_EVENT_GESTURE_UP) {
        // Swipe up opens the care screen.
        if (!screen_asleep && pet_alive() && !guess.active) {
            gesture_used = true;
            open_care();
        }
        return;
    }
    if (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING &&
        code != LV_EVENT_RELEASED && code != LV_EVENT_PRESS_LOST) return;
    const uint32_t now = lv_tick_get();
    if (code == LV_EVENT_PRESSED) {
        touch_pressed_at = now;
        hold_handled = false;
        gesture_used = false;
        if (!pet_sleeping()) start_bibi_sound(SOUND_TOUCH);
    }

    last_activity = now;
    tracking_touch = code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING;
    const bool waking = screen_asleep || screen_brightness < awake_brightness() || waking_up;
    if (waking && !waking_up) {
        waking_up = true;
        wake_started = last_activity;
        wake_brightness = screen_brightness;
        start_awake_cycle(last_activity);
    }
    if (screen_asleep) {
        screen_asleep = false;
        update_battery(last_activity);
        if (tama_state.phase == tama::Phase::egg) say("Постучи по яйцу");
    }
    if (tama_state.phase == tama::Phase::dead) return;  // the memorial screen has its own button
    if (guess.active) {
        if (code == LV_EVENT_RELEASED) {
            lv_point_t point;
            lv_indev_get_point(lv_indev_active(), &point);
            guess_tap(point.x);
        }
        return;
    }

    if (code == LV_EVENT_PRESSING && !hold_handled && !gesture_used && now - touch_pressed_at >= 850 &&
        pet_alive()) {
        hold_handled = true;
        if (tama_state.asleep) {
            say("Тсс, Биби спит");
        } else {
            // Stroking: a little fun, counted at most every 30 seconds.
            tama::care(tama_state, tama::Care::pet, wall_now());
            force_emotion(PetMood::happy, 1500, SOUND_HAPPY);
            tama_refresh();
        }
    }
    if ((code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) && !hold_handled && !gesture_used) {
        lv_point_t point;
        lv_indev_get_point(lv_indev_active(), &point);
        if (tama_state.phase == tama::Phase::egg) {
            ++egg_taps;
            pet_egg_tap();
            pet_set_egg(true, LV_MIN(4, egg_taps));
            haptics_pulse();
            if (egg_taps >= 5) hatch_egg();
        } else if (tama_state.asleep) {
            // A light tap does not wake a sleeping puppy; the care screen does.
        } else if (pet_is_want(point.x, point.y)) {
            open_care();
        } else if (now - last_tap_at < 430) {
            force_emotion(PetMood::excited, 1700, SOUND_HAPPY);
            last_tap_at = 0;
        } else {
            last_tap_at = now;
            if (pet_is_nose(point.x, point.y)) pet_show(PetMood::boop, 900);
            if (secret_step == 3 && now - secret_step_at < 3500) {
                secret_step = 0;
                tama::care(tama_state, tama::Care::pet, wall_now());
                force_emotion(PetMood::love, 2800, SOUND_SECRET);
            }
        }
    }
    if (!tracking_touch || tama_state.asleep) {
        pet_release_look();
        return;
    }
    lv_point_t point;
    lv_indev_get_point(lv_indev_active(), &point);
    pet_look(point.x, point.y);
}

static void log_memory(lv_timer_t *) {
    const uint32_t internal = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    ESP_LOGI("BIBI", "Free heap: internal=%zu bytes, PSRAM=%zu bytes",
             heap_caps_get_free_size(internal), heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

[[maybe_unused]] static void check_bmi160() {
    bool found = false;
    const auto bus = i2c_dev.Get_I2cBusHandle();
    for (uint16_t address = 0x68; address <= 0x69; ++address) {
        auto result = i2c_master_probe(bus, address, 50);
        if (result != ESP_OK) {
            ESP_LOGW("BMI160", "I2C 0x%02X: %s", address, esp_err_to_name(result));
            continue;
        }
        i2c_device_config_t config = {};
        config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
        config.device_address = address;
        config.scl_speed_hz = 100000;
        i2c_master_dev_handle_t device = nullptr;
        result = i2c_master_bus_add_device(bus, &config, &device);
        if (result != ESP_OK) {
            ESP_LOGW("BMI160", "I2C 0x%02X setup: %s", address, esp_err_to_name(result));
            continue;
        }
        const uint8_t reg = 0x00;
        uint8_t id = 0;
        result = i2c_master_transmit_receive(device, &reg, 1, &id, 1, 50);
        i2c_master_bus_rm_device(device);
        const bool match = result == ESP_OK && id == 0xD1;
        found |= match;
        ESP_LOGI("BMI160", "I2C 0x%02X: %s, chip ID 0x%02X%s",
                 address, esp_err_to_name(result), id, match ? " (BMI160 confirmed)" : "");
    }
    if (!found) ESP_LOGW("BMI160", "BMI160 not confirmed");
}

static bool init_bmi160() {
    const auto bus = i2c_dev.Get_I2cBusHandle();
    uint16_t address = 0;
    for (uint16_t candidate = 0x68; candidate <= 0x69; ++candidate) {
        if (i2c_master_probe(bus, candidate, 50) == ESP_OK) {
            address = candidate;
            break;
        }
    }
    if (!address) return false;
    i2c_device_config_t config = {};
    config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    config.device_address = address;
    config.scl_speed_hz = 100000;
    if (i2c_master_bus_add_device(bus, &config, &bmi160_device) != ESP_OK) return false;
    const uint8_t chip_reg = 0x00;
    uint8_t chip_id = 0;
    if (i2c_master_transmit_receive(bmi160_device, &chip_reg, 1, &chip_id, 1, 50) != ESP_OK || chip_id != 0xD1) {
        i2c_master_bus_rm_device(bmi160_device);
        bmi160_device = nullptr;
        return false;
    }
    // Accelerometer normal mode; default range remains +/-2 g.
    const uint8_t normal_mode[] = {0x7E, 0x11};
    if (i2c_master_transmit(bmi160_device, normal_mode, sizeof(normal_mode), 50) != ESP_OK) {
        i2c_master_bus_rm_device(bmi160_device);
        bmi160_device = nullptr;
        return false;
    }
    vTaskDelay(pdMS_TO_TICKS(10) + 1);
    ESP_LOGI("BMI160", "Ready at I2C 0x%02X; shake reaction enabled", address);
    return true;
}

static void bmi160_tick(lv_timer_t *) {
    if (photo_sync_is_open() || wifi_setup_open || wifi_startup_wait || pairing_open || photo_pairing_locked()) return;
    const uint32_t now = lv_tick_get();
    // A sleeping puppy or an egg does not react to being moved.
    const bool reacts = pet_alive() && !tama_state.asleep && !pet_panel_open() && !settings_open;
    if (!bmi160_ok || !bmi160_device) {
        static uint32_t last_retry = 0;
        if (now - last_retry >= 2000) {
            last_retry = now;
            if (bmi160_device) {
                i2c_master_bus_rm_device(bmi160_device);
                bmi160_device = nullptr;
            }
            bmi160_ok = init_bmi160();
        }
        return;
    }
    const uint8_t accel_reg = 0x12;
    uint8_t data[6] = {};
    if (i2c_master_transmit_receive(bmi160_device, &accel_reg, 1, data, sizeof(data), 25) != ESP_OK) {
        bmi160_ok = false;
        i2c_master_bus_rm_device(bmi160_device);
        bmi160_device = nullptr;
        return;
    }
    const int16_t x = static_cast<int16_t>((data[1] << 8) | data[0]);
    const int16_t y = static_cast<int16_t>((data[3] << 8) | data[2]);
    const int16_t z = static_cast<int16_t>((data[5] << 8) | data[4]);
    static int16_t previous_x = x, previous_y = y, previous_z = z;
    static uint32_t last_shake = 0;
    const int jerk = abs(static_cast<int>(x) - previous_x) +
        abs(static_cast<int>(y) - previous_y) + abs(static_cast<int>(z) - previous_z);
    previous_x = x;
    previous_y = y;
    previous_z = z;
    // Low-pass gravity vector, then a second slower filter for physical-looking inertia.
    tilt_x += (static_cast<int>(x) - tilt_x) / 5;
    tilt_y += (static_cast<int>(y) - tilt_y) / 5;
    const int target_x = LV_CLAMP(-20, -tilt_x / 700, 20);
    const int target_y = LV_CLAMP(-14, tilt_y / 950, 14);
    inertial_x += (target_x - inertial_x) / 4;
    inertial_y += (target_y - inertial_y) / 4;
    pet_lean(inertial_x * 5, inertial_y * 7);
    if (catch_game_running()) {
        // The tilt steers the bowl; nothing else reacts meanwhile.
        catch_game_tilt(LV_CLAMP(-100, -tilt_x * 100 / 7000, 100));
        last_activity = now;
        return;
    }
    if (guess.active) return;

    if (jerk > 23000 && now - last_shake > 1700 && tama_state.phase != tama::Phase::dead && !pet_panel_open() &&
        !settings_open) {
        last_shake = now;
        shake_until = now + 1450;
        // Shaken three times within 12 s, the puppy stops finding it funny.
        static uint32_t shakes[2];
        const bool too_much = shakes[0] && now - shakes[0] < 12000;
        shakes[0] = shakes[1];
        shakes[1] = now;
        if (tama_state.phase == tama::Phase::egg) {
            pet_egg_tap();
        } else {
            if (tama_state.asleep) {
                // Shaking wakes a sleeping puppy, and it is not pleased.
                tama::care(tama_state, tama::Care::wake, wall_now());
                save_tama();
                say("Биби проснулся");
                tama_refresh();
            }
            pet_shake(100);
            force_emotion(too_much || tama_state.asleep ? PetMood::grumpy : PetMood::dizzy,
                          too_much ? 4000 : 2400, SOUND_ANGRY);
        }
        last_activity = now;
        tracking_touch = false;
        if (screen_asleep) {
            screen_asleep = false;
            set_brightness(255);
        }
        ESP_LOGI("BMI160", "Shake detected (jerk=%d)", jerk);
    }

    // Pick-up / sudden movement without a full shake.
    static uint32_t last_pickup = 0;
    if (jerk > 8500 && jerk <= 23000 && now - last_pickup > 2500 && reacts &&
        static_cast<int32_t>(shake_until - now) <= 0) {
        last_pickup = now;
        last_activity = now;
        force_emotion(PetMood::surprised, 1250, SOUND_SURPRISE);
        pet_shake(35);
        if (screen_asleep) {
            screen_asleep = false;
            waking_up = true;
            wake_started = now;
            wake_brightness = screen_brightness;
        }
    }

    // Learn which Z direction means screen-up on this particular mounting.
    static int screen_up_sign = 0;
    static int orientation_samples = 0;
    if (!screen_up_sign && abs(static_cast<int>(z)) > 9000 && ++orientation_samples >= 8)
        screen_up_sign = z >= 0 ? 1 : -1;
    // Face-down is an intentional sleep gesture; turning back wakes BIBI.
    const bool now_face_down = screen_up_sign && static_cast<int>(z) * screen_up_sign < -10500;
    if (now_face_down && !face_down && !face_down_since) face_down_since = now;
    if (now_face_down && !face_down && now - face_down_since > 650) {
        face_down = true;
        start_bibi_sound(SOUND_SLEEP);
        set_brightness(0);
        screen_asleep = true;
        waking_up = false;
    } else if (!now_face_down && face_down) {
        face_down = false;
        face_down_since = 0;
        screen_asleep = false;
        waking_up = true;
        wake_started = now;
        wake_brightness = 0;
        last_activity = now;
        if (reacts) force_emotion(PetMood::surprised, 1100, SOUND_SURPRISE);
    } else if (!now_face_down) face_down_since = 0;

    // Secret gesture: left -> right -> left, then tap the screen.
    const int side = tilt_x < -8500 ? -1 : tilt_x > 8500 ? 1 : 0;
    static int previous_side = 0;
    if (side && side != previous_side) {
        if (now - secret_step_at > 3000) secret_step = 0;
        const int expected = secret_step == 0 ? -1 : secret_step == 1 ? 1 : -1;
        secret_step = side == expected ? secret_step + 1 : (side == -1 ? 1 : 0);
        secret_step_at = now;
        previous_side = side;
        if (secret_step < 3 && now - last_pickup > 900) {
            if (reacts) force_emotion(PetMood::curious, 650, SOUND_CURIOUS);
            last_pickup = now;
        }
    } else if (!side) previous_side = 0;
}

static uint8_t sht_crc(const uint8_t *data) {
    uint8_t crc = 0xff;
    for (int i = 0; i < 2; ++i) {
        crc ^= data[i];
        for (int j = 0; j < 8; ++j)
            crc = (crc << 1) ^ ((crc & 0x80) ? 0x31 : 0);
    }
    return crc;
}

static bool read_sht40(double &temperature, double &humidity) {
    const auto bus = i2c_dev.Get_I2cBusHandle();
    for (uint16_t address = 0x44; address <= 0x46; ++address) {
        auto result = i2c_master_probe(bus, address, 50);
        if (result != ESP_OK) {
            ESP_LOGW("SHT40", "I2C 0x%02X: %s", address, esp_err_to_name(result));
            continue;
        }
        i2c_device_config_t config = {};
        config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
        config.device_address = address;
        config.scl_speed_hz = 100000;
        i2c_master_dev_handle_t device = nullptr;
        result = i2c_master_bus_add_device(bus, &config, &device);
        if (result != ESP_OK) continue;
        const uint8_t command = 0xfd;
        uint8_t data[6] = {};
        result = i2c_master_transmit(device, &command, 1, 50);
        if (result == ESP_OK) {
            vTaskDelay(pdMS_TO_TICKS(20) + 1);
            result = i2c_master_receive(device, data, sizeof(data), 50);
        }
        i2c_master_bus_rm_device(device);
        if (result != ESP_OK || sht_crc(data) != data[2] || sht_crc(data + 3) != data[5]) {
            ESP_LOGW("SHT40", "I2C 0x%02X: invalid measurement (%s)", address, esp_err_to_name(result));
            continue;
        }
        const double temp = -45.0 + 175.0 * ((data[0] << 8) | data[1]) / 65535.0;
        const double rh = -6.0 + 125.0 * ((data[3] << 8) | data[4]) / 65535.0;
        // One-point comparison: SHT40 25.9 C / 49.7 %RH, reference 23.7 C / 41.0 %RH.
        constexpr double temperature_offset_c = -2.2;
        constexpr double humidity_offset_points = -8.7;
        temperature = temp + temperature_offset_c;
        const double corrected_rh = rh + humidity_offset_points;
        humidity = corrected_rh < 0 ? 0.0 : corrected_rh > 100 ? 100.0 : corrected_rh;
        return true;
    }
    return false;
}

// Russian plural of "день" for n.
static const char *days_word(int n);

static void tama_levels(int levels[tama::need_count]) {
    for (int i = 0; i < tama::need_count; ++i) levels[i] = static_cast<int>(std::lround(tama_state.need[i]));
}

static const char *const form_names[tama::form_count] = {
    "Малыш", "Щенок", "Подросток", "Хулиган", "Золотце", "Пятныш", "Рыжик", "Шоколадка", "Лохматик"};
static const char *const stage_names[] = {"Малыш", "Ребёнок", "Подросток", "Взрослый", "Старичок"};

static PetMood base_mood_for_needs() {
    if (tama_state.misbehaving) return PetMood::naughty;
    if (tama_state.asleep) return PetMood::sleepy;
    tama::Need need;
    if (!tama::most_wanted(tama_state, need)) return tama_state.poops >= 3 ? PetMood::sad : PetMood::idle;
    switch (need) {
        case tama::Need::health: return PetMood::sick;
        case tama::Need::food: return PetMood::hungry;
        case tama::Need::fun: return PetMood::sad;
        case tama::Need::energy: return PetMood::sleepy;
        case tama::Need::clean: return PetMood::idle;  // the mud on its fur says enough
    }
    return PetMood::idle;
}

// What the thought bubble asks for, most urgent first.
static int want_icon_for_needs() {
    using icons::Icon;
    if (tama::sick(tama_state)) return static_cast<int>(Icon::medicine);
    if (tama_state.misbehaving) return static_cast<int>(Icon::exclaim);
    if (tama_state.asleep) return tama_state.light_on ? static_cast<int>(Icon::lamp) : -1;
    tama::Need need;
    if (tama::most_wanted(tama_state, need)) {
        switch (need) {
            case tama::Need::food: return static_cast<int>(Icon::bowl);
            case tama::Need::fun: return static_cast<int>(Icon::games);
            case tama::Need::energy: return static_cast<int>(Icon::moon);
            case tama::Need::clean: return static_cast<int>(Icon::bubbles);
            case tama::Need::health: return static_cast<int>(Icon::medicine);
        }
    }
    return tama_state.poops >= 2 ? static_cast<int>(Icon::broom) : -1;
}

static void show_memorial() {
    const int days = tama::age_days(tama_state, wall_now());
    char text[128];
    if (tama_state.death == tama::Death::old_age) {
        std::snprintf(text, sizeof(text), "Прожил долгую жизнь: %d %s.\nПоколение %d", days, days_word(days),
                      tama_state.generation);
    } else {
        const char *cause = tama_state.death == tama::Death::hunger ? "еды" :
                            tama_state.death == tama::Death::sadness ? "внимания" :
                            tama_state.death == tama::Death::dirt ? "чистоты" : "лечения";
        if (days == 0) std::snprintf(text, sizeof(text), "Прожил меньше дня. Ему не хватило %s.", cause);
        else std::snprintf(text, sizeof(text), "Прожил %d %s. Ему не хватило %s.", days, days_word(days), cause);
    }
    // Called every second while the memorial shows; unchanged text is not redrawn.
    if (std::strcmp(lv_label_get_text(ui::memorial_text), text) == 0) return;
    lv_label_set_text(ui::memorial_title, "Биби на радуге");
    lv_label_set_text(ui::memorial_text, text);
}

// Shows the pet state on the home screen: egg, puppy or memorial.
static void tama_refresh() {
    const bool egg = tama_state.phase == tama::Phase::egg;
    const bool dead = tama_state.phase == tama::Phase::dead;
    pet_set_visible(!dead);
    pet_set_egg(egg, LV_MIN(4, egg_taps));
    lv_obj_set_hidden(ui::memorial_panel, !dead);
    lv_obj_set_hidden(ui::needs_layer, !pet_alive());
    lv_obj_set_hidden(ui::care_hint, !pet_alive() || guess.active);
    if (dead) show_memorial();
    if (!pet_alive()) {
        pet_want(-1);
        pet_set_poops(0);
        return;
    }
    pet_set_form(static_cast<int>(tama_state.form));
    pet_set_age(tama_state.stage <= tama::Stage::child ? PetAge::young :
                tama_state.stage == tama::Stage::senior ? PetAge::old : PetAge::grown);
    int levels[tama::need_count];
    tama_levels(levels);
    ui::set_needs(levels);
    pet_set_poops(tama_state.poops);
    if (!guess.active) {
        pet_set_base(base_mood_for_needs());
        pet_want(want_icon_for_needs());
    }
    // Mud shows up once the puppy is less than 60 % clean.
    pet_set_dirt(LV_CLAMP(0, (60 - levels[static_cast<int>(tama::Need::clean)]) * 100 / 60, 100));
}

static void age_text(char *text, size_t size) {
    const int days = tama::age_days(tama_state, wall_now());
    const char *stage = stage_names[static_cast<int>(tama_state.stage)];
    if (days == 0) std::snprintf(text, size, "%s, первый день", stage);
    else std::snprintf(text, size, "%s, %d %s", stage, days, days_word(days));
}

static void refresh_care_panel() {
    ui::CareView view = {};
    tama_levels(view.levels);
    view.asleep = tama_state.asleep;
    view.light_on = tama_state.light_on;
    view.sick = tama::sick(tama_state);
    view.misbehaving = tama_state.misbehaving;
    view.poops = tama_state.poops;
    view.discipline = static_cast<int>(tama_state.discipline);
    ui::set_care(view);
    lv_label_set_text(ui::care_name, form_names[static_cast<int>(tama_state.form)]);
    char age[48];
    age_text(age, sizeof(age));
    lv_label_set_text(ui::care_age, age);
    tama::Need need;
    const char *status = "Всё хорошо";
    uint32_t color = ui::good;
    if (tama::sick(tama_state)) {
        status = "Болеет";
        color = ui::love;
    } else if (tama_state.misbehaving) {
        status = "Капризничает";
        color = ui::accent;
    } else if (tama_state.asleep) {
        status = tama_state.light_on ? "Спит при свете" : "Спит";
        color = tama_state.light_on ? ui::accent : ui::muted;
    } else if (tama::most_wanted(tama_state, need)) {
        static const char *const wants[] = {"Хочет есть", "Скучает", "Устал", "Хочет помыться", "Болеет"};
        status = wants[static_cast<int>(need)];
        color = ui::accent;
    } else if (tama_state.poops) {
        status = "Надо убрать";
        color = ui::accent;
    }
    lv_label_set_text(ui::care_status, status);
    lv_obj_set_style_text_color(ui::care_status, lv_color_hex(color), 0);
}

static void refresh_status_panel() {
    char age[48], weight[16];
    age_text(age, sizeof(age));
    std::snprintf(weight, sizeof(weight), "%.1f кг", tama_state.weight);
    for (char *c = weight; *c; ++c)
        if (*c == '.') *c = ',';
    ui::set_status({form_names[static_cast<int>(tama_state.form)], age, weight,
                    static_cast<int>(tama::level(tama_state, tama::Need::food)),
                    static_cast<int>(tama::level(tama_state, tama::Need::fun)),
                    static_cast<int>(tama_state.discipline), tama_state.generation, tama_state.mistakes});
}

static void show_pet_panel(lv_obj_t *panel) {
    for (lv_obj_t *other : {ui::care_panel, ui::status_panel, ui::games_panel})
        lv_obj_set_hidden(other, other != panel);
    care_open = panel == ui::care_panel;
    status_open = panel == ui::status_panel;
    games_open = panel == ui::games_panel;
    if (panel) lv_obj_move_foreground(panel);
    last_activity = lv_tick_get();
    tracking_touch = false;
    pet_release_look();
}

static void open_care() {
    if (pet_panel_open() || !pet_alive()) return;
    tama::advance(tama_state, wall_now());
    refresh_care_panel();
    show_pet_panel(ui::care_panel);
    set_brightness(255);
    haptics_pulse();
}

// Closes the care, status and games screens (not a running catch game).
static void close_care() {
    if (!care_open && !status_open && !games_open) return;
    show_pet_panel(nullptr);
    start_awake_cycle(last_activity);
}

// Asks the rules whether the puppy would play now, without changing anything.
static tama::Result play_check() {
    tama::State probe = tama_state;
    return tama::care(probe, tama::Care::game_lost, wall_now());
}

static void refusal(tama::Result result, tama::Care care) {
    using tama::Result;
    if (result == Result::asleep) {
        say("Тсс, Биби спит");
        return;
    }
    const char *why = result == Result::not_hungry ? (care == tama::Care::treat ? "Хватит вкусняшек" : "Биби не голоден") :
                      result == Result::too_tired ? "Биби устал играть" :
                      result == Result::not_tired ? "Биби не хочет спать" :
                      result == Result::not_sick ? "Биби здоров" :
                      result == Result::nothing ? "Тут чисто" :
                      result == Result::naughty ? "Биби капризничает" : nullptr;
    force_emotion(result == Result::too_tired ? PetMood::sleepy :
                  result == Result::naughty ? PetMood::naughty : PetMood::refuse, 1600, SOUND_REFUSE);
    if (why) say(why);
}

static void game_result(bool won, const char *text) {
    tama::care(tama_state, won ? tama::Care::game_won : tama::Care::game_lost, wall_now());
    save_tama();
    last_activity = lv_tick_get();
    start_awake_cycle(last_activity);
    force_emotion(won ? PetMood::excited : PetMood::sad, 2200, won ? SOUND_SECRET : SOUND_REFUSE);
    say(text);
    tama_refresh();
}

static void start_guess_round() {
    guess.waiting = true;
    pet_release_look();
    pet_show(PetMood::curious, 60000);
    lv_obj_set_hidden(ui::game_arrows, false);
    lv_label_set_text_fmt(ui::game_label, "%d : %d", guess.wins, guess.round - guess.wins);
}

static void start_guess() {
    close_care();
    guess = {true, false, 0, 0, 0};
    lv_obj_set_hidden(ui::clock_label, true);
    lv_obj_set_hidden(ui::game_label, false);
    lv_obj_set_hidden(ui::care_hint, true);
    pet_want(-1);
    say("Куда он посмотрит?");
    start_guess_round();
}

static void end_guess(bool counted) {
    if (!guess.active) return;
    const int wins = guess.wins;
    guess.active = false;
    guess.waiting = false;
    lv_obj_set_hidden(ui::game_arrows, true);
    lv_obj_set_hidden(ui::game_label, true);
    lv_obj_set_hidden(ui::clock_label, false);
    pet_release_look();
    pet_show(PetMood::idle, 1);
    if (!counted) {
        tama_refresh();
        return;
    }
    char text[48];
    std::snprintf(text, sizeof(text), wins >= 3 ? "Победа! %d из 5" : "Не вышло: %d из 5", wins);
    game_result(wins >= 3, text);
}

static void guess_tap(int x) {
    if (!guess.waiting) return;
    guess.waiting = false;
    lv_obj_set_hidden(ui::game_arrows, true);
    const int chosen = x < 233 ? -1 : 1;
    const int looked = lv_rand(0, 1) ? 1 : -1;
    // Looking far to one side and holding it there while the round is judged.
    pet_look(looked < 0 ? 0 : 466, 150);
    const bool right = chosen == looked;
    if (right) ++guess.wins;
    ++guess.round;
    force_emotion(right ? PetMood::happy : PetMood::sad, 1100, right ? SOUND_HAPPY : SOUND_REFUSE);
    lv_label_set_text_fmt(ui::game_label, "%d : %d", guess.wins, guess.round - guess.wins);
    guess.next_at = lv_tick_get() + 1400;
}

static void guess_tick(lv_timer_t *) {
    if (!guess.active) return;
    if (screen_asleep) {
        end_guess(false);
        return;
    }
    if (guess.waiting || static_cast<int32_t>(lv_tick_get() - guess.next_at) < 0) return;
    if (guess.round >= 5) end_guess(true);
    else start_guess_round();
}

static void start_catch() {
    close_care();
    catch_game_start([](int caught, int dropped) {
        char text[48];
        // Most of the bones, and at least eight of them.
        const bool won = caught >= 8 && caught * 10 >= (caught + dropped) * 6;
        std::snprintf(text, sizeof(text), won ? "Поймал %d! Победа" : "Поймал %d. Ещё разок?", caught);
        game_result(won, text);
    }, [] { start_bibi_sound(SOUND_TOUCH); });
    set_brightness(255);
}

static void open_games() {
    const tama::Result check = play_check();
    if (check != tama::Result::done) {
        close_care();
        refusal(check, tama::Care::game_lost);
        return;
    }
    show_pet_panel(ui::games_panel);
}

static void do_care(ui::CareButton button) {
    using tama::Care;
    using tama::Result;
    if (button == ui::CareButton::games) {
        open_games();
        return;
    }
    Care care = Care::meal;
    switch (button) {
        case ui::CareButton::meal: care = Care::meal; break;
        case ui::CareButton::treat: care = Care::treat; break;
        case ui::CareButton::light:
            care = tama_state.asleep && !tama_state.light_on ? Care::wake : Care::sleep;
            break;
        case ui::CareButton::heal: care = Care::heal; break;
        case ui::CareButton::wash: care = Care::wash; break;
        case ui::CareButton::flush: care = Care::flush; break;
        case ui::CareButton::scold: care = Care::scold; break;
        case ui::CareButton::games: break;
    }
    const bool was_asleep = tama_state.asleep;
    close_care();
    const Result result = tama::care(tama_state, care, wall_now());
    save_tama();
    haptics_pulse();
    if (result == Result::done || result == Result::still_sick || result == Result::unfair) {
        switch (care) {
            case Care::meal:
                pet_prop(PetProp::bowl, 3200);
                force_emotion(PetMood::eating, 3200, SOUND_EAT);
                break;
            case Care::treat:
                pet_prop(PetProp::bone, 2400);
                force_emotion(PetMood::eating, 2400, SOUND_EAT);
                break;
            case Care::wash:
                force_emotion(PetMood::bath, 3200, SOUND_SPLASH);
                break;
            case Care::flush:
                force_emotion(PetMood::happy, 1500, SOUND_SPLASH);
                say("Чисто!");
                break;
            case Care::sleep:
                start_bibi_sound(SOUND_SLEEP);
                say(was_asleep ? "Свет выключен" : "Спокойной ночи");
                break;
            case Care::wake:
                force_emotion(PetMood::surprised, 1300, SOUND_SURPRISE);
                break;
            case Care::heal:
                force_emotion(PetMood::healed, 2800, SOUND_SECRET);
                if (result == Result::still_sick) say("Нужно ещё лекарство");
                break;
            case Care::scold:
                force_emotion(PetMood::sad, 1800, SOUND_REFUSE);
                say(result == Result::unfair ? "За что?" : "Биби понял");
                break;
            default:
                break;
        }
    } else {
        refusal(result, care);
    }
    tama_refresh();
}

static void hatch_egg() {
    egg_taps = 0;
    if (tama::care(tama_state, tama::Care::hatch, wall_now()) != tama::Result::done) return;
    save_tama();
    for (bool &alarm : alarmed) alarm = false;
    tama_refresh();
    force_emotion(PetMood::excited, 3000, SOUND_SECRET);
    say("Привет! Я Биби");
}

static void start_new_egg() {
    if (tama_state.phase != tama::Phase::dead) return;
    tama::care(tama_state, tama::Care::hatch, wall_now());
    egg_taps = 0;
    save_tama();
    tama_refresh();
    start_bibi_sound(SOUND_CURIOUS);
    say("Постучи по яйцу");
}

// Wakes the screen for something the puppy needs right now.
static void call_attention(const char *text, int sound) {
    const uint32_t now = lv_tick_get();
    last_activity = now;
    if (screen_asleep) {
        screen_asleep = false;
        waking_up = true;
        wake_started = now;
        wake_brightness = 0;
    }
    haptics_pulse();
    start_bibi_sound(sound);
    say(text);
}

static void tama_tick(lv_timer_t *) {
    if (photo_pairing_locked() || pairing_unlocking || wifi_startup_wait || wifi_setup_open) return;
    const uint32_t now = lv_tick_get();
    const bool was_alive = pet_alive();
    const auto stage = tama_state.stage;
    const bool was_naughty = tama_state.misbehaving;
    const bool was_dark_wanted = tama::calling(tama_state) && tama_state.asleep;
    const int poops = tama_state.poops;
    tama::advance(tama_state, wall_now());
    const bool quiet = settings_open || photo_sync_is_open() || pet_panel_open() || guess.active;
    if (was_alive && tama_state.phase == tama::Phase::dead) {
        save_tama();
        end_guess(false);
        catch_game_stop();
        close_care();
        tama_refresh();
        call_attention(tama_state.death == tama::Death::old_age ? "Биби прожил долгую жизнь" : "Биби ушёл на радугу",
                       SOUND_SAD);
        return;
    }
    if (pet_alive()) {
        if (tama_state.stage != stage) {
            save_tama();
            char text[48];
            if (tama_state.stage == tama::Stage::adult)
                std::snprintf(text, sizeof(text), "Биби вырос: %s!", form_names[static_cast<int>(tama_state.form)]);
            else if (tama_state.stage == tama::Stage::senior)
                std::snprintf(text, sizeof(text), "Биби стал старичком");
            else
                std::snprintf(text, sizeof(text), "Биби подрос!");
            tama_refresh();
            if (!quiet) {
                call_attention(text, SOUND_SECRET);
                force_emotion(PetMood::excited, 3000);
            }
        }
        // One alarm when a need runs low; it re-arms once the need recovers.
        static const char *const alarms[] = {"Биби голоден", "Биби скучает", "Биби устал", "Биби испачкался",
                                             "Биби заболел"};
        for (int i = 0; i < tama::need_count; ++i) {
            const auto need = static_cast<tama::Need>(i);
            const float value = tama::level(tama_state, need);
            const float low = need == tama::Need::health ? tama::sick_below : tama::low_below;
            if (!alarmed[i] && value < low && !(need == tama::Need::energy && tama_state.asleep)) {
                alarmed[i] = true;
                if (!quiet) call_attention(alarms[i], SOUND_SAD);
            } else if (alarmed[i] && value > low + 10) {
                alarmed[i] = false;
            }
        }
        if (!quiet) {
            if (tama_state.misbehaving && !was_naughty) call_attention("Биби капризничает", SOUND_CURIOUS);
            else if (tama::calling(tama_state) && tama_state.asleep && !was_dark_wanted)
                call_attention("Биби уснул. Выключи свет", SOUND_SLEEP);
            else if (tama_state.poops > poops && !screen_asleep) say("Биби накакал");
        }
    }
    // The meters move by about one percent every ten minutes; refreshing the
    // open care screen every few seconds is plenty.
    static unsigned ticks;
    if (++ticks % 5 == 0) {
        if (care_open) refresh_care_panel();
        if (status_open) refresh_status_panel();
    }
    tama_refresh();
    if (now - last_tama_save >= 10 * 60 * 1000) save_tama();
}

static void environment_tick(lv_timer_t *) {
    if (photo_pairing_locked() || pairing_unlocking || wifi_startup_wait || wifi_setup_open) return;
    const uint32_t now = lv_tick_get();
    if (now - last_environment_read < 15000) return;
    last_environment_read = now;
    double temperature, humidity;
    if (!read_sht40(temperature, humidity)) {
        environment_ok = false;
        return;
    }
    const double previous_temperature = ambient_temperature;
    ambient_temperature = temperature;
    ambient_humidity = humidity;
    const bool first = !environment_ok;
    environment_ok = true;
    if (first || now - last_environment_reaction < 60000 || photo_sync_is_open() || settings_open || care_open ||
        !pet_alive() || tama_state.asleep) return;
    if (temperature >= 28.0) {
        force_emotion(PetMood::hot, 3000, SOUND_SLEEP);
        last_environment_reaction = now;
    } else if (temperature <= 18.0) {
        force_emotion(PetMood::cold, 3000, SOUND_SURPRISE);
        last_environment_reaction = now;
    } else if (humidity >= 70.0 || std::fabs(temperature - previous_temperature) >= 2.0) {
        force_emotion(PetMood::curious, 1500, SOUND_CURIOUS);
        last_environment_reaction = now;
    }
}

void user_app_init(void) {
    init_storage();
    load_tama();
    haptics_init();
    photo_sync_init();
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
    bmi160_ok = init_bmi160();
    ESP_LOGI("BMI160", "Self-test: %s", bmi160_ok ? "ОК" : "FAILED");
}

void set_speaker_volume(int value);
static void show_activation_screen();
static void refresh_settings_values();

static void close_pairing_screen() {
    if (!pairing_open || photo_pairing_locked() || pairing_unlocking) return;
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
    ui::set_steps(ui::wifi_steps, photo_pairing_locked() ? 1 : 0, photo_pairing_locked() ? 2 : 0);
    lv_label_set_text(wifi_setup_title, "Wi-Fi");
    lv_label_set_text(wifi_setup_instruction,
        state == BibiWifiSetup::starting ? "Запускаем сеть Биби…" :
        state == BibiWifiSetup::connecting ? "Подключаемся к сети…" :
        state == BibiWifiSetup::connected ? "Сеть сохранена!" :
        state == BibiWifiSetup::bad_network ? "Проверь пароль Wi-Fi" :
        state == BibiWifiSetup::save_failed ? "Не удалось сохранить" :
        joined ? "Открой страницу по QR" : "Подключи телефон по QR");
    lv_label_set_text(wifi_setup_label, !show_qr ? "" : joined ? "http://192.168.4.1/" : "BIBI-Setup");
    char password_line[32];
    std::snprintf(password_line, sizeof(password_line), "Пароль %s", wifi_setup_password);
    lv_label_set_text(wifi_setup_hint, !show_qr ? "Статус будет на экране" :
                      joined ? "Или введи адрес в браузере" : password_line);
}

static void open_wifi_setup() {
    wifi_startup_wait = false;
    bibi_wifi_begin_setup(wifi_setup_password);
    settings_open = false;
    wifi_setup_open = true;
    wifi_qr_visible = false;
    lv_obj_set_hidden(settings_panel, true);
    lv_obj_set_hidden(wifi_setup_panel, false);
    lv_obj_move_foreground(wifi_setup_panel);
    lv_label_set_text(wifi_setup_footer, photo_pairing_locked() || !bibi_wifi_has_profiles() ?
                      "Биби продолжит сам" : "PWR — отмена");
    refresh_wifi_setup();
    set_brightness(255);
}

static void close_reset_screen() {
    reset_open = false;
    lv_obj_set_hidden(reset_panel, true);
    last_activity = lv_tick_get();
}

static void settings_tick(lv_timer_t *) {
    static bool raw = false, stable = false;
    static uint32_t edge = 0;
    const uint32_t now = lv_tick_get();
    const bool pressed = gpio_get_level(settings_key) == 0;
    bool toggle = false;
    if (raw != pressed) {
        raw = pressed;
        edge = now;
    } else if (stable != raw && now - edge >= 40) {
        stable = raw;
        toggle = stable;
    }
    if (update_open) {
        if (toggle) {
            screen_asleep = false;
            set_brightness(255);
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
            if (photo_pairing_locked()) show_activation_screen();
        } else if (toggle && !photo_pairing_locked() && bibi_wifi_has_profiles()) {
            close_wifi_setup();
        }
        return;
    }
    if (wifi_startup_wait) {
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
    if (photo_pairing_locked()) {
        if (toggle) {
            open_wifi_setup();
        } else if (pairing_open && !shown_pairing_code[0] && !pairing_wait_notified &&
                   now - pairing_wait_started >= 16000) {
            pairing_wait_notified = true;
            lv_label_set_text(pairing_instruction, bibi_wifi_ready() ?
                              "Сервер молчит. Пробуем ещё…" : "Подключаемся к Wi-Fi…");
        }
        return;
    }
    if (photo_sync_is_open()) return;
    if (catch_game_running()) {
        if (toggle) catch_game_stop();  // PWR ends the game without a result
        return;
    }
    if (guess.active && toggle) {
        end_guess(false);
        return;
    }
    if (care_open || status_open || games_open) {
        // PWR or a quiet while closes the pet screens.
        if (toggle) close_care();
        else if (now - last_activity >= idle_timeout_ms) {
            close_care();
            screen_asleep = true;
            set_brightness(0);
        }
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
        ESP_LOGI("BIBI", "Sensors: BMI160 %s, SHT40 %s", bmi160_ok ? "ok" : "error", environment_ok ? "ok" : "waiting");
        refresh_settings_values();
        lv_obj_update_layout(settings_panel);
        ui::scroll_settings_to(0, false);
    }
    if (!settings_open) start_awake_cycle(now);
}

void bibi_photo_visibility_changed(bool open) {
    const uint32_t now = lv_tick_get();
    if (open) {
        close_care();
        end_guess(false);
        catch_game_stop();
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

static void photo_button_tick(lv_timer_t *) {
    static bool sampled = false;
    static bool stable = false;
    static uint32_t changed_at = 0;
    const uint32_t now = lv_tick_get();
    const bool pressed = gpio_get_level(GPIO_NUM_0) == 0;
    if (pressed != sampled) {
        sampled = pressed;
        changed_at = now;
    } else if (stable != sampled && now - changed_at >= 40) {
        stable = sampled;
        if (stable && !wifi_setup_open && !wifi_startup_wait && !pairing_open &&
            !update_open && !photo_pairing_locked()) photo_sync_toggle();
    }
}

static void refresh_settings_values() {
    lv_label_set_text_fmt(ui::volume_value, "%d%%", volume);
    static const char *const levels[] = {"Выкл", "Слабо", "Средне", "Сильно"};
    lv_label_set_text(ui::vibration_value, haptics_available() ? levels[haptics_level()] : "Нет вибромотора");
}

static void show_activation_screen() {
    shown_pairing_code[0] = '\0';
    pairing_open = true;
    pairing_wait_started = lv_tick_get();
    pairing_wait_notified = false;
    ui::set_steps(ui::pairing_steps, 2, 2);
    lv_label_set_text(pairing_title, "Привязка");
    lv_label_set_text(pairing_instruction, photo_pairing_reset_pending() ?
                      "Отвязываем Биби…" : "Подключаемся к серверу…");
    lv_obj_set_hidden(pairing_qr_card, true);
    lv_label_set_text(pairing_code_label, "");
    lv_label_set_text(pairing_hint, "PWR — настроить Wi-Fi");
    lv_obj_set_hidden(pairing_panel, false);
    lv_obj_move_foreground(pairing_panel);
    set_brightness(255);
}

void ui::action(ui::Action id) {
    last_activity = lv_tick_get();
    switch (id) {
        case ui::Action::volume:
            volume = volume >= 100 ? 0 : (volume / 25 + 1) * 25;
            set_speaker_volume(volume);
            refresh_settings_values();
            start_speaker_test();
            break;
        case ui::Action::vibration:
            if (!haptics_available()) break;
            haptics_set_level((haptics_level() + 1) % 4);
            refresh_settings_values();
            haptics_pulse();
            break;
        case ui::Action::sound_test:
            start_speaker_test();
            break;
        case ui::Action::wifi_setup:
            open_wifi_setup();
            break;
        case ui::Action::my_bibi:
            settings_open = false;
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
        case ui::Action::care_close:
            close_care();
            break;
        case ui::Action::status_open:
            refresh_status_panel();
            show_pet_panel(ui::status_panel);
            break;
        case ui::Action::status_close:
            refresh_care_panel();
            show_pet_panel(ui::care_panel);
            break;
        case ui::Action::games_close:
            close_care();
            break;
        case ui::Action::game_guess:
            start_guess();
            break;
        case ui::Action::game_catch:
            start_catch();
            break;
        case ui::Action::new_egg:
            start_new_egg();
            break;
        default: {
            const auto index = static_cast<intptr_t>(id) - static_cast<intptr_t>(ui::Action::care_first);
            if (index >= 0 && index < ui::care_button_count) do_care(static_cast<ui::CareButton>(index));
            break;
        }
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

// The line under the face takes turns between "together", the next date and a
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
    return couple_notice && !settings_open && !pet_panel_open() && !guess.active && !wifi_setup_open && !wifi_startup_wait &&
           !pairing_open && !reset_open && !update_open && !photo_sync_is_open() &&
           lv_obj_is_hidden(couple_notice);
}

bool bibi_update_may_start() {
    if (!update_panel || update_open || settings_open || pet_panel_open() || guess.active || wifi_setup_open || wifi_startup_wait ||
        reset_open || pairing_unlocking || photo_sync_is_open() || !lv_obj_is_hidden(couple_notice))
        return false;
    // Install while nobody is looking, or while BIBI waits for activation.
    return screen_asleep || photo_pairing_locked();
}

void bibi_update_progress(int percent) {
    if (!update_panel) return;
    if (percent < 0) {
        update_open = false;
        lv_obj_set_hidden(update_panel, true);
        last_activity = lv_tick_get();
        if (!pairing_open) start_awake_cycle(last_activity);
        return;
    }
    if (!update_open) {
        update_open = true;
        lv_obj_set_hidden(update_panel, false);
        lv_obj_move_foreground(update_panel);
        // Keep a sleeping screen dark; a touch or PWR lights it up.
        if (!screen_asleep) set_brightness(255);
    }
    ui::set_update_progress(percent);
}

bool bibi_couple_notify(const char *kind, int together) {
    if (!couple_notice_timer || !bibi_photo_auto_ready()) return false;
    const bool dog = std::strcmp(kind, "dog") == 0;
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
        heart = !dog;
        std::snprintf(title, sizeof(title), "%s", dog ? "Пёс рад вам обоим!" :
                      std::strcmp(kind, "date") == 0 ? "Сегодня наш день!" : "Думаю о тебе");
    }
    const auto now = lv_tick_get();
    last_activity = now;
    screen_asleep = false;
    set_brightness(255);
    start_awake_cycle(now);
    if (dog) force_emotion(PetMood::excited, 3800, SOUND_CURIOUS);
    else if (std::strcmp(kind, "date") == 0) pet_show(PetMood::excited, 3600);
    else pet_show(PetMood::love, 3600);
    ui::show_notice(title, icon, heart);
    lv_timer_reset(couple_notice_timer);
    lv_timer_resume(couple_notice_timer);
    return true;
}

void bibi_pairing_lost() {
    if (reset_open) close_reset_screen();
    if (wifi_setup_open || wifi_startup_wait) return;  // Activation follows Wi-Fi setup.
    settings_open = false;
    lv_obj_set_hidden(settings_panel, true);
    lv_obj_set_hidden(couple_notice, true);
    show_activation_screen();
}

bool bibi_pairing_code_changed(const char *code) {
    if (!pairing_qr || wifi_startup_wait || wifi_setup_open) return false;
    if (std::strcmp(shown_pairing_code, code) == 0) return true;
    std::memcpy(shown_pairing_code, code, sizeof(shown_pairing_code));
    char url[sizeof(BIBI_WEB_URL) + sizeof("#pair=") + 8];
    std::snprintf(url, sizeof(url), "%s#pair=%s", BIBI_WEB_URL, code);
    lv_qrcode_set_data(pairing_qr, url);
    lv_obj_set_hidden(pairing_qr_card, false);
    lv_label_set_text(pairing_instruction, "Наведи камеру на QR");
    lv_label_set_text_fmt(pairing_code_label, "%.4s-%.4s", code, code + 4);
    lv_label_set_text(pairing_hint, "Или введи код на сайте");
    ESP_LOGI("BIBI_PAIR", "QR and activation code shown");
    return true;
}

bool bibi_pairing_confirmed(void) {
    if (!pairing_success_panel || wifi_startup_wait || wifi_setup_open) return false;
    close_wifi_setup();
    pairing_unlocking = true;
    lv_obj_set_hidden(pairing_panel, true);
    lv_obj_set_hidden(pairing_success_panel, false);
    lv_obj_move_foreground(pairing_success_panel);
    set_brightness(255);

    ui::play_welcome();
    lv_timer_t *finish = lv_timer_create([](lv_timer_t *) {
        pairing_unlocking = false;
        lv_obj_set_hidden(pairing_success_panel, true);
        close_pairing_screen();
    }, 2050, nullptr);
    lv_timer_set_repeat_count(finish, 1);
    return true;
}

void user_ui_init(void) {
    lv_obj_t *screen = lv_screen_active();
#if LV_USE_PERF_MONITOR
    // The round panel clips the debug FPS text, leaving stray white pixels.
    lv_sysmon_hide_performance(lv_display_get_default());
#endif
    lv_obj_set_scrollable(screen, false);
    lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);

    pet_init(screen);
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

    // One transparent touch target covers the whole face and battery indicator.
    lv_obj_t *touch_area = lv_obj_create(screen);
    lv_obj_remove_style_all(touch_area);
    lv_obj_set_size(touch_area, lv_pct(100), lv_pct(100));
    lv_obj_center(touch_area);
    lv_obj_set_scrollable(touch_area, false);
    lv_obj_set_clickable(touch_area, true);
    // Keep swipes here instead of passing them to the screen.
    lv_obj_set_gesture_bubble(touch_area, false);
    lv_obj_add_event_cb(touch_area, bibi_touch, LV_EVENT_ALL, nullptr);

    lv_timer_create(photo_button_tick, 20, nullptr);
    ui::build_panels(screen, BIBI_WEB_URL);
    catch_game_init(screen);
    lv_obj_add_event_cb(ui::settings_list, [](lv_event_t *) { last_activity = lv_tick_get(); },
                        LV_EVENT_SCROLL, nullptr);
    lv_obj_add_event_cb(update_panel, bibi_touch, LV_EVENT_PRESSED, nullptr);
    // A touch on the memorial screen wakes the display like one on the pet.
    lv_obj_add_event_cb(ui::memorial_panel, bibi_touch, LV_EVENT_PRESSED, nullptr);
    refresh_settings_values();
    lv_timer_create(settings_tick, 20, nullptr);

    last_activity = lv_tick_get();
    last_environment_read = last_activity - 15000;
    start_awake_cycle(last_activity);
    update_battery(last_activity);
    lv_timer_create(animate_pet, 25, nullptr);
    lv_timer_create(bmi160_tick, 40, nullptr);
    lv_timer_create(tama_tick, 1000, nullptr);
    lv_timer_create(guess_tick, 100, nullptr);
    lv_timer_create(environment_tick, 1000, nullptr);
    tama_refresh();
    if (tama_state.phase == tama::Phase::egg) say("Постучи по яйцу");
    lv_timer_t *memory_timer = lv_timer_create(log_memory, 1800, nullptr);
    lv_timer_set_repeat_count(memory_timer, 1);
    photo_sync_ui_init();
    if (!bibi_wifi_has_profiles()) {
        open_wifi_setup();
    } else if (photo_pairing_locked()) {
        wifi_startup_wait = true;
        wifi_startup_time = lv_tick_get();
        ui::set_steps(ui::wifi_steps, 1, 2);
        lv_label_set_text(wifi_setup_title, "Wi-Fi");
        lv_label_set_text(wifi_setup_instruction, "Подключаемся к Wi-Fi…");
        lv_label_set_text(wifi_setup_footer, "PWR — выбрать другую сеть");
        lv_obj_set_hidden(wifi_setup_qr_card, true);
        lv_obj_set_hidden(wifi_setup_panel, false);
        lv_obj_move_foreground(wifi_setup_panel);
    }
}
