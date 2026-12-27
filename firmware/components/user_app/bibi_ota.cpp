#include "bibi_ota.h"

#include <atomic>
#include <cstdio>
#include <cstring>

#include "bibi_server.h"
#include "bibi_wifi.h"
#include "esp_https_ota.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl_port_bsp.h"
#include "nvs.h"

namespace {
constexpr char tag[] = "BIBI_OTA";
constexpr int64_t second_us = 1000 * 1000;
constexpr int64_t first_check_us = 40 * second_us;
constexpr int64_t check_interval_us = 2 * 3600 * second_us;
constexpr int64_t retry_interval_us = 30 * 60 * second_us;
constexpr int64_t busy_retry_us = 60 * second_us;
// A freshly installed build must talk to the server within this time.
constexpr int64_t verify_deadline_us = 5 * 60 * second_us;

std::atomic_bool pending_verify{false};
std::atomic_bool asked{false};  // «Обновление» was tapped in the settings
std::atomic_bool server_reached{false};
int64_t next_check_us = first_check_us;
int64_t offline_since_us = 0;
// Build being installed, and the last build that failed to start or to reach
// the server. A rejected build is not downloaded again; publish a higher one.
int32_t trying_build = 0;
int32_t rejected_build = 0;

void save_builds() {
    nvs_handle_t handle;
    if (nvs_open("bibi_ota", NVS_READWRITE, &handle) != ESP_OK) return;
    nvs_set_i32(handle, "trying", trying_build);
    nvs_set_i32(handle, "rejected", rejected_build);
    nvs_commit(handle);
    nvs_close(handle);
}

bool read_manifest(int &build, int &size) {
    char manifest_url[128];
    bibi_device_url(manifest_url, sizeof(manifest_url), "firmware");
    auto client = bibi_http_client(manifest_url);
    if (!client) return false;
    char body[48] = {};
    bool ok = false;
    if (esp_http_client_open(client, 0) == ESP_OK) {
        const int64_t length = esp_http_client_fetch_headers(client);
        if (esp_http_client_get_status_code(client) == 200 && length > 0 &&
            length < static_cast<int64_t>(sizeof(body))) {
            int received = 0;
            while (received < length) {
                const int count = esp_http_client_read(client, body + received, length - received);
                if (count <= 0) break;
                received += count;
            }
            if (received == length) {
                build = 0;
                size = 0;
                char end = 0;
                ok = std::strcmp(body, "NONE\n") == 0 ||
                     (std::sscanf(body, "FIRMWARE %d %d%c", &build, &size, &end) == 3 && end == '\n' &&
                      build > 0 && size > 0);
            }
        }
        esp_http_client_close(client);
    }
    esp_http_client_cleanup(client);
    return ok;
}

void show_progress(int percent) {
    if (lvgl_lock(500)) {
        bibi_update_progress(percent);
        lvgl_unlock();
    }
}

esp_err_t add_headers(esp_http_client_handle_t client) {
    bibi_add_device_headers(client);
    return ESP_OK;
}

bool install(int size) {
    char image_url[128];
    bibi_device_url(image_url, sizeof(image_url), "firmware.bin");
    esp_http_client_config_t http = {};
    http.url = image_url;
    http.cert_pem = bibi_server_ca;
    http.cert_len = bibi_server_ca_len;
    http.timeout_ms = 20000;
    http.buffer_size = 4096;
    http.buffer_size_tx = 1024;
    http.keep_alive_enable = true;
    esp_https_ota_config_t config = {};
    config.http_config = &http;
    config.http_client_init_cb = add_headers;

    esp_https_ota_handle_t handle = nullptr;
    if (esp_https_ota_begin(&config, &handle) != ESP_OK) {
        ESP_LOGW(tag, "Could not start the download");
        return false;
    }
    esp_err_t result;
    int shown = -1;
    while ((result = esp_https_ota_perform(handle)) == ESP_ERR_HTTPS_OTA_IN_PROGRESS) {
        const int percent = static_cast<int>(
            static_cast<int64_t>(esp_https_ota_get_image_len_read(handle)) * 100 / size);
        if (percent != shown && percent <= 100) {
            shown = percent;
            show_progress(percent);
        }
    }
    if (result != ESP_OK || !esp_https_ota_is_complete_data_received(handle)) {
        ESP_LOGW(tag, "Download failed: %s", esp_err_to_name(result));
        esp_https_ota_abort(handle);
        return false;
    }
    // Validates the image and selects it for the next boot.
    result = esp_https_ota_finish(handle);
    if (result != ESP_OK) {
        ESP_LOGW(tag, "New firmware rejected: %s", esp_err_to_name(result));
        return false;
    }
    return true;
}
}  // namespace

void bibi_ota_init() {
    nvs_handle_t handle;
    if (nvs_open("bibi_ota", NVS_READONLY, &handle) == ESP_OK) {
        nvs_get_i32(handle, "trying", &trying_build);
        nvs_get_i32(handle, "rejected", &rejected_build);
        nvs_close(handle);
    }
    if (trying_build && trying_build != BIBI_FIRMWARE_BUILD) {
        // Back on the old build. If the bootloader marked the other slot
        // invalid, the new build crashed before confirming itself. Otherwise
        // the download was interrupted (for example by a flat battery) and the
        // same build may be tried again later.
        if (esp_ota_get_last_invalid_partition()) {
            ESP_LOGW(tag, "Build %ld did not start; it will not be installed again",
                     static_cast<long>(trying_build));
            rejected_build = trying_build;
        }
        trying_build = 0;
        save_builds();
    }
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    if (running && esp_ota_get_state_partition(running, &state) == ESP_OK &&
        state == ESP_OTA_IMG_PENDING_VERIFY) {
        pending_verify = true;
        ESP_LOGW(tag, "Build %d is new on this device and waits for the server", BIBI_FIRMWARE_BUILD);
    } else {
        ESP_LOGI(tag, "Firmware build %d from %s", BIBI_FIRMWARE_BUILD, running ? running->label : "?");
    }
}

void bibi_ota_check_now() { asked = true; }

void bibi_ota_server_reached() {
    if (server_reached.exchange(true)) return;
    if (pending_verify.exchange(false)) {
        const esp_err_t result = esp_ota_mark_app_valid_cancel_rollback();
        ESP_LOGI(tag, "Build %d confirmed: %s", BIBI_FIRMWARE_BUILD, esp_err_to_name(result));
    }
    if (trying_build) {
        trying_build = 0;
        save_builds();
    }
}

void bibi_ota_tick() {
    const int64_t now = esp_timer_get_time();

    if (pending_verify) {
        // Count only time on Wi-Fi without an answer from the server. A router
        // that is switched off, or Wi-Fi setup, is not the new build's fault.
        const bool may_count = bibi_wifi_ready();
        if (!may_count) offline_since_us = 0;
        else if (!offline_since_us) offline_since_us = now;
        else if (now - offline_since_us >= verify_deadline_us) {
            ESP_LOGE(tag, "Build %d never reached the server; returning to the previous firmware",
                     BIBI_FIRMWARE_BUILD);
            trying_build = 0;
            rejected_build = BIBI_FIRMWARE_BUILD;
            save_builds();
            esp_ota_mark_app_invalid_rollback_and_reboot();
        }
        return;  // Do not stack another update on an unconfirmed one.
    }

    const bool asked_now = asked.load();
    if ((now < next_check_us && !asked_now) || !bibi_wifi_ready()) return;
    asked = false;
    int build = 0, size = 0;
    if (!read_manifest(build, size)) {
        next_check_us = now + retry_interval_us;
        if (asked_now && lvgl_lock(500)) {
            bibi_update_checked(false);
            lvgl_unlock();
        }
        return;
    }
    next_check_us = now + check_interval_us;
    const bool newer = build > BIBI_FIRMWARE_BUILD && build != rejected_build;
    if (asked_now && !newer && lvgl_lock(500)) {
        bibi_update_checked(false);
        lvgl_unlock();
    }
    if (!newer) return;

    const esp_partition_t *target = esp_ota_get_next_update_partition(nullptr);
    if (!target || static_cast<uint32_t>(size) > target->size) {
        ESP_LOGW(tag, "Build %d (%d bytes) does not fit the OTA slot", build, size);
        return;
    }
    bool may_start = false;
    if (lvgl_lock(500)) {
        may_start = bibi_update_may_start(asked_now);
        if (may_start) bibi_update_progress(0);
        lvgl_unlock();
    }
    if (!may_start) {
        next_check_us = now + busy_retry_us;
        return;
    }

    ESP_LOGI(tag, "Installing build %d over build %d", build, BIBI_FIRMWARE_BUILD);
    trying_build = build;
    save_builds();
    if (install(size)) {
        show_progress(100);
        ESP_LOGI(tag, "Build %d installed, restarting", build);
        vTaskDelay(pdMS_TO_TICKS(900));
        esp_restart();
    }
    trying_build = 0;
    save_builds();
    show_progress(-1);
    next_check_us = esp_timer_get_time() + retry_interval_us;
}
