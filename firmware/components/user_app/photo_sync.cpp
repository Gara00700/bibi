#include "bibi_fonts.h"
#include "photo_sync.h"
#include "near.h"
#include "bibi_ota.h"
#include "bibi_server.h"
#include "bibi_wifi.h"
#include "haptics.h"
#include "speaker.h"
#include "photo_reactions.h"
#include "couple_link.h"
#include "home_scene.h"
#include "home_shop.h"

#include <cstring>
#include <cstdlib>
#include <cstdio>
#include <atomic>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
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
// Album format 4 adds the TOGETHER line and reaction/anniversary notifications,
// format 5 the PET line: notifications from the partner (couple_link.cpp).
static constexpr char ALBUM_PATH[] = "album?display=7";
static int last_http_status;
static std::atomic_bool pairing_locked{true};
static std::atomic_bool reset_pending{false};
static char reset_token[33];
static constexpr int32_t photo_full_side = 466;
static constexpr size_t PHOTO_BYTES = photo_full_side * photo_full_side * sizeof(uint16_t);

static char pending_ssid[33] = {};
static char pending_password[65] = {};
static uint8_t own_addr_type;
static constexpr size_t ALBUM_CAPACITY = 32;
struct PhotoFrame {
    uint64_t version = 0;
    uint8_t *pixels = nullptr;
};
static PhotoFrame buffers[3];
static PhotoFrame *latest_photo = nullptr;
static uint64_t wall_photo_version;
static uint64_t wall_thumb_version;
static uint8_t wall_thumb[home::frame_photo_w * home::frame_photo_h];
static bool wall_open_requested;
static bool fridge_has_heart;
static char fridge_message[97];

const uint8_t *photo_sync_wall_thumb() {
    return wall_photo_version && wall_thumb_version == wall_photo_version ? wall_thumb : nullptr;
}

const char *photo_sync_fridge_note(bool &heart) {
    heart = fridge_has_heart;
    return fridge_message;
}

static void cache_wall_thumb(const PhotoFrame &frame) {
    if (!wall_photo_version || frame.version != wall_photo_version || wall_thumb_version == frame.version)
        return;
    for (int y = 0; y < home::frame_photo_h; ++y)
        for (int x = 0; x < home::frame_photo_w; ++x) {
            const int sx = (2 * x + 1) * photo_full_side / (2 * home::frame_photo_w);
            const int sy = (2 * y + 1) * photo_full_side / (2 * home::frame_photo_h);
            const size_t offset = 2 * (sy * photo_full_side + sx);
            const uint16_t color = frame.pixels[offset] | (frame.pixels[offset + 1] << 8);
            wall_thumb[y * home::frame_photo_w + x] = home::photo_palette_index(color);
        }
    wall_thumb_version = frame.version;
}

static PhotoFrame *current_photo = nullptr;
static uint64_t album[ALBUM_CAPACITY];
static size_t album_count = 0;
static uint64_t requested_photo = 0;
static lv_obj_t *photo_panel = nullptr;
static lv_obj_t *photo_image = nullptr;
static lv_obj_t *sync_badge = nullptr;
enum class ServerStatus { waiting, ready, retrying };
static std::atomic<ServerStatus> album_connection{ServerStatus::waiting};
static lv_image_dsc_t photo_dsc = {};
static constexpr int32_t photo_closed_side = 2;
static constexpr int32_t photo_border_only_side = 318;
static constexpr int32_t photo_settle_start_side = 214;
static int32_t photo_side = photo_closed_side;
static int32_t photo_render_side = photo_closed_side;
static uint16_t *photo_preview_pixels = nullptr;
static lv_image_dsc_t photo_preview = {};
static bool photo_folding = false;
static lv_timer_t *photo_transition_timer = nullptr;
static lv_timer_t *photo_dismiss_timer = nullptr;
static uint32_t photo_display_seconds = 10;
static bool auto_dismiss_photo = false;
struct ReactionJob {
    uint64_t version;
    uint32_t id;
    PhotoReaction kind;
};
static QueueHandle_t reactions;
static bool first_photo_tap;
static uint32_t first_photo_tap_at;
static bool photo_press_tracking;
static bool photo_press_paused;
static bool photo_press_moved;
static lv_point_t photo_press_origin;
static uint32_t last_gallery_swipe;
static uint32_t reaction_sequence;
static uint32_t pending_reaction;
static int32_t photo_start_side;
static int32_t photo_target_side;
static int32_t photo_elapsed_ms;
static int32_t photo_duration_ms;
static uint32_t photo_last_tick;
static unsigned photo_frames;
static int64_t photo_transition_started;
static int64_t photo_resample_us;
static int64_t photo_refresh_us;
static int64_t photo_reveal_started;
static unsigned photo_reveal_frames;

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

static std::atomic_bool ble_synced{false};
static std::atomic<uint16_t> ble_connection{BLE_HS_CONN_HANDLE_NONE};
static std::atomic_bool setup_advertising{false};  // the Wi-Fi setup's advertising, not «Рядом» (near.cpp)

static bool copy_mbuf(struct os_mbuf *om, char *dst, size_t capacity) {
    const uint16_t length = OS_MBUF_PKTLEN(om);
    if (length >= capacity) return false;
    uint16_t copied = 0;
    if (ble_hs_mbuf_to_flat(om, dst, capacity - 1, &copied) != 0) return false;
    dst[copied] = '\0';
    return true;
}

// Bluetooth Wi-Fi setup works only while the Wi-Fi setup screen is open on
// BIBI (first start or PWR -> Биби -> Настройка Wi-Fi). Someone nearby cannot
// change the saved networks without holding the keychain.
static int gatt_access(uint16_t, uint16_t, ble_gatt_access_ctxt *ctxt, void *) {
    const ble_uuid_t *uuid = ctxt->chr->uuid;
    if (!bibi_wifi_setup_active()) return BLE_ATT_ERR_INSUFFICIENT_AUTHOR;
    if (ble_uuid_cmp(uuid, &status_uuid.u) == 0 && ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        char status[80];
        bibi_wifi_setup_status(status, sizeof(status));
        return os_mbuf_append(ctxt->om, status, std::strlen(status)) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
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
        // 1: let BIBI tell what the network is, 2: the phone's hotspot, 3: the home Wi-Fi.
        if (command < 1 || command > 3) return BLE_ATT_ERR_UNLIKELY;
        const WifiKind kind = command == 2 ? WifiKind::hotspot : command == 3 ? WifiKind::home : WifiKind::automatic;
        const auto result = bibi_wifi_submit(pending_ssid, pending_password, kind, true);
        std::memset(pending_password, 0, sizeof(pending_password));
        return result == BibiWifiSubmit::queued ? 0 : BLE_ATT_ERR_UNLIKELY;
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

static int gap_event(ble_gap_event *event, void *);

static void ble_advertise() {
    // A legacy BLE advertising packet is limited to 31 bytes. The flags,
    // complete device name and 128-bit service UUID did not fit together,
    // so Android could not see the BIBI name used by the web-app filter.
    // Keep the name in the primary packet and move the UUID to scan data.
    ble_hs_adv_fields fields = {};
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.name = reinterpret_cast<const uint8_t *>(bibi_device_code());
    fields.name_len = std::strlen(bibi_device_code());
    fields.name_is_complete = 1;
    int rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "BLE advertising fields failed: %d", rc);
        return;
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
    else ESP_LOGI(TAG, "Bluetooth Wi-Fi setup open as %s", bibi_device_code());
    setup_advertising = rc == 0;
}

static int gap_event(ble_gap_event *event, void *) {
    if (event->type == BLE_GAP_EVENT_CONNECT || event->type == BLE_GAP_EVENT_ADV_COMPLETE) setup_advertising = false;
    if (event->type == BLE_GAP_EVENT_CONNECT) {
        ble_connection = event->connect.status == 0 ? event->connect.conn_handle : BLE_HS_CONN_HANDLE_NONE;
    } else if (event->type == BLE_GAP_EVENT_DISCONNECT) {
        ble_connection = BLE_HS_CONN_HANDLE_NONE;
    }
    // Advertising restarts from ble_update() while Wi-Fi setup stays open.
    return 0;
}

// Advertise only while the Wi-Fi setup screen is open and drop any Bluetooth
// connection when it closes. Saves battery and closes the setup channel.
static void ble_update() {
    if (!ble_synced) return;
    const bool wanted = bibi_wifi_setup_active();
    const uint16_t connection = ble_connection;
    if (wanted) {
        // «Рядом» stops its own advertising within a second of the setup opening.
        if (connection == BLE_HS_CONN_HANDLE_NONE && !ble_gap_adv_active()) ble_advertise();
        return;
    }
    if (setup_advertising) {
        setup_advertising = false;
        ble_gap_adv_stop();
        ESP_LOGI(TAG, "Bluetooth Wi-Fi setup closed");
    }
    static uint16_t terminating = BLE_HS_CONN_HANDLE_NONE;
    if (connection != BLE_HS_CONN_HANDLE_NONE && connection != terminating) {
        terminating = connection;
        ble_gap_terminate(connection, BLE_ERR_REM_USER_CONN_TERM);
    } else if (connection == BLE_HS_CONN_HANDLE_NONE) {
        terminating = BLE_HS_CONN_HANDLE_NONE;
    }
}

static void ble_synced_cb() {
    ble_hs_util_ensure_addr(0);
    if (ble_hs_id_infer_auto(0, &own_addr_type) == 0) ble_synced = true;
    near_ble_start();
}

static void ble_host_task(void *) {
    nimble_port_run();
    nimble_port_freertos_deinit();
}

static void ble_init() {
    ESP_ERROR_CHECK(nimble_port_init());
    ble_hs_cfg.sync_cb = ble_synced_cb;
    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_gatts_count_cfg(gatt_services);
    ble_gatts_add_svcs(gatt_services);
    ble_svc_gap_device_name_set(bibi_device_code());
    nimble_port_freertos_init(ble_host_task);
}

static bool read_bytes(const char *url, uint8_t *dest, size_t capacity, size_t &received,
                       const char *reset = nullptr, bool post = false) {
    auto client = bibi_http_client(url);
    if (!client) return false;
    if (reset || post) esp_http_client_set_method(client, HTTP_METHOD_POST);
    if (reset) {
        esp_http_client_set_header(client, "X-BIBI-Reset", reset);
    }
    const esp_err_t opened = esp_http_client_open(client, 0);
    bool ok = false;
    received = 0;
    last_http_status = 0;
    if (opened == ESP_OK) {
        const int64_t length = esp_http_client_fetch_headers(client);
        last_http_status = esp_http_client_get_status_code(client);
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
    if (ok) bibi_ota_server_reached();
    if (!ok) {
        int tls_error = 0;
        int tls_flags = 0;
        esp_http_client_get_and_clear_last_tls_error(client, &tls_error, &tls_flags);
        ESP_LOGW(TAG, "Device request failed: %s (%s; HTTP %d; TLS %d/%d)", url,
                 esp_err_to_name(opened), esp_http_client_get_status_code(client), tls_error, tls_flags);
    }
    esp_http_client_cleanup(client);
    return ok;
}

bool bibi_device_call(const char *path, bool post, char *reply, size_t capacity, size_t &received) {
    if (capacity < 2) return false;
    char url[192];
    bibi_device_url(url, sizeof(url), path);
    return read_bytes(url, reinterpret_cast<uint8_t *>(reply), capacity - 1, received, nullptr, post);
}

bool bibi_device_send(const char *path, const uint8_t *body, size_t size, char *reply, size_t capacity,
                      size_t &received) {
    received = 0;
    if (capacity < 2) return false;
    char url[192];
    bibi_device_url(url, sizeof(url), path);
    auto client = bibi_http_client(url);
    if (!client) return false;
    esp_http_client_set_method(client, HTTP_METHOD_POST);
    esp_http_client_set_header(client, "Content-Type", "application/octet-stream");
    bool ok = false;
    if (esp_http_client_open(client, static_cast<int>(size)) == ESP_OK) {
        size_t sent = 0;
        while (sent < size) {
            const int count = esp_http_client_write(client, reinterpret_cast<const char *>(body + sent),
                                                    static_cast<int>(size - sent));
            if (count <= 0) break;
            sent += count;
        }
        const int64_t length = sent == size ? esp_http_client_fetch_headers(client) : -1;
        if (length >= 0 && esp_http_client_get_status_code(client) == 200 &&
            static_cast<uint64_t>(length) < capacity) {
            while (received < static_cast<size_t>(length)) {
                const int count = esp_http_client_read(client, reply + received, length - received);
                if (count <= 0) break;
                received += count;
            }
            ok = received == static_cast<size_t>(length);
        }
        esp_http_client_close(client);
    }
    if (!ok) ESP_LOGW(TAG, "Upload failed: %s (HTTP %d)", url, esp_http_client_get_status_code(client));
    esp_http_client_cleanup(client);
    reply[received] = '\0';
    return ok;
}

bool photo_pairing_locked(void) {
    return pairing_locked.load();
}

bool photo_pairing_reset_pending(void) {
    return reset_pending.load();
}

static bool save_pairing_confirmation(bool confirmed) {
    nvs_handle_t storage;
    auto result = nvs_open("bibi_pairing", NVS_READWRITE, &storage);
    if (result == ESP_OK) {
        result = nvs_set_u8(storage, "confirmed", confirmed);
        if (result == ESP_OK) result = nvs_commit(storage);
        nvs_close(storage);
    }
    if (result != ESP_OK) ESP_LOGW("BIBI_PAIR", "Could not save activation: %s", esp_err_to_name(result));
    return result == ESP_OK;
}

static bool send_pairing_reset() {
    uint8_t reply[6];
    size_t received;
    char url[128];
    bibi_device_url(url, sizeof(url), "reset");
    if (!read_bytes(url, reply, sizeof(reply), received, reset_token) ||
        received != sizeof(reply) || std::memcmp(reply, "RESET\n", sizeof(reply)) != 0 ||
        !save_pairing_confirmation(false)) return false;

    nvs_handle_t storage;
    auto result = nvs_open("bibi_pairing", NVS_READWRITE, &storage);
    if (result != ESP_OK) return false;
    result = nvs_erase_key(storage, "reset_token");
    if (result == ESP_OK || result == ESP_ERR_NVS_NOT_FOUND) result = nvs_commit(storage);
    nvs_close(storage);
    if (result != ESP_OK) return false;
    reset_pending.store(false);
    ESP_LOGI("BIBI_PAIR", "Ownership reset confirmed");
    return true;
}

static bool poll_pairing() {
    char body[20] = {};
    size_t received;
    char url[128];
    bibi_device_url(url, sizeof(url), "pairing");
    if (!read_bytes(url, reinterpret_cast<uint8_t *>(body), sizeof(body) - 1, received)) return false;
    if (received == 7 && std::strcmp(body, "PAIRED\n") == 0) {
        if (!lvgl_lock(1000)) return true;
        const bool displayed = bibi_pairing_confirmed();
        if (displayed) pairing_locked.store(false);
        lvgl_unlock();
        if (displayed) {
            save_pairing_confirmation(true);
            ESP_LOGI("BIBI_PAIR", "Activation confirmed");
            vTaskDelay(pdMS_TO_TICKS(2200));
        }
        return true;
    }
    if (received != 14 || std::strncmp(body, "PAIR ", 5) != 0 || body[13] != '\n') return false;
    body[13] = '\0';
    if (std::strspn(body + 5, "ABCDEFGHJKLMNPQRSTUVWXYZ23456789") != 8) return false;
    if (lvgl_lock(1000)) {
        bibi_pairing_code_changed(body + 5);
        lvgl_unlock();
    }
    return true;
}

struct CoupleSummary {
    unsigned surprises = 0;
    int days = -1;
    int together = -1;
    unsigned long long event = 0;
    unsigned long long photo = 0;
    uint64_t next = 0;
    char kind[12] = {};
    uint64_t frame_version = 0;
    bool note_heart = false;
    char note[97] = {};
    bool decor_valid = false;
    int8_t decor[home::shop_slots] = {};
};

static bool read_album(uint64_t *versions, size_t &count, uint32_t &seconds, CoupleSummary &summary,
                       CoupleStatus &pet) {
    char list[ALBUM_CAPACITY * 21 + 480] = {};
    size_t received;
    count = 0;
    char url[128];
    static int supported_display = 7;
    static TickType_t probe_at = 0;
    const TickType_t now = xTaskGetTickCount();
    int display = now - probe_at >= pdMS_TO_TICKS(60000) ? 7 : supported_display;
    auto fetch = [&](const char *path) {
        bibi_device_url(url, sizeof(url), path);
        return read_bytes(url, reinterpret_cast<uint8_t *>(list), sizeof(list) - 1, received);
    };
    if (!fetch(display == 7 ? ALBUM_PATH : display == 6 ? "album?display=6" : "album?display=5")) return false;
    if (display == 7 && std::strncmp(list, "APT ", 4) != 0) {
        display = 6;
        if (!fetch("album?display=6")) return false;
    }
    if (display == 6 && std::strncmp(list, "APT ", 4) != 0) {
        display = 5;
        if (!fetch("album?display=5")) return false;
    }
    if (display != supported_display || now - probe_at >= pdMS_TO_TICKS(60000)) probe_at = now;
    supported_display = display;
    list[received] = '\0';
    char *line = list;
    if (std::strncmp(line, "APT ", 4) == 0) {
        char *end = std::strchr(line, '\n');
        if (!end) return false;
        *end = '\0';
        unsigned long long version = 0;
        unsigned heart = 0;
        char encoded[193] = {};
        if (std::sscanf(line + 4, "%llu %u %192s", &version, &heart, encoded) == 3 && heart <= 1) {
            size_t length = std::strlen(encoded);
            bool valid = std::strcmp(encoded, "-") == 0;
            if (!valid && length > 0 && length % 2 == 0) {
                valid = true;
                for (size_t i = 0; i < length; i += 2) {
                    const char *digits = "0123456789abcdef";
                    const char *hi = std::strchr(digits, encoded[i]);
                    const char *lo = std::strchr(digits, encoded[i + 1]);
                    if (!hi || !lo || (hi == digits && lo == digits)) {
                        valid = false;
                        break;
                    }
                    summary.note[i / 2] = static_cast<char>((hi - digits) * 16 + (lo - digits));
                }
            }
            if (valid) {
                summary.frame_version = version;
                summary.note_heart = heart != 0;
            } else {
                summary.note[0] = '\0';
            }
        }
        line = end + 1;
    }
    if (std::strncmp(line, "DECOR ", 6) == 0) {
        char *end = std::strchr(line, '\n');
        if (!end) return false;
        char *part = line + 5;
        summary.decor_valid = true;
        for (int slot = 0; slot < home::shop_slots; ++slot) {
            char *next;
            const long item = std::strtol(part, &next, 10);
            if (*part != ' ' || next == part || next > end || item < -1 || item >= home::shop_items ||
                (item >= 0 && home::shop_item(item).slot != slot)) {
                summary.decor_valid = false;
                break;
            }
            summary.decor[slot] = static_cast<int8_t>(item);
            part = next;
        }
        summary.decor_valid = summary.decor_valid && part == end;
        line = end + 1;
    }
    pet = {};
    if (std::strncmp(line, "PET ", 4) == 0) {
        // A PET line this firmware cannot read must not stop the photos.
        char *end = std::strchr(line, '\n');
        if (!end) return false;
        *end = '\0';
        if (!couple_link_parse(line, pet)) ESP_LOGW(TAG, "Unknown PET line: %s", line);
        line = end + 1;
        if (std::strncmp(line, "PARTNER ", 8) == 0 && (end = std::strchr(line, '\n'))) {
            line = end + 1;  // the partner's old pet name: not used any more
        }
    }
    if (std::strncmp(line, "TOGETHER ", 9) == 0) {
        char *end;
        const long days = std::strtol(line + 9, &end, 10);
        if (end == line + 9 || *end != '\n' || days < -1 || days > 100000) return false;
        summary.together = static_cast<int>(days);
        line = end + 1;
    }
    if (std::strncmp(line, "PAIR ", 5) == 0) {
        char *end = std::strchr(line, '\n');
        if (!end) return false;
        *end = '\0';
        if (std::sscanf(line + 5, "%u %d %llu %11s %llu", &summary.surprises, &summary.days,
                        &summary.event, summary.kind, &summary.photo) != 5) return false;
        line = end + 1;
    }
    if (std::strncmp(line, "NEXT ", 5) == 0) {
        char *end;
        summary.next = std::strtoull(line + 5, &end, 10);
        if (end == line + 5 || *end != '\n') return false;
        line = end + 1;
    }
    if (std::strncmp(line, "SHOW ", 5) == 0) {
        char *end;
        const unsigned long duration = std::strtoul(line + 5, &end, 10);
        if (*end != '\n' || (duration != 5 && duration != 10 && duration != 30 && duration != 60))
            return false;
        seconds = duration;
        line = end + 1;
    }
    for (; *line && count < ALBUM_CAPACITY;) {
        char *end;
        const uint64_t version = std::strtoull(line, &end, 10);
        if (end == line || *end != '\n' || !version ||
            (count && version <= versions[count - 1])) return false;
        versions[count++] = version;
        line = end + 1;
    }
    return !*line;
}

static lv_area_t photo_area(lv_obj_t *object, int32_t side) {
    lv_area_t bounds;
    lv_obj_get_coords(object, &bounds);
    const int32_t offset = (photo_full_side - side) / 2;
    return {bounds.x1 + offset, bounds.y1 + offset,
            bounds.x1 + offset + side - 1, bounds.y1 + offset + side - 1};
}

// RGB565 is opaque. Never redraw the flat underneath a covered tile.
// Outside the current square, keep the real background visible.
static void photo_cover(lv_event_t *event) {
    if (!current_photo) return;
    const auto area = photo_area(photo_image, photo_render_side);
    const auto *tile = lv_event_get_cover_area(event);
    if (tile && tile->x1 >= area.x1 && tile->x2 <= area.x2 &&
        tile->y1 >= area.y1 && tile->y2 <= area.y2)
        lv_event_set_cover_res(event, LV_COVER_RES_COVER);
}

static void draw_photo(lv_event_t *event) {
    if (!current_photo) return;
    const auto area = photo_area(photo_image, photo_render_side);
    auto *layer = lv_event_get_layer(event);
    lv_draw_image_dsc_t image;
    lv_draw_image_dsc_init(&image);
    if (photo_render_side < photo_border_only_side) {
        image.src = &photo_preview;
        lv_draw_image(layer, &image, &area);
        return;
    }

    // The last part reveals the edge of the correctly positioned
    // full-size photo. Pixels already on screen do not have to move again.
    const auto previous_clip = layer->_clip_area;
    layer->_clip_area = {LV_MAX(area.x1, previous_clip.x1), LV_MAX(area.y1, previous_clip.y1),
                         LV_MIN(area.x2, previous_clip.x2), LV_MIN(area.y2, previous_clip.y2)};
    if (layer->_clip_area.x1 <= layer->_clip_area.x2 && layer->_clip_area.y1 <= layer->_clip_area.y2) {
        const auto full = photo_area(photo_image, photo_full_side);
        image.src = &photo_dsc;
        lv_draw_image(layer, &image, &full);
    }
    layer->_clip_area = previous_clip;
}

static void invalidate_photo_border(int32_t previous_side, int32_t side) {
    if (previous_side == side) return;
    const auto outer = photo_area(photo_image, LV_MAX(previous_side, side));
    const auto inner = photo_area(photo_image, LV_MIN(previous_side, side));
    const lv_area_t strips[] = {
        {outer.x1, outer.y1, outer.x2, inner.y1 - 1},
        {outer.x1, inner.y2 + 1, outer.x2, outer.y2},
        {outer.x1, inner.y1, inner.x1 - 1, inner.y2},
        {inner.x2 + 1, inner.y1, outer.x2, inner.y2}
    };
    for (const auto &strip : strips) lv_obj_invalidate_area(photo_image, &strip);
}

static int32_t ease_smooth(int32_t t) {
    return t * t * (3072 - 2 * t) / (1024 * 1024);
}

static void render_photo_at(int32_t side, bool new_image = false) {
    if (!current_photo) return;
    if (side < photo_border_only_side && !photo_preview_pixels) {
        constexpr size_t preview_side = photo_border_only_side - 1;
        photo_preview_pixels = static_cast<uint16_t *>(
            heap_caps_malloc(preview_side * preview_side * sizeof(uint16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (!photo_preview_pixels) side = photo_full_side;
    }
    const int32_t previous_side = photo_render_side;
    if (side < photo_border_only_side) {
        lv_image_cache_drop(&photo_preview);
        const int32_t blend = ease_smooth(LV_CLAMP(0, (side - photo_settle_start_side) * 1024 /
                                   (photo_border_only_side - photo_settle_start_side), 1024));
        const int32_t margin = (photo_full_side - side) * blend / 2048;
        const int32_t span = photo_full_side - 2 * margin;
        uint16_t columns[photo_full_side];
        for (int32_t x = 0; x < side; ++x)
            columns[x] = margin + ((2 * x + 1) * span) / (2 * side);
        alignas(4) uint16_t source_row[photo_full_side];
        alignas(4) uint16_t scaled_row[photo_full_side];
        const auto *source = reinterpret_cast<const uint16_t *>(photo_dsc.data);
        for (int32_t y = 0; y < side; ++y) {
            const int32_t row = margin + ((2 * y + 1) * span) / (2 * side);
            std::memcpy(source_row, source + row * photo_full_side, sizeof(source_row));
            for (int32_t x = 0; x < side; ++x) scaled_row[x] = source_row[columns[x]];
            std::memcpy(photo_preview_pixels + y * side, scaled_row, side * sizeof(uint16_t));
        }
        photo_preview.header = photo_dsc.header;
        photo_preview.header.w = side;
        photo_preview.header.h = side;
        photo_preview.header.stride = side * sizeof(uint16_t);
        photo_preview.data_size = side * side * sizeof(uint16_t);
        photo_preview.data = reinterpret_cast<const uint8_t *>(photo_preview_pixels);
    }
    photo_render_side = side;
    if (!new_image && previous_side >= photo_border_only_side && side >= photo_border_only_side) {
        invalidate_photo_border(previous_side, side);
    } else {
        // Keep the exposed border separate on close, so the still-covered
        // centre also takes the fast path. All edges align to the LCD grid.
        if (!new_image && previous_side > side) invalidate_photo_border(previous_side, side);
        const auto dirty = photo_area(photo_image, new_image ? LV_MAX(previous_side, side) : side);
        lv_obj_invalidate_area(photo_image, &dirty);
    }
}

static bool set_photo_side(int32_t side) {
    const int32_t even_side = (side & ~3) + 2;
    if (even_side == photo_side) return false;
    photo_side = even_side;
    render_photo_at(photo_side);
    return true;
}

static void release_photo_preview() {
    if (!photo_preview_pixels) return;
    lv_image_cache_drop(&photo_preview);
    heap_caps_free(photo_preview_pixels);
    photo_preview_pixels = nullptr;
    photo_preview.data = nullptr;
}

static void cancel_photo_dismiss() {
    auto_dismiss_photo = false;
    if (photo_dismiss_timer) lv_timer_pause(photo_dismiss_timer);
}

static void start_photo_dismiss() {
    if (auto_dismiss_photo && photo_dismiss_timer) {
        lv_timer_set_period(photo_dismiss_timer, photo_display_seconds * 1000);
        lv_timer_reset(photo_dismiss_timer);
        lv_timer_resume(photo_dismiss_timer);
    }
}

static void hide_reactions() {
    first_photo_tap = false;
    photo_press_tracking = false;
    photo_press_paused = false;
    pending_reaction = 0;
    photo_reactions_hide();
}

static void submit_reaction(PhotoReaction kind) {
    if (!current_photo || pending_reaction) return;
    if (++reaction_sequence == 0) ++reaction_sequence;
    const ReactionJob job{current_photo->version, reaction_sequence, kind};
    if (reactions && xQueueSend(reactions, &job, 0) == pdPASS) {
        speaker_play(Cue::reaction);
        pending_reaction = job.id;
        photo_reactions_pending();
    } else {
        photo_reactions_result(kind, false);
    }
}

static void send_queued_reaction() {
    ReactionJob job;
    if (!reactions || xQueueReceive(reactions, &job, 0) != pdPASS) return;
    char path[64];
    std::snprintf(path, sizeof(path), "reaction/%llu/%s",
                  static_cast<unsigned long long>(job.version), photo_reaction_name(job.kind));
    char url[160];
    bibi_device_url(url, sizeof(url), path);
    uint8_t reply[5];
    size_t received;
    const bool sent = !photo_pairing_locked() && bibi_wifi_ready() &&
                      read_bytes(url, reply, sizeof(reply), received, nullptr, true) &&
                      received == sizeof(reply) && std::memcmp(reply, "SENT\n", sizeof(reply)) == 0;
    if (lvgl_lock(0)) {
        if (pending_reaction == job.id) {
            pending_reaction = 0;
            photo_reactions_result(job.kind, sent);
        }
        lvgl_unlock();
    }
}

static void finish_photo_transition() {
    release_photo_preview();
    if (!photo_folding) {
        start_photo_dismiss();
        return;
    }
    photo_folding = false;
    lv_obj_set_hidden(photo_panel, true);
    lv_obj_set_hidden(sync_badge, false);
    current_photo = nullptr;
    bibi_photo_visibility_changed(false);
}

static void photo_transition_tick(lv_timer_t *timer) {
    // Pace by elapsed time, bounding jumps after a long LCD transfer.
    const uint32_t now = lv_tick_get();
    photo_elapsed_ms += LV_MIN(now - photo_last_tick, 48u);
    photo_last_tick = now;
    const int32_t t = LV_MIN(1024, photo_elapsed_ms * 1024 / photo_duration_ms);
    const int32_t eased = ease_smooth(t);
    const int32_t side = photo_start_side + (photo_target_side - photo_start_side) * eased / 1024;
    const auto frame_started = esp_timer_get_time();
    const bool changed = set_photo_side(side);
    if (!photo_folding && changed && photo_side >= photo_border_only_side) {
        if (!photo_reveal_started) photo_reveal_started = frame_started;
        ++photo_reveal_frames;
    }
    photo_resample_us += esp_timer_get_time() - frame_started;
    const bool done = t == 1024;
    const bool closing = photo_folding;
    if (done) {
        lv_timer_pause(timer);
        finish_photo_transition();
    }
    if (changed || (done && closing)) {
        // Present each size before advancing. A slow full-screen flush should
        // extend the animation instead of jumping over intermediate sizes.
        const auto refresh_started = esp_timer_get_time();
        lv_refr_now(lv_display_get_default());
        photo_refresh_us += esp_timer_get_time() - refresh_started;
        ++photo_frames;
    }
    if (done) {
        ESP_LOGI(TAG, "Photo %s: %u frames in %lld ms (resize %lld ms, refresh %lld ms)",
                 closing ? "close" : "open", photo_frames,
                 static_cast<long long>((esp_timer_get_time() - photo_transition_started) / 1000),
                 static_cast<long long>(photo_resample_us / 1000),
                 static_cast<long long>(photo_refresh_us / 1000));
        if (photo_reveal_started) {
            ESP_LOGI(TAG, "Photo finish: %u frames in %lld ms", photo_reveal_frames,
                     static_cast<long long>((esp_timer_get_time() - photo_reveal_started) / 1000));
        }
    }
}

static void animate_photo(bool fold) {
    if (fold) {
        cancel_photo_dismiss();
        hide_reactions();
    }
    photo_folding = fold;
    photo_target_side = fold ? photo_closed_side : photo_full_side;
    if (photo_side == photo_target_side || !photo_transition_timer) {
        if (photo_transition_timer) lv_timer_pause(photo_transition_timer);
        set_photo_side(photo_target_side);
        finish_photo_transition();
        return;
    }
    photo_start_side = photo_side;
    photo_last_tick = lv_tick_get();
    photo_elapsed_ms = 0;
    photo_duration_ms = LV_MAX(140, (fold ? 480 : 560) * std::abs(photo_target_side - photo_side) /
                                       (photo_full_side - photo_closed_side));
    photo_frames = 0;
    photo_resample_us = 0;
    photo_refresh_us = 0;
    photo_reveal_started = 0;
    photo_reveal_frames = 0;
    photo_transition_started = esp_timer_get_time();
    lv_timer_reset(photo_transition_timer);
    lv_timer_resume(photo_transition_timer);
}

// Gallery state is accessed under the LVGL lock. Only the sync task writes
// into the spare buffer, which is never the on-screen or newest photo.
static void show_photo(PhotoFrame *frame, bool delivered = false) {
    if (!photo_panel || !frame) return;
    const bool unfold = !photo_sync_is_open() || photo_folding;
    cancel_photo_dismiss();
    hide_reactions();
    auto_dismiss_photo = delivered;
    current_photo = frame;
    lv_image_cache_drop(&photo_dsc);
    photo_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    photo_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    photo_dsc.header.w = photo_full_side;
    photo_dsc.header.h = photo_full_side;
    photo_dsc.header.stride = photo_full_side * sizeof(uint16_t);
    photo_dsc.data_size = PHOTO_BYTES;
    photo_dsc.data = frame->pixels;
    render_photo_at(photo_side, true);
    lv_obj_set_hidden(sync_badge, true);
    lv_obj_set_hidden(photo_panel, false);
    lv_obj_move_foreground(photo_panel);
    bibi_photo_visibility_changed(true);
    if (unfold) animate_photo(false);
    else if (photo_side == photo_full_side) start_photo_dismiss();
    ESP_LOGI(TAG, "Photo displayed: %llu", static_cast<unsigned long long>(frame->version));
}

bool photo_sync_is_open(void) {
    return photo_panel && !lv_obj_is_hidden(photo_panel);
}

void photo_sync_toggle(void) {
    requested_photo = 0;
    if (photo_sync_is_open() && !photo_folding) {
        animate_photo(true);
    } else if (latest_photo) {
        show_photo(latest_photo);
    }
}

bool photo_sync_open_wall() {
    if (photo_pairing_locked() || !wall_photo_version) return false;
    for (auto &frame : buffers) {
        if (frame.version == wall_photo_version && frame.pixels) {
            show_photo(&frame);
            return true;
        }
    }
    wall_open_requested = true;
    return true;
}

// Drops the album and closes the photo. Called with the LVGL lock held.
static void forget_album() {
    latest_photo = nullptr;
    wall_photo_version = wall_thumb_version = 0;
    wall_open_requested = fridge_has_heart = false;
    fridge_message[0] = '\0';
    current_photo = nullptr;
    album_count = 0;
    requested_photo = 0;
    lv_timer_pause(photo_transition_timer);
    cancel_photo_dismiss();
    hide_reactions();
    set_photo_side(photo_closed_side);
    lv_obj_set_hidden(photo_panel, true);
    release_photo_preview();
    bibi_couple_status(0, -1, -1);
}

// The server no longer knows this keychain as paired: it was unpaired in the
// web app or reflashed with a new key. Show a new pairing code.
static void lose_pairing() {
    ESP_LOGW("BIBI_PAIR", "Server reports this keychain as unpaired (HTTP %d)", last_http_status);
    save_pairing_confirmation(false);
    if (lvgl_lock(1000)) {
        forget_album();
        pairing_locked.store(true);
        bibi_pairing_lost();
        lvgl_unlock();
    } else {
        pairing_locked.store(true);
    }
}

bool photo_pairing_request_reset(void) {
    if (photo_pairing_locked()) return false;
    nvs_handle_t storage;
    if (nvs_open("bibi_pairing", NVS_READWRITE, &storage) != ESP_OK) return false;
    unsigned char random[16];
    esp_fill_random(random, sizeof(random));
    for (size_t i = 0; i < sizeof(random); ++i) {
        std::snprintf(reset_token + i * 2, 3, "%02x", static_cast<unsigned>(random[i]));
    }
    auto saved = nvs_set_str(storage, "reset_token", reset_token);
    if (saved == ESP_OK) saved = nvs_commit(storage);
    nvs_close(storage);
    if (saved != ESP_OK) return false;

    forget_album();
    reset_pending.store(true);
    pairing_locked.store(true);
    return true;
}

static void request_adjacent(bool newer) {
    if (!current_photo || photo_folding) return;
    first_photo_tap = false;
    last_gallery_swipe = lv_tick_get();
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
    cancel_photo_dismiss();
    hide_reactions();
    requested_photo = adjacent;
    for (auto &frame : buffers) {
        if (frame.version == adjacent) {
            requested_photo = 0;
            show_photo(&frame);
            break;
        }
    }
}

static void photo_touch_event(lv_event_t *event) {
    const auto code = lv_event_get_code(event);
    if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        if (photo_press_paused && auto_dismiss_photo && photo_dismiss_timer)
            lv_timer_resume(photo_dismiss_timer);
        photo_press_paused = false;
        if (code == LV_EVENT_PRESS_LOST) {
            first_photo_tap = false;
            photo_press_tracking = false;
        }
        return;
    }
    if (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING &&
        code != LV_EVENT_LONG_PRESSED && code != LV_EVENT_SHORT_CLICKED) return;
    if (code == LV_EVENT_PRESSED) photo_press_tracking = false;
    if (!current_photo || photo_side != photo_full_side || photo_folding ||
        photo_reactions_visible() || lv_tick_elaps(last_gallery_swipe) < 280) return;
    auto *indev = lv_indev_active();
    if (!indev) return;
    if (code == LV_EVENT_PRESSED) {
        lv_indev_get_point(indev, &photo_press_origin);
        photo_press_tracking = true;
        photo_press_moved = false;
        photo_press_paused = auto_dismiss_photo && photo_dismiss_timer;
        if (photo_press_paused) lv_timer_pause(photo_dismiss_timer);
        return;
    }
    if (!photo_press_tracking) return;
    if (code == LV_EVENT_PRESSING) {
        lv_point_t point;
        lv_indev_get_point(indev, &point);
        if (std::abs(point.x - photo_press_origin.x) > 14 ||
            std::abs(point.y - photo_press_origin.y) > 14) {
            photo_press_moved = true;
            first_photo_tap = false;
        }
        return;
    }
    if (photo_press_moved) return;
    photo_press_tracking = false;
    if (code == LV_EVENT_LONG_PRESSED) {
        first_photo_tap = false;
        photo_press_paused = false;
        if (photo_dismiss_timer) lv_timer_pause(photo_dismiss_timer);
        photo_reactions_open();
        lv_indev_wait_release(indev);
    } else if (first_photo_tap && lv_tick_elaps(first_photo_tap_at) <= 340) {
        first_photo_tap = false;
        if (photo_dismiss_timer) lv_timer_pause(photo_dismiss_timer);
        submit_reaction(PhotoReaction::heart);
    } else {
        first_photo_tap = true;
        first_photo_tap_at = lv_tick_get();
    }
}

static void sync_task(void *) {
    TickType_t last_poll = xTaskGetTickCount() - pdMS_TO_TICKS(5000);
    TickType_t last_pairing_poll = last_poll;
    unsigned album_failures = 0;
    unsigned pairing_failures = 0;
    CoupleSummary summary;
    uint64_t seen = 0;
    uint64_t to_deliver = 0;
    bool was_resting = false;
    while (true) {
        ble_update();
        if (bibi_wifi_ready() && !bibi_identity_ensure_key()) {
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        bibi_ota_tick();
        send_queued_reaction();
        if (photo_pairing_locked()) {
            summary = {};
            seen = to_deliver = 0;
            const TickType_t now = xTaskGetTickCount();
            if (bibi_wifi_ready() && now - last_pairing_poll >= pdMS_TO_TICKS(3500)) {
                last_pairing_poll = now;
                const bool ok = photo_pairing_reset_pending() ? send_pairing_reset() : poll_pairing();
                if (ok) pairing_failures = 0;
                else if (++pairing_failures >= 3) {
                    pairing_failures = 0;
                    bibi_wifi_try_next();
                }
            }
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        if (bibi_wifi_ready()) {
            const TickType_t now = xTaskGetTickCount();
            // Closing each TLS connection costs radio and CPU time. Keep the
            // normal cadence when awake, and fetch promptly after a long sleep.
            const bool resting = bibi_ui_resting();
            const TickType_t interval = pdMS_TO_TICKS(resting ? 60000 : 2500);
            const bool woke_up = was_resting && !resting;
            was_resting = resting;
            if (now - last_poll >= interval || (woke_up && now - last_poll >= pdMS_TO_TICKS(1000))) {
                last_poll = now;
                auto ack = [](const char *action, uint64_t id) {
                    if (!id) return false;
                    char path[40];
                    std::snprintf(path, sizeof(path), "%s/%llu", action, static_cast<unsigned long long>(id));
                    char url[160];
                    bibi_device_url(url, sizeof(url), path);
                    uint8_t reply[3];
                    size_t received;
                    return read_bytes(url, reply, sizeof(reply), received, nullptr, true) &&
                           received == sizeof(reply) && std::memcmp(reply, "OK\n", sizeof(reply)) == 0;
                };
                if (ack("delivered", to_deliver)) {
                    if (summary.next == to_deliver) summary.next = 0;
                    to_deliver = 0;
                }
                if (summary.event && summary.event == seen) ack("seen", seen);
                uint64_t versions[ALBUM_CAPACITY];
                size_t count;
                uint32_t seconds = 0;
                CoupleSummary update;
                CoupleStatus pet;
                if (read_album(versions, count, seconds, update, pet)) {
                    album_connection = ServerStatus::ready;
                    album_failures = 0;
                    if (lvgl_lock(1000)) {
                        if (!photo_pairing_locked()) {
                            summary = update;
                            if (wall_photo_version != update.frame_version) wall_open_requested = false;
                            wall_photo_version = update.frame_version;
                            if (update.decor_valid) bibi_shop_decor(update.decor);
                            fridge_has_heart = update.note_heart;
                            std::memcpy(fridge_message, update.note, sizeof(fridge_message));
                            for (const auto &frame : buffers)
                                if (frame.pixels && frame.version == wall_photo_version)
                                    cache_wall_thumb(frame);
                            bibi_couple_status(summary.surprises, summary.days, summary.together);
                            if (seconds) photo_display_seconds = seconds;
                            album_count = count;
                            std::memcpy(album, versions, count * sizeof(versions[0]));
                        }
                        lvgl_unlock();
                    }
                    couple_link_run(pet);
                } else if (last_http_status == 401 || last_http_status == 403) {
                    lose_pairing();
                    continue;
                } else {
                    album_connection = ServerStatus::retrying;
                    if (++album_failures >= 3) {
                        album_failures = 0;
                        bibi_wifi_try_next();
                    }
                }
            }

            PhotoFrame *spare = nullptr;
            uint64_t version = 0;
            enum class Download { cache, incoming, event, manual, wall };
            Download purpose = Download::cache;
            if (lvgl_lock(1000)) {
                const bool pending_event = summary.event && summary.event != seen;
                const bool may_show = !to_deliver && bibi_photo_auto_ready();
                if (requested_photo && photo_sync_is_open()) {
                    version = requested_photo;
                    purpose = Download::manual;
                } else if (may_show && pending_event && summary.photo) {
                    version = summary.photo;
                    purpose = Download::event;
                } else if (may_show && pending_event && !summary.photo && bibi_couple_notify(summary.kind, summary.together)) {
                    seen = summary.event;
                } else if (may_show && summary.next) {
                    version = summary.next;
                    purpose = Download::incoming;
                } else if (!resting && wall_photo_version &&
                           (wall_open_requested || wall_thumb_version != wall_photo_version)) {
                    version = wall_photo_version;
                    purpose = Download::wall;
                } else if (!resting && album_count &&
                           (!latest_photo || album[album_count - 1] != latest_photo->version)) {
                    const uint64_t newest = album[album_count - 1];
                    if (newest != summary.next && (!pending_event || newest != summary.photo)) version = newest;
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
                char path[32];
                std::snprintf(path, sizeof(path), "photo/%llu", static_cast<unsigned long long>(version));
                char url[160];
                bibi_device_url(url, sizeof(url), path);
                size_t received;
                const bool ok = spare->pixels &&
                    read_bytes(url, spare->pixels, PHOTO_BYTES, received) && received == PHOTO_BYTES;
                if (lvgl_lock(1000)) {
                    if (ok && !photo_pairing_locked()) {
                        spare->version = version;
                        cache_wall_thumb(*spare);
                        if (purpose == Download::wall && wall_open_requested && version == wall_photo_version) {
                            wall_open_requested = false;
                            if (bibi_photo_auto_ready()) show_photo(spare);
                        }
                        if (album_count && album[album_count - 1] == version) latest_photo = spare;
                        if ((purpose == Download::event || purpose == Download::incoming) &&
                            bibi_photo_auto_ready()) {
                            show_photo(spare, true);
                            to_deliver = version;
                            if (purpose == Download::event) seen = summary.event;
                            speaker_play(Cue::photo);
                            haptics_pulse();
                        } else if (purpose == Download::manual && photo_sync_is_open() &&
                                   !photo_folding && requested_photo == version) {
                            requested_photo = 0;
                            show_photo(spare);
                            if (!to_deliver) to_deliver = version;
                        }
                    } else if (purpose == Download::manual && requested_photo == version) {
                        requested_photo = 0;
                    }
                    lvgl_unlock();
                }
                if (!ok) vTaskDelay(pdMS_TO_TICKS(1000));
            }
        } else {
            album_connection = ServerStatus::waiting;
        }
        vTaskDelay(pdMS_TO_TICKS(bibi_ui_resting() ? 200 : 100));
    }
}

void photo_sync_ui_init(void) {
    lv_obj_t *screen = lv_screen_active();
    sync_badge = lv_label_create(screen);
    lv_label_set_text(sync_badge, bibi_wifi_has_profiles() ? "Подключаемся…" : "PWR — настроить Wi-Fi");
    lv_obj_set_style_text_font(sync_badge, &bibi_font_16, 0);
    lv_obj_set_style_text_color(sync_badge, lv_color_hex(0x9C8E85), 0);
    lv_obj_align(sync_badge, LV_ALIGN_BOTTOM_MID, 0, -22);
    lv_timer_create([](lv_timer_t *) {
        const auto state = album_connection.load();
        const char *status = !bibi_wifi_ready() ? "Подключаемся к Wi-Fi…" :
                             state == ServerStatus::ready ? "" :
                             state == ServerStatus::retrying ? "Сервер молчит. Повторяем…" :
                             "Подключаемся к серверу…";
        if (std::strcmp(lv_label_get_text(sync_badge), status) != 0)
            lv_label_set_text(sync_badge, status);
    }, 500, nullptr);

    photo_panel = lv_obj_create(screen);
    lv_obj_remove_style_all(photo_panel);
    lv_obj_set_size(photo_panel, 466, 466);
    lv_obj_center(photo_panel);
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
    lv_obj_add_event_cb(photo_panel, photo_touch_event, LV_EVENT_ALL, nullptr);
    photo_image = lv_obj_create(photo_panel);
    lv_obj_remove_style_all(photo_image);
    lv_obj_set_size(photo_image, photo_full_side, photo_full_side);
    lv_obj_set_clickable(photo_image, false);
    lv_obj_set_scrollable(photo_image, false);
    lv_obj_center(photo_image);
    lv_obj_add_event_cb(photo_image, photo_cover, LV_EVENT_COVER_CHECK, nullptr);
    lv_obj_add_event_cb(photo_image, draw_photo, LV_EVENT_DRAW_MAIN, nullptr);
    lv_obj_set_hidden(photo_panel, true);
    photo_transition_timer = lv_timer_create(photo_transition_tick, 16, nullptr);
    if (photo_transition_timer) lv_timer_pause(photo_transition_timer);
    photo_dismiss_timer = lv_timer_create([](lv_timer_t *) {
        if (photo_sync_is_open()) animate_photo(true);
        else cancel_photo_dismiss();
    }, 10000, nullptr);
    if (photo_dismiss_timer) lv_timer_pause(photo_dismiss_timer);
    photo_reactions_init(photo_panel, submit_reaction, start_photo_dismiss);
}

void photo_sync_init(void) {
    nvs_handle_t storage;
    uint8_t confirmed = 0;
    if (nvs_open("bibi_pairing", NVS_READONLY, &storage) == ESP_OK) {
        nvs_get_u8(storage, "confirmed", &confirmed);
        size_t length = sizeof(reset_token);
        reset_pending.store(nvs_get_str(storage, "reset_token", reset_token, &length) == ESP_OK &&
                            length == sizeof(reset_token));
        nvs_close(storage);
    }
    pairing_locked.store(confirmed != 1 || photo_pairing_reset_pending());
    ESP_LOGI("BIBI_PAIR", "%s", photo_pairing_reset_pending() ? "Resuming ownership reset" :
             photo_pairing_locked() ? "Waiting for web activation" : "Activated");
    bibi_identity_init();
    bibi_ota_init();
    bibi_wifi_init();
    ble_init();
    reactions = xQueueCreate(2, sizeof(ReactionJob));
    // Network work (TLS, photo downloads, OTA) runs next to Wi-Fi on core 0; the
    // screen is drawn on core 1 (see LVGL_TASK_CORE).
    xTaskCreatePinnedToCore(sync_task, "bibi_photo_sync", 8192, nullptr, 4, nullptr, 0);
}
