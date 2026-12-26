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
#include "shop.h"
#include "family.h"
#include "album.h"
#include "room.h"
#include "goals.h"
#include "minigames.h"
#include "together.h"
#include "power_fx.h"
#include "update_fx.h"
#include <sys/time.h>
#include "driver/usb_serial_jtag.h"
#include "home_gift.h"
#include "home_view.h"
#include "pet_link.h"
#include "near.h"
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

// The flat of Sofa and Igor is the home screen; the old pet stays in the code
// (saved data, the shop and the games) but is not shown or ticked.
static constexpr bool home_mode = true;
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
// Manual sleep is latched separately from idle dimming and face-down sleep.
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

static void force_emotion(PetMood mood, uint32_t duration_ms) {
    pet_show(mood, duration_ms);
    next_moment = lv_tick_get() + duration_ms + lv_rand(4000, 8000);
}

// ------------------------------------------------------------------ the pet
// The rules live in tama.cpp; this file stores the state, shows it and turns
// touches and care buttons into care actions.

// tama_state is what the screen shows: this keychain's own puppy, or after the
// wedding the couple's puppy computed from `family` and the queued actions.
static tama::State tama_state;
static family::Family couple_family;
static bool married;
static shop::Wallet wallet;
static int64_t clock_base;   // wall time at boot, used until SNTP knows the time
static uint32_t last_tama_save;
static int egg_taps;
static bool care_open;     // the care screen
static bool status_open;   // the status screen
static bool games_open;    // the game picker
static bool shop_open;
static bool proposal_open;  // the partner's puppy proposes
static bool wedding_open;
static int shop_page;
static bool species_open;   // picking who hatches from an egg of its own
static bool naming_open;    // the name screen or the letter screen
static bool passport_open;
static bool album_open;
static bool tree_open;
static int gift_item = -1;     // waiting for the server to take the gift
static goals::Progress pet_goals;
static int pending_steps;      // counted by bmi160_tick, added once in a while
static uint32_t last_wave;
// The partner's mood, 1..mood_count (0 none), and when it came (wall clock).
struct PartnerMood {
    uint8_t mood;
    int64_t at;
};
static PartnerMood partner_mood;

static void send_wave(bool loud);
static int album_page;
static album::Album pet_album;
// The name of this keychain's own pet, and the names of the couple's family.
static char own_name[32];
static FamilyNames family_names;
// From the server's PET line.
static int love;
static int partner_form = -1;
static uint32_t partner_genes;
static char partner_name[32];
static uint32_t handled_pet_event;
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
static bool pet_panel_open() {
    return care_open || status_open || games_open || shop_open || proposal_open || wedding_open || species_open ||
           naming_open || passport_open || album_open || tree_open || catch_game_running() || minigame_running() ||
           together_open_now();
}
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

static void save_blob(const char *key, const void *data, size_t size) {
    nvs_handle_t handle;
    if (nvs_open("tama", NVS_READWRITE, &handle) != ESP_OK) return;
    if (nvs_set_blob(handle, key, data, size) == ESP_OK) nvs_commit(handle);
    nvs_close(handle);
}

static bool load_blob(const char *key, void *data, size_t size) {
    nvs_handle_t handle;
    if (nvs_open("tama", NVS_READONLY, &handle) != ESP_OK) return false;
    size_t stored = size;
    const bool ok = nvs_get_blob(handle, key, data, &stored) == ESP_OK && stored == size;
    nvs_close(handle);
    return ok;
}

// The shared puppy is stored as its family; the keychain's own puppy stays
// saved under "state" as it was on the wedding day.
static void save_tama() {
    if (married) save_blob("family", &couple_family, sizeof(couple_family));
    else save_blob("state", &tama_state, sizeof(tama_state));
    last_tama_save = lv_tick_get();
}

static void save_wallet() { save_blob("wallet", &wallet, sizeof(wallet)); }
static void save_album() { save_blob("album", &pet_album, sizeof(pet_album)); }
static void save_goals() { save_blob("goals", &pet_goals, sizeof(pet_goals)); }

// The shared puppy as the screen shows it: the family's checkpoint with the
// actions still on their way to the server, moved to now.
static void compute_shared() {
    family::Pending pending[8];
    const int count = pet_link_pending(pending, 8);
    tama_state = family::view(couple_family, pending, count, wall_now());
}

static void load_tama() {
    // The wallet of the first version is converted, so no coins are lost.
    uint8_t raw[sizeof(shop::Wallet) + 16];
    size_t size = sizeof(raw);
    nvs_handle_t handle;
    bool have_wallet = false;
    if (nvs_open("tama", NVS_READONLY, &handle) == ESP_OK) {
        if (nvs_get_blob(handle, "wallet", raw, &size) == ESP_OK) {
            if (size == sizeof(wallet)) {
                std::memcpy(&wallet, raw, sizeof(wallet));
                have_wallet = shop::valid(wallet);
            } else {
                have_wallet = shop::from_version_1(raw, static_cast<unsigned>(size), wallet);
            }
        }
        nvs_close(handle);
    }
    if (!have_wallet) wallet = shop::new_wallet();
    save_wallet();
    if (!load_blob("album", &pet_album, sizeof(pet_album)) || !album::valid(pet_album)) pet_album = album::empty();
    if (!load_blob("goals", &pet_goals, sizeof(pet_goals)) || !goals::valid(pet_goals)) pet_goals = goals::fresh();
    married = load_blob("family", &couple_family, sizeof(couple_family)) && family::valid(couple_family);
    if (!load_blob("name", own_name, sizeof(own_name))) own_name[0] = '\0';
    own_name[sizeof(own_name) - 1] = '\0';
    if (!married || !load_blob("fnames", &family_names, sizeof(family_names))) family_names = {};
    if (!load_blob("pmood", &partner_mood, sizeof(partner_mood)) || partner_mood.mood > mood_count) partner_mood = {};
    uint8_t near_off = 0;
    if (load_blob("nearoff", &near_off, sizeof(near_off))) near_enable(!near_off);
    family_names.pet[sizeof(family_names.pet) - 1] = '\0';
    const bool loaded = load_blob("state", &tama_state, sizeof(tama_state)) && tama::valid(tama_state);
    // 2026-01-01 when nothing is known; a new egg does not age anyway.
    clock_base = married ? couple_family.checkpoint.updated : loaded ? tama_state.updated : 1767225600;
    if (married) {
        pet_link_family(couple_family.header.id, couple_family.applied);
        compute_shared();
    } else if (!loaded) {
        tama_state = tama::new_egg(wall_now());
        save_tama();
    }
    ESP_LOGI("TAMA", "Pet %s, phase %d, %u coins", married ? "shared" : loaded ? "loaded" : "created",
             static_cast<int>(tama_state.phase), static_cast<unsigned>(wallet.coins));
}

// Every care action goes through here. The keychain's own puppy changes at
// once; for the shared puppy an accepted action is also queued for the server,
// which shares it with the partner's keychain.
static tama::Result apply_care(tama::Care care) {
    const int64_t now = wall_now();
    if (!married) return tama::care(tama_state, care, now);
    tama::State probe = tama_state;
    const tama::Result result = tama::care(probe, care, now);
    using tama::Result;
    if (result == Result::done || result == Result::still_sick || result == Result::unfair) {
        if (!pet_link_act({now, care})) return Result::unavailable;  // the queue is full: offline too long
        tama_state = probe;
    }
    return result;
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
    brightness_changed_at = lv_tick_get();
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
static bool update_open;
static bool update_asked;  // «Обновление» tapped: say what the check found
static std::atomic_bool ui_resting{false};
static constexpr gpio_num_t settings_key = GPIO_NUM_17; // PWR sense; GPIO18 holds power.

bool bibi_ui_resting() { return ui_resting.load(); }

static uint8_t awake_brightness() {
    // A sleeping puppy dims the screen; with the light off it is nearly dark.
    if (!pet_sleeping()) return 255;
    return tama_state.light_on ? 170 : 35;
}

// ------------------------------------------------------------------ power
// The board tells nothing about the charger, so charging shows in the cell
// voltage: plugging in lifts it by 100 mV or more within a second or two, and
// it stays up; unplugging drops it the same way. A step right after the screen
// changed brightness is ignored, and a step must last 4 s to count. A keychain
// on a computer's USB port is also seen through the USB serial link.
constexpr int charge_step_mv = 70;    // a jump within 3 s that starts a check
constexpr int charge_hold_mv = 50;    // still this far after 4 s: confirmed
constexpr int charge_full_mv = 4170;  // charging and this high: full
static bool charging;
static int mv_history[4], mv_samples;
static int step_dir, step_base;
static uint32_t step_at;
static bool low_warned, critical_warned, full_shown;
static int pending_low = -1;

static bool fx_allowed() {
    return !home_view_prologue_active() && !photo_sync_is_open() && !settings_open && !pairing_open && !wifi_setup_open && !wifi_startup_wait &&
           !reset_open && !update_open && !catch_game_running() && !minigame_running();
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
    const uint32_t now = lv_tick_get();
    if (on) {
        low_warned = critical_warned = full_shown = false;
        pending_low = -1;
        if (manual_sleep || home_view_prologue_active()) return;
        if (fx_allowed()) {
            wake_for(now);
            power_fx_plugged(percent);
            haptics_pulse();
            if (pet_alive() && !tama_state.asleep) force_emotion(PetMood::excited, 4200);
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
    if (mv < 0) return;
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
    if (charging && mv >= charge_full_mv && !full_shown) {
        full_shown = true;
        if (!screen_asleep && fx_allowed() && !pet_panel_open()) power_fx_full();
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
    if (pending_low >= 0 && !screen_asleep && fx_allowed() && !pet_panel_open() && !power_fx_showing()) {
        power_fx_low(pending_low);
        if (pet_alive() && !tama_state.asleep) force_emotion(PetMood::sleepy, 3200);
        pending_low = -1;
    }
    power_fx_home(charging, battery_shown, !screen_asleep && fx_allowed() && !pet_panel_open() && !power_fx_showing());
}

static void animate_pet(lv_timer_t *) {
    if (home_mode) {
        const bool covered = photo_sync_is_open() || settings_open || pairing_open || wifi_setup_open ||
                             wifi_startup_wait || update_open || reset_open || pet_panel_open() || together_open_now() ||
                             catch_game_running() || minigame_running() || pairing_unlocking;
        if (home_view_prologue_active()) {
            // No fading out in the middle of the gift.
            last_activity = lv_tick_get();
            if (screen_asleep && !home_view_star_waiting()) screen_asleep = false;
        }
        home_view_set_visible(!screen_asleep && !covered);
    }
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
    if (home_mode) return;
    if (pet_sleeping()) sleep = 1000;
    pet_update(now, sleep);
}

static void open_care();
static void open_species();
static const char *pet_line(const char *both);
static void remember_pet();
static void hatch_egg();
static void guess_tap(int x);
static void end_guess(bool counted);
static void open_together();
static void wake_now(uint32_t now);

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
    if (pairing_open || wifi_setup_open || wifi_startup_wait || photo_pairing_locked()) return;
    const auto code = lv_event_get_code(event);
    if (home_mode && code == LV_EVENT_GESTURE_UP) {
        if (!screen_asleep) {
            gesture_used = true;
            say("Магазин и игры появятся позже");
        }
        return;
    }
    if (code == LV_EVENT_GESTURE_UP) {
        // Swipe up opens the care screen.
        if (!screen_asleep && pet_alive() && !guess.active) {
            gesture_used = true;
            open_care();
        }
        return;
    }
    if (code == LV_EVENT_GESTURE_DOWN) {
        // Swipe down opens "Вместе": hand, drawing, mood, "I miss you".
        if (!screen_asleep && !guess.active && !pet_panel_open() && tama_state.phase != tama::Phase::dead) {
            gesture_used = true;
            open_together();
        }
        return;
    }
    if (home_mode && (code == LV_EVENT_GESTURE_LEFT || code == LV_EVENT_GESTURE_RIGHT)) {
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
    if (code == LV_EVENT_PRESSED) {
        touch_pressed_at = now;
        hold_handled = false;
        gesture_used = false;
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
        if (home_mode) {
            home_view_wake();
            return;  // the touch that wakes the screen does nothing else
        }
        if (tama_state.phase == tama::Phase::egg) say("Постучи по яйцу");
    }
    if (home_mode) {
        if (code == LV_EVENT_GESTURE_LEFT || code == LV_EVENT_GESTURE_RIGHT) gesture_used = true;
        if (!gesture_used || code == LV_EVENT_GESTURE_LEFT || code == LV_EVENT_GESTURE_RIGHT) home_view_touch(event);
        return;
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
            say(pet_line("Тсс, {n} спит"));
        } else {
            // Stroking: a little fun, counted at most every 30 seconds.
            apply_care(tama::Care::pet);
            force_emotion(PetMood::happy, 1500);
            tama_refresh();
        }
    }
    if ((code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) && !hold_handled && !gesture_used) {
        lv_point_t point;
        lv_indev_get_point(lv_indev_active(), &point);
        if (tama_state.phase == tama::Phase::egg && !tama_state.chosen && !married) {
            open_species();  // who hatches is picked first
        } else if (tama_state.phase == tama::Phase::egg) {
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
            force_emotion(PetMood::excited, 1700);
            last_tap_at = 0;
            // A double tap also tells the partner's pet "I miss you".
            send_wave(false);
        } else {
            last_tap_at = now;
            if (pet_is_nose(point.x, point.y)) pet_show(PetMood::boop, 900);
            if (secret_step == 3 && now - secret_step_at < 3500) {
                secret_step = 0;
                apply_care(tama::Care::pet);
                force_emotion(PetMood::love, 2800);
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
    {
        // Steps: while BIBI is carried, the pull rises above its slow average
        // once per step. Four in a row at a walking pace start a count, so a
        // single bump is not a walk.
        static float baseline = 16384;
        static bool above;
        static uint32_t last_step;
        static int streak;
        const float magnitude = std::sqrt(static_cast<float>(x) * x + static_cast<float>(y) * y +
                                          static_cast<float>(z) * z);
        baseline += (magnitude - baseline) * 0.03f;
        const float rise = magnitude - baseline;
        if (!above && rise > 2600 && now - last_step > 260) {
            above = true;
            if (now - last_step > 2000) streak = 0;
            last_step = now;
            if (++streak == 4) pending_steps += 4;
            else if (streak > 4) ++pending_steps;
        } else if (above && rise < 800) {
            above = false;
        }
    }
    static int16_t previous_x = x, previous_y = y, previous_z = z;
    static uint32_t last_shake = 0;
    const int jerk = abs(static_cast<int>(x) - previous_x) +
        abs(static_cast<int>(y) - previous_y) + abs(static_cast<int>(z) - previous_z);
    previous_x = x;
    previous_y = y;
    previous_z = z;
    if (manual_sleep) return;  // Keep the step counter and motion baseline current.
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
    if (minigame_running()) {
        // The tilt games read it; the pet does not react to shakes meanwhile.
        if (minigame_uses_tilt())
            minigame_tilt(LV_CLAMP(-100, -tilt_x * 100 / 7000, 100), LV_CLAMP(-100, tilt_y * 100 / 7000, 100));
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
                apply_care(tama::Care::wake);
                save_tama();
                say(pet_line("{n} проснулся|{n} проснулась"));
                tama_refresh();
            }
            pet_shake(100);
            force_emotion(too_much || tama_state.asleep ? PetMood::grumpy : PetMood::dizzy,
                          too_much ? 4000 : 2400);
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
        force_emotion(PetMood::surprised, 1250);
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
        if (reacts) force_emotion(PetMood::surprised, 1100);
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
            if (reacts) force_emotion(PetMood::curious, 650);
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
    "Малыш", "Ребёнок", "Подросток", "Хулиган", "Золотце", "Умница", "Добряк", "Шалун", "Лохматик", "Амурчик"};

static bool is_girl() { return tama_state.gender == tama::Gender::girl; }

// The pet's name, or its species until it has one.
static const char *pet_name() {
    const char *name = married ? family_names.pet : own_name;
    return name[0] ? name : genes::species_name(tama::looks(tama_state).species);
}

// A line about the pet: "boy|girl" picks by gender, {n} becomes the name.
// Returns one of a few rotating buffers, so two can be used at once.
static const char *pet_line(const char *both) {
    static char buffers[4][96];
    static int turn;
    char *out = buffers[turn++ % 4];
    const char *bar = std::strchr(both, '|');
    const char *from = both, *to = bar ? bar : both + std::strlen(both);
    if (bar && is_girl()) {
        from = bar + 1;
        to = from + std::strlen(from);
    }
    size_t n = 0;
    for (const char *c = from; c < to && n + 1 < sizeof(buffers[0]); ++c) {
        if (c[0] == '{' && c[1] == 'n' && c[2] == '}') {
            for (const char *m = pet_name(); *m && n + 1 < sizeof(buffers[0]); ++m) out[n++] = *m;
            c += 2;
        } else {
            out[n++] = *c;
        }
    }
    out[n] = '\0';
    return out;
}

// The look of a pet in a state: its genes, its size for the stage and the
// touches of its title.
static PetLook look_of(const tama::State &state) {
    static const uint16_t scales[] = {580, 700, 800, 900, 900};
    using tama::Form;
    uint8_t flags = 0;
    if (state.form == Form::adult_golden) flags |= pet_look_shine;
    if (state.form == Form::teen_rough || state.form == Form::adult_shaggy) flags |= pet_look_shaggy;
    if (state.form == Form::adult_cupid) flags |= pet_look_cupid;
    return {state.genes, scales[static_cast<int>(state.stage)], flags};
}

static PetLook grown_look(uint32_t genes) { return {genes::valid(genes) && genes ? genes : 0u, 900, 0}; }

static const char *partner_pet_name(uint32_t genes) {
    if (partner_name[0]) return partner_name;
    return genes::species_name(genes::unpack(genes::valid(genes) ? genes : 0).species);
}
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
        std::snprintf(text, sizeof(text), "%s: %d %s.\nПоколение %d", pet_line("Прожил долгую жизнь|Прожила долгую жизнь"),
                      days, days_word(days), tama_state.generation);
    } else {
        const char *cause = tama_state.death == tama::Death::hunger ? "еды" :
                            tama_state.death == tama::Death::sadness ? "внимания" :
                            tama_state.death == tama::Death::dirt ? "чистоты" : "лечения";
        const char *who = pet_line("Прожил|Прожила"), *whom = pet_line("Ему|Ей");
        if (days == 0) std::snprintf(text, sizeof(text), "%s меньше дня. %s не хватило %s.", who, whom, cause);
        else std::snprintf(text, sizeof(text), "%s %d %s. %s не хватило %s.", who, days, days_word(days), whom, cause);
    }
    // Called every second while the memorial shows; unchanged text is not redrawn.
    if (std::strcmp(lv_label_get_text(ui::memorial_text), text) == 0) return;
    lv_label_set_text(ui::memorial_title, pet_line("{n} на радуге"));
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
    pet_set_look(look_of(tama_state));
    pet_set_wear(wallet.worn == shop::nothing_worn ? -1 : wallet.worn);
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
    lv_label_set_text(ui::care_name, pet_name());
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
    char age[48], weight[16], parents[64];
    age_text(age, sizeof(age));
    std::snprintf(weight, sizeof(weight), "%.1f кг", tama_state.weight);
    for (char *c = weight; *c; ++c)
        if (*c == '.') *c = ',';
    if (married)
        std::snprintf(parents, sizeof(parents), "Родители: %s и %s",
                      family_names.mother[0] ? family_names.mother : "мама",
                      family_names.father[0] ? family_names.father : "папа");
    ui::set_status({pet_name(), age, weight,
                    static_cast<int>(tama::level(tama_state, tama::Need::food)),
                    static_cast<int>(tama::level(tama_state, tama::Need::fun)),
                    static_cast<int>(tama_state.discipline), tama_state.generation, tama_state.mistakes,
                    wallet.coins, married ? 4 : love, married ? parents : nullptr});
}

static void show_pet_panel(lv_obj_t *panel) {
    for (lv_obj_t *other : {ui::care_panel, ui::status_panel, ui::games_panel, ui::shop_panel, ui::proposal_panel,
                            ui::wedding_panel, ui::species_panel, ui::name_panel, ui::letters_panel,
                            ui::passport_panel, ui::album_panel, ui::tree_panel})
        lv_obj_set_hidden(other, other != panel);
    care_open = panel == ui::care_panel;
    status_open = panel == ui::status_panel;
    games_open = panel == ui::games_panel;
    shop_open = panel == ui::shop_panel;
    proposal_open = panel == ui::proposal_panel;
    wedding_open = panel == ui::wedding_panel;
    species_open = panel == ui::species_panel;
    naming_open = panel == ui::name_panel || panel == ui::letters_panel;
    passport_open = panel == ui::passport_panel;
    album_open = panel == ui::album_panel;
    tree_open = panel == ui::tree_panel;
    if (!tree_open)
        for (int slot = 0; slot < 7; ++slot) pet_portrait_hide(slot);
    if (panel) lv_obj_move_foreground(panel);
    if (panel == ui::care_panel || panel == ui::games_panel) ui::pop_in(panel);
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

// Closes the care, status, games and shop screens (not a running catch game,
// not the proposal or the wedding).
static void close_care() {
    if (!care_open && !status_open && !games_open && !shop_open && !passport_open && !album_open && !tree_open) return;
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
        say(pet_line("Тсс, {n} спит"));
        return;
    }
    const bool snack = care == tama::Care::treat || care == tama::Care::cake || care == tama::Care::ice_cream;
    const char *why = result == Result::unavailable ? "Нет связи, попробуй позже" :
                      result == Result::not_hungry ? (snack ? "Хватит вкусняшек" : pet_line("{n} не голоден|{n} не голодна")) :
                      result == Result::too_tired ? pet_line("{n} устал играть|{n} устала играть") :
                      result == Result::not_tired ? pet_line("{n} не хочет спать") :
                      result == Result::not_sick ? pet_line("{n} здоров|{n} здорова") :
                      result == Result::nothing ? "Тут чисто" :
                      result == Result::naughty ? pet_line("{n} капризничает") : nullptr;
    force_emotion(result == Result::too_tired ? PetMood::sleepy :
                  result == Result::naughty ? PetMood::naughty : PetMood::refuse, 1600);
    if (why) say(why);
}

static void earn(int coins) {
    if (coins <= 0) return;
    shop::earn(wallet, coins);
    save_wallet();
    if (!screen_asleep) {
        char text[16];
        std::snprintf(text, sizeof(text), "+%d", coins);
        ui::float_text(lv_obj_get_screen(ui::care_panel), text, icons::coin_color);
    }
}

static void game_result(bool won, int coins, const char *text) {
    ++pet_goals.games;
    save_goals();
    apply_care(won ? tama::Care::game_won : tama::Care::game_lost);
    save_tama();
    earn(coins);
    last_activity = lv_tick_get();
    start_awake_cycle(last_activity);
    force_emotion(won ? PetMood::excited : PetMood::sad, 2200);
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
    char text[64];
    const int coins = shop::guess_coins(wins, wins >= 3);
    std::snprintf(text, sizeof(text), wins >= 3 ? "Победа! %d из 5, +%d монет" : "%d из 5, +%d монет", wins, coins);
    game_result(wins >= 3, coins, text);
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
    force_emotion(right ? PetMood::happy : PetMood::sad, 1100);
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

// "Ловля" together: the state of the live game with the partner's keychain.
static struct {
    bool together;       // this game has the partner's bones too
    bool over;           // this keychain's game ended
    int caught;          // its final score
    int partner;         // the partner's last known score, -1 unknown
} duel_state = {false, false, 0, -1};

static void play_catch(uint32_t seed) {
    duel_state.together = seed != 0;
    duel_state.over = false;
    duel_state.partner = seed ? 0 : -1;
    catch_game_start([](int caught, int dropped) {
        duel_state.over = true;
        duel_state.caught = caught;
        char text[72];
        // Most of the bones, and at least eight of them.
        const bool won = caught >= 8 && caught * 10 >= (caught + dropped) * 6;
        const int coins = shop::catch_coins(caught, won);
        if (duel_state.together && duel_state.partner >= 0)
            std::snprintf(text, sizeof(text), "Вместе %d + %d! +%d монет", caught, duel_state.partner, coins);
        else
            std::snprintf(text, sizeof(text), won ? "Поймал %d! +%d монет" : "Поймал %d, +%d монет", caught, coins);
        game_result(won, coins, text);
        if (partner_genes || partner_form >= 0) pet_link_request(PetRequest::score, static_cast<uint32_t>(caught));
    }, nullptr, seed);
}

// Leaves the game, and the partner's keychain if it was waiting for it.
static void stop_catch() {
    catch_game_stop();
    if (!duel_state.over) pet_link_duel_stop();
}

static void start_catch() {
    close_care();
    set_brightness(255);
    duel_state = {false, false, 0, -1};
    if (!partner_genes && partner_form < 0) {
        play_catch(0);
        return;
    }
    // With a partner: wait for the other keychain first; a tap plays alone.
    catch_game_wait([] {
        pet_link_duel_stop();
        play_catch(0);
    });
    pet_link_duel_start();
}

void bibi_duel_go(uint32_t seed, uint32_t delay_ms) {
    if (!catch_game_waiting()) return;
    static uint32_t shared_seed;
    shared_seed = seed ? seed : 1;
    lv_timer_t *later = lv_timer_create([](lv_timer_t *) {
        if (catch_game_waiting()) play_catch(shared_seed);
    }, LV_MAX(1u, delay_ms), nullptr);
    lv_timer_set_repeat_count(later, 1);
}

void bibi_duel_alone() {
    if (!catch_game_waiting()) return;
    say("Половинка не пришла. Играем одни");
    play_catch(0);
}

int bibi_duel_score(bool &done) {
    done = duel_state.over || !catch_game_running();
    return duel_state.over ? duel_state.caught : catch_game_caught();
}

// ---------------------------------------------------------- together

// "I miss you" to the partner's pet, at most every two minutes.
static void send_wave(bool loud) {
    const uint32_t now = lv_tick_get();
    if (!partner_genes) {
        if (loud) say("У половинки пока нет питомца");
        return;
    }
    if (last_wave && now - last_wave < 120000) {
        if (loud) say("Скучаю уже летит. Чуть позже");
        return;
    }
    if (pet_link_request(PetRequest::wave, 0)) last_wave = now;
}


static lv_timer_t *heartbeat_timer;

static void heartbeat(bool on) {
    if (!heartbeat_timer) {
        // Two quick pulses a second, like a heartbeat.
        heartbeat_timer = lv_timer_create([](lv_timer_t *) {
            haptics_pulse();
            lv_timer_t *second = lv_timer_create([](lv_timer_t *) { haptics_pulse(); }, 180, nullptr);
            lv_timer_set_repeat_count(second, 1);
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

static void open_hand() {
    PetLook partner = grown_look(partner_genes);
    together_open_hand(look_of(tama_state), partner_genes ? &partner : nullptr);
    partner_holds = false;
    pet_link_hand_start();
    set_brightness(255);
}

static void close_together() {
    together_close();
    pet_link_hand_stop();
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
    close_care();
    TogetherHooks hooks = {};
    static bool ready;
    if (!ready) {
        ready = true;
        hooks.hand = [](bool holding) {
            pet_link_hand_set(holding);
            heartbeat(holding && partner_holds);
        };
        hooks.send_drawing = [](const uint8_t *data, size_t size) {
            if (!partner_genes && partner_form < 0) {
                together_say("Сначала нужен брелок половинки");
                return;
            }
            together_say(pet_link_send_drawing(data, size) ? "Отправляем..." : "Прошлый рисунок ещё летит");
        };
        hooks.mood = [](int mood) {
            if (pet_link_request(PetRequest::mood, static_cast<uint32_t>(mood))) {
                close_together();
                force_emotion(mood_pet(mood), 2400);
                char text[64];
                std::snprintf(text, sizeof(text), "Половинка узнает: «%s»", mood_word(mood));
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
        together_init(lv_obj_get_screen(ui::care_panel), hooks);
    }
    together_open();
    set_brightness(255);
}

void bibi_duel_partner(int caught, bool done) {
    duel_state.partner = caught;
    if (catch_game_running() && !catch_game_waiting()) catch_game_partner(caught, done);
}

static void open_games() {
    const tama::Result check = play_check();
    if (check != tama::Result::done) {
        close_care();
        refusal(check, tama::Care::game_lost);
        return;
    }
    ui::show_games_page(0);
    show_pet_panel(ui::games_panel);
}

// ------------------------------------------------------------------- shop

static void call_attention(const char *text);

static void refresh_shop() {
    using shop::Item;
    using shop::Kind;
    const auto item = static_cast<Item>(shop_page);
    const shop::Info &info = shop::info(item);
    static char note[40];
    // A section's goods need not be in one run: later ones were added at the end.
    int position = 0, count = 0;
    for (int i = 0; i < shop::item_count; ++i)
        if (shop::info(static_cast<Item>(i)).kind == info.kind) {
            ++count;
            if (i <= shop_page) ++position;
        }
    ui::ShopView view = {shop_page, shop::category_name(info.kind), position, count, wallet.coins, note,
                         true, wallet.coins >= info.price, nullptr, false};
    note[0] = '\0';
    switch (info.kind) {
        case Kind::food: {
            const int count = wallet.stock[shop_page];
            if (count) std::snprintf(note, sizeof(note), "В сумке: %d", count);
            if (count) view.use = "Дать";
            if (count >= shop::most_food) {
                view.can_buy = false;
                std::snprintf(note, sizeof(note), "Сумка полна");
            }
            break;
        }
        case Kind::wear:
            if (shop::has(wallet, item)) {
                const bool on = wallet.worn == shop_page;
                std::snprintf(note, sizeof(note), on ? "Надето" : "Куплено");
                view.show_buy = false;
                view.use = on ? "Снять" : "Надеть";
            }
            break;
        case Kind::ring:
            if (married) std::snprintf(note, sizeof(note), "Вы уже одна семья");
            else std::snprintf(note, sizeof(note), "Симпатия %d из 4", love);
            if (shop::has(wallet, item)) {
                view.show_buy = false;
                if (!married) view.use = "Предложение";
            }
            break;
        case Kind::room:
            if (shop::has(wallet, item)) {
                const bool here = !wallet.dark && wallet.room == shop_page - shop::first_room;
                std::snprintf(note, sizeof(note), here ? "Сейчас здесь" : "Куплено");
                view.show_buy = false;
                view.use = here ? nullptr : "Выбрать";
            }
            break;
        case Kind::furniture:
            if (shop::has(wallet, item)) {
                const bool standing = shop::placed(wallet, item);
                std::snprintf(note, sizeof(note), standing ? "Стоит в комнате" : "Куплено");
                view.show_buy = false;
                view.use = standing ? "Убрать" : "Поставить";
            }
            break;
        case Kind::egg: {
            const int count = wallet.stock[shop_page];
            if (count) {
                std::snprintf(note, sizeof(note), "В сумке: %d", count);
                // Only into an egg that has not hatched yet (a shared one too).
                if (tama_state.phase == tama::Phase::egg) view.use = "Подложить";
                else std::snprintf(note, sizeof(note), "В сумке: %d, для нового яйца", count);
            }
            if (count >= shop::most_food) view.can_buy = false;
            break;
        }
    }
    view.can_gift = (partner_genes || partner_form >= 0) &&
                    (((info.kind == Kind::food || info.kind == Kind::egg) && wallet.stock[shop_page] > 0) ||
                     (info.kind == Kind::wear && shop::has(wallet, item)));
    if (view.show_buy && wallet.coins < info.price && (!note[0] || info.kind == Kind::ring))
        std::snprintf(note, sizeof(note), "Нужно %d монет", info.price);
    ui::set_shop(view);
}

static void open_shop() {
    refresh_shop();
    show_pet_panel(ui::shop_panel);
}

// Turns pages within the section.
static void shop_turn(int step) {
    const shop::Kind kind = shop::info(static_cast<shop::Item>(shop_page)).kind;
    do shop_page = (shop_page + step + shop::item_count) % shop::item_count;
    while (shop::info(static_cast<shop::Item>(shop_page)).kind != kind);
    refresh_shop();
}

static void shop_next_section() {
    const int kind = static_cast<int>(shop::info(static_cast<shop::Item>(shop_page)).kind);
    shop_page = static_cast<int>(shop::first_of(static_cast<shop::Kind>((kind + 1) % shop::category_count)));
    refresh_shop();
}

static void update_room();
static void start_minigame(MiniGame game);

static void shop_gift() {
    if (gift_item >= 0) return;
    if (pet_link_request(PetRequest::gift, static_cast<uint32_t>(shop_page))) {
        gift_item = shop_page;
        say("Отправляем подарок...");
    }
}

static void shop_buy() {
    const auto item = static_cast<shop::Item>(shop_page);
    switch (shop::buy(wallet, item)) {
        case shop::Buy::done:
            save_wallet();
            haptics_pulse();
            break;
        case shop::Buy::too_poor:
            say("Не хватает монет. Сыграй в игры");
            break;
        default:
            break;
    }
    refresh_shop();
}

static void propose();

// Gives food from the bag, puts on clothes or proposes with the ring.
static void shop_use() {
    using shop::Kind;
    const auto item = static_cast<shop::Item>(shop_page);
    const shop::Info &info = shop::info(item);
    if (info.kind == Kind::wear) {
        shop::wear(wallet, item);
        save_wallet();
        pet_set_wear(wallet.worn == shop::nothing_worn ? -1 : wallet.worn);
        refresh_shop();
        return;
    }
    if (info.kind == Kind::ring) {
        propose();
        return;
    }
    if (info.kind == Kind::egg) {
        // As a care action, so a shared egg changes the same way on both keychains.
        if (!shop::has(wallet, item) ||
            apply_care(item == shop::Item::heart_egg ? tama::Care::heart_egg : tama::Care::rare_egg) !=
                tama::Result::done) {
            return;
        }
        shop::take(wallet, item);
        save_wallet();
        save_tama();
        close_care();
        tama_refresh();
        force_emotion(PetMood::excited, 2400);
        say("Яйцо засияло! Кто же вылупится?");
        return;
    }
    if (info.kind == Kind::room || info.kind == Kind::furniture) {
        if (info.kind == Kind::room) shop::choose_room(wallet, item);
        else shop::place(wallet, item);
        save_wallet();
        update_room();
        refresh_shop();
        return;
    }
    if (!shop::has(wallet, item)) return;
    close_care();
    const tama::Result result = apply_care(info.care);
    haptics_pulse();
    if (result != tama::Result::done) {
        refusal(result, info.care);  // the food stays in the bag
        tama_refresh();
        return;
    }
    shop::take(wallet, item);
    save_wallet();
    save_tama();
    if (info.care == tama::Care::vitamins) {
        force_emotion(PetMood::healed, 2600);
    } else {
        pet_prop(info.care == tama::Care::steak ? PetProp::bowl : PetProp::bone, 2800);
        force_emotion(PetMood::eating, 2800);
    }
    char text[40];
    std::snprintf(text, sizeof(text), "Ням! %s", info.name);
    say(text);
    tama_refresh();
}

// ---------------------------------------------------- visits and the wedding
// The partner's puppy appears as a still portrait next to ours.

static uint32_t guest_started, guest_until;
static bool guest_shown;

static void hide_guest() {
    if (!guest_shown) return;
    guest_shown = false;
    pet_portrait_hide(0);
    pet_set_offset(0);
}

static void show_guest(uint32_t genes, const char *text, bool loud = true) {
    if (!genes || !genes::valid(genes) || !pet_alive() || pet_panel_open()) {
        if (loud) call_attention(text);
        else say(text);
        return;
    }
    pet_set_offset(-92);
    pet_portrait_show(0, nullptr, grown_look(genes), 332, 352, 0.62f, true);
    guest_shown = true;
    guest_started = lv_tick_get();
    guest_until = guest_started + 6500;
    if (loud) call_attention(text);
    else say(text);
    force_emotion(PetMood::love, 6000);
}

// Hops of the guest, and of both puppies at the wedding.
static void guest_tick(lv_timer_t *) {
    const uint32_t now = lv_tick_get();
    if (!screen_asleep && !pet_panel_open()) room::tick(now);
    const float t = (now - guest_started) / 1000.0f;
    if (guest_shown) {
        if (static_cast<int32_t>(now - guest_until) >= 0 || pet_panel_open() || guess.active) hide_guest();
        else pet_portrait_move(0, 332, 352 - static_cast<int>(std::fabs(std::sin(t * 5)) * 14));
    }
    if (wedding_open && t < 12) {
        pet_portrait_move(0, 150, 322 - static_cast<int>(std::fabs(std::sin(t * 5)) * 12));
        pet_portrait_move(1, 316, 322 - static_cast<int>(std::fabs(std::cos(t * 5)) * 12));
    }
}

static void start_visit() {
    if (married) {
        close_care();
        say("Вы уже одна семья");
        return;
    }
    tama::State probe = tama_state;
    const tama::Result check = tama::care(probe, tama::Care::visit, wall_now());
    close_care();
    if (check != tama::Result::done) {
        refusal(check, tama::Care::visit);
        return;
    }
    if (!pet_link_request(PetRequest::visit, tama_state.genes)) return;
    say(pet_line("{n} собирается в гости..."));
}

// «Рядом» (near.cpp): the partner's keychain is a few steps away.
static bool near_here;
static uint32_t near_left_at, near_guest_at;
static bool near_met, meet_pending;
constexpr uint32_t near_again_ms = 20 * 60 * 1000;   // apart this long: the next one is a new meeting
constexpr uint32_t near_guest_ms = 15 * 60 * 1000;   // the partner's pet drops by while near

static void greet_partner(bool meeting) {
    near_guest_at = lv_tick_get();
    if (home_mode) {
        if (meeting && !screen_asleep && !home_view_prologue_active()) say("Половинка рядом!");
        return;
    }
    char text[64];
    if (meeting) std::snprintf(text, sizeof(text), "Половинка рядом!");
    else std::snprintf(text, sizeof(text), "%s рядом", married ? "Половинка" : partner_pet_name(partner_genes));
    if (!married && partner_genes) {
        show_guest(partner_genes, text, meeting);
    } else {
        if (meeting) call_attention(text);
        else say(text);
        if (pet_alive() && !tama_state.asleep) force_emotion(PetMood::love, meeting ? 6000 : 3000);
    }
}

static void near_ui_tick() {
    if (photo_pairing_locked() || wifi_setup_open) return;
    const uint32_t now = lv_tick_get();
    const bool here = near_partner_here();
    if (here && !near_here) {
        near_here = true;
        if (!near_met || now - near_left_at >= near_again_ms) {
            near_met = true;
            meet_pending = true;
            greet_partner(true);
        }
    } else if (!here && near_here) {
        near_here = false;
        near_left_at = now;
    }
    if (meet_pending && pet_link_request(PetRequest::meet, 0)) meet_pending = false;
    if (here && !screen_asleep && !pet_panel_open() && !settings_open && now - near_guest_at >= near_guest_ms)
        greet_partner(false);
}

static void propose() {
    close_care();
    if (married) return;
    if (!tama::can_marry(tama_state)) {
        say(pet_line("Сначала {n} должен вырасти|Сначала {n} должна вырасти"));
        return;
    }
    if (love < 4) {
        say("Нужно 4 сердца: ходите в гости");
        return;
    }
    if (pet_link_request(PetRequest::propose, tama_state.genes, tama_state.parent_genes[0], tama_state.parent_genes[1])) say("Отправляем предложение...");
}

static void open_proposal(uint32_t form) {
    char text[96];
    std::snprintf(text, sizeof(text), "%s делает предложение. Поженим питомцев?", partner_pet_name(form));
    lv_label_set_text(ui::proposal_text, text);
    show_pet_panel(ui::proposal_panel);
    pet_portrait_show(0, ui::proposal_panel, grown_look(form), 233, 340, 0.6f, true);
    call_attention("Предложение!");
    set_brightness(255);
}

static void answer_proposal(bool yes) {
    pet_portrait_hide(0);
    show_pet_panel(nullptr);
    start_awake_cycle(lv_tick_get());
    if (!yes) {
        pet_link_request(PetRequest::answer_no, 0);
        say("Может, в другой раз");
        return;
    }
    if (!tama::can_marry(tama_state)) {
        say(pet_line("Сначала {n} должен вырасти|Сначала {n} должна вырасти"));
        pet_link_request(PetRequest::answer_no, 0);
        return;
    }
    if (pet_link_request(PetRequest::answer_yes, tama_state.genes, tama_state.parent_genes[0], tama_state.parent_genes[1])) say("Ура! Готовим свадьбу...");
}

static void open_wedding(const PetLook &ours, uint32_t theirs) {
    hide_guest();
    char text[96];
    std::snprintf(text, sizeof(text), "%s и %s теперь семья.\nСкоро у них будет малыш!", pet_name(),
                  partner_pet_name(theirs));
    lv_label_set_text(ui::wedding_text, text);
    show_pet_panel(ui::wedding_panel);
    pet_set_visible(false);
    pet_portrait_show(0, ui::wedding_panel, ours, 150, 322, 0.55f, true);
    pet_portrait_show(1, ui::wedding_panel, grown_look(theirs), 316, 322, 0.55f, true);
    guest_started = lv_tick_get();
    // The proposer's ring is used up; both get a wedding gift.
    shop::take(wallet, shop::Item::ring);
    earn(50);
    call_attention("Свадьба!");
    set_brightness(255);
}

static void close_wedding() {
    pet_portrait_hide(0);
    pet_portrait_hide(1);
    show_pet_panel(nullptr);
    pet_set_visible(true);
    start_awake_cycle(lv_tick_get());
    tama_refresh();
    if (tama_state.phase == tama::Phase::egg) say("Ваше общее яйцо! Стучите по нему");
}

// Notifications from the server's PET line, one at a time.
void bibi_pet_status(const PetStatus &status) {
    love = status.love;
    partner_form = status.partner_form;
    partner_genes = status.partner_genes;
    std::snprintf(partner_name, sizeof(partner_name), "%s", status.partner_name);
    if (!status.event || status.event == handled_pet_event) return;
    if (home_view_prologue_active()) return;  // after the gift prologue
    if (home_mode && std::strcmp(status.kind, "hand") != 0 && std::strcmp(status.kind, "mood") != 0 &&
        std::strcmp(status.kind, "wave") != 0) {
        handled_pet_event = status.event;  // the old pet's visits, gifts and weddings
        pet_link_seen(status.event);
        return;
    }
    const bool ready = !settings_open && !photo_sync_is_open() && !pairing_open && !wifi_setup_open &&
                       !wifi_startup_wait && !reset_open && !update_open && !guess.active && !catch_game_running() &&
                       !proposal_open && !wedding_open;
    if (!ready) return;  // the same event comes again with the next poll
    const char *kind = status.kind;
    if (std::strcmp(kind, "wedding") == 0) {
        close_care();
        open_wedding(married ? grown_look(couple_family.header.mother) : look_of(tama_state), status.partner_genes);
    } else if (std::strcmp(kind, "hand") == 0 && together_open_now()) {
        // Already together on screen: the live task shows it.
    } else if (pet_panel_open()) {
        return;  // after the open screen closes
    } else if (std::strcmp(kind, "hand") == 0) {
        call_attention("Половинка держит тебя за руку");
        if (tama_state.phase != tama::Phase::dead) {
            open_together();
            open_hand();
        }
    } else if (std::strcmp(kind, "mood") == 0 && status.arg >= 1 && status.arg <= mood_count) {
        partner_mood.mood = static_cast<uint8_t>(status.arg);
        partner_mood.at = wall_now();
        save_blob("pmood", &partner_mood, sizeof(partner_mood));
        char text[64];
        std::snprintf(text, sizeof(text), "Настроение половинки: %s", mood_word(status.arg));
        call_attention(text);
        if (pet_alive() && !tama_state.asleep) force_emotion(mood_pet(status.arg), 3000);
    } else if (std::strcmp(kind, "visit") == 0) {
        char text[64];
        std::snprintf(text, sizeof(text), "В гости пришёл %s", partner_pet_name(status.arg));
        if (pet_alive() && !tama_state.asleep) {
            apply_care(tama::Care::visit);
            save_tama();
        }
        show_guest(status.arg, text);
    } else if (std::strcmp(kind, "proposal") == 0) {
        open_proposal(status.arg);
    } else if (std::strcmp(kind, "gift") == 0 && status.arg < static_cast<uint32_t>(shop::item_count)) {
        const auto item = static_cast<shop::Item>(status.arg);
        const shop::Info &info = shop::info(item);
        if (info.kind == shop::Kind::food || info.kind == shop::Kind::egg) {
            if (wallet.stock[status.arg] < shop::most_food) ++wallet.stock[status.arg];
        } else if (info.kind == shop::Kind::wear) {
            wallet.owned |= 1u << status.arg;
        }
        save_wallet();
        char text[64];
        std::snprintf(text, sizeof(text), "Подарок от %s: %s", partner_pet_name(partner_genes), info.name);
        call_attention(text);
        force_emotion(PetMood::excited, 2600);
    } else if (std::strcmp(kind, "wave") == 0) {
        char text[64];
        std::snprintf(text, sizeof(text), "%s", home_mode ? "Половинка думает о тебе" : "");
        if (!home_mode) std::snprintf(text, sizeof(text), "%s скучает по тебе", partner_pet_name(partner_genes));
        call_attention(text);
        force_emotion(PetMood::love, 3000);
    } else if (std::strcmp(kind, "duel") == 0) {
        // The partner opened "Ловля" together: join when the pet can play.
        call_attention("Половинка зовёт в «Ловлю»!");
        if (play_check() == tama::Result::done && !pet_link_duel_running()) start_catch();
    } else if (std::strcmp(kind, "team") == 0) {
        earn(10);
        char text[64];
        std::snprintf(text, sizeof(text), "Командная ловля: %u! +10 монет", static_cast<unsigned>(status.arg));
        call_attention(text);
    } else if (std::strcmp(kind, "declined") == 0) {
        call_attention("Предложение отклонили");
        force_emotion(PetMood::sad, 2500);
    }
    handled_pet_event = status.event;
    pet_link_seen(status.event);
}

void bibi_pet_reply(PetRequest request, const char *reply) {
    if (request == PetRequest::gift && (!reply || std::strncmp(reply, "OK", 2) != 0)) gift_item = -1;
    if (request == PetRequest::meet) {
        unsigned long value = 0;
        if (!reply || std::sscanf(reply, "MET %lu", &value) != 1) return;  // already counted, or no network: quiet
        if (!married) love = static_cast<int>(value);
        if (pet_alive() && !tama_state.asleep) apply_care(tama::Care::visit);
        save_tama();
        earn(shop::meet_reward);
        char text[64];
        if (married) std::snprintf(text, sizeof(text), "Встреча! +%d монет", shop::meet_reward);
        else std::snprintf(text, sizeof(text), "Встреча! Симпатия %d из 4", love);
        say(text);
        return;
    }
    if (request == PetRequest::score || request == PetRequest::mood || (request == PetRequest::wave && !reply))
        return;  // quiet ones
    if (!reply) {
        say("Нет связи с сервером");
        return;
    }
    const bool refused = std::strncmp(reply, "NO ", 3) == 0;
    const char *why = refused ? reply + 3 : "";
    auto is = [&](const char *reason) { return std::strncmp(why, reason, std::strlen(reason)) == 0 &&
                                               (why[std::strlen(reason)] == '\n' || !why[std::strlen(reason)]); };
    if (refused) {
        say(is("no_partner") ? "У партнёра пока нет питомца" : is("family") ? "Вы уже одна семья" :
            is("love") ? "Нужно 4 сердца: ходите в гости" : is("young") ? pet_line("Сначала {n} должен вырасти|Сначала {n} должна вырасти") :
            is("partner_young") ? "Щенку партнёра надо подрасти" : is("expired") ? "Предложение уже не действует" :
            "Не получилось");
        return;
    }
    switch (request) {
        case PetRequest::visit: {
            unsigned long value = 0;
            if (std::sscanf(reply, "WAIT %lu", &value) == 1) {
                char text[48];
                if (value >= 3600) std::snprintf(text, sizeof(text), "В гости снова через %lu ч", value / 3600 + 1);
                else std::snprintf(text, sizeof(text), "В гости снова через %lu мин", value / 60 + 1);
                say(text);
            } else if (std::sscanf(reply, "LOVE %lu", &value) == 1) {
                love = static_cast<int>(value);
                ++pet_goals.visits;
                save_goals();
                apply_care(tama::Care::visit);
                save_tama();
                earn(shop::visit_reward);
                char text[64];
                std::snprintf(text, sizeof(text), "%s в гостях! Симпатия %d из 4", pet_name(), love);
                if (partner_genes) show_guest(partner_genes, text);
                else say(text);
            }
            break;
        }
        case PetRequest::gift:
            if (gift_item >= 0 && std::strncmp(reply, "OK", 2) == 0) {
                const auto item = static_cast<shop::Item>(gift_item);
                if (shop::counted(shop::info(item).kind)) {
                    shop::take(wallet, item);
                } else {
                    wallet.owned &= ~(1u << gift_item);
                    if (wallet.worn == gift_item) wallet.worn = shop::nothing_worn;
                }
                save_wallet();
                say("Подарок отправлен!");
                if (shop_open) refresh_shop();
                tama_refresh();
            }
            gift_item = -1;
            break;
        case PetRequest::wave:
            if (std::strncmp(reply, "OK", 2) == 0) say("Твой питомец передал: скучаю!");
            break;
        case PetRequest::propose:
            call_attention("Предложение отправлено!");
            force_emotion(PetMood::love, 3000);
            break;
        default:
            break;  // the wedding itself comes as a notification
    }
}

// New actions of the shared puppy. A new family is the wedding: from now on
// the screen shows the couple's puppy.
void bibi_pet_actions(const family::Header &header, const FamilyNames &names, const family::Action *actions,
                      int count) {
    if (!married || couple_family.header.id != header.id) {
        if (!married) {
            save_blob("state", &tama_state, sizeof(tama_state));  // the own pet, as it was
            remember_pet();
        }
        couple_family = family::start(header);
        family_names = {};
        married = true;
        egg_taps = 0;
    }
    for (int i = 0; i < count; ++i) {
        if (actions[i].n <= couple_family.applied) continue;
        if (!family::apply(couple_family, actions[i])) break;  // a gap: fetched again next time
    }
    if (names.pet[0] || names.mother[0] || names.father[0]) {
        // A name chosen here waits for the server; do not overwrite it with the old one.
        FamilyNames kept = names;
        if (!names.pet[0] && family_names.pet[0]) std::snprintf(kept.pet, sizeof(kept.pet), "%s", family_names.pet);
        if (std::memcmp(&kept, &family_names, sizeof(kept)) != 0) {
            family_names = kept;
            save_blob("fnames", &family_names, sizeof(family_names));
        }
    }
    pet_link_family(couple_family.header.id, couple_family.applied);
    compute_shared();
    save_tama();
    if (!wedding_open) tama_refresh();
}

static void do_care(ui::CareButton button) {
    using tama::Care;
    using tama::Result;
    if (button == ui::CareButton::games) {
        open_games();
        return;
    }
    if (button == ui::CareButton::shop) {
        open_shop();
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
        case ui::CareButton::games:
        case ui::CareButton::shop: break;
    }
    const bool was_asleep = tama_state.asleep;
    close_care();
    const Result result = apply_care(care);
    save_tama();
    haptics_pulse();
    if (result == Result::done || result == Result::still_sick || result == Result::unfair) {
        switch (care) {
            case Care::meal:
                pet_prop(PetProp::bowl, 3200);
                force_emotion(PetMood::eating, 3200);
                break;
            case Care::treat:
                pet_prop(PetProp::bone, 2400);
                force_emotion(PetMood::eating, 2400);
                break;
            case Care::wash:
                force_emotion(PetMood::bath, 3200);
                // The bath leaves bubbles to pop: «Пузыри» starts after it.
                if (result == Result::done) {
                    say("Сколько пузырей! Лопай!");
                    lv_timer_t *later = lv_timer_create([](lv_timer_t *) {
                        if (!screen_asleep && !pet_panel_open() && pet_alive() && !tama_state.asleep)
                            start_minigame(MiniGame::bubbles);
                    }, 3300, nullptr);
                    lv_timer_set_repeat_count(later, 1);
                }
                break;
            case Care::flush:
                force_emotion(PetMood::happy, 1500);
                say("Чисто!");
                break;
            case Care::sleep:
                say(was_asleep ? "Свет выключен" : "Спокойной ночи");
                break;
            case Care::wake:
                force_emotion(PetMood::surprised, 1300);
                break;
            case Care::heal:
                force_emotion(PetMood::healed, 2800);
                if (result == Result::still_sick) say("Нужно ещё лекарство");
                break;
            case Care::scold:
                force_emotion(PetMood::sad, 1800);
                say(result == Result::unfair ? "За что?" : pet_line("{n} понял|{n} поняла"));
                break;
            default:
                break;
        }
    } else {
        refusal(result, care);
    }
    tama_refresh();
}

// ------------------------------------------------------- species and name

static void open_species() {
    show_pet_panel(ui::species_panel);
    set_brightness(255);
}

static void choose_species(int species) {
    tama::choose_species(tama_state, static_cast<genes::Species>(species));
    save_tama();
    show_pet_panel(nullptr);
    start_awake_cycle(lv_tick_get());
    tama_refresh();
    say("Постучи по яйцу");
}

static const char *const name_ideas[] = {
    "Бублик", "Пончик", "Ириска", "Тофу", "Кекс", "Бусинка", "Персик", "Зефир", "Мармелад", "Крошка",
    "Пуговка", "Снежок", "Уголёк", "Плюша", "Тимоша", "Соня", "Лапка", "Булочка", "Кнопка", "Пирожок",
    "Мася", "Фантик", "Луна", "Чиж", "Шустрик", "Мокко", "Карамелька", "Пломбир", "Орешек", "Ватрушка",
    "Тучка", "Пушок", "Кузя", "Жужа", "Боня", "Мотя", "Яша", "Люся", "Сырник", "Вафелька"};
constexpr int name_idea_count = sizeof(name_ideas) / sizeof(name_ideas[0]);
static const char *const upper_letters[] = {"А", "Б", "В", "Г", "Д", "Е", "Ё", "Ж", "З", "И", "Й", "К", "Л", "М",
                                            "Н", "О", "П", "Р", "С", "Т", "У", "Ф", "Х", "Ц", "Ч", "Ш", "Щ", "Ъ",
                                            "Ы", "Ь", "Э", "Ю", "Я"};
static const char *const lower_letters[] = {"а", "б", "в", "г", "д", "е", "ё", "ж", "з", "и", "й", "к", "л", "м",
                                            "н", "о", "п", "р", "с", "т", "у", "ф", "х", "ц", "ч", "ш", "щ", "ъ",
                                            "ы", "ь", "э", "ю", "я"};
constexpr int letter_count = 33;
constexpr int longest_name = 10;  // letters
static char name_draft[32];
static int name_idea;
static int letter_index;

static int letters_in(const char *text) {
    int n = 0;
    for (const unsigned char *c = reinterpret_cast<const unsigned char *>(text); *c; ++c) n += (*c & 0xC0) != 0x80;
    return n;
}

static void show_name_draft() {
    lv_label_set_text(ui::name_label, name_draft);
    lv_label_set_text(ui::letters_name, name_draft[0] ? name_draft : "...");
    lv_label_set_text(ui::letters_letter, (name_draft[0] ? lower_letters : upper_letters)[letter_index]);
    lv_label_set_text(ui::name_gender, is_girl() ? "Девочка" : "Мальчик");
}

static void open_naming() {
    name_idea = static_cast<int>(lv_rand(0, name_idea_count - 1));
    std::snprintf(name_draft, sizeof(name_draft), "%s", name_ideas[name_idea]);
    // The couple's pet was born a boy or a girl; one of its own can be either.
    lv_obj_set_hidden(lv_obj_get_parent(ui::name_gender), married);
    show_name_draft();
    show_pet_panel(ui::name_panel);
    set_brightness(255);
}

static void name_action(ui::Action id) {
    switch (id) {
        case ui::Action::name_gender:
            if (!married) {
                tama_state.gender = is_girl() ? tama::Gender::boy : tama::Gender::girl;
                save_tama();
            }
            break;
        case ui::Action::name_next:
            name_idea = (name_idea + 1) % name_idea_count;
            std::snprintf(name_draft, sizeof(name_draft), "%s", name_ideas[name_idea]);
            break;
        case ui::Action::name_edit:
            name_draft[0] = '\0';
            letter_index = 0;
            show_pet_panel(ui::letters_panel);
            break;
        case ui::Action::letter_prev:
        case ui::Action::letter_next:
            letter_index = (letter_index + (id == ui::Action::letter_next ? 1 : letter_count - 1)) % letter_count;
            break;
        case ui::Action::letter_add:
            if (letters_in(name_draft) < longest_name)
                std::strncat(name_draft, (name_draft[0] ? lower_letters : upper_letters)[letter_index],
                             sizeof(name_draft) - std::strlen(name_draft) - 1);
            break;
        case ui::Action::letter_erase: {
            size_t n = std::strlen(name_draft);
            while (n && (static_cast<unsigned char>(name_draft[n - 1]) & 0xC0) == 0x80) --n;  // UTF-8 tail bytes
            if (n) --n;
            name_draft[n] = '\0';
            break;
        }
        case ui::Action::name_done: {
            if (!name_draft[0]) std::snprintf(name_draft, sizeof(name_draft), "%s", name_ideas[name_idea]);
            if (married) {
                std::snprintf(family_names.pet, sizeof(family_names.pet), "%s", name_draft);
                save_blob("fnames", &family_names, sizeof(family_names));
                pet_link_name_family(name_draft);
            } else {
                std::snprintf(own_name, sizeof(own_name), "%s", name_draft);
                save_blob("name", own_name, sizeof(own_name));
            }
            show_pet_panel(nullptr);
            start_awake_cycle(lv_tick_get());
            tama_refresh();
            force_emotion(PetMood::excited, 3000);
            say(pet_line("Привет! Я {n}"));
            return;
        }
        default:
            break;
    }
    show_name_draft();
}

// ---------------------------------------------------------------- passport

static void open_passport() {
    const genes::Genes g = tama::looks(tama_state);
    static char breed[40], coat[40], pattern[48], eyes[24], title[24], tricks[64], parents[72], life[40], rarity[40];
    std::snprintf(breed, sizeof(breed), "%s", genes::breed_name(g));
    std::snprintf(coat, sizeof(coat), "%s", genes::color_name(g.base));
    if (g.pattern == genes::Pattern::solid) std::snprintf(pattern, sizeof(pattern), "%s", genes::pattern_name(g.pattern));
    else std::snprintf(pattern, sizeof(pattern), "%s, %s", genes::pattern_name(g.pattern), genes::color_name(g.marking));
    std::snprintf(eyes, sizeof(eyes), "%s", genes::eyes_name(g.eyes));
    static const char *const characters[] = {"Игривый|Игривая", "Ленивый|Ленивая", "Обжора", "Соня",
                                             "Ласковый|Ласковая"};
    std::snprintf(title, sizeof(title), "%s", form_names[static_cast<int>(tama_state.form)]);
    static const char *const trick_names[] = {"сидеть", "лапу", "кружиться", "голос"};
    tricks[0] = '\0';
    for (int i = 0; i < tama::trick_count; ++i)
        if (tama::knows(tama_state, i)) {
            if (tricks[0]) std::strncat(tricks, ", ", sizeof(tricks) - std::strlen(tricks) - 1);
            std::strncat(tricks, trick_names[i], sizeof(tricks) - std::strlen(tricks) - 1);
        }
    std::snprintf(life, sizeof(life), "%d, ошибок %d", tama_state.generation, tama_state.mistakes);
    const genes::Rarity level = genes::rarity(g);
    static const uint32_t rarity_colors[] = {ui::muted, ui::good, 0x8FB8FF, 0xC39BFF, 0xFFC94D};
    std::snprintf(rarity, sizeof(rarity), "Редкость: %s", genes::rarity_name(level));
    ui::PassportView view = {pet_name(), rarity, rarity_colors[static_cast<int>(level)], 0, {}};
    auto row = [&](const char *key, const char *value) {
        if (view.count < 10) {
            view.rows[view.count][0] = key;
            view.rows[view.count][1] = value;
            ++view.count;
        }
    };
    row("Порода", breed);
    row("Пол", is_girl() ? "Девочка" : "Мальчик");
    row("Окрас", coat);
    row("Узор", pattern);
    row("Глаза", eyes);
    row("Характер", pet_line(characters[static_cast<int>(tama_state.personality)]));
    row("Звание", title);
    row("Трюки", tricks[0] ? tricks : "пока нет");
    if (married) {
        std::snprintf(parents, sizeof(parents), "%s и %s", family_names.mother[0] ? family_names.mother : "мама",
                      family_names.father[0] ? family_names.father : "папа");
        row("Родители", parents);
    }
    row("Поколение", life);
    ui::set_passport(view);
    show_pet_panel(ui::passport_panel);
}

// ------------------------------------------------------------------- room
// The background of the home screen: the chosen room with the sky of the
// time of day and some weather, or black. A sleeping pet in the dark and the
// battery setting turn it off.

static int moscow_hour() {
    const time_t now = time(nullptr);
    return now > 1700000000 ? static_cast<int>((now + 3 * 3600) / 3600 % 24) : 13;
}

static int moscow_month() {
    const time_t now = time(nullptr) + 3 * 3600;
    tm date;
    gmtime_r(&now, &date);
    return time(nullptr) > 1700000000 ? date.tm_mon + 1 : 6;
}

static void update_room() {
    const bool dark = wallet.dark || (pet_sleeping() && !tama_state.light_on) || tama_state.phase == tama::Phase::dead;
    if (dark) {
        room::hide();
        return;
    }
    const auto place = static_cast<room::Place>(wallet.room);
    const room::Daytime daytime = room::daytime_at(moscow_hour());
    room::show(place, daytime, wallet.placed);
    const int month = moscow_month();
    const bool winter = month == 12 || month <= 2;
    room::Weather weather = room::Weather::none;
    if (place == room::Place::space) weather = room::Weather::stars;
    else if (place == room::Place::snow || (winter && room::outdoor(place) && place != room::Place::beach))
        weather = room::Weather::snow;
    else if (room::outdoor(place) && environment_ok && ambient_humidity >= 70) weather = room::Weather::rain;
    else if ((place == room::Place::forest || place == room::Place::park) && daytime == room::Daytime::night)
        weather = room::Weather::fireflies;
    else if (room::outdoor(place) && daytime == room::Daytime::night) weather = room::Weather::stars;
    else if ((place == room::Place::park || place == room::Place::forest) && daytime == room::Daytime::day &&
             (!environment_ok || ambient_temperature >= 20))
        weather = room::Weather::butterflies;
    room::set_weather(weather);
}

// ------------------------------------------------------------------ album

static void discover(uint32_t genes) {
    const int found = album::discover(pet_album, genes);
    save_album();
    if (found) {
        char text[48];
        std::snprintf(text, sizeof(text), "Новое в альбоме: +%d", found);
        say(text);
    }
}

// The pet joins the album's history: when it dies, or moves into the family.
static void remember_pet() {
    if (tama_state.phase == tama::Phase::egg) return;
    album::Past pet = {};
    pet.genes = tama_state.genes;
    std::snprintf(pet.name, sizeof(pet.name), "%s", pet_name());
    pet.generation = tama_state.generation;
    pet.days = static_cast<uint8_t>(LV_MIN(255, tama::age_days(tama_state, wall_now())));
    pet.title = static_cast<uint8_t>(tama_state.form);
    pet.shared = married;
    album::remember(pet_album, pet);
    save_album();
}

static void show_album() {
    static const char *const titles[] = {"Окрасы", "Узоры и глаза", "Виды и породы", "Наши питомцы", "Достижения",
                                         "Достижения"};
    static char progress[40], text[420];
    const album::Progress done = album::progress(pet_album);
    std::snprintf(progress, sizeof(progress), "Открыто %d из %d", done.found, done.total);
    text[0] = '\0';
    auto line = [&](const char *value) {
        std::strncat(text, value, sizeof(text) - std::strlen(text) - 1);
        std::strncat(text, "\n", sizeof(text) - std::strlen(text) - 1);
    };
    auto found = [](uint32_t bits, int i, const char *name) { return bits >> i & 1 ? name : "???"; };
    switch (album_page) {
        case 1: {
            char row[64];
            for (int i = 0; i < genes::pattern_count; i += 2) {
                std::snprintf(row, sizeof(row), "%s   %s", found(pet_album.patterns, i,
                              genes::pattern_name(static_cast<genes::Pattern>(i))),
                              i + 1 < genes::pattern_count ? found(pet_album.patterns, i + 1,
                              genes::pattern_name(static_cast<genes::Pattern>(i + 1))) : "");
                line(row);
            }
            line("");
            for (int i = 0; i < genes::eyes_count; i += 3) {
                std::snprintf(row, sizeof(row), "%s   %s   %s",
                              found(pet_album.eyes, i, genes::eyes_name(static_cast<genes::Eyes>(i))),
                              i + 1 < genes::eyes_count ? found(pet_album.eyes, i + 1, genes::eyes_name(static_cast<genes::Eyes>(i + 1))) : "",
                              i + 2 < genes::eyes_count ? found(pet_album.eyes, i + 2, genes::eyes_name(static_cast<genes::Eyes>(i + 2))) : "");
                line(row);
            }
            break;
        }
        case 2: {
            char row[64];
            std::snprintf(row, sizeof(row), "%s   %s   %s", found(pet_album.species, 0, "Щенок"),
                          found(pet_album.species, 1, "Котёнок"), found(pet_album.species, 2, "Лисёнок"));
            line(row);
            std::snprintf(row, sizeof(row), "%s   %s", found(pet_album.species, 3, "Зайчик"),
                          found(pet_album.species, 4, "Панда"));
            line(row);
            line("");
            for (int i = 0; i < album::breed_count; i += 3) {
                std::snprintf(row, sizeof(row), "%s   %s   %s", found(pet_album.breeds, i, album::breed(i)),
                              i + 1 < album::breed_count ? found(pet_album.breeds, i + 1, album::breed(i + 1)) : "",
                              i + 2 < album::breed_count ? found(pet_album.breeds, i + 2, album::breed(i + 2)) : "");
                line(row);
            }
            break;
        }
        case 3:
            if (!pet_album.count) line("Здесь появятся питомцы,\nкоторых ты вырастишь");
            for (int i = 0; i < pet_album.count && i < 7; ++i) {
                const album::Past &pet = pet_album.history[i];
                char row[96];
                std::snprintf(row, sizeof(row), "%s, %s, %d %s", pet.name, genes::breed_name(genes::unpack(pet.genes)),
                              pet.days, days_word(pet.days));
                line(row);
            }
            break;
        case 4:
        case 5: {
            int done = 0;
            for (int i = 0; i < goals::goal_count; ++i) done += pet_goals.done >> i & 1;
            std::snprintf(progress, sizeof(progress), "Получено %d из %d", done, goals::goal_count);
            for (int i = (album_page - 4) * 7; i < goals::goal_count && i < (album_page - 3) * 7; ++i) {
                const auto goal = static_cast<goals::Goal>(i);
                char row[80];
                if (pet_goals.done >> i & 1) std::snprintf(row, sizeof(row), "+ %s", goals::name(goal));
                else std::snprintf(row, sizeof(row), "- %s, %d", goals::about(goal), goals::reward(goal));
                line(row);
            }
            break;
        }
        default:
            break;
    }
    ui::set_album({album_page + 1, 6, titles[album_page], progress, pet_album.colors, album_page ? text : nullptr});
}

static void open_album() {
    album_page = 0;
    show_album();
    show_pet_panel(ui::album_panel);
}

static void open_tree() {
    show_pet_panel(ui::tree_panel);
    static char text[120];
    bool ancestors = false;
    if (married) {
        lv_label_set_text(ui::tree_names[0], family_names.mother[0] ? family_names.mother : "Мама");
        lv_label_set_text(ui::tree_names[1], family_names.father[0] ? family_names.father : "Папа");
        pet_portrait_show(0, ui::tree_panel, grown_look(couple_family.header.mother), ui::tree_parent_x[0],
                          ui::tree_parent_ground, 0.34f, false);
        pet_portrait_show(1, ui::tree_panel, grown_look(couple_family.header.father), ui::tree_parent_x[1],
                          ui::tree_parent_ground, 0.34f, false);
        // Grandparents, when the parents were shared pets themselves.
        for (int i = 0; i < 4; ++i) {
            const uint32_t genes = family_names.ancestors[i];
            if (genes && genes::valid(genes)) {
                pet_portrait_show(3 + i, ui::tree_panel, grown_look(genes), ui::tree_grand_x[i], ui::tree_grand_ground,
                                  0.19f, false);
                ancestors = true;
            } else {
                pet_portrait_hide(3 + i);
            }
        }
    } else {
        lv_label_set_text(ui::tree_names[0], "");
        lv_label_set_text(ui::tree_names[1], "");
    }
    ui::set_tree_ancestors(ancestors);
    lv_label_set_text(ui::tree_names[2], pet_name());
    PetLook look = look_of(tama_state);
    if (tama_state.phase == tama::Phase::egg) look.scale_milli = 700;
    pet_portrait_show(2, ui::tree_panel, look, 233, ui::tree_pet_ground, 0.42f, false);
    // Earlier generations from the album.
    std::snprintf(text, sizeof(text), "Поколение %d", tama_state.generation);
    if (!married && !pet_album.count) std::snprintf(text, sizeof(text), "Поженитесь, и у малыша будет семья");
    // One line at the bottom of the circle: the pet before this one.
    if (pet_album.count) {
        char more[48];
        std::snprintf(more, sizeof(more), ", раньше %s", pet_album.history[0].name);
        std::strncat(text, more, sizeof(text) - std::strlen(text) - 1);
    }
    lv_label_set_text(ui::tree_text, text);
}

// ------------------------------------------------- tricks and more games

static const char *const trick_names[] = {"сидеть", "лапу", "кружиться", "голос"};

static const char *pet_voice() {
    static const char *const voices[] = {"Гав!", "Мяу!", "Тяв!", "Фыр!", "Ур-р!"};
    return voices[static_cast<int>(tama::looks(tama_state).species)];
}

// Shows a learned trick.
static void show_trick(int trick) {
    static const PetMood moods[] = {PetMood::happy, PetMood::boop, PetMood::playing, PetMood::excited};
    force_emotion(moods[trick], 2200);
    char text[48];
    if (trick == 3) std::snprintf(text, sizeof(text), "%s %s", pet_name(), pet_voice());
    else if (trick == 1) std::snprintf(text, sizeof(text), "%s", pet_line("{n} даёт лапу"));
    else if (trick == 2) std::snprintf(text, sizeof(text), "%s", pet_line("{n} кружится!"));
    else std::snprintf(text, sizeof(text), "%s", pet_line("{n} сидит, умница|{n} сидит, умничка"));
    say(text);
}

static int training_trick = -1;

static void minigame_done(MiniGame game, int score, bool won) {
    char text[80];
    if (game == MiniGame::train) {
        const int trick = training_trick;
        training_trick = -1;
        ++pet_goals.games;
        save_goals();
        last_activity = lv_tick_get();
        start_awake_cycle(last_activity);
        if (!won || trick < 0) {
            force_emotion(PetMood::sad, 1800);
            std::snprintf(text, sizeof(text), "%d из 5. Позанимаемся ещё", score);
            say(text);
            tama_refresh();
            return;
        }
        apply_care(static_cast<tama::Care>(static_cast<int>(tama::Care::train_sit) + trick));
        save_tama();
        earn(3);
        if (tama::knows(tama_state, trick)) {
            std::snprintf(text, sizeof(text), "%s: %s! +3 монеты", pet_line("Выучил трюк|Выучила трюк"),
                          trick_names[trick]);
            show_trick(trick);
        } else {
            std::snprintf(text, sizeof(text), "Хороший урок: %d из %d, +3 монеты", tama_state.tricks[trick],
                          tama::lessons_per_trick);
            force_emotion(PetMood::excited, 2000);
        }
        say(text);
        tama_refresh();
        return;
    }
    const int coins = LV_MIN(15, score / 2 + (won ? 5 : 0));
    std::snprintf(text, sizeof(text), won ? "%s: %d, победа! +%d монет" : "%s: %d, +%d монет",
                  minigame_name(game), score, coins);
    game_result(won, coins, text);
}

static void start_minigame(MiniGame game) {
    const tama::Result check = play_check();
    close_care();
    if (check != tama::Result::done) {
        refusal(check, tama::Care::game_lost);
        return;
    }
    char subtitle[48] = "";
    if (game == MiniGame::train) {
        training_trick = -1;
        for (int i = 0; i < tama::trick_count; ++i)
            if (!tama::knows(tama_state, i)) {
                training_trick = i;
                break;
            }
        if (training_trick < 0) {
            // Everything learned: show a trick instead of a lesson.
            int trick = static_cast<int>(lv_rand(0, tama::trick_count - 1));
            apply_care(tama::Care::pet);
            show_trick(trick);
            return;
        }
        std::snprintf(subtitle, sizeof(subtitle), "Учим: %s", trick_names[training_trick]);
    }
    minigame_start(game, look_of(tama_state), subtitle, minigame_done);
    set_brightness(255);
}

// Once a minute: holidays, birthdays and achievements.
static void life_tick() {
    static int minutes;
    ++minutes;
    if (partner_mood.mood && wall_now() - partner_mood.at < 12 * 3600 && minutes % 5 == 0 && !screen_asleep &&
        !pet_panel_open() && pet_alive() && !tama_state.asleep) {
        char text[64];
        std::snprintf(text, sizeof(text), "Половинка: %s", mood_word(partner_mood.mood));
        say(text);
        force_emotion(mood_pet(partner_mood.mood), 2200);
    }
    const time_t now = time(nullptr);
    if (now > 1700000000) {
        const time_t local = now + 3 * 3600;
        tm date;
        gmtime_r(&local, &date);
        const goals::Holiday holiday = goals::holiday(date.tm_mon + 1, date.tm_mday);
        const int year = date.tm_year + 1900 + (holiday == goals::Holiday::new_year && date.tm_mon == 11 ? 1 : 0);
        if (holiday != goals::Holiday::none && goals::celebrate(pet_goals, holiday, year)) {
            earn(goals::holiday_coins(holiday));
            const char *text = "Хэллоуин! +20 монет";
            if (holiday == goals::Holiday::new_year) {
                // A fir tree with lights for the room.
                const int tree = static_cast<int>(shop::Item::fir_tree);
                wallet.owned |= 1u << tree;
                wallet.placed |= 1u << (tree - shop::first_furniture);
                // And a hat with a pompom, put on at once.
                const int hat = static_cast<int>(shop::Item::santa_hat);
                wallet.owned |= 1u << hat;
                wallet.worn = static_cast<uint8_t>(hat);
                pet_set_wear(hat);
                save_wallet();
                update_room();
                text = "С Новым годом! Ёлка, шапка и +30 монет";
            } else if (holiday == goals::Holiday::valentine) {
                // A heart egg for the next egg of its own.
                const int egg = static_cast<int>(shop::Item::heart_egg);
                if (wallet.stock[egg] < shop::most_food) ++wallet.stock[egg];
                save_wallet();
                text = "С днём влюблённых! Сердечное яйцо и +30 монет";
            }
            call_attention(text);
            force_emotion(PetMood::love, 3000);
        }
    }
    const int age = tama::age_days(tama_state, wall_now());
    if (pet_alive() && age > 0 && age % 7 == 0 && pet_goals.birthday != age) {
        pet_goals.birthday = static_cast<uint8_t>(age);
        const int cake = static_cast<int>(shop::Item::cake);
        if (wallet.stock[cake] < shop::most_food) ++wallet.stock[cake];
        save_wallet();
        char text[64];
        std::snprintf(text, sizeof(text), "У %s день рождения! Торт в сумке", pet_name());
        call_attention(text);
        force_emotion(PetMood::excited, 3000);
    }
    goals::Facts facts = {};
    const genes::Rarity rarity = genes::rarity(tama::looks(tama_state));
    facts.hatched = tama_state.phase != tama::Phase::egg || pet_album.count;
    facts.adult = tama_state.stage >= tama::Stage::adult;
    facts.golden = tama_state.form == tama::Form::adult_golden;
    facts.cupid = tama_state.form == tama::Form::adult_cupid;
    facts.married = married;
    facts.perfect_week = pet_alive() && age >= 7 && tama_state.mistakes == 0;
    facts.rare = tama_state.phase != tama::Phase::egg && rarity >= genes::Rarity::rare;
    facts.legendary = tama_state.phase != tama::Phase::egg && rarity >= genes::Rarity::legendary;
    facts.all_tricks = true;
    for (int i = 0; i < tama::trick_count; ++i) facts.all_tricks &= tama::knows(tama_state, i);
    facts.album_found = album::progress(pet_album).found;
    facts.earned = wallet.earned;
    const uint32_t reached = goals::check(pet_goals, facts);
    // Every goal reached pays; the screen names the first of them.
    int announced = -1, coins = 0;
    for (int i = 0; i < goals::goal_count; ++i)
        if (reached >> i & 1) {
            const auto goal = static_cast<goals::Goal>(i);
            coins += goals::reward(goal);
            if (announced < 0) announced = i;
            // The collector finds a rare egg.
            if (goal == goals::Goal::collector) {
                const int egg = static_cast<int>(shop::Item::rare_egg);
                if (wallet.stock[egg] < shop::most_food) ++wallet.stock[egg];
            }
        }
    if (announced >= 0) {
        earn(coins);
        const auto goal = static_cast<goals::Goal>(announced);
        char text[72];
        std::snprintf(text, sizeof(text), goal == goals::Goal::collector ? "Достижение: %s! +%d и редкое яйцо" :
                      "Достижение: %s! +%d", goals::name(goal), coins);
        call_attention(text);
    }
    save_goals();
}

static void walk_tick() {
    if (!pending_steps) return;
    const int steps = pending_steps;
    pending_steps = 0;
    int coins = 0;
    const time_t local = (time(nullptr) > 1700000000 ? time(nullptr) : 0) + 3 * 3600;
    const int walks = goals::add_steps(pet_goals, steps, static_cast<int32_t>(local / 86400), coins);
    if (coins) earn(coins);
    for (int i = 0; i < walks && i < 3; ++i) apply_care(tama::Care::walk);
    if (walks) {
        save_tama();
        save_goals();
        if (!screen_asleep && pet_alive()) {
            char text[64];
            std::snprintf(text, sizeof(text), "Прогулка! Шагов сегодня: %u", static_cast<unsigned>(pet_goals.steps_today));
            say(text);
            force_emotion(PetMood::happy, 1800);
        }
    }
}

static void hatch_egg() {
    egg_taps = 0;
    if (apply_care(tama::Care::hatch) != tama::Result::done) return;
    save_tama();
    album::discover(pet_album, tama_state.genes);
    save_album();
    for (bool &alarm : alarmed) alarm = false;
    tama_refresh();
    force_emotion(PetMood::excited, 3000);
    // A pet of its own is named every time; the couple's when it has no name yet.
    if (!married || !family_names.pet[0]) open_naming();
    else say(pet_line("Привет! Я {n}"));
}

static void start_new_egg() {
    if (tama_state.phase != tama::Phase::dead) return;
    apply_care(tama::Care::hatch);
    egg_taps = 0;
    save_tama();
    tama_refresh();
    say("Постучи по яйцу");
}

// Wakes the screen for something the puppy needs right now.
static void call_attention(const char *text) {
    if (manual_sleep) return;
    const uint32_t now = lv_tick_get();
    last_activity = now;
    if (screen_asleep) {
        screen_asleep = false;
        waking_up = true;
        wake_started = now;
        wake_brightness = 0;
    }
    haptics_pulse();
    say(text);
}

static void tama_tick(lv_timer_t *) {
    if (photo_pairing_locked() || pairing_unlocking || wifi_startup_wait || wifi_setup_open) return;
    const uint32_t now = lv_tick_get();
    // Remembered across ticks: the shared puppy can also change when the
    // partner's actions arrive.
    static auto seen_phase = tama_state.phase;
    static auto stage = tama_state.stage;
    const bool was_alive = seen_phase == tama::Phase::alive;
    const bool was_naughty = tama_state.misbehaving;
    const bool was_dark_wanted = tama::calling(tama_state) && tama_state.asleep;
    const int poops = tama_state.poops;
    tama::advance(tama_state, wall_now());
    pet_link_report(static_cast<int>(tama_state.phase), static_cast<int>(tama_state.stage),
                    static_cast<int>(tama_state.form), tama_state.generation, tama_state.genes, married ? "" : own_name);
    const bool quiet = settings_open || photo_sync_is_open() || pet_panel_open() || guess.active;
    seen_phase = tama_state.phase;
    if (!quiet && !screen_asleep && time(nullptr) > 1700000000) {
        // A gift on the first look each day, Moscow time like the clock.
        const int32_t day = static_cast<int32_t>((time(nullptr) + 3 * 3600) / 86400);
        if (shop::take_daily_gift(wallet, day)) {
            save_wallet();
            say("Подарок дня: +10 монет");
        }
    }
    if (was_alive && tama_state.phase == tama::Phase::dead) {
        save_tama();
        remember_pet();
        end_guess(false);
        stop_catch();
        minigame_stop();
        close_care();
        tama_refresh();
        call_attention(tama_state.death == tama::Death::old_age ? pet_line("{n} прожил долгую жизнь|{n} прожила долгую жизнь")
                                                                : pet_line("{n} ушёл на радугу|{n} ушла на радугу"));
        return;
    }
    if (pet_alive()) {
        if (tama_state.stage != stage) {
            const bool grew = tama_state.stage > stage;
            stage = tama_state.stage;
            save_tama();
            if (grew) earn(shop::grow_reward);
            if (tama_state.stage == tama::Stage::adult) discover(tama_state.genes);
            char text[64];
            if (tama_state.stage == tama::Stage::adult)
                std::snprintf(text, sizeof(text), "%s: %s! +%d монет", pet_line("{n} вырос|{n} выросла"),
                              form_names[static_cast<int>(tama_state.form)], shop::grow_reward);
            else if (tama_state.stage == tama::Stage::senior)
                std::snprintf(text, sizeof(text), "%s", pet_line("{n} стал старичком|{n} стала старушкой"));
            else
                std::snprintf(text, sizeof(text), "%s! +%d монет", pet_line("{n} подрос|{n} подросла"), shop::grow_reward);
            if (tama_state.stage == tama::Stage::adult && tama_state.glowed)
                std::snprintf(text, sizeof(text), "%s", pet_line("{n}: шёрстка заиграла новыми красками!"));
            tama_refresh();
            if (!quiet) {
                call_attention(text);
                force_emotion(PetMood::excited, 3000);
            }
        }
        // One alarm when a need runs low; it re-arms once the need recovers.
        static const char *const alarms[] = {"{n} голоден|{n} голодна", "{n} скучает", "{n} устал|{n} устала",
                                             "{n} испачкался|{n} испачкалась", "{n} заболел|{n} заболела"};
        for (int i = 0; i < tama::need_count; ++i) {
            const auto need = static_cast<tama::Need>(i);
            const float value = tama::level(tama_state, need);
            const float low = need == tama::Need::health ? tama::sick_below : tama::low_below;
            if (!alarmed[i] && value < low && !(need == tama::Need::energy && tama_state.asleep)) {
                alarmed[i] = true;
                if (!quiet) call_attention(pet_line(alarms[i]));
            } else if (alarmed[i] && value > low + 10) {
                alarmed[i] = false;
            }
        }
        if (!quiet) {
            if (tama_state.misbehaving && !was_naughty) call_attention(pet_line("{n} капризничает"));
            else if (tama::calling(tama_state) && tama_state.asleep && !was_dark_wanted)
                call_attention(pet_line("{n} уснул. Выключи свет|{n} уснула. Выключи свет"));
            else if (tama_state.poops > poops && !screen_asleep) say(pet_line("{n} накакал|{n} накакала"));
        }
    }
    // The meters move by about one percent every ten minutes; refreshing the
    // open care screen every few seconds is plenty.
    static unsigned ticks;
    if (++ticks % 5 == 0) {
        if (care_open) refresh_care_panel();
        if (status_open) refresh_status_panel();
    }
    if (!pet_alive()) stage = tama_state.stage;
    tama_refresh();
    update_room();
    if (ticks % 10 == 0) walk_tick();
    if (ticks % 60 == 7) life_tick();
    // The shared puppy's checkpoint only changes with actions, saved then.
    if (!married && now - last_tama_save >= 10 * 60 * 1000) save_tama();
}

static void environment_tick(lv_timer_t *) {
    if (photo_pairing_locked() || pairing_unlocking || wifi_startup_wait || wifi_setup_open) return;
    const uint32_t now = lv_tick_get();
    if (settings_open || pet_panel_open() || photo_sync_is_open()) return;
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
        force_emotion(PetMood::hot, 3000);
        last_environment_reaction = now;
    } else if (temperature <= 18.0) {
        force_emotion(PetMood::cold, 3000);
        last_environment_reaction = now;
    } else if (humidity >= 70.0 || std::fabs(temperature - previous_temperature) >= 2.0) {
        force_emotion(PetMood::curious, 1500);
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

// PWR on the home screen: a short press puts BIBI to sleep or wakes it, a
// hold of about a second opens the settings. Elsewhere PWR goes back at once.
static constexpr uint32_t settings_hold_ms = 520;

static void sleep_now() {
    set_manual_sleep(true);
    close_care();
    screen_asleep = true;
    waking_up = false;
    tracking_touch = false;
    sleep_amount = 1000;
    set_brightness(0);
}

static void wake_now(uint32_t now) {
    last_activity = now;
    tracking_touch = false;
    if (home_mode && screen_asleep) home_view_wake();
    if (screen_asleep || screen_brightness < awake_brightness()) {
        screen_asleep = false;
        waking_up = true;
        wake_started = now;
        wake_brightness = screen_brightness;
        start_awake_cycle(now);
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
    if (catch_game_running() || minigame_running()) {
        if (toggle) {  // PWR ends the game without a result
            stop_catch();
            minigame_stop();
            start_awake_cycle(now);
        }
        return;
    }
    if (guess.active && toggle) {
        end_guess(false);
        return;
    }
    if (wedding_open || proposal_open || species_open || naming_open) {
        // These wait for an answer; PWR only closes the wedding.
        if (toggle && wedding_open) close_wedding();
        return;
    }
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
    if (care_open || status_open || games_open || shop_open || passport_open || album_open || tree_open) {
        // PWR or a quiet while closes the pet screens.
        if (toggle) close_care();
        else if (now - last_activity >= idle_timeout_ms) {
            close_care();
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
        ESP_LOGI("BIBI", "Sensors: BMI160 %s, SHT40 %s", bmi160_ok ? "ok" : "error", environment_ok ? "ok" : "waiting");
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
        close_care();
        end_guess(false);
        stop_catch();
        minigame_stop();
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
        if (stable && !manual_sleep && !wifi_setup_open && !wifi_startup_wait && !pairing_open &&
            !update_open && !photo_pairing_locked()) photo_sync_toggle();
    }
}

static void refresh_settings_values() {
    static const char *const levels[] = {"Выкл", "Слабо", "Средне", "Сильно"};
    lv_label_set_text(ui::vibration_value, haptics_available() ? levels[haptics_level()] : "Нет вибромотора");
    lv_label_set_text(ui::background_value, wallet.dark ? "Тёмный, бережёт батарею" : "Комната");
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
        case ui::Action::vibration:
            if (!haptics_available()) break;
            haptics_set_level((haptics_level() + 1) % 4);
            refresh_settings_values();
            haptics_pulse();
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
            open_passport();
            break;
        case ui::Action::album_open:
            open_album();
            break;
        case ui::Action::album_prev:
        case ui::Action::album_next:
            album_page = (album_page + (id == ui::Action::album_next ? 1 : 5)) % 6;
            show_album();
            break;
        case ui::Action::album_close:
            open_passport();
            break;
        case ui::Action::passport_close:
            refresh_care_panel();
            show_pet_panel(ui::care_panel);
            break;
        case ui::Action::name_gender:
        case ui::Action::name_next:
        case ui::Action::name_edit:
        case ui::Action::name_done:
        case ui::Action::letter_prev:
        case ui::Action::letter_next:
        case ui::Action::letter_erase:
        case ui::Action::letter_add:
            name_action(id);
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
        case ui::Action::game_train:
            start_minigame(MiniGame::train);
            break;
        case ui::Action::game_bubbles:
            start_minigame(MiniGame::bubbles);
            break;
        case ui::Action::game_jump:
            start_minigame(MiniGame::jump);
            break;
        case ui::Action::game_hide:
            start_minigame(MiniGame::hide);
            break;
        case ui::Action::game_memory:
            start_minigame(MiniGame::memory);
            break;
        case ui::Action::game_fishing:
            start_minigame(MiniGame::fishing);
            break;
        case ui::Action::game_maze:
            start_minigame(MiniGame::maze);
            break;
        case ui::Action::game_snake:
            start_minigame(MiniGame::snake);
            break;
        case ui::Action::update_check:
            update_asked = true;
            bibi_ota_check_now();
            lv_label_set_text(ui::update_value, "Проверяем…");
            break;
        case ui::Action::games_page:
            ui::show_games_page(-1);
            break;
        case ui::Action::new_egg:
            start_new_egg();
            break;
        case ui::Action::game_visit:
            start_visit();
            break;
        case ui::Action::shop_prev:
            shop_turn(-1);
            break;
        case ui::Action::shop_next:
            shop_turn(1);
            break;
        case ui::Action::shop_buy:
            shop_buy();
            break;
        case ui::Action::shop_use:
            shop_use();
            break;
        case ui::Action::shop_gift:
            shop_gift();
            break;
        case ui::Action::tree_open:
            open_tree();
            break;
        case ui::Action::tree_close:
            open_passport();
            break;
        case ui::Action::shop_category:
            shop_next_section();
            break;
        case ui::Action::near_toggle: {
            near_enable(!near_enabled());
            const uint8_t near_off = near_enabled() ? 0 : 1;
            save_blob("nearoff", &near_off, sizeof(near_off));
            refresh_settings_values();
            break;
        }
        case ui::Action::background:
            wallet.dark = !wallet.dark;
            save_wallet();
            update_room();
            refresh_settings_values();
            break;
        case ui::Action::shop_close:
            refresh_care_panel();
            show_pet_panel(ui::care_panel);
            break;
        case ui::Action::proposal_yes:
            answer_proposal(true);
            break;
        case ui::Action::proposal_no:
            answer_proposal(false);
            break;
        case ui::Action::wedding_close:
            close_wedding();
            break;
        default: {
            const auto index = static_cast<intptr_t>(id) - static_cast<intptr_t>(ui::Action::care_first);
            const auto species = static_cast<intptr_t>(id) - ui::species_base;
            if (index >= 0 && index < ui::care_button_count) do_care(static_cast<ui::CareButton>(index));
            else if (species >= 0 && species < genes::species_count) choose_species(static_cast<int>(species));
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
    if (home_view_prologue_active()) return false;
    return couple_notice && !settings_open && !pet_panel_open() && !guess.active && !wifi_setup_open && !wifi_startup_wait &&
           !pairing_open && !reset_open && !update_open && !photo_sync_is_open() &&
           lv_obj_is_hidden(couple_notice);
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
        update_fx_start(static_cast<int>(tama::looks(tama_state).species));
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
    if (dog) force_emotion(PetMood::excited, 3800);
    else if (std::strcmp(kind, "date") == 0) pet_show(PetMood::excited, 3600);
    else pet_show(PetMood::love, 3600);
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
    if (home_view_prologue_active()) return false;
    if (!pairing_success_panel || wifi_startup_wait || wifi_setup_open) return false;
    close_wifi_setup();
    pairing_unlocking = true;
    lv_obj_set_hidden(pairing_panel, true);
    if (home_mode) {
        // The heroes come home: one short scene, then the flat.
        set_brightness(255);
        home_view_welcome_home([] {
            pairing_unlocking = false;
            close_pairing_screen();
            home_view_wake();
        });
        return true;
    }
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
    start_setup_steps();
    home_view_wake();
}

// Wi-Fi first (only if nothing is saved), then the QR for the account.
static void start_setup_steps() {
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
    room::init(screen);
    if (home_mode) {
        pet_set_visible(false);
        HomeHooks hooks;
        hooks.local_time = home_local_time;
        hooks.heart = [] { send_wave(false); };
        hooks.prologue_done = after_prologue;
        hooks.needs_wifi = [] { return !bibi_wifi_has_profiles(); };
        uint8_t said = 0;
        load_blob("pillow", &said, sizeof(said));
        hooks.pillow_said = said != 0;
        hooks.pillow_seen = [] {
            uint8_t one = 1;
            save_blob("pillow", &one, sizeof(one));
        };
        home_view_init(screen, hooks);
        gift_init();
        gift_set_reporters(home_view_plan_text, home_view_perf_text);
        lv_timer_create([](lv_timer_t *) { home_view_service(); }, 200, nullptr);
    }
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
    minigames_init(screen);
    power_fx_init(screen);
    update_fx_init(ui::update_panel);
    lv_timer_create(power_tick, 1000, nullptr);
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
    if (!home_mode) {
        lv_timer_create(tama_tick, 1000, nullptr);
        lv_timer_create(guess_tick, 100, nullptr);
        lv_timer_create(guest_tick, 40, nullptr);
        lv_timer_create(environment_tick, 1000, nullptr);
        tama_refresh();
        if (tama_state.phase == tama::Phase::egg) say("Постучи по яйцу");
    }
    lv_timer_t *memory_timer = lv_timer_create(log_memory, 1800, nullptr);
    lv_timer_set_repeat_count(memory_timer, 1);
    photo_sync_ui_init();
    const GiftState gift = home_mode ? gift_state() : GiftState::normal;
    if (gift == GiftState::armed) {
        home_view_show_star();               // waits for the recipient
    } else if (gift_in_progress()) {
        // Interrupted: continue from the chapter it reached.
        home_view_start_prologue(false, static_cast<uint8_t>(gift) - static_cast<uint8_t>(GiftState::greeting) + 1);
    } else {
        start_setup_steps();
        if (home_mode) home_view_wake();
    }
}
