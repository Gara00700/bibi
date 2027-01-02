#pragma once
// The couple's side of the server connection (vps-api/pets.py keeps the old
// addresses): events from the partner (hand, taps, mood, «скучаю», a hero's
// command), the heart screen, drawings, moods and the day's «Рядом» keys.
//
// The photo sync task drives it after every album poll. The application talks
// to it with the LVGL lock held and gets answers through the bibi_* callbacks,
// also with the LVGL lock held.

#include <cstddef>
#include <cstdint>

// The PET line of the album: only the notification part is used now.
struct CoupleStatus {
    uint32_t event;   // a notification for this keychain, 0 none
    char kind[12];    // hand, tap, mood, wave, cmd, ...
    uint32_t arg;
};

// The shop (vps-api/home_shop.py): shop reads the wallet; buy carries item | op << 8 (op: 1..2^24-1,
// the same op is never spent twice); wear and wear_off carry the item. Each is followed by bibi_shop_state.
enum class CoupleRequest : uint8_t { none, wave, mood, meet, command, invite, reply, box_leave, box_open,
                                     shop, buy, wear, wear_off };

// --- for the application, with the LVGL lock held
// One request at a time; false while another one waits.
bool couple_link_request(CoupleRequest request, uint32_t arg);
void couple_link_seen(uint32_t event);

// The heart screen: while it is open a task of its own tells the server about
// every 0.4–1.5 s whether a finger is on the heart and sends the taps with
// their rhythm; it hands back whether the partner holds (bibi_hand_partner)
// and the partner's taps (bibi_hand_taps).
void couple_link_hand_start();
void couple_link_hand_set(bool holding);
void couple_link_hand_tap();
void couple_link_hand_stop();

// A drawing for the partner's keychain (copied); sent with the next poll,
// then bibi_drawing_sent() tells how it went. False while one is waiting.
bool couple_link_send_drawing(const uint8_t *data, size_t size);

// --- for the photo sync task, without the lock
bool couple_link_parse(const char *line, CoupleStatus &status);
void couple_link_run(const CoupleStatus &status);

// --- implemented by the application, called with the LVGL lock held
void bibi_couple_event(const CoupleStatus &status);
// reply: the server's line, or nullptr when it could not be reached.
void bibi_couple_reply(CoupleRequest request, const char *reply);
void bibi_hand_partner(bool holding);
// The partner's taps: gaps in ms before each tap (the first is 0).
void bibi_hand_taps(const uint16_t *gaps, int count);
void bibi_drawing_sent(bool ok);
// The day's lines for the heroes arrived (reset first, then one call a line).
void bibi_hero_lines_reset();
void bibi_hero_line(int command, int hero, const char *line);
// The shared wallet after a shop request: WALLET/OWN/WORN lines, or nullptr offline.
void bibi_shop_state(const char *state);
namespace home { struct ShopStyle; }
void bibi_shop_style(const home::ShopStyle &style, bool completed);
