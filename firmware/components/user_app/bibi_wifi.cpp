#include "bibi_wifi.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"

namespace {
constexpr char tag[] = "BIBI_WIFI";
constexpr char setup_ssid[] = "BIBI-Setup";
constexpr TickType_t attempt_timeout = pdMS_TO_TICKS(12000);

struct Profile {
    char ssid[33];
    char password[65];
};

Profile profiles[2] = {};
SemaphoreHandle_t state_lock;
char status_text[80] = "not-configured";
char setup_password[9] = {};
std::atomic_bool online{false};
std::atomic_bool setup_requested{false};
std::atomic_bool try_next{false};
std::atomic_uint revision{0};
int preferred_slot = 0;

void set_status(const char *state, const char *ssid = "") {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    std::snprintf(status_text, sizeof(status_text), "%s:%s", state, ssid);
    xSemaphoreGive(state_lock);
}

void wifi_event(void *, esp_event_base_t base, int32_t id, void *) {
    if (base == WIFI_EVENT && (id == WIFI_EVENT_STA_DISCONNECTED || id == WIFI_EVENT_STA_STOP)) {
        online = false;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        online = true;
    }
}

void load_profiles() {
    nvs_handle_t handle;
    if (nvs_open("bibi_wifi", NVS_READONLY, &handle) != ESP_OK) return;
    size_t size = sizeof(profiles);
    if (nvs_get_blob(handle, "profiles_v1", profiles, &size) != ESP_OK || size != sizeof(profiles)) {
        std::memset(profiles, 0, sizeof(profiles));
        size_t ssid_size = sizeof(profiles[0].ssid);
        size_t password_size = sizeof(profiles[0].password);
        if (nvs_get_str(handle, "ssid", profiles[0].ssid, &ssid_size) != ESP_OK ||
            nvs_get_str(handle, "password", profiles[0].password, &password_size) != ESP_OK) {
            profiles[0] = {};
        }
    }
    nvs_close(handle);
    for (auto &profile : profiles) {
        profile.ssid[32] = '\0';
        profile.password[64] = '\0';
    }
}

constexpr char page[] = R"HTML(<!doctype html><html lang="ru"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>БИБИ · Wi-Fi</title>
<style>body{font:16px system-ui;max-width:26em;margin:3em auto;padding:0 1em;color:#24304a}input,select,button{box-sizing:border-box;width:100%;font:inherit;padding:.7em;margin:.4em 0 1em}button{background:#43388b;color:white;border:0;border-radius:.5em}</style>
<h1>Wi-Fi для БИБИ</h1><p>Сохрани до двух сетей. Например, домашнюю и точку доступа телефона.</p>
<form method="post" action="/save"><label>Сеть<select name="slot"><option value="0">Сеть 1</option><option value="1">Сеть 2</option></select></label>
<label>Название<input name="ssid" maxlength="32" required autocomplete="off" autocapitalize="none"></label>
<label>Пароль<input type="password" name="password" maxlength="64" autocomplete="new-password"></label>
<button>Сохранить сеть</button></form><p>Когда закончишь, нажми PWR на БИБИ. Он подключится к доступной сети.</p></html>)HTML";

int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + c - 'a';
    if (c >= 'A' && c <= 'F') return 10 + c - 'A';
    return -1;
}

bool decode_field(const char *input, char *out, size_t capacity) {
    size_t length = 0;
    while (*input) {
        char c = *input++;
        if (c == '+') c = ' ';
        else if (c == '%') {
            if (!input[0] || !input[1]) return false;
            const int high = hex_value(input[0]);
            const int low = hex_value(input[1]);
            if (high < 0 || low < 0) return false;
            c = static_cast<char>((high << 4) | low);
            input += 2;
        }
        if (!c || length + 1 >= capacity) return false;
        out[length++] = c;
    }
    out[length] = '\0';
    return true;
}

esp_err_t form_page(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, page, HTTPD_RESP_USE_STRLEN);
}

esp_err_t save_form(httpd_req_t *req) {
    char type[64];
    if (httpd_req_get_hdr_value_str(req, "Content-Type", type, sizeof(type)) != ESP_OK ||
        std::strcmp(type, "application/x-www-form-urlencoded") != 0)
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid form");
    char form[384];
    if (!req->content_len || req->content_len >= sizeof(form))
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid form");
    size_t offset = 0;
    while (offset < req->content_len) {
        const int count = httpd_req_recv(req, form + offset, req->content_len - offset);
        if (count <= 0) return ESP_FAIL;
        offset += count;
    }
    form[offset] = '\0';
    char slot[2], raw_ssid[97], raw_password[193];
    Profile profile = {};
    if (httpd_query_key_value(form, "slot", slot, sizeof(slot)) != ESP_OK ||
        (slot[0] != '0' && slot[0] != '1') ||
        httpd_query_key_value(form, "ssid", raw_ssid, sizeof(raw_ssid)) != ESP_OK ||
        httpd_query_key_value(form, "password", raw_password, sizeof(raw_password)) != ESP_OK ||
        !decode_field(raw_ssid, profile.ssid, sizeof(profile.ssid)) ||
        !decode_field(raw_password, profile.password, sizeof(profile.password)) ||
        !bibi_wifi_save(profile.ssid, profile.password, slot[0] - '0')) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid Wi-Fi profile");
    }
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, "<meta charset=utf-8><p>Сеть сохранена.</p><a href=/>Добавить вторую сеть</a>");
}

httpd_handle_t start_portal() {
    wifi_config_t config = {};
    std::memcpy(config.ap.ssid, setup_ssid, sizeof(setup_ssid) - 1);
    config.ap.ssid_len = sizeof(setup_ssid) - 1;
    xSemaphoreTake(state_lock, portMAX_DELAY);
    std::memcpy(config.ap.password, setup_password, sizeof(setup_password));
    xSemaphoreGive(state_lock);
    config.ap.channel = 1;
    config.ap.authmode = WIFI_AUTH_WPA2_PSK;
    config.ap.max_connection = 1;
    if (esp_wifi_set_mode(WIFI_MODE_AP) != ESP_OK ||
        esp_wifi_set_config(WIFI_IF_AP, &config) != ESP_OK) return nullptr;
    httpd_config_t http = HTTPD_DEFAULT_CONFIG();
    httpd_handle_t server = nullptr;
    if (httpd_start(&server, &http) != ESP_OK) return nullptr;
    const httpd_uri_t root = {.uri = "/", .method = HTTP_GET, .handler = form_page};
    const httpd_uri_t save = {.uri = "/save", .method = HTTP_POST, .handler = save_form};
    if (httpd_register_uri_handler(server, &root) != ESP_OK ||
        httpd_register_uri_handler(server, &save) != ESP_OK) {
        httpd_stop(server);
        return nullptr;
    }
    return server;
}

void start_connection(const Profile &profile) {
    wifi_config_t config = {};
    std::memcpy(config.sta.ssid, profile.ssid, sizeof(config.sta.ssid));
    std::memcpy(config.sta.password, profile.password, sizeof(config.sta.password));
    config.sta.threshold.authmode = profile.password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    config.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    online = false;
    esp_wifi_disconnect();
    set_status("connecting", profile.ssid);
    if (esp_wifi_set_config(WIFI_IF_STA, &config) == ESP_OK) esp_wifi_connect();
}

void connection_task(void *) {
    unsigned configured_revision = ~0u;
    TickType_t deadline = 0;
    unsigned slot = 0;
    bool was_online = false;
    httpd_handle_t portal = nullptr;
    Profile selected = {};
    bool setup = false;
    for (;;) {
        const bool wants_setup = setup_requested;
        if (wants_setup != setup) {
            setup = wants_setup;
            online = false;
            was_online = false;
            if (setup) {
                esp_wifi_disconnect();
                portal = start_portal();
                if (!portal) ESP_LOGE(tag, "Setup portal failed to start");
            } else {
                if (portal) httpd_stop(portal);
                portal = nullptr;
                esp_wifi_set_mode(WIFI_MODE_STA);
                configured_revision = ~0u;
            }
        }
        if (!setup) {
            const TickType_t now = xTaskGetTickCount();
            const unsigned saved_revision = revision;
            const bool connected = online;
            const bool rotate = try_next.exchange(false);
            if (connected && !was_online) {
                set_status("connected", selected.ssid);
                ESP_LOGI(tag, "Wi-Fi profile %u connected", slot + 1);
            }
            if (rotate || saved_revision != configured_revision || (!connected &&
                (was_online || static_cast<int32_t>(now - deadline) >= 0))) {
                xSemaphoreTake(state_lock, portMAX_DELAY);
                if (saved_revision != configured_revision) slot = preferred_slot;
                else if (rotate || !was_online) slot ^= 1u;
                if (!profiles[slot].ssid[0]) slot ^= 1u;
                selected = profiles[slot];
                xSemaphoreGive(state_lock);
                configured_revision = saved_revision;
                deadline = now + attempt_timeout;
                if (selected.ssid[0]) {
                    ESP_LOGI(tag, "Trying Wi-Fi profile %u", slot + 1);
                    start_connection(selected);
                } else {
                    set_status("not-configured");
                }
                was_online = false;
            } else {
                was_online = connected;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}
}

void bibi_wifi_init() {
    state_lock = xSemaphoreCreateMutex();
    configASSERT(state_lock);
    load_profiles();
    ESP_ERROR_CHECK(esp_netif_init());
    const esp_err_t loop = esp_event_loop_create_default();
    if (loop != ESP_ERR_INVALID_STATE) ESP_ERROR_CHECK(loop);
    esp_netif_create_default_wifi_sta();
    esp_netif_create_default_wifi_ap();
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event, nullptr));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    const auto started = xTaskCreate(connection_task, "bibi_wifi", 4608, nullptr, 4, nullptr);
    configASSERT(started == pdPASS);
}

bool bibi_wifi_ready() { return online && !setup_requested; }

void bibi_wifi_try_next() {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    if (profiles[0].ssid[0] && profiles[1].ssid[0]) try_next = true;
    xSemaphoreGive(state_lock);
}

bool bibi_wifi_has_profiles() {
    if (!state_lock) return false;
    xSemaphoreTake(state_lock, portMAX_DELAY);
    const bool configured = profiles[0].ssid[0] || profiles[1].ssid[0];
    xSemaphoreGive(state_lock);
    return configured;
}

bool bibi_wifi_save(const char *ssid, const char *password, int slot) {
    const size_t ssid_len = std::strlen(ssid), password_len = std::strlen(password);
    if (!ssid_len || ssid_len > 32 || password_len > 64 ||
        (password_len > 0 && password_len < 8) || slot < -1 || slot > 1) return false;
    if (password_len == 64) {
        for (size_t i = 0; i < password_len; ++i)
            if (hex_value(password[i]) < 0) return false;
    }
    xSemaphoreTake(state_lock, portMAX_DELAY);
    if (slot < 0) {
        if (!profiles[0].ssid[0] || std::strcmp(profiles[0].ssid, ssid) == 0) slot = 0;
        else slot = 1;
    }
    Profile updated[2] = {profiles[0], profiles[1]};
    updated[slot] = {};
    std::memcpy(updated[slot].ssid, ssid, ssid_len);
    std::memcpy(updated[slot].password, password, password_len);
    nvs_handle_t handle;
    esp_err_t result = nvs_open("bibi_wifi", NVS_READWRITE, &handle);
    if (result == ESP_OK) {
        result = nvs_set_blob(handle, "profiles_v1", updated, sizeof(updated));
        if (result == ESP_OK) result = nvs_commit(handle);
        nvs_close(handle);
    }
    if (result == ESP_OK) {
        std::memcpy(profiles, updated, sizeof(profiles));
        preferred_slot = setup_requested ? 0 : slot;
        ++revision;
    }
    xSemaphoreGive(state_lock);
    return result == ESP_OK;
}

void bibi_wifi_status(char *out, size_t capacity) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    std::snprintf(out, capacity, "%s", status_text);
    xSemaphoreGive(state_lock);
}

void bibi_wifi_begin_setup(char (&password)[9]) {
    std::snprintf(password, sizeof(password), "%08lu",
                  static_cast<unsigned long>(esp_random() % 100000000u));
    xSemaphoreTake(state_lock, portMAX_DELAY);
    std::memcpy(setup_password, password, sizeof(setup_password));
    xSemaphoreGive(state_lock);
    setup_requested = true;
}

void bibi_wifi_end_setup() { setup_requested = false; }
