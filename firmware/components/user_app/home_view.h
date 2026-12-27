#pragma once
// The flat on the keychain's screen: a 465 px canvas behind the clock and the
// battery ring, the speech bubble, the room name with three dots, taps and
// swipes, and the gift prologue. user_app.cpp decides when it is visible.

#include <cstdint>
#include "lvgl.h"

struct HomeHooks {
    // Local wall time in the couple's zone; false until the clock is known
    // (the flat then lives on an approximate time).
    bool (*local_time)(int64_t &seconds, int &ms) = nullptr;
    void (*heart)() = nullptr;              // double tap: «думаю о тебе» to the partner
    void (*prologue_done)(bool skipped) = nullptr;
    bool (*needs_wifi)() = nullptr;          // a new keychain: end the prologue with the key
    void (*pillow_seen)() = nullptr;         // remember the «Вообще-то наш» tap
    bool pillow_said = false;
};

void home_view_init(lv_obj_t *screen, const HomeHooks &hooks);

// Draw the flat (true while nothing covers it and the screen is on).
void home_view_set_visible(bool visible);
bool home_view_visible();

// Touches on the home screen. Returns true when the flat used the event.
bool home_view_touch(lv_event_t *event);

// The screen woke up: jump to where the interesting thing is.
void home_view_wake();

// Gift prologue.
bool home_view_prologue_active();          // the prologue or the waiting star is on screen
void home_view_show_star();                // a prepared gift: dark screen with a glowing star
bool home_view_star_waiting();
void home_view_start_prologue(bool preview, uint8_t resume_chapter);
void home_view_stop_preview();
void home_view_pwr();                      // a deliberate PWR press while the star waits
void home_view_service();                  // USB console requests; call from a timer

// «Мы дома!» after the first pairing; calls done when over (under 2 s).
void home_view_welcome_home(void (*done)());

// Paints Sofa (0) or Igor (1) standing, three times larger, on black into a
// w x h RGB565 buffer (90 x 120 fits a hero). For the heart screen.
void home_view_paint_hero(uint16_t *dst, int w, int h, int who, bool happy);

int home_view_plan_text(char *out, int capacity);
int home_view_perf_text(char *out, int capacity);
