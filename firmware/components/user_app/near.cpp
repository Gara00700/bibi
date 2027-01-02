#include "near.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <ctime>

#include "bibi_wifi.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "host/ble_hs.h"
#include "nimble/nimble_npl.h"
#include "nimble/nimble_port.h"
#include "photo_sync.h"

namespace {

constexpr const char *TAG = "BIBI_NEAR";
constexpr int64_t second = 1000000;
constexpr int64_t tokens_every = 3600 * second;  // and right after Moscow midnight
constexpr int64_t tokens_retry = 600 * second;
constexpr int64_t scan_every_awake = 20 * second;
constexpr int64_t scan_every_resting = 60 * second;
constexpr int64_t gone_after = 4 * 60 * second;  // four missed scans while resting
constexpr int32_t scan_ms = 1200;               // covers at least one advertisement
constexpr uint16_t adv_interval = 1600;         // 0.625 ms units: once a second
constexpr int8_t min_rssi = -88;                // roughly the same room or a few steps away
constexpr uint8_t marker[] = {0xFF, 0xFF, 'B', 'B'};  // test company id, then "BB"

portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
uint8_t mine[6], partner[6];  // under lock
bool have_tokens;             // under lock
uint32_t generation;          // under lock; changes with the tokens

// Sync task.
int64_t tokens_at;
bool tokens_answered;
long tokens_day = -1;

std::atomic_bool enabled{true};
std::atomic<int64_t> heard_at{0};

// NimBLE host task.
ble_npl_callout tick;
bool started, advertising, scanning;
uint32_t advertised = UINT32_MAX;
int64_t next_scan;

long moscow_day() {
    const time_t now = std::time(nullptr);
    if (now < 1700000000) return -1;  // no time from the network yet
    return static_cast<long>((now + 3 * 3600) / 86400);
}

bool parse_hex(const char *text, uint8_t out[6]) {
    for (int i = 0; i < 6; ++i) {
        unsigned value;
        if (std::sscanf(text + i * 2, "%2x", &value) != 1) return false;
        out[i] = static_cast<uint8_t>(value);
    }
    return true;
}

bool is_partner(const uint8_t *data, uint8_t length) {
    uint8_t wanted[6];
    bool have;
    portENTER_CRITICAL(&lock);
    have = have_tokens;
    std::memcpy(wanted, partner, sizeof(wanted));
    portEXIT_CRITICAL(&lock);
    if (!have) return false;
    for (uint8_t at = 0; at + 1 < length;) {
        const uint8_t size = data[at];
        if (!size || at + 1 + size > length) return false;
        if (data[at + 1] == 0xFF && size == 1 + sizeof(marker) + 6 &&
            std::memcmp(data + at + 2, marker, sizeof(marker)) == 0 &&
            std::memcmp(data + at + 2 + sizeof(marker), wanted, 6) == 0)
            return true;
        at += 1 + size;
    }
    return false;
}

int gap_event(ble_gap_event *event, void *) {
    switch (event->type) {
        case BLE_GAP_EVENT_DISC:
            if (event->disc.rssi >= min_rssi && is_partner(event->disc.data, event->disc.length_data))
                heard_at = esp_timer_get_time();
            break;
        case BLE_GAP_EVENT_DISC_COMPLETE: scanning = false; break;
        case BLE_GAP_EVENT_ADV_COMPLETE: advertising = false; break;
        default: break;
    }
    return 0;
}

void stop() {
    if (scanning) ble_gap_disc_cancel();
    if (advertising) ble_gap_adv_stop();
    scanning = advertising = false;
}

void advertise(const uint8_t token[6], uint32_t token_generation) {
    if (advertised != token_generation) {
        // A new day: a new address too, so yesterday's cannot be followed.
        ble_addr_t address;
        if (ble_hs_id_gen_rnd(1, &address) != 0 || ble_hs_id_set_rnd(address.val) != 0) return;
    }
    uint8_t data[2 + sizeof(marker) + 6] = {1 + sizeof(marker) + 6, 0xFF};
    std::memcpy(data + 2, marker, sizeof(marker));
    std::memcpy(data + 2 + sizeof(marker), token, 6);
    if (ble_gap_adv_set_data(data, sizeof(data)) != 0) return;
    ble_gap_adv_params params = {};
    params.conn_mode = BLE_GAP_CONN_MODE_NON;
    params.disc_mode = BLE_GAP_DISC_MODE_NON;
    params.itvl_min = adv_interval;
    params.itvl_max = adv_interval + 160;
    const int rc = ble_gap_adv_start(BLE_OWN_ADDR_RANDOM, nullptr, BLE_HS_FOREVER, &params, gap_event, nullptr);
    if (rc != 0) {
        ESP_LOGW(TAG, "Advertising failed: %d", rc);
        return;
    }
    advertising = true;
    advertised = token_generation;
}

void scan(int64_t now) {
    ble_gap_disc_params params = {};
    params.passive = 1;
    params.filter_duplicates = 1;
    params.itvl = 80;  // 50 ms, listening all of it
    params.window = 80;
    if (ble_gap_disc(BLE_OWN_ADDR_RANDOM, scan_ms, &params, gap_event, nullptr) == 0) scanning = true;
    next_scan = now + (bibi_ui_resting() ? scan_every_resting : scan_every_awake);
}

void on_tick(ble_npl_event *) {
    uint8_t token[6];
    uint32_t token_generation;
    bool have;
    portENTER_CRITICAL(&lock);
    have = have_tokens;
    token_generation = generation;
    std::memcpy(token, mine, sizeof(token));
    portEXIT_CRITICAL(&lock);
    if (advertising && !ble_gap_adv_active()) advertising = false;
    if (scanning && !ble_gap_disc_active()) scanning = false;

    const int64_t now = esp_timer_get_time();
    if (!have || !enabled || bibi_wifi_setup_active()) {
        stop();
    } else {
        if (advertising && advertised != token_generation) {
            ble_gap_adv_stop();
            advertising = false;
        }
        // The address can change only while the radio is idle.
        if (!advertising && !ble_gap_adv_active() && !(scanning && advertised != token_generation))
            advertise(token, token_generation);
        if (!scanning && advertising && now >= next_scan) scan(now);
    }
    ble_npl_callout_reset(&tick, ble_npl_time_ms_to_ticks32(1000));
}

}  // namespace

bool near_tokens_due() {
    if (!enabled) return false;
    const long day = moscow_day();
    if (day >= 0 && day != tokens_day && tokens_answered) return true;  // new tokens after midnight
    return !tokens_at || esp_timer_get_time() - tokens_at >= (tokens_answered ? tokens_every : tokens_retry);
}

void near_set_tokens(const char *reply) {
    tokens_at = esp_timer_get_time();
    tokens_answered = reply != nullptr;
    if (!reply) return;  // keep the day's tokens while the network is away
    tokens_day = moscow_day();
    char a[13] = "", b[13] = "";
    uint8_t own[6], theirs[6];
    const bool ok = std::sscanf(reply, "NEAR %12s %12s", a, b) == 2 && std::strlen(a) == 12 &&
                    std::strlen(b) == 12 && parse_hex(a, own) && parse_hex(b, theirs);
    portENTER_CRITICAL(&lock);
    if (ok && (!have_tokens || std::memcmp(own, mine, 6) || std::memcmp(theirs, partner, 6))) {
        std::memcpy(mine, own, 6);
        std::memcpy(partner, theirs, 6);
        ++generation;
    }
    have_tokens = ok;
    portEXIT_CRITICAL(&lock);
}

void near_ble_start() {
    if (started) return;
    started = true;
    ble_npl_callout_init(&tick, nimble_port_get_dflt_eventq(), on_tick, nullptr);
    ble_npl_callout_reset(&tick, ble_npl_time_ms_to_ticks32(3000));
}

void near_enable(bool on) {
    enabled = on;
    if (!on) heard_at = 0;
}

bool near_enabled() { return enabled; }

bool near_partner_here() {
    const int64_t at = heard_at;
    return enabled && at && esp_timer_get_time() - at < gone_after;
}
