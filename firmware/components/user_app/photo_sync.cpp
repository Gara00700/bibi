#include "photo_sync.h"

#include <cstring>
#include <cstdlib>
#include <cstdio>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "nvs.h"
#include "lvgl.h"
#include "src/misc/cache/instance/lv_image_cache.h"
#include "lvgl_port_bsp.h"

#include "host/ble_hs.h"
#include "host/ble_uuid.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

static const char *TAG = "BIBI_SYNC";
static constexpr char DEVICE_NAME[] = "BIBI-7K2P9";
static constexpr char PHOTO_URL[] = "https://bibi.89.108.79.42.nip.io/api/devices/BIBI-7K2P9/photo";
static constexpr char ALBUM_URL[] = "https://bibi.89.108.79.42.nip.io/api/devices/BIBI-7K2P9/album";
// Per-device prototype key. The web client has a separate upload-only key.
static constexpr char DEVICE_API_KEY[] = BIBI_DEVICE_API_KEY;
static constexpr size_t PHOTO_BYTES = 466 * 466 * 2;

// Let's Encrypt YE2 intermediate used by the BIBI VPS endpoint.
static constexpr char SITE_CA_CERT[] = R"PEM(-----BEGIN CERTIFICATE-----
MIICjDCCAhGgAwIBAgIQTfOxXdbAeExQfNN7WObxFTAKBggqhkjOPQQDAzAuMQsw
CQYDVQQGEwJVUzENMAsGA1UEChMESVNSRzEQMA4GA1UEAxMHUm9vdCBZRTAeFw0y
NTA5MDMwMDAwMDBaFw0yODA5MDIyMzU5NTlaMDMxCzAJBgNVBAYTAlVTMRYwFAYD
VQQKEw1MZXQncyBFbmNyeXB0MQwwCgYDVQQDEwNZRTIwdjAQBgcqhkjOPQIBBgUr
gQQAIgNiAARxmrQzkdbEEL3MqXt3dJQttYc47axkdDTHud5TPqM2z5uSD5cmk0Wr
HlWXvnlvqBLqiB34kluxIbmMyAiq3/YD6e80/vV259K8XQIdjFXloYOa0mIU71f7
HQ09PvYDlw+jge4wgeswDgYDVR0PAQH/BAQDAgGGMBMGA1UdJQQMMAoGCCsGAQUF
BwMBMBIGA1UdEwEB/wQIMAYBAf8CAQAwHQYDVR0OBBYEFLlZ8o7PIvCG0zdI/3YU
GLqC2FWHMB8GA1UdIwQYMBaAFKPIJlqOoUzQNWP8myPIOq5W809WMDIGCCsGAQUF
BwEBBCYwJDAiBggrBgEFBQcwAoYWaHR0cDovL3llLmkubGVuY3Iub3JnLzATBgNV
HSAEDDAKMAgGBmeBDAECATAnBgNVHR8EIDAeMBygGqAYhhZodHRwOi8veWUuYy5s
ZW5jci5vcmcvMAoGCCqGSM49BAMDA2kAMGYCMQDIcnw5dcZLN9ffynXnnkLD/itS
JEycJPb3sRkzeqBowup7vOsAwaqoCnNn/jh9wycCMQCJM6CPlaOC4pQYYbJtVPYb
DKrIb2EKk5NpOpE6/XttQYZV/3gilB9l+Cc/DOVwmyg=
-----END CERTIFICATE-----
)PEM";

static char pending_ssid[33] = {};
static char pending_password[64] = {};
static char wifi_status[64] = "not-configured";
static bool wifi_ready = false;
static bool wifi_started = false;
static uint8_t own_addr_type;
static constexpr size_t ALBUM_CAPACITY = 32;
struct PhotoFrame {
    uint64_t version = 0;
    uint8_t *pixels = nullptr;
};
static PhotoFrame buffers[3];
static PhotoFrame *latest_photo = nullptr;
static PhotoFrame *current_photo = nullptr;
static uint64_t album[ALBUM_CAPACITY];
static size_t album_count = 0;
static uint64_t requested_photo = 0;
static lv_obj_t *photo_panel = nullptr;
static lv_obj_t *photo_image = nullptr;
static lv_obj_t *sync_badge = nullptr;
static lv_image_dsc_t photo_dsc = {};

/* d8c50000-7c63-4a74-9b2a-38f9b7452100 */
static const ble_uuid128_t service_uuid = BLE_UUID128_INIT(
    0x00, 0x21, 0x45, 0xb7, 0xf9, 0x38, 0x2a, 0x9b,
    0x74, 0x4a, 0x63, 0x7c, 0x00, 0x00, 0xc5, 0xd8);
static const ble_uuid128_t ssid_uuid = BLE_UUID128_INIT(
    0x00, 0x21, 0x45, 0xb7, 0xf9, 0x38, 0x2a, 0x9b,
    0x74, 0x4a, 0x63, 0x7c, 0x01, 0x00, 0xc5, 0xd8);
static const ble_uuid128_t password_uuid = BLE_UUID128_INIT(
    0x00, 0x21, 0x45, 0xb7, 0xf9, 0x38, 0x2a, 0x9b,
    0x74, 0x4a, 0x63, 0x7c, 0x02, 0x00, 0xc5, 0xd8);
static const ble_uuid128_t command_uuid = BLE_UUID128_INIT(
    0x00, 0x21, 0x45, 0xb7, 0xf9, 0x38, 0x2a, 0x9b,
    0x74, 0x4a, 0x63, 0x7c, 0x03, 0x00, 0xc5, 0xd8);
static const ble_uuid128_t status_uuid = BLE_UUID128_INIT(
    0x00, 0x21, 0x45, 0xb7, 0xf9, 0x38, 0x2a, 0x9b,
    0x74, 0x4a, 0x63, 0x7c, 0x04, 0x00, 0xc5, 0xd8);

static bool copy_mbuf(struct os_mbuf *om, char *dst, size_t capacity) {
    const uint16_t length = OS_MBUF_PKTLEN(om);
    if (length >= capacity) return false;
    uint16_t copied = 0;
    if (ble_hs_mbuf_to_flat(om, dst, capacity - 1, &copied) != 0) return false;
    dst[copied] = '\0';
    return true;
}

static void save_wifi_credentials() {
    nvs_handle_t handle;
    if (nvs_open("bibi_wifi", NVS_READWRITE, &handle) != ESP_OK) return;
    nvs_set_str(handle, "ssid", pending_ssid);
    nvs_set_str(handle, "password", pending_password);
    nvs_commit(handle);
    nvs_close(handle);
}

static bool load_wifi_credentials() {
    nvs_handle_t handle;
    if (nvs_open("bibi_wifi", NVS_READONLY, &handle) != ESP_OK) return false;
    size_t ssid_size = sizeof(pending_ssid);
    size_t password_size = sizeof(pending_password);
    const bool ok = nvs_get_str(handle, "ssid", pending_ssid, &ssid_size) == ESP_OK
        && nvs_get_str(handle, "password", pending_password, &password_size) == ESP_OK
        && pending_ssid[0] != '\0';
    nvs_close(handle);
    return ok;
}

static void connect_wifi() {
    if (!pending_ssid[0]) return;
    wifi_config_t config = {};
    std::memcpy(config.sta.ssid, pending_ssid, std::strlen(pending_ssid));
    std::memcpy(config.sta.password, pending_password, std::strlen(pending_password));
    config.sta.threshold.authmode = pending_password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    config.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    std::snprintf(wifi_status, sizeof(wifi_status), "connecting:%s", pending_ssid);
    esp_wifi_disconnect();
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &config));
    ESP_ERROR_CHECK(esp_wifi_connect());
}

static void wifi_event(void *, esp_event_base_t base, int32_t id, void *data) {
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        wifi_ready = false;
        std::snprintf(wifi_status, sizeof(wifi_status), "failed:%s", pending_ssid);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const auto *event = static_cast<ip_event_got_ip_t *>(data);
        wifi_ready = true;
        std::snprintf(wifi_status, sizeof(wifi_status), "connected:%s", pending_ssid);
        ESP_LOGI(TAG, "Wi-Fi ready, IP=" IPSTR, IP2STR(&event->ip_info.ip));
    }
}

static void wifi_init() {
    ESP_ERROR_CHECK(esp_netif_init());
    esp_err_t loop_result = esp_event_loop_create_default();
    if (loop_result != ESP_OK && loop_result != ESP_ERR_INVALID_STATE) ESP_ERROR_CHECK(loop_result);
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event, nullptr));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    wifi_started = true;
    if (load_wifi_credentials()) connect_wifi();
}

static int gatt_access(uint16_t, uint16_t, ble_gatt_access_ctxt *ctxt, void *) {
    const ble_uuid_t *uuid = ctxt->chr->uuid;
    if (ble_uuid_cmp(uuid, &status_uuid.u) == 0 && ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        return os_mbuf_append(ctxt->om, wifi_status, std::strlen(wifi_status)) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
    }
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_WRITE_NOT_PERMITTED;
    if (ble_uuid_cmp(uuid, &ssid_uuid.u) == 0) {
        return copy_mbuf(ctxt->om, pending_ssid, sizeof(pending_ssid)) ? 0 : BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }
    if (ble_uuid_cmp(uuid, &password_uuid.u) == 0) {
        return copy_mbuf(ctxt->om, pending_password, sizeof(pending_password)) ? 0 : BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }
    if (ble_uuid_cmp(uuid, &command_uuid.u) == 0) {
        uint8_t command = 0;
        uint16_t copied = 0;
        if (ble_hs_mbuf_to_flat(ctxt->om, &command, 1, &copied) != 0 || copied != 1) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        if (command == 1 && pending_ssid[0] && wifi_started) {
            save_wifi_credentials();
            connect_wifi();
        }
        return 0;
    }
    return BLE_ATT_ERR_UNLIKELY;
}

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
static const ble_gatt_svc_def gatt_services[] = {{
    .type = BLE_GATT_SVC_TYPE_PRIMARY,
    .uuid = &service_uuid.u,
    .characteristics = (ble_gatt_chr_def[]) {
        {.uuid = &ssid_uuid.u, .access_cb = gatt_access, .flags = BLE_GATT_CHR_F_WRITE},
        {.uuid = &password_uuid.u, .access_cb = gatt_access, .flags = BLE_GATT_CHR_F_WRITE},
        {.uuid = &command_uuid.u, .access_cb = gatt_access, .flags = BLE_GATT_CHR_F_WRITE},
        {.uuid = &status_uuid.u, .access_cb = gatt_access, .flags = BLE_GATT_CHR_F_READ},
        {0}
    }
}, {0}};
#pragma GCC diagnostic pop

static int gap_event(ble_gap_event *event, void *) {
    if (event->type == BLE_GAP_EVENT_DISCONNECT || event->type == BLE_GAP_EVENT_ADV_COMPLETE) {
        // A legacy BLE advertising packet is limited to 31 bytes. The flags,
        // complete device name and 128-bit service UUID did not fit together,
        // so Android could not see the BIBI name used by the web-app filter.
        // Keep the name in the primary packet and move the UUID to scan data.
        ble_hs_adv_fields fields = {};
        fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
        fields.name = reinterpret_cast<const uint8_t *>(DEVICE_NAME);
        fields.name_len = std::strlen(DEVICE_NAME);
        fields.name_is_complete = 1;
        int rc = ble_gap_adv_set_fields(&fields);
        if (rc != 0) {
            ESP_LOGE(TAG, "BLE advertising fields failed: %d", rc);
            return 0;
        }

        ble_hs_adv_fields scan_fields = {};
        scan_fields.uuids128 = const_cast<ble_uuid128_t *>(&service_uuid);
        scan_fields.num_uuids128 = 1;
        scan_fields.uuids128_is_complete = 1;
        rc = ble_gap_adv_rsp_set_fields(&scan_fields);
        if (rc != 0) ESP_LOGW(TAG, "BLE scan response failed: %d", rc);

        ble_gap_adv_params params = {};
        params.conn_mode = BLE_GAP_CONN_MODE_UND;
        params.disc_mode = BLE_GAP_DISC_MODE_GEN;
        rc = ble_gap_adv_start(own_addr_type, nullptr, BLE_HS_FOREVER, &params, gap_event, nullptr);
        if (rc != 0) ESP_LOGE(TAG, "BLE advertising start failed: %d", rc);
        else ESP_LOGI(TAG, "Bluetooth ready as %s", DEVICE_NAME);
    }
    return 0;
}

static void start_advertising() {
    ble_hs_util_ensure_addr(0);
    if (ble_hs_id_infer_auto(0, &own_addr_type) != 0) return;
    ble_gap_event event = {};
    event.type = BLE_GAP_EVENT_ADV_COMPLETE;
    gap_event(&event, nullptr);
}

static void ble_host_task(void *) {
    nimble_port_run();
    nimble_port_freertos_deinit();
}

static void ble_init() {
    ESP_ERROR_CHECK(nimble_port_init());
    ble_hs_cfg.sync_cb = start_advertising;
    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_gatts_count_cfg(gatt_services);
    ble_gatts_add_svcs(gatt_services);
    ble_svc_gap_device_name_set(DEVICE_NAME);
    nimble_port_freertos_init(ble_host_task);
}

static esp_http_client_handle_t http_client(const char *url) {
    esp_http_client_config_t config = {};
    config.url = url;
    config.cert_pem = SITE_CA_CERT;
    config.cert_len = sizeof(SITE_CA_CERT);
    config.timeout_ms = 12000;
    config.buffer_size = 4096;
    config.buffer_size_tx = 1024;
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) return nullptr;
    esp_http_client_set_header(client, "X-BIBI-Device-Key", DEVICE_API_KEY);
    esp_http_client_set_header(client, "Cache-Control", "no-store");
    return client;
}

static bool read_bytes(const char *url, uint8_t *dest, size_t capacity, size_t &received) {
    auto client = http_client(url);
    if (!client) return false;
    const esp_err_t opened = esp_http_client_open(client, 0);
    bool ok = false;
    received = 0;
    if (opened == ESP_OK) {
        const int64_t length = esp_http_client_fetch_headers(client);
        if (esp_http_client_get_status_code(client) == 200 &&
            length >= 0 && static_cast<uint64_t>(length) <= capacity) {
            while (received < static_cast<size_t>(length)) {
                const int count = esp_http_client_read(
                    client, reinterpret_cast<char *>(dest + received), length - received);
                if (count <= 0) break;
                received += count;
            }
            ok = received == static_cast<size_t>(length);
        }
        esp_http_client_close(client);
    }
    esp_http_client_cleanup(client);
    if (!ok) ESP_LOGW(TAG, "Album request failed: %s", url);
    return ok;
}

static bool read_album(uint64_t *versions, size_t &count) {
    char list[ALBUM_CAPACITY * 21 + 1] = {};
    size_t received;
    count = 0;
    if (!read_bytes(ALBUM_URL, reinterpret_cast<uint8_t *>(list), sizeof(list) - 1, received)) {
        return false;
    }
    for (char *line = list; *line && count < ALBUM_CAPACITY;) {
        char *end;
        const uint64_t version = std::strtoull(line, &end, 10);
        if (end == line || *end != '\n' || !version ||
            (count && version <= versions[count - 1])) return false;
        versions[count++] = version;
        line = end + 1;
    }
    return true;
}

// Gallery state is accessed under the LVGL lock. Only the sync task writes
// into the spare buffer, which is never the on-screen or newest photo.
static void show_photo(PhotoFrame *frame) {
    if (!photo_panel || !frame) return;
    current_photo = frame;
    lv_image_cache_drop(&photo_dsc);
    photo_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    photo_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    photo_dsc.header.w = 466;
    photo_dsc.header.h = 466;
    photo_dsc.header.stride = 466 * 2;
    photo_dsc.data_size = PHOTO_BYTES;
    photo_dsc.data = frame->pixels;
    lv_image_set_src(photo_image, &photo_dsc);
    lv_obj_set_hidden(sync_badge, true);
    lv_obj_set_hidden(photo_panel, false);
    lv_obj_move_foreground(photo_panel);
    lv_obj_invalidate(photo_image);
    bibi_photo_visibility_changed(true);
    ESP_LOGI(TAG, "Photo displayed: %llu", static_cast<unsigned long long>(frame->version));
}

bool photo_sync_is_open(void) {
    return photo_panel && !lv_obj_has_flag(photo_panel, LV_OBJ_FLAG_HIDDEN);
}

void photo_sync_toggle(void) {
    requested_photo = 0;
    if (photo_sync_is_open()) {
        lv_obj_set_hidden(photo_panel, true);
        current_photo = nullptr;
        bibi_photo_visibility_changed(false);
    } else if (latest_photo) {
        show_photo(latest_photo);
    }
}

static void request_adjacent(bool newer) {
    if (!current_photo) return;
    const uint64_t from = requested_photo ? requested_photo : current_photo->version;
    uint64_t adjacent = 0;
    for (size_t i = 0; i < album_count; ++i) {
        if (album[i] > from && newer) {
            adjacent = album[i];
            break;
        }
        if (album[i] < from && !newer) adjacent = album[i];
    }
    if (!adjacent) return;
    requested_photo = adjacent;
    for (auto &frame : buffers) {
        if (frame.version == adjacent) {
            requested_photo = 0;
            show_photo(&frame);
            break;
        }
    }
}

static void sync_task(void *) {
    TickType_t last_poll = xTaskGetTickCount() - pdMS_TO_TICKS(5000);
    while (true) {
        if (wifi_ready) {
            const TickType_t now = xTaskGetTickCount();
            if (now - last_poll >= pdMS_TO_TICKS(5000)) {
                last_poll = now;
                uint64_t versions[ALBUM_CAPACITY];
                size_t count;
                if (read_album(versions, count) && lvgl_lock(1000)) {
                    album_count = count;
                    std::memcpy(album, versions, count * sizeof(versions[0]));
                    lvgl_unlock();
                }
            }

            PhotoFrame *spare = nullptr;
            uint64_t version = 0;
            bool incoming = false;
            if (lvgl_lock(1000)) {
                if (album_count && (!latest_photo || album[album_count - 1] != latest_photo->version)) {
                    version = album[album_count - 1];
                    incoming = true;
                } else {
                    version = requested_photo;
                }
                if (version && photo_panel) {
                    for (auto &frame : buffers) {
                        if (&frame != current_photo && &frame != latest_photo) {
                            spare = &frame;
                            spare->version = 0;
                            break;
                        }
                    }
                }
                lvgl_unlock();
            }
            if (spare) {
                if (!spare->pixels) {
                    spare->pixels = static_cast<uint8_t *>(
                        heap_caps_malloc(PHOTO_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
                }
                char url[sizeof(PHOTO_URL) + 22];
                std::snprintf(url, sizeof(url), "%s/%llu", PHOTO_URL,
                              static_cast<unsigned long long>(version));
                size_t received;
                const bool ok = spare->pixels &&
                    read_bytes(url, spare->pixels, PHOTO_BYTES, received) && received == PHOTO_BYTES;
                if (lvgl_lock(1000)) {
                    if (ok) {
                        spare->version = version;
                        if (incoming) {
                            latest_photo = spare;
                            requested_photo = 0;
                            show_photo(spare);
                        } else if (photo_sync_is_open() && requested_photo == version) {
                            requested_photo = 0;
                            show_photo(spare);
                        }
                    } else if (!incoming && requested_photo == version) {
                        requested_photo = 0;
                    }
                    lvgl_unlock();
                }
                if (!ok) vTaskDelay(pdMS_TO_TICKS(1000));
            }
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

void photo_sync_ui_init(void) {
    lv_obj_t *screen = lv_screen_active();
    sync_badge = lv_label_create(screen);
    lv_label_set_text(sync_badge, load_wifi_credentials() ? "Wi-Fi..." : "Open app to set Wi-Fi");
    lv_obj_set_style_text_font(sync_badge, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(sync_badge, lv_color_hex(0x8A8591), 0);
    lv_obj_align(sync_badge, LV_ALIGN_BOTTOM_MID, 0, -42);

    photo_panel = lv_obj_create(screen);
    lv_obj_remove_style_all(photo_panel);
    lv_obj_set_size(photo_panel, 466, 466);
    lv_obj_center(photo_panel);
    lv_obj_set_style_bg_color(photo_panel, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(photo_panel, LV_OPA_COVER, 0);
    lv_obj_set_clickable(photo_panel, true);
    lv_obj_set_scrollable(photo_panel, false);
    lv_obj_remove_flag(photo_panel, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(photo_panel, [](lv_event_t *) {
        auto *indev = lv_indev_active();
        if (!indev) return;
        const auto direction = lv_indev_get_gesture_dir(indev);
        if (direction == LV_DIR_LEFT || direction == LV_DIR_RIGHT) {
            request_adjacent(direction == LV_DIR_LEFT);
        }
    }, LV_EVENT_GESTURE, nullptr);
    photo_image = lv_image_create(photo_panel);
    lv_obj_remove_flag(photo_image, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_center(photo_image);
    lv_obj_set_hidden(photo_panel, true);
}

void photo_sync_init(void) {
    wifi_init();
    ble_init();
    xTaskCreate(sync_task, "bibi_photo_sync", 8192, nullptr, 4, nullptr);
}
