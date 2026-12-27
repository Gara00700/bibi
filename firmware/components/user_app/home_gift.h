#pragma once
// The gift prologue's saved state and the service commands over USB.
//
// The state lives in its own NVS namespace ("bibi_home"), apart from Wi-Fi,
// keys, the wallet and the pet. It is written only when a chapter changes.
// A shared build never shows the personal prologue: only a keychain that was
// prepared over USB for its exact device code does.
//
// USB commands (115200 baud is not needed: USB Serial/JTAG, one line each):
//   bibi gift status
//   bibi gift preview          plays the prologue now; nothing is saved
//   bibi gift preview key      the same, ending with the Wi-Fi key scene
//   bibi gift stop             ends a preview
//   bibi gift arm BIBI-XXXXXX  prepares this keychain as the gift
//   bibi gift disarm BIBI-XXXXXX
//   bibi home plan             today's plan of the heroes
//   bibi perf                  frame and touch timings of the flat

#include <cstdint>

enum class GiftState : uint8_t {
    normal = 0,    // an ordinary keychain: no personal prologue
    armed = 1,     // prepared: waits for the recipient's own PWR press or a tap on the star
    greeting = 2,  // started; the number is also the chapter to resume
    room = 3,
    light = 4,
    note = 5,
    finished = 6,
    skipped = 7,
};

void gift_init();
GiftState gift_state();
const char *gift_state_name(GiftState state);
// Saves at once (before the next screen shows), only if it changed.
void gift_set_state(GiftState state);
bool gift_in_progress();  // greeting..note

// Requests from the USB console, taken once by the UI.
enum class GiftCommand : uint8_t { none, preview, preview_key, stop };
GiftCommand gift_take_command();

// Hooks for console output that only the UI knows.
void gift_set_reporters(int (*plan)(char *out, int capacity), int (*perf)(char *out, int capacity));
