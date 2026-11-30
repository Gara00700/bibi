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

struct Eye {
    lv_obj_t *lid;
    lv_obj_t *pupil;
    lv_obj_t *depth;
    lv_obj_t *glints[2];
    lv_obj_t *star;
    lv_obj_t *smile;
    lv_obj_t *sleep_lid;
};

struct Expression {
    int height[2];
    int width[2];
    int pupil[2];
    uint32_t white[2];
    uint32_t iris;
    int look_x;
    int look_y;
    int roundness;
};

static constexpr Expression normal = {{170, 170}, {146, 146}, {82, 82},
    {0xB9DDFF, 0xB9DDFF}, 0x123D83, 0, -2, 73};
static constexpr Expression alien = {{145, 145}, {125, 125}, {0, 0},
    {0x9FF7CB, 0xA5F4FF}, 0x06262C, 0, 0, 65};
static constexpr Expression excited = {{172, 172}, {152, 152}, {113, 113},
    {0xFFF9FF, 0xFFF9FF}, 0x33104D, 0, 0, 76};
static constexpr Expression happy = {{72, 72}, {146, 146}, {0, 0},
    {0xFFF5DB, 0xFFF5DB}, 0x070605, 0, 0, 73};
static constexpr Expression sleepy = {{83, 83}, {150, 150}, {75, 75},
    {0xDEC2FF, 0xDEC2FF}, 0x39205A, 0, 9, 28};
static constexpr Expression curious = {{160, 82}, {151, 139}, {79, 73},
    {0xC9ECFF, 0xC9ECFF}, 0x071526, 24, 0, 75};
static constexpr Expression angry = {{92, 92}, {164, 164}, {68, 68},
    {0xFFB7A8, 0xFFB7A8}, 0x4A0500, 0, 8, 24};
static constexpr Expression surprised = {{184, 184}, {154, 154}, {62, 62},
    {0xE8FAFF, 0xE8FAFF}, 0x123D83, 0, 0, 78};
static constexpr Expression secret = {{174, 174}, {150, 150}, {92, 92},
    {0xFFD1F5, 0xC8FFF1}, 0x7A156E, 0, -1, 78};
static constexpr int closed_eye_height = 12;
static constexpr uint32_t idle_timeout_ms = 20000;
static constexpr uint32_t sleep_fade_ms = 2500;
static constexpr uint32_t sleep_start_ms = idle_timeout_ms - sleep_fade_ms;
static constexpr uint32_t eyelid_close_ms = 1950;
static constexpr uint32_t battery_interval_ms = 10000;
static constexpr uint32_t moment_duration_ms = 1850;
static Eye eyes[2];
static adc_oneshot_unit_handle_t battery_adc;
static adc_cali_handle_t battery_cali;
static uint32_t last_activity;
static uint32_t last_battery_read;
static uint32_t last_blink;
static uint32_t next_blink_delay;
static int touch_x;
static int touch_y;
static const Expression *moment;
static uint32_t moment_started;
static uint32_t moment_delay;
static int moment_look_x;
static int moment_look_y;
static bool first_glance;
static int shown_x;
static int shown_y;
static bool tracking_touch;
static bool screen_asleep;
static uint8_t screen_brightness = 255;
static bool waking_up;
static uint32_t wake_started;
static uint8_t wake_brightness;
static int sleep_amount;
static int sleep_blink;
static int battery_shown = -1;
static i2c_master_dev_handle_t bmi160_device;
static bool bmi160_ok;
static uint32_t angry_until;
static uint32_t forced_until;
static uint32_t forced_started;
static const Expression *forced_expression;
static int inertial_x;
static int inertial_y;
static int tilt_x;
static int tilt_y;
static int mood = 62;
static int energy = 72;
static int curiosity = 68;
static int irritation = 8;
static bool personality_dirty;
static uint32_t last_personality_tick;
static uint32_t last_personality_save;
static uint32_t last_environment_read;
static uint32_t last_environment_reaction;
static double ambient_temperature = 23.0;
static double ambient_humidity = 45.0;
static bool environment_ok;
static uint32_t touch_pressed_at;
static uint32_t last_tap_at;
static bool hold_handled;
static int secret_step;
static uint32_t secret_step_at;
static bool face_down;
static uint32_t face_down_since;
static uint32_t calm_since;

enum BibiSound {
    SOUND_TOUCH = 0,
    SOUND_HAPPY,
    SOUND_SURPRISE,
    SOUND_ANGRY,
    SOUND_SLEEP,
    SOUND_SECRET,
    SOUND_CURIOUS,
};

void start_bibi_sound(int sound);

static void change_personality(int mood_delta, int energy_delta, int curiosity_delta, int irritation_delta) {
    mood = LV_CLAMP(0, mood + mood_delta, 100);
    energy = LV_CLAMP(0, energy + energy_delta, 100);
    curiosity = LV_CLAMP(0, curiosity + curiosity_delta, 100);
    irritation = LV_CLAMP(0, irritation + irritation_delta, 100);
    personality_dirty = true;
}

// The eye faces and the puppy share one emotion vocabulary.
static PetMood pet_mood_for(const Expression *expression) {
    if (expression == &happy) return PetMood::happy;
    if (expression == &excited) return PetMood::excited;
    if (expression == &sleepy) return PetMood::sleepy;
    if (expression == &curious || expression == &alien) return PetMood::curious;
    if (expression == &angry) return PetMood::grumpy;
    if (expression == &surprised) return PetMood::surprised;
    if (expression == &secret) return PetMood::love;
    return PetMood::idle;
}

static void force_emotion(const Expression *expression, uint32_t duration_ms, int sound = -1) {
    pet_show(pet_mood_for(expression), duration_ms);
    forced_expression = expression;
    forced_started = lv_tick_get();
    forced_until = forced_started + duration_ms;
    moment = nullptr;
    if (sound >= 0) start_bibi_sound(sound);
}

static void load_personality() {
    esp_err_t init = nvs_flash_init();
    if (init == ESP_ERR_NVS_NO_FREE_PAGES || init == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        init = nvs_flash_init();
    }
    if (init != ESP_OK) return;
    nvs_handle_t handle;
    if (nvs_open("bibi", NVS_READONLY, &handle) != ESP_OK) return;
    uint8_t value;
    if (nvs_get_u8(handle, "mood", &value) == ESP_OK) mood = value;
    if (nvs_get_u8(handle, "energy", &value) == ESP_OK) energy = value;
    if (nvs_get_u8(handle, "curiosity", &value) == ESP_OK) curiosity = value;
    if (nvs_get_u8(handle, "irritation", &value) == ESP_OK) irritation = value;
    nvs_close(handle);
}

static void save_personality() {
    if (!personality_dirty) return;
    nvs_handle_t handle;
    if (nvs_open("bibi", NVS_READWRITE, &handle) != ESP_OK) return;
    nvs_set_u8(handle, "mood", mood);
    nvs_set_u8(handle, "energy", energy);
    nvs_set_u8(handle, "curiosity", curiosity);
    nvs_set_u8(handle, "irritation", irritation);
    nvs_commit(handle);
    nvs_close(handle);
    personality_dirty = false;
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

static int ease_toward(int value, int target) {
    const int delta = target - value;
    return value + (delta > 0 ? (delta + 3) / 4 : (delta - 3) / 4);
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
    moment = nullptr;
    moment_started = now;
    moment_delay = lv_rand(1100, 2100);
    first_glance = true;
    last_blink = now - 210;
    next_blink_delay = lv_rand(600, 1000);
}

static void update_moment(uint32_t now, uint32_t idle_ms) {
    const uint32_t age = now - moment_started;
    if (moment && age >= moment_duration_ms) moment = nullptr;
    if (age < moment_delay || idle_ms + moment_duration_ms >= sleep_start_ms) return;

    // Glances and pauses are more common than big reactions.
    const uint32_t choice = first_glance ? 0 : lv_rand(0, 99);
    first_glance = false;
    if (choice < 22) moment = &normal;
    else if (choice < 22 + curiosity / 3) moment = &curious;
    else if (choice < 42 + mood / 3) moment = &happy;
    else if (choice < 52 + energy / 3) moment = &excited;
    else if (choice < 90) moment = irritation > 55 ? &angry : &alien;
    else moment = nullptr;

    // Pick a point on the whole 360-degree viewing circle instead of only left/right.
    const float angle = static_cast<float>(lv_rand(0, 359)) * 0.0174532925f;
    moment_look_x = static_cast<int>(std::cos(angle) * 24.0f);
    moment_look_y = static_cast<int>(std::sin(angle) * 17.0f);
    if (moment == &curious) moment_look_x = 8;
    moment_started = now;
    moment_delay = (moment ? moment_duration_ms : 0) + lv_rand(2500, 5100);
}

static void draw_smile(lv_event_t *event) {
    lv_area_t area;
    lv_obj_get_coords(lv_event_get_current_target_obj(event), &area);
    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.center = {area.x1 + 76, area.y1 + 79};
    arc.radius = 73;
    arc.width = 29;
    arc.start_angle = 199;
    arc.end_angle = 341;
    arc.rounded = true;
    arc.color = lv_color_hex(0xFFF5DB);
    arc.opa = lv_obj_get_style_opa(lv_event_get_current_target_obj(event), LV_PART_MAIN);
    lv_draw_arc(lv_event_get_layer(event), &arc);
}

static void draw_star(lv_event_t *event) {
    lv_obj_t *star = lv_event_get_current_target_obj(event);
    lv_area_t area;
    lv_obj_get_coords(star, &area);
    const int x = area.x1 + 18, y = area.y1 + 18;
    static constexpr int points[][2] = {
        {0,-17}, {5,-6}, {16,-5}, {8,3}, {10,15},
        {0,9}, {-10,15}, {-8,3}, {-16,-5}, {-5,-6}
    };
    lv_draw_triangle_dsc_t triangle;
    lv_draw_triangle_dsc_init(&triangle);
    triangle.color = lv_color_white();
    triangle.opa = lv_obj_get_style_opa(star, LV_PART_MAIN);
    triangle.p[0] = {x, y};
    for (unsigned i = 0; i < 10; ++i) {
        const auto &a = points[i];
        const auto &b = points[(i + 1) % 10];
        triangle.p[1] = {x + a[0], y + a[1]};
        triangle.p[2] = {x + b[0], y + b[1]};
        lv_draw_triangle(lv_event_get_layer(event), &triangle);
    }
}

// Screens live in ui.cpp; these names keep the application logic readable.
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
static bool dog_visible = true;
static lv_timer_t *couple_notice_timer;
static int volume = 65;
static bool update_open;
static std::atomic_bool ui_resting{false};
static constexpr gpio_num_t settings_key = GPIO_NUM_17; // PWR sense; GPIO18 holds power.

bool bibi_ui_resting() { return ui_resting.load(); }

static void animate_eyes(lv_timer_t *) {
    ui_resting = screen_asleep && !photo_sync_is_open() && !settings_open && !pairing_open &&
                 !wifi_setup_open && !wifi_startup_wait && !reset_open && !update_open;
    if (photo_sync_is_open() || settings_open || pairing_open || wifi_setup_open || wifi_startup_wait ||
        update_open) return;
    const uint32_t now = lv_tick_get();
    if (screen_asleep) return;
    const uint32_t idle_ms = tracking_touch ? 0 : now - last_activity;
    if (idle_ms >= idle_timeout_ms) {
        set_brightness(0);
        sleep_amount = 1000;
        sleep_blink = 1000;
        screen_asleep = true;
        return;
    }
    if (now - last_battery_read >= battery_interval_ms) update_battery(now);

    const Expression *pose = &normal;
    int amount = 0;
    int blink = 0;
    int gaze_x = 0;
    int gaze_y = 0;
    if (idle_ms >= sleep_start_ms) {
        const uint32_t elapsed = idle_ms - sleep_start_ms;
        pose = &sleepy;
        amount = smooth_progress(elapsed, 900);
        blink = elapsed > 900 ? smooth_progress(elapsed - 900, eyelid_close_ms - 900) : 0;
        sleep_amount = amount;
        sleep_blink = blink;
        const int fade = smooth_progress(elapsed, sleep_fade_ms);
        set_brightness(1 + 254 * (1000 - fade) / 1000);
        gaze_y = 12;
    } else if (waking_up) {
        const int progress = smooth_progress(now - wake_started, 320);
        pose = &sleepy;
        amount = blend(sleep_amount, 0, progress);
        blink = blend(sleep_blink, 0, progress);
        set_brightness(blend(wake_brightness, 255, progress));
        waking_up = progress < 1000;
    } else {
        if (idle_ms + 210 < sleep_start_ms && now - last_blink >= next_blink_delay) {
            last_blink = now;
            next_blink_delay = lv_rand(2400, 4400);
        }
        const uint32_t blink_ms = now - last_blink;
        if (blink_ms < 90) blink = smooth_progress(blink_ms, 90);
        else if (blink_ms < 210) blink = 1000 - smooth_progress(blink_ms - 90, 120);

        const bool angry_active = static_cast<int32_t>(angry_until - now) > 0;
        const bool forced_active = forced_expression && static_cast<int32_t>(forced_until - now) > 0;
        if (!angry_active && !forced_active) update_moment(now, idle_ms);
        if (angry_active) {
            pose = &angry;
            const uint32_t remaining = angry_until - now;
            const uint32_t elapsed = 1450 - LV_MIN(1450u, remaining);
            const int enter = smooth_progress(elapsed, 140);
            const int leave = remaining < 260 ? smooth_progress(260 - remaining, 260) : 0;
            amount = enter * (1000 - leave) / 1000;
            gaze_y = 8;
            blink = 0;
        } else if (forced_active) {
            pose = forced_expression;
            const uint32_t remaining = forced_until - now;
            const int enter = smooth_progress(now - forced_started, 150);
            const int leave = remaining < 260 ? smooth_progress(260 - remaining, 260) : 0;
            amount = enter * (1000 - leave) / 1000;
            blink = blink * (1000 - amount) / 1000;
        } else if (moment) {
            const uint32_t age = now - moment_started;
            const int weight = age < 350 ? smooth_progress(age, 350) :
                age < 1250 ? 1000 : 1000 - smooth_progress(age - 1250, moment_duration_ms - 1250);
            pose = moment;
            amount = pose == &normal ? 0 : weight;
            gaze_x = blend(0, moment_look_x, weight);
            gaze_y = blend(0, moment_look_y, weight);
            blink = blink * (1000 - amount) / 1000;
        }

        // The accelerometer moves a virtual eyeball with inertia. The opposite
        // direction feels like a loose, three-dimensional eye inside the case.
        if (!tracking_touch && !angry_active) {
            gaze_x += inertial_x;
            gaze_y += inertial_y;
        }

        if (tracking_touch || idle_ms < 850) {
            const int release = tracking_touch ? 0 : smooth_progress(idle_ms, 850);
            gaze_x = blend(touch_x - blend(0, pose->look_x, amount), gaze_x, release);
            gaze_y = blend(touch_y - blend(normal.look_y, pose->look_y, amount), gaze_y, release);
        }
    }
    if (dog_visible) {
        // Drowsiness first lowers the eyelids, then the closing blink shuts them.
        const int sleep = idle_ms >= sleep_start_ms || waking_up ? LV_MAX(amount * 4 / 10, blink) : 0;
        static const Expression *shown_moment = nullptr;
        if (moment != shown_moment) {
            shown_moment = moment;
            if (moment && moment != &normal) pet_show(pet_mood_for(moment), moment_duration_ms);
        }
        pet_update(now, sleep);
        return;
    }
    const int x = ease_toward(shown_x, LV_CLAMP(-27, gaze_x + blend(0, pose->look_x, amount), 27));
    const int y = ease_toward(shown_y, gaze_y + blend(normal.look_y, pose->look_y, amount));
    static int previous_amount = -1, previous_blink = -1;
    static const Expression *previous_pose;
    if (amount == previous_amount && blink == previous_blink && pose == previous_pose &&
        x == shown_x && y == shown_y) return;

    const int smile_strength = pose == &happy ? amount : 0;
    const int star_strength = pose == &excited ? amount : 0;
    for (int i = 0; i < 2; ++i) {
        const Eye &eye = eyes[i];
        const int width = blend(normal.width[i], pose->width[i], amount);
        const int open_height = blend(normal.height[i], pose->height[i], amount);
        const int height = blend(open_height, closed_eye_height, blink);
        const int pupil = blend(normal.pupil[i], pose->pupil[i], amount);
        // A circle projected near the edge of a sphere becomes an ellipse. This
        // small perspective deformation is what makes the eye feel three-dimensional.
        const int x_perspective = LV_CLAMP(0, LV_ABS(x) * 1000 / 27, 1000);
        const int y_perspective = LV_CLAMP(0, LV_ABS(y) * 1000 / 25, 1000);
        const int pupil_width = pupil * (1000 - 270 * x_perspective / 1000) / 1000;
        const int pupil_height = pupil * height / open_height *
            (1000 - 180 * y_perspective / 1000) / 1000;
        const auto eye_color = lv_color_mix(lv_color_hex(pose->white[i]),
            lv_color_hex(normal.white[i]), blend(0, 255, amount));
        lv_obj_set_size(eye.lid, width, height);
        lv_obj_set_style_radius(eye.lid, blend(normal.roundness, pose->roundness, amount), 0);
        lv_obj_set_style_bg_color(eye.lid, eye_color, 0);
        lv_obj_set_style_opa(eye.lid, blend(255, 0, smile_strength), 0);
        lv_obj_set_hidden(eye.lid, smile_strength == 1000);
        lv_obj_set_hidden(eye.smile, smile_strength == 0);
        lv_obj_set_style_opa(eye.smile, blend(0, 255, smile_strength), 0);
        lv_obj_set_hidden(eye.pupil, pupil_width < 4 || pupil_height < 14);
        lv_obj_set_size(eye.pupil, pupil_width, pupil_height);
        lv_obj_set_style_bg_color(eye.pupil, lv_color_mix(lv_color_hex(pose->iris),
            lv_color_hex(normal.iris), blend(0, 255, amount)), 0);
        lv_obj_set_style_bg_color(eye.depth, lv_color_mix(lv_color_hex(pose->iris),
            lv_color_hex(0x245AA8), blend(0, 190, amount)), 0);
        const int x_limit = LV_MAX(0, (width - pupil_width) / 2 - 6);
        const int y_limit = LV_MAX(0, (height - pupil_height) / 2 - 6);
        lv_obj_align(eye.pupil, LV_ALIGN_CENTER, LV_CLAMP(-x_limit, x, x_limit),
            LV_CLAMP(-y_limit, y * height / open_height, y_limit));
        lv_obj_set_size(eye.depth, LV_MAX(4, pupil_width * 72 / 100),
            LV_MAX(4, pupil_height * 72 / 100));
        lv_obj_align(eye.depth, LV_ALIGN_CENTER, -x / 7 - 5, -y / 7 - 6);
        const int droop = pose == &sleepy ? amount : 0;
        const int gleam = LV_MIN(1000 - LV_MAX(star_strength, droop),
            LV_CLAMP(0, (pupil_height - 24) * 22, 1000));
        for (lv_obj_t *glint : eye.glints) lv_obj_set_style_bg_opa(glint, blend(0, 255, gleam), 0);
        lv_obj_set_hidden(eye.star, star_strength == 0 || pupil_height < 42);
        lv_obj_set_style_opa(eye.star, blend(0, 255, star_strength), 0);
        lv_obj_set_hidden(eye.sleep_lid, droop == 0 || height < 30);
        lv_obj_set_height(eye.sleep_lid, LV_MAX(1, height * droop * 46 / 100000));
        lv_obj_set_style_bg_opa(eye.sleep_lid, blend(0, 255, droop), 0);
    }
    previous_amount = amount;
    previous_blink = blink;
    previous_pose = pose;
    shown_x = x;
    shown_y = y;
}

void start_speaker_test();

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
    if (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING &&
        code != LV_EVENT_RELEASED && code != LV_EVENT_PRESS_LOST) return;
    const uint32_t now = lv_tick_get();
    if (code == LV_EVENT_PRESSED) {
        touch_pressed_at = now;
        hold_handled = false;
        start_bibi_sound(SOUND_TOUCH);
    }

    last_activity = now;
    tracking_touch = code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING;
    const bool waking = screen_asleep || screen_brightness < 255 || waking_up;
    if (waking && !waking_up) {
        waking_up = true;
        wake_started = last_activity;
        wake_brightness = screen_brightness;
        start_awake_cycle(last_activity);
    }
    if (screen_asleep) {
        screen_asleep = false;
        update_battery(last_activity);
    }
    if (code == LV_EVENT_PRESSING && !hold_handled && now - touch_pressed_at >= 850) {
        hold_handled = true;
        change_personality(5, -1, 0, -10);
        force_emotion(&happy, 1500, SOUND_HAPPY);
    }
    if ((code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) && !hold_handled) {
        if (now - last_tap_at < 430) {
            change_personality(8, 2, 2, -4);
            force_emotion(&excited, 1700, SOUND_HAPPY);
            last_tap_at = 0;
        } else {
            last_tap_at = now;
            change_personality(1, 0, 1, -1);
            lv_point_t point;
            lv_indev_get_point(lv_indev_active(), &point);
            if (dog_visible && pet_is_nose(point.x, point.y)) pet_show(PetMood::boop, 900);
            if (secret_step == 3 && now - secret_step_at < 3500) {
                secret_step = 0;
                change_personality(12, 4, 8, -12);
                force_emotion(&secret, 2800, SOUND_SECRET);
            }
        }
    }
    if (!tracking_touch) {
        pet_release_look();
        return;
    }
    lv_point_t point;
    lv_indev_get_point(lv_indev_active(), &point);
    pet_look(point.x, point.y);
    touch_x = (LV_CLAMP(0, point.x, LCD_H_RES - 1) - LCD_H_RES / 2) / 10;
    touch_y = (LV_CLAMP(0, point.y, LCD_V_RES - 1) - LCD_V_RES / 2) / 17;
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

    if (jerk > 23000 && now - last_shake > 1700) {
        last_shake = now;
        angry_until = now + 1450;
        // Shaken three times within 12 s, the puppy stops finding it funny.
        static uint32_t shakes[2];
        const bool too_much = shakes[0] && now - shakes[0] < 12000;
        shakes[0] = shakes[1];
        shakes[1] = now;
        pet_shake(100);
        pet_show(too_much ? PetMood::grumpy : PetMood::dizzy, too_much ? 4000 : 2400);
        change_personality(-4, -2, 0, 12);
        start_bibi_sound(SOUND_ANGRY);
        last_activity = now;
        tracking_touch = false;
        moment = nullptr;
        if (screen_asleep) {
            screen_asleep = false;
            set_brightness(255);
        }
        ESP_LOGI("BMI160", "Shake detected (jerk=%d)", jerk);
    }

    // Pick-up / sudden movement without a full shake.
    static uint32_t last_pickup = 0;
    if (jerk > 8500 && jerk <= 23000 && now - last_pickup > 2500 &&
        static_cast<int32_t>(angry_until - now) <= 0) {
        last_pickup = now;
        last_activity = now;
        change_personality(1, 1, 4, 0);
        force_emotion(&surprised, 1250, SOUND_SURPRISE);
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
        change_personality(0, 3, 0, -3);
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
        force_emotion(&surprised, 1100, SOUND_SURPRISE);
    } else if (!now_face_down) face_down_since = 0;

    // Resting peacefully for a while lowers irritation and makes BIBI content.
    if (jerk < 500 && screen_up_sign && static_cast<int>(z) * screen_up_sign > 10500) {
        if (!calm_since) calm_since = now;
        if (now - calm_since > 9000 && now - last_pickup > 9000) {
            calm_since = now;
            change_personality(2, 1, 0, -3);
        }
    } else calm_since = 0;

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
            force_emotion(&curious, 650, SOUND_CURIOUS);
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

static void personality_tick(lv_timer_t *) {
    if (photo_pairing_locked() || pairing_unlocking || wifi_startup_wait || wifi_setup_open) return;
    const uint32_t now = lv_tick_get();
    // Slow evolution makes two sessions feel connected without wearing flash out.
    if (now - last_personality_tick >= 60000) {
        last_personality_tick = now;
        change_personality(screen_asleep ? 0 : -1, screen_asleep ? 2 : -1,
            screen_asleep ? 0 : 1, irritation > 0 ? -1 : 0);
    }
    // Long-term personality decides the mood the puppy rests in.
    pet_set_base(irritation > 60 ? PetMood::grumpy : mood < 30 ? PetMood::sad :
                 energy < 22 ? PetMood::sleepy : PetMood::idle);
    if (personality_dirty && now - last_personality_save >= 120000) {
        save_personality();
        last_personality_save = now;
    }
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
    if (first || now - last_environment_reaction < 60000 || photo_sync_is_open() || settings_open) return;
    if (temperature >= 28.0) {
        change_personality(-2, -4, 0, 2);
        force_emotion(&sleepy, 1800, SOUND_SLEEP);
        pet_show(PetMood::hot, 3000);
        last_environment_reaction = now;
    } else if (temperature <= 18.0) {
        change_personality(-1, -2, 1, 1);
        force_emotion(&surprised, 1500, SOUND_SURPRISE);
        pet_show(PetMood::cold, 3000);
        last_environment_reaction = now;
    } else if (humidity >= 70.0) {
        change_personality(0, -1, 5, 0);
        force_emotion(&alien, 1900, SOUND_CURIOUS);
        last_environment_reaction = now;
    } else if (std::fabs(temperature - previous_temperature) >= 2.0) {
        change_personality(1, 0, 4, 0);
        force_emotion(&curious, 1500, SOUND_CURIOUS);
        last_environment_reaction = now;
    }
}

void user_app_init(void) {
    load_personality();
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
    lv_label_set_text(ui::face_value, dog_visible ? "Пёс" : "Глаза");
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

// Puppy or eye faces. The hidden face is not drawn at all; before, the eyes
// kept rendering behind the puppy (and showed through it).
static void set_face_mode(bool dog) {
    dog_visible = dog;
    pet_set_visible(dog);
    for (Eye &eye : eyes) {
        lv_obj_set_hidden(eye.lid, dog);
        if (dog) lv_obj_set_hidden(eye.smile, true);
    }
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
        case ui::Action::face:
            set_face_mode(!dog_visible);
            refresh_settings_values();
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
    }
}

// Russian plural of "день" for n.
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
    return couple_notice && !settings_open && !wifi_setup_open && !wifi_startup_wait &&
           !pairing_open && !reset_open && !update_open && !photo_sync_is_open() &&
           lv_obj_is_hidden(couple_notice);
}

bool bibi_update_may_start() {
    if (!update_panel || update_open || settings_open || wifi_setup_open || wifi_startup_wait ||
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
    if (dog) force_emotion(&excited, 3800, SOUND_CURIOUS);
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

static lv_obj_t *rounded_shape(lv_obj_t *parent, int width, int height, uint32_t color) {
    lv_obj_t *shape = lv_obj_create(parent);
    lv_obj_remove_style_all(shape);
    lv_obj_set_scrollable(shape, false);
    lv_obj_set_clickable(shape, false);
    lv_obj_set_size(shape, width, height);
    lv_obj_set_style_radius(shape, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(shape, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(shape, LV_OPA_COVER, 0);
    return shape;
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

    for (int i = 0; i < 2; ++i) {
        Eye &eye = eyes[i];
        const int offset = i == 0 ? -78 : 78;
        eye.lid = rounded_shape(screen, normal.width[i], normal.height[i], normal.white[i]);
        lv_obj_align(eye.lid, LV_ALIGN_CENTER, offset, 0);
        const int pupil = normal.pupil[i];
        eye.pupil = rounded_shape(eye.lid, pupil, pupil, normal.iris);
        lv_obj_center(eye.pupil);
        eye.depth = rounded_shape(eye.pupil, pupil * 72 / 100, pupil * 72 / 100, 0x245AA8);
        lv_obj_set_style_bg_opa(eye.depth, 105, 0);
        lv_obj_align(eye.depth, LV_ALIGN_CENTER, -5, -6);
        eye.glints[0] = rounded_shape(eye.pupil, 24, 24, 0xFFFFFF);
        lv_obj_align(eye.glints[0], LV_ALIGN_CENTER, -17, -18);
        eye.glints[1] = rounded_shape(eye.pupil, 10, 10, 0xFFFFFF);
        lv_obj_align(eye.glints[1], LV_ALIGN_CENTER, 18, 14);

        eye.star = rounded_shape(eye.pupil, 37, 37, 0);
        lv_obj_set_style_bg_opa(eye.star, LV_OPA_TRANSP, 0);
        lv_obj_align(eye.star, LV_ALIGN_CENTER, 13, -13);
        lv_obj_add_event_cb(eye.star, draw_star, LV_EVENT_DRAW_MAIN, nullptr);
        lv_obj_set_hidden(eye.star, true);

        eye.sleep_lid = rounded_shape(eye.lid, lv_pct(100), 1, 0xB795E4);
        lv_obj_align(eye.sleep_lid, LV_ALIGN_TOP_MID, 0, 0);
        lv_obj_set_hidden(eye.sleep_lid, true);

        eye.smile = rounded_shape(screen, 152, 96, 0);
        lv_obj_set_style_bg_opa(eye.smile, LV_OPA_TRANSP, 0);
        lv_obj_align(eye.smile, LV_ALIGN_CENTER, offset, 3);
        lv_obj_add_event_cb(eye.smile, draw_smile, LV_EVENT_DRAW_MAIN, nullptr);
        lv_obj_set_hidden(eye.smile, true);
    }

    pet_init(screen);
    set_face_mode(dog_visible);
    ui::build_home(screen);
    couple_notice_timer = lv_timer_create([](lv_timer_t *timer) {
        ui::hide_notice();
        lv_timer_pause(timer);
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
    lv_obj_add_event_cb(touch_area, bibi_touch, LV_EVENT_ALL, nullptr);

    lv_timer_create(photo_button_tick, 20, nullptr);
    ui::build_panels(screen, BIBI_WEB_URL);
    lv_obj_add_event_cb(ui::settings_list, [](lv_event_t *) { last_activity = lv_tick_get(); },
                        LV_EVENT_SCROLL, nullptr);
    lv_obj_add_event_cb(update_panel, bibi_touch, LV_EVENT_PRESSED, nullptr);
    refresh_settings_values();
    lv_timer_create(settings_tick, 20, nullptr);

    last_activity = lv_tick_get();
    last_personality_tick = last_activity;
    last_personality_save = last_activity;
    last_environment_read = last_activity - 15000;
    start_awake_cycle(last_activity);
    update_battery(last_activity);
    lv_timer_create(animate_eyes, 25, nullptr);
    lv_timer_create(bmi160_tick, 40, nullptr);
    lv_timer_create(personality_tick, 1000, nullptr);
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
