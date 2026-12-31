#include "home_gift.h"

#include <atomic>
#include <cstdio>
#include <cstring>

#include "bibi_server.h"
#include "bmi160_motion.h"
#include "driver/usb_serial_jtag.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "user_app.h"

namespace {

const char *tag = "BIBI_GIFT";
std::atomic<uint8_t> state{0};
std::atomic<uint8_t> command{0};
int (*plan_reporter)(char *, int) = nullptr;
int (*perf_reporter)(char *, int) = nullptr;

void save(uint8_t value) {
    nvs_handle_t nvs;
    if (nvs_open("bibi_home", NVS_READWRITE, &nvs) != ESP_OK) return;
    nvs_set_u8(nvs, "gift", value);
    nvs_commit(nvs);
    nvs_close(nvs);
}

void print_status() {
    const GiftState s = gift_state();
    ESP_LOGI(tag, "state=%s device=%s build=%d", gift_state_name(s), bibi_device_code(), BIBI_FIRMWARE_BUILD);
}

void handle(char *line) {
    // Trim.
    size_t n = std::strlen(line);
    while (n && (line[n - 1] == '\r' || line[n - 1] == '\n' || line[n - 1] == ' ')) line[--n] = 0;
    char *p = line;
    while (*p == ' ') ++p;
    if (std::strncmp(p, "bibi ", 5) != 0) return;
    p += 5;
    if (std::strcmp(p, "gift status") == 0) {
        print_status();
    } else if (std::strcmp(p, "gift preview") == 0 || std::strcmp(p, "gift preview key") == 0) {
        command = static_cast<uint8_t>(std::strcmp(p, "gift preview key") == 0 ? GiftCommand::preview_key
                                                                                 : GiftCommand::preview);
        ESP_LOGI(tag, "preview requested; the saved state stays %s", gift_state_name(gift_state()));
    } else if (std::strcmp(p, "gift stop") == 0) {
        command = static_cast<uint8_t>(GiftCommand::stop);
        ESP_LOGI(tag, "stop requested");
    } else if (std::strncmp(p, "gift arm ", 9) == 0 || std::strncmp(p, "gift disarm ", 12) == 0) {
        const bool arm = p[5] == 'a';
        const char *code = p + (arm ? 9 : 12);
        if (std::strcmp(code, bibi_device_code()) != 0) {
            ESP_LOGW(tag, "refused: this keychain is %s, not %s", bibi_device_code(), code);
            return;
        }
        if (gift_in_progress()) {
            ESP_LOGW(tag, "refused: the prologue is running (%s)", gift_state_name(gift_state()));
            return;
        }
        gift_set_state(arm ? GiftState::armed : GiftState::normal);
        if (arm)
            ESP_LOGI(tag, "READY %s: the gift waits for a new PWR press or a tap on the star", bibi_device_code());
        else
            ESP_LOGI(tag, "disarmed %s", bibi_device_code());
        print_status();
    } else if (std::strcmp(p, "home plan") == 0 && plan_reporter) {
        static char text[2048];
        plan_reporter(text, sizeof(text));
        for (char *line_start = text; *line_start;) {
            char *end = std::strchr(line_start, '\n');
            if (end) *end = 0;
            ESP_LOGI("BIBI_HOME", "%s", line_start);
            if (!end) break;
            line_start = end + 1;
        }
    } else if (std::strcmp(p, "battery test") == 0) {
        bibi_battery_test_request(true);
    } else if (std::strcmp(p, "battery status") == 0) {
        bibi_battery_test_request(false);
    } else if (std::strcmp(p, "motion") == 0) {
        bmi160_motion_log();
    } else if (std::strcmp(p, "perf") == 0 && perf_reporter) {
        char text[256];
        perf_reporter(text, sizeof(text));
        ESP_LOGI("BIBI_PERF", "%s", text);
    } else {
        ESP_LOGW(tag, "unknown command: %s", p);
    }
}

void console_task(void *) {
    char line[96];
    size_t len = 0;
    uint8_t buf[32];
    while (true) {
        const int got = usb_serial_jtag_read_bytes(buf, sizeof(buf), pdMS_TO_TICKS(200));
        for (int i = 0; i < got; ++i) {
            const char c = static_cast<char>(buf[i]);
            if (c == '\n' || c == '\r') {
                line[len] = 0;
                if (len) handle(line);
                len = 0;
            } else if (len + 1 < sizeof(line)) {
                line[len++] = c;
            }
        }
    }
}

}  // namespace

void gift_init() {
    nvs_handle_t nvs;
    uint8_t value = 0;
    if (nvs_open("bibi_home", NVS_READONLY, &nvs) == ESP_OK) {
        nvs_get_u8(nvs, "gift", &value);
        nvs_close(nvs);
    }
    if (value > static_cast<uint8_t>(GiftState::skipped)) value = 0;
    state = value;
    print_status();
    if (!usb_serial_jtag_is_driver_installed()) {
        usb_serial_jtag_driver_config_t config = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
        config.rx_buffer_size = 256;
        config.tx_buffer_size = 256;
        if (usb_serial_jtag_driver_install(&config) != ESP_OK) {
            ESP_LOGW(tag, "USB console unavailable");
            return;
        }
    }
    xTaskCreate(console_task, "bibi_console", 3072, nullptr, 2, nullptr);
}

GiftState gift_state() { return static_cast<GiftState>(state.load()); }

const char *gift_state_name(GiftState s) {
    switch (s) {
        case GiftState::normal: return "normal";
        case GiftState::armed: return "armed";
        case GiftState::greeting: return "greeting";
        case GiftState::room: return "room";
        case GiftState::light: return "light";
        case GiftState::note: return "note";
        case GiftState::finished: return "finished";
        case GiftState::skipped: return "skipped";
    }
    return "?";
}

void gift_set_state(GiftState s) {
    if (static_cast<uint8_t>(s) == state.load()) return;
    state = static_cast<uint8_t>(s);
    save(static_cast<uint8_t>(s));
    ESP_LOGI(tag, "state -> %s", gift_state_name(s));
}

bool gift_in_progress() {
    const GiftState s = gift_state();
    return s >= GiftState::greeting && s <= GiftState::note;
}

GiftCommand gift_take_command() { return static_cast<GiftCommand>(command.exchange(0)); }

void gift_set_reporters(int (*plan)(char *, int), int (*perf)(char *, int)) {
    plan_reporter = plan;
    perf_reporter = perf;
}
