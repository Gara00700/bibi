#include "bmi160_motion.h"

#include <atomic>
#include <cmath>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "home_shake.h"

namespace {
constexpr char tag[] = "BMI160";
constexpr int timeout_ms = 12;
constexpr uint8_t command_reg = 0x7E;
constexpr uint8_t acc_suspend = 0x10;
constexpr uint8_t acc_normal = 0x11;
constexpr uint8_t acc_data = 0x12;

i2c_master_bus_handle_t bus;
TaskHandle_t worker;
std::atomic_bool enabled{false};
std::atomic_bool shake{false};
std::atomic_bool reading{false}, shaking{false};
std::atomic_uint samples{0}, read_errors{0}, longest_streak{0}, most_turns{0};
std::atomic<int32_t> peak_energy{0};

bool write_reg(i2c_master_dev_handle_t device, uint8_t reg, uint8_t value) {
    const uint8_t data[] = {reg, value};
    return i2c_master_transmit(device, data, sizeof(data), timeout_ms) == ESP_OK;
}

i2c_master_dev_handle_t find_sensor() {
    constexpr uint8_t addresses[] = {0x68, 0x69};
    for (uint8_t address : addresses) {
        if (i2c_master_probe(bus, address, timeout_ms) != ESP_OK) continue;
        i2c_device_config_t config = {};
        config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
        config.device_address = address;
        config.scl_speed_hz = 100000;
        i2c_master_dev_handle_t device = nullptr;
        if (i2c_master_bus_add_device(bus, &config, &device) != ESP_OK) continue;
        const uint8_t reg = 0x00;
        uint8_t id = 0;
        if (i2c_master_transmit_receive(device, &reg, 1, &id, 1, timeout_ms) == ESP_OK && id == 0xD1) {
            ESP_LOGI(tag, "Motion sensor at 0x%02X", address);
            return device;
        }
        i2c_master_bus_rm_device(device);
    }
    return nullptr;
}

int16_t axis(const uint8_t *p) {
    return static_cast<int16_t>(p[0] | (p[1] << 8));
}

void poll(void *) {
    i2c_master_dev_handle_t device = nullptr;
    bool reported_missing = false;
    bool retry = false;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, retry && enabled.load() ? pdMS_TO_TICKS(1500) : portMAX_DELAY);
        retry = false;
        if (!enabled.load()) continue;
        if (!device) device = find_sensor();
        if (!device) {
            if (!reported_missing) ESP_LOGI(tag, "Motion sensor unavailable");
            reported_missing = true;
            retry = true;
            continue;
        }
        reported_missing = false;
        if (!write_reg(device, command_reg, acc_normal)) {
            i2c_master_bus_rm_device(device);
            device = nullptr;
            retry = true;
            continue;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
        // 100 Hz sensor, normal filtering and +/-2 g.
        if (!write_reg(device, 0x40, 0x28) || !write_reg(device, 0x41, 0x03)) {
            write_reg(device, command_reg, acc_suspend);
            i2c_master_bus_rm_device(device);
            device = nullptr;
            retry = true;
            continue;
        }
        home::ShakeDetector detector;
        int failed = 0;
        reading.store(true);
        while (enabled.load()) {
            uint8_t data[6];
            if (i2c_master_transmit_receive(device, &acc_data, 1, data, sizeof(data), timeout_ms) == ESP_OK) {
                failed = 0;
                const bool triggered = detector.sample(esp_timer_get_time() / 1000, axis(data), axis(data + 2), axis(data + 4));
                shaking.store(detector.streak() >= 500 && detector.turns() >= 3, std::memory_order_relaxed);
                samples.fetch_add(1, std::memory_order_relaxed);
                if (detector.energy() > peak_energy.load()) peak_energy.store(detector.energy());
                if (detector.streak() > longest_streak.load()) longest_streak.store(detector.streak());
                if (detector.turns() > most_turns.load()) most_turns.store(detector.turns());
                if (triggered && enabled.load()) shake.store(true);
            } else {
                read_errors.fetch_add(1, std::memory_order_relaxed);
                if (++failed == 3) break;
            }
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(20));
        }
        reading.store(false);
        shaking.store(false);
        if (!write_reg(device, command_reg, acc_suspend) || failed == 3) {
            ESP_LOGW(tag, "Motion sensor stopped responding");
            i2c_master_bus_rm_device(device);
            device = nullptr;
            retry = true;
        }
    }
}
} // namespace

void bmi160_motion_init(i2c_master_bus_handle_t handle) {
    bus = handle;
    if (xTaskCreatePinnedToCore(poll, "bibi_motion", 3072, nullptr, 2, &worker, 0) != pdPASS)
        ESP_LOGW(tag, "Could not start motion task");
}

void bmi160_motion_enable(bool active) {
    if (!worker || enabled.exchange(active) == active) return;
    if (!active) shake.store(false);
    xTaskNotifyGive(worker);
}

bool bmi160_motion_take_shake() {
    return shake.exchange(false);
}

bool bmi160_motion_in_progress() {
    return shaking.load(std::memory_order_relaxed);
}

void bmi160_motion_log() {
    const unsigned peak_mg = static_cast<unsigned>(std::sqrt(static_cast<float>(peak_energy.load())) * 1000 / 1024);
    ESP_LOGI(tag, "enabled=%d reading=%d samples=%u errors=%u peak_mg=%u streak_ms=%u reversals=%u",
             enabled.load(), reading.load(), samples.load(), read_errors.load(), peak_mg,
             longest_streak.load(), most_turns.load());
}
