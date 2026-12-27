#pragma once
// The flat on the keychain's screen: a 465 px canvas behind the clock and the
// battery ring, the speech bubble, the room name with three dots, taps and
// swipes, and the gift prologue. user_app.cpp decides when it is visible.

#include <cstdint>
#include "lvgl.h"

// Moments the keychain can be felt for: a sound and a rhythm of vibration.
enum class Feel : unsigned char { kiss, hug, laugh, tune, surprise, knock, light, sparkle, hello, heartbeat, tap };

struct HomeHooks {
    // Local wall time in the couple's zone; false until the clock is known
    // (the flat then lives on an approximate time).
    bool (*local_time)(int64_t &seconds, int &ms) = nullptr;
    void (*heart)() = nullptr;              // double tap: «думаю о тебе» to the partner
    void (*prologue_done)(bool skipped) = nullptr;
    bool (*needs_wifi)() = nullptr;          // a new keychain: end the prologue with the key
    void (*pillow_seen)() = nullptr;         // remember the «Вообще-то наш» tap
    bool pillow_said = false;
    int (*me)() = nullptr;                   // whose keychain: 0 Sofa, 1 Igor
    // A command given here (home_life.h: Command, hero 0/1): send it to the partner.
    void (*command)(int command, int hero) = nullptr;
    void (*feel)(Feel feel) = nullptr;       // a sound and vibration for a moment on screen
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

// Commands to the heroes. The server's line for the running command (UTF-8),
// and a command the partner gave: it plays now, or when the screen wakes
// within half an hour.
void home_view_command_line(const char *line);
void home_view_remote_command(int command, int hero);
bool home_view_commands_open();
void home_view_open_commands(int hero);   // the ring of commands (also for previews)
void home_view_give_command(int command, int hero);

int home_view_plan_text(char *out, int capacity);
int home_view_perf_text(char *out, int capacity);
