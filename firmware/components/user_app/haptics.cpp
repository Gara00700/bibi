#include "haptics.h"

#include <atomic>
#include <cstdint>
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"

namespace {
constexpr auto timer_id = LEDC_TIMER_2;
constexpr auto mode = LEDC_LOW_SPEED_MODE;
constexpr auto channel = LEDC_CHANNEL_4;
constexpr unsigned duties[] = {0, 128, 192, 255};
constexpr char tag[] = "BIBI_HAPTIC";
std::atomic_int strength{0};
esp_timer_handle_t pulse_timer;
esp_timer_handle_t pattern_timer;
SemaphoreHandle_t pulse_lock;
unsigned short pattern[8];
int pattern_count, pattern_step;

void pattern_next(void *) {
    xSemaphoreTake(pulse_lock, portMAX_DELAY);
    if (pattern_step >= pattern_count || !strength) {
        ledc_set_duty_and_update(mode, channel, 0, 0);
        pattern_count = 0;
    } else {
        const bool on = (pattern_step & 1) == 0;
        ledc_set_duty_and_update(mode, channel, on ? duties[strength] : 0, 0);
        esp_timer_start_once(pattern_timer, pattern[pattern_step] * 1000ULL);
        ++pattern_step;
    }
    xSemaphoreGive(pulse_lock);
}

void stop_motor(void *) {
    xSemaphoreTake(pulse_lock, portMAX_DELAY);
    // A new request might have restarted the timer while this callback waited.
    if (!esp_timer_is_active(pulse_timer)) ledc_set_duty_and_update(mode, channel, 0, 0);
    xSemaphoreGive(pulse_lock);
}
}

void haptics_init() {
    nvs_handle_t handle;
    if (nvs_open("bibi_haptics", NVS_READONLY, &handle) == ESP_OK) {
        uint8_t saved = 0;
        if (nvs_get_u8(handle, "level", &saved) == ESP_OK && saved <= 3) strength = saved;
        nvs_close(handle);
    }
    constexpr int pin = CONFIG_BIBI_HAPTIC_GPIO;
    if (pin < 0 || !GPIO_IS_VALID_OUTPUT_GPIO(pin)) {
        ESP_LOGI(tag, "Motor output disabled");
        return;
    }
    ledc_timer_config_t timer = {};
    timer.speed_mode = mode;
    timer.duty_resolution = LEDC_TIMER_8_BIT;
    timer.timer_num = timer_id;
    timer.freq_hz = 20000;
    timer.clk_cfg = LEDC_AUTO_CLK;
    ledc_channel_config_t output = {};
    output.gpio_num = pin;
    output.speed_mode = mode;
    output.channel = channel;
    output.timer_sel = timer_id;
    pulse_lock = xSemaphoreCreateMutex();
    if (!pulse_lock || ledc_timer_config(&timer) != ESP_OK || ledc_channel_config(&output) != ESP_OK) {
        ESP_LOGW(tag, "Motor output initialization failed");
        return;
    }
    esp_timer_create_args_t pulse = {};
    pulse.callback = stop_motor;
    pulse.name = "bibi_haptic";
    if (esp_timer_create(&pulse, &pulse_timer) != ESP_OK) {
        pulse_timer = nullptr;
        ESP_LOGW(tag, "Motor timeout initialization failed");
    }
    esp_timer_create_args_t rhythm = {};
    rhythm.callback = pattern_next;
    rhythm.name = "bibi_rhythm";
    if (esp_timer_create(&rhythm, &pattern_timer) != ESP_OK) pattern_timer = nullptr;
}

bool haptics_available() { return pulse_timer != nullptr; }
int haptics_level() { return strength; }

bool haptics_set_level(int level) {
    if (level < 0 || level > 3) return false;
    if (level == strength) return true;
    nvs_handle_t handle;
    if (nvs_open("bibi_haptics", NVS_READWRITE, &handle) != ESP_OK) return false;
    esp_err_t result = nvs_set_u8(handle, "level", level);
    if (result == ESP_OK) result = nvs_commit(handle);
    nvs_close(handle);
    if (result != ESP_OK) return false;
    strength = level;
    if (!level && haptics_available()) {
        xSemaphoreTake(pulse_lock, portMAX_DELAY);
        esp_timer_stop(pulse_timer);
        ledc_set_duty_and_update(mode, channel, 0, 0);
        xSemaphoreGive(pulse_lock);
    }
    return true;
}

void haptics_pulse() {
    if (!haptics_available()) return;
    xSemaphoreTake(pulse_lock, portMAX_DELAY);
    const int level = strength;
    if (level) {
        esp_timer_stop(pulse_timer);
        if (esp_timer_start_once(pulse_timer, 160000) == ESP_OK)
            ledc_set_duty_and_update(mode, channel, duties[level], 0);
        else
            ledc_set_duty_and_update(mode, channel, 0, 0);
    }
    xSemaphoreGive(pulse_lock);
}

void haptics_pattern(const unsigned short *steps, int count) {
    if (!haptics_available() || !pattern_timer || count <= 0 || !strength) return;
    if (count > 8) count = 8;
    xSemaphoreTake(pulse_lock, portMAX_DELAY);
    esp_timer_stop(pattern_timer);
    esp_timer_stop(pulse_timer);
    for (int i = 0; i < count; ++i) pattern[i] = steps[i];
    pattern_count = count;
    pattern_step = 0;
    xSemaphoreGive(pulse_lock);
    pattern_next(nullptr);
}
