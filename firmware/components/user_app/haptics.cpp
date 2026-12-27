// The vibration motor: an external module with IN/VCC/GND, IN on GPIO 1.
// A plain digital output, active high, low after start. No PWM: the 20 kHz PWM
// of build 19 gave no noticeable buzz and must not come back.
//
// One task owns GPIO 1 and does all the waiting, so the UI never blocks:
//   - «Тест 2/3» (verified in build 20): 2 s HIGH, 3 s LOW, again and again
//     until switched off; switching off drops the pin to LOW at once. The test
//     is never restored after a restart.
//   - «В сценках»: short rhythms for the flat's moments (a kiss, a hug...),
//     HIGH for each «on» step of at least 120 ms. Saved in NVS bibi_haptics/scenes.
#include "haptics.h"

#include <cstring>

#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"

namespace {
constexpr gpio_num_t pin = GPIO_NUM_1;
static_assert(CONFIG_BIBI_HAPTIC_GPIO == 1, "the motor module is on GPIO 1");
constexpr unsigned short shortest_on = 120;  // a shorter HIGH is not felt through the module

TaskHandle_t worker;
SemaphoreHandle_t lock;
bool testing, high;          // the 2/3 test
bool scenes;                 // rhythms for the flat's moments
unsigned short rhythm[8];
int rhythm_count, rhythm_step = -1;

void save_scenes(bool on) {
    nvs_handle_t handle;
    if (nvs_open("bibi_haptics", NVS_READWRITE, &handle) != ESP_OK) return;
    nvs_set_u8(handle, "scenes", on ? 1 : 0);
    nvs_commit(handle);
    nvs_close(handle);
}

void run(void *) {
    for (;;) {
        xSemaphoreTake(lock, portMAX_DELAY);
        TickType_t wait = portMAX_DELAY;
        if (testing) {
            high = !high;
            if (gpio_set_level(pin, high) == ESP_OK) {
                wait = pdMS_TO_TICKS(high ? 2000 : 3000);
            } else {
                testing = high = false;
                gpio_set_level(pin, 0);
            }
        } else if (rhythm_step >= 0 && rhythm_step < rhythm_count) {
            const bool on = (rhythm_step & 1) == 0;
            unsigned short ms = rhythm[rhythm_step];
            if (on && ms < shortest_on) ms = shortest_on;
            gpio_set_level(pin, on);
            wait = pdMS_TO_TICKS(ms);
            ++rhythm_step;
        } else {
            rhythm_step = -1;
            gpio_set_level(pin, 0);
        }
        xSemaphoreGive(lock);
        ulTaskNotifyTake(pdTRUE, wait);
    }
}
}  // namespace

void haptics_init() {
    nvs_handle_t handle;
    scenes = true;
    if (nvs_open("bibi_haptics", NVS_READONLY, &handle) == ESP_OK) {
        uint8_t saved = 1;
        if (nvs_get_u8(handle, "scenes", &saved) == ESP_OK) scenes = saved != 0;
        nvs_close(handle);
    }
    lock = xSemaphoreCreateMutex();
    if (!lock || gpio_reset_pin(pin) != ESP_OK || gpio_set_level(pin, 0) != ESP_OK ||
        gpio_set_direction(pin, GPIO_MODE_OUTPUT) != ESP_OK)
        return;
    if (xTaskCreate(run, "gpio1_motor", 3072, nullptr, 5, &worker) != pdPASS) worker = nullptr;
}

bool haptics_available() { return worker != nullptr; }

int haptics_level() {
    if (!worker) return 0;
    xSemaphoreTake(lock, portMAX_DELAY);
    const int level = testing ? 2 : scenes ? 1 : 0;
    xSemaphoreGive(lock);
    return level;
}

bool haptics_set_level(int level) {
    if (!worker || level < 0 || level > 2) return false;
    xSemaphoreTake(lock, portMAX_DELAY);
    testing = level == 2;
    const bool want_scenes = level == 1;
    high = false;
    rhythm_step = -1;
    gpio_set_level(pin, 0);  // whatever comes next starts from LOW
    xTaskNotifyGive(worker);
    const bool changed = want_scenes != scenes && level != 2;
    if (level != 2) scenes = want_scenes;
    xSemaphoreGive(lock);
    if (changed) save_scenes(want_scenes);
    return true;
}

void haptics_pattern(const unsigned short *steps, int count) {
    if (!worker || count <= 0) return;
    if (count > 8) count = 8;
    xSemaphoreTake(lock, portMAX_DELAY);
    if (scenes && !testing) {
        std::memcpy(rhythm, steps, sizeof(unsigned short) * count);
        rhythm_count = count;
        rhythm_step = 0;
        xTaskNotifyGive(worker);
    }
    xSemaphoreGive(lock);
}

void haptics_pulse() {}  // Kept empty since build 20: nothing buzzes on photos or taps.
