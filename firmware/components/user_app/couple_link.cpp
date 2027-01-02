#include "couple_link.h"
#include "home_shop.h"

#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "lvgl.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl_port_bsp.h"
#include "near.h"
#include "photo_sync.h"

namespace {

constexpr const char *TAG = "COUPLE";

// Shared between the LVGL task and the sync task, only with the LVGL lock.
CoupleRequest request = CoupleRequest::none;
uint32_t request_arg;
uint32_t seen_event;

// Sync task only.
char reply[160];
char shop_page[256];
EXT_RAM_BSS_ATTR char lines_page[4096];  // PSRAM: read once in hours
TickType_t lines_at;
bool lines_once;

// GET pet/lines four times a day: fresh lines for the commands, also offline.
void fetch_lines() {
    if (lines_once && xTaskGetTickCount() - lines_at < pdMS_TO_TICKS(6 * 3600 * 1000)) return;
    size_t received = 0;
    if (!bibi_device_call("pet/lines", false, lines_page, sizeof(lines_page) - 1, received)) return;
    lines_page[received] = 0;
    lines_once = true;
    lines_at = xTaskGetTickCount();
    if (std::strncmp(lines_page, "LINE ", 5) != 0) return;
    if (!lvgl_lock(1000)) return;
    bibi_hero_lines_reset();
    for (char *line = lines_page; *line;) {
        char *end = std::strchr(line, '\n');
        if (end) *end = 0;
        int command = -1, hero = -1;
        char hex[160] = "";
        if (std::sscanf(line, "LINE %d %d %159s", &command, &hero, hex) == 3) {
            char text[80];
            size_t n = 0;
            bool ok = true;
            for (const char *c = hex; c[0] && c[1] && n + 1 < sizeof(text); c += 2) {
                auto v = [](char d) { return d >= '0' && d <= '9' ? d - '0' : d >= 'a' && d <= 'f' ? d - 'a' + 10 : -1; };
                if (v(c[0]) < 0 || v(c[1]) < 0) {
                    ok = false;
                    break;
                }
                text[n++] = static_cast<char>(v(c[0]) << 4 | v(c[1]));
            }
            text[n] = 0;
            if (ok) bibi_hero_line(command, hero, text);
        }
        if (!end) break;
        line = end + 1;
    }
    lvgl_unlock();
}

bool call(const char *path, bool post, char *out, size_t capacity) {
    size_t received = 0;
    if (!bibi_device_call(path, post, out, capacity, received)) return false;
    out[received] = '\0';
    return true;
}

// The drawing waiting for the sync task.
uint8_t *drawing;
size_t drawing_size;
bool drawing_waiting;   // with the LVGL lock

void upload_drawing() {
    bool waiting = false;
    if (lvgl_lock(1000)) {
        waiting = drawing_waiting;
        lvgl_unlock();
    }
    if (!waiting) return;
    char answer[32];
    size_t received = 0;
    const bool ok = bibi_device_send("pet/drawing", drawing, drawing_size, answer, sizeof(answer), received) &&
                    std::strncmp(answer, "OK", 2) == 0;
    if (lvgl_lock(1000)) {
        drawing_waiting = false;
        std::free(drawing);
        drawing = nullptr;
        bibi_drawing_sent(ok);
        lvgl_unlock();
    }
}

}  // namespace

bool couple_link_request(CoupleRequest kind, uint32_t arg) {
    if (request != CoupleRequest::none || kind == CoupleRequest::none) return false;
    request = kind;
    request_arg = arg;
    return true;
}

void couple_link_seen(uint32_t event) {
    if (event > seen_event) seen_event = event;
}

bool couple_link_parse(const char *line, CoupleStatus &status) {
    // PET love partner_phase partner_stage partner_form genes family actions event kind arg
    CoupleStatus parsed = {};
    int a, b, c, d;
    unsigned long genes, family, actions, event, arg;
    int used = 0;
    if (std::sscanf(line, "PET %d %d %d %d %lu %lu %lu %lu %11s %lu%n", &a, &b, &c, &d, &genes, &family, &actions,
                    &event, parsed.kind, &arg, &used) != 10 || (line[used] && line[used] != '\n'))
        return false;
    if (event > UINT32_MAX || arg > UINT32_MAX) return false;
    parsed.event = static_cast<uint32_t>(event);
    parsed.arg = static_cast<uint32_t>(arg);
    status = parsed;
    return true;
}

void couple_link_run(const CoupleStatus &status) {
    CoupleRequest ask = CoupleRequest::none;
    uint32_t ask_arg = 0, ack = 0;
    if (!lvgl_lock(1000)) return;
    bibi_couple_event(status);
    ask = request;
    ask_arg = request_arg;
    ack = seen_event;
    lvgl_unlock();

    char path[64];
    upload_drawing();
    fetch_lines();
    if (near_tokens_due()) near_set_tokens(call("pet/near", false, reply, sizeof(reply)) ? reply : nullptr);
    if (ack) {
        std::snprintf(path, sizeof(path), "pet/seen/%" PRIu32, ack);
        if (call(path, true, reply, sizeof(reply)) && lvgl_lock(1000)) {
            if (seen_event == ack) seen_event = 0;
            lvgl_unlock();
        }
    }
    if (ask != CoupleRequest::none) {
        switch (ask) {
            case CoupleRequest::wave: std::snprintf(path, sizeof(path), "pet/wave"); break;
            case CoupleRequest::mood: std::snprintf(path, sizeof(path), "pet/mood/%" PRIu32, ask_arg); break;
            case CoupleRequest::meet: std::snprintf(path, sizeof(path), "pet/near/meet"); break;
            case CoupleRequest::invite: std::snprintf(path, sizeof(path), "pet/invite/%" PRIu32, ask_arg); break;
            case CoupleRequest::reply: std::snprintf(path, sizeof(path), "pet/reply/%" PRIu32, ask_arg); break;
            case CoupleRequest::box_leave: std::snprintf(path, sizeof(path), "pet/box/leave"); break;
            case CoupleRequest::box_open: std::snprintf(path, sizeof(path), "pet/box/open"); break;
            case CoupleRequest::shop: break;
            case CoupleRequest::buy:
                std::snprintf(path, sizeof(path), "pet/buy/%" PRIu32 "/%" PRIu32, ask_arg & 0xFF, ask_arg >> 8);
                break;
            case CoupleRequest::wear: std::snprintf(path, sizeof(path), "pet/wear/%" PRIu32, ask_arg); break;
            case CoupleRequest::wear_off:
                std::snprintf(path, sizeof(path), "pet/wear/off/%u/%" PRIu32,
                              static_cast<unsigned>(home::shop_item(ask_arg).slot), ask_arg);
                break;
            default: std::snprintf(path, sizeof(path), "pet/cmd/%" PRIu32, ask_arg); break;
        }
        const bool shop = ask == CoupleRequest::shop || ask == CoupleRequest::buy || ask == CoupleRequest::wear ||
                          ask == CoupleRequest::wear_off;
        const bool ok = ask == CoupleRequest::shop || call(path, true, reply, sizeof(reply));
        if (!ok) ESP_LOGW(TAG, "%s: no answer", path);
        const bool state = shop && call("pet/home?wardrobe=2", false, shop_page, sizeof(shop_page) - 1);
        if (lvgl_lock(1000)) {
            request = CoupleRequest::none;
            if (ask != CoupleRequest::shop) bibi_couple_reply(ask, ok ? reply : nullptr);
            if (shop) bibi_shop_state(state ? shop_page : nullptr);
            lvgl_unlock();
        }
    }
}

// ------------------------------------------------- the heart screen

namespace {

enum class Hand : uint8_t { off, on, stopping };
Hand hand = Hand::off;           // with the LVGL lock
bool hand_holding;               // with the LVGL lock
TaskHandle_t hand_task_handle;   // with the LVGL lock
constexpr int tap_batch = 8;
uint16_t tap_gaps[tap_batch];    // with the LVGL lock
int tap_count;
uint32_t last_tap_ms;            // lv tick of the last tap
uint16_t tap_seq;                // this keychain's batch number
uint32_t partner_seq = UINT32_MAX;
TickType_t lively_until;         // poll faster while someone taps

void hand_task(void *) {
    char answer[96];
    for (;;) {
        Hand state = Hand::off;
        bool holding = false;
        uint16_t gaps[tap_batch];
        int taps = 0;
        uint16_t seq = 0;
        if (lvgl_lock(1000)) {
            state = hand;
            holding = hand_holding && hand == Hand::on;
            taps = tap_count;
            std::memcpy(gaps, tap_gaps, sizeof(gaps));
            tap_count = 0;
            if (taps) seq = ++tap_seq;
            lvgl_unlock();
        }
        if (state == Hand::off) break;
        char path[96];
        int n = std::snprintf(path, sizeof(path), "pet/hand/%d", holding ? 1 : 0);
        if (taps) {
            n += std::snprintf(path + n, sizeof(path) - n, "/%u", seq);
            for (int i = 0; i < taps && n < static_cast<int>(sizeof(path)) - 8; ++i)
                n += std::snprintf(path + n, sizeof(path) - n, "/%u", gaps[i]);
            lively_until = xTaskGetTickCount() + pdMS_TO_TICKS(15000);
        }
        const bool ok = call(path, true, answer, sizeof(answer));
        // HAND <theirs> [<seq> <gap> <gap> ...]
        int theirs = 0;
        int used = 0;
        const bool parsed = ok && std::sscanf(answer, "HAND %d%n", &theirs, &used) == 1;
        uint16_t their_gaps[tap_batch];
        int their_count = 0;
        unsigned long their_seq = 0;
        if (parsed) {
            const char *p = answer + used;
            int more = 0;
            if (std::sscanf(p, " %lu%n", &their_seq, &more) == 1) {
                p += more;
                unsigned long gap;
                while (their_count < tap_batch && std::sscanf(p, " %lu%n", &gap, &more) == 1) {
                    their_gaps[their_count++] = static_cast<uint16_t>(gap > 3000 ? 3000 : gap);
                    p += more;
                }
            }
        }
        if (lvgl_lock(1000)) {
            if (hand == Hand::on && parsed) {
                bibi_hand_partner(theirs != 0);
                if (their_count && their_seq != partner_seq) {
                    partner_seq = static_cast<uint32_t>(their_seq);
                    bibi_hand_taps(their_gaps, their_count);
                    lively_until = xTaskGetTickCount() + pdMS_TO_TICKS(15000);
                }
            }
            lvgl_unlock();
        }
        if (state == Hand::stopping) break;  // "0" was the last word
        const bool lively = static_cast<int32_t>(lively_until - xTaskGetTickCount()) > 0;
        vTaskDelay(pdMS_TO_TICKS(lively ? 400 : holding ? 600 : 1500));
    }
    if (lvgl_lock(1000)) {
        hand = Hand::off;
        hand_task_handle = nullptr;
        lvgl_unlock();
    }
    vTaskDeleteWithCaps(nullptr);
}

}  // namespace

void couple_link_hand_start() {
    hand_holding = false;
    tap_count = 0;
    if (hand_task_handle) {
        hand = Hand::on;
        return;
    }
    hand = Hand::on;
    if (xTaskCreatePinnedToCoreWithCaps(hand_task, "bibi_hand", 8192, nullptr, 4, &hand_task_handle, 0,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        hand = Hand::off;
        hand_task_handle = nullptr;
    }
}

void couple_link_hand_set(bool holding) { hand_holding = holding; }

void couple_link_hand_tap() {
    const uint32_t now = lv_tick_get();
    if (tap_count >= tap_batch) return;  // the next poll takes them
    const uint32_t gap = tap_count == 0 ? 0 : now - last_tap_ms;
    tap_gaps[tap_count++] = static_cast<uint16_t>(gap > 3000 ? 3000 : gap);
    last_tap_ms = now;
}

void couple_link_hand_stop() {
    hand_holding = false;
    if (hand == Hand::on) hand = Hand::stopping;
}

bool couple_link_send_drawing(const uint8_t *data, size_t size) {
    if (drawing_waiting || !size || size > 16384) return false;
    std::free(drawing);
    drawing = static_cast<uint8_t *>(std::malloc(size));
    if (!drawing) return false;
    std::memcpy(drawing, data, size);
    drawing_size = size;
    drawing_waiting = true;
    return true;
}
