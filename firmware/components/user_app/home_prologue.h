#pragma once
// «Ты там?» — the one-time gift prologue. A pure renderer of a timeline in
// milliseconds; the controller in home_view.cpp owns the clock, taps, the
// pause at the light switch and the saved chapter.

#include <cstdint>
#include "home_gfx.h"

namespace home {

namespace prologue {

// Timeline marks, milliseconds.
constexpr uint32_t t_peek = 400;
constexpr uint32_t t_jump = 1500;
constexpr uint32_t t_knock = 2100;
constexpr uint32_t t_hello = 4000;
constexpr uint32_t t_fade = 7000;
constexpr uint32_t t_room = 7400;
constexpr uint32_t t_igor = 10000;
constexpr uint32_t t_sofa = 13000;
constexpr uint32_t t_switch = 16000;   // waits here for a tap, up to 4 s
constexpr uint32_t t_reach = 20000;    // nobody tapped: Sofa reaches the switch
constexpr uint32_t t_light = 21000;
constexpr uint32_t t_note = 22200;
constexpr uint32_t t_end = 25200;
constexpr uint32_t t_key = 25200;      // optional: the Wi-Fi key
constexpr uint32_t t_key_end = 27900;

// Chapters saved to flash when they begin; a restart resumes there.
enum Chapter : uint8_t { greeting = 1, room = 2, light = 3, note = 4 };
uint32_t chapter_start(Chapter c);
Chapter chapter_at(uint32_t t);

// Beats a tap can skip to (the start of the next scene).
uint32_t next_beat(uint32_t t);

}  // namespace prologue

struct PrologueView {
    Light light;
    int bubble_who = -1;      // 0 Sofa, 1 Igor
    int bubble_x = 0, bubble_y = 0;  // world pixels: the speaker's head top
    const char *text = nullptr;
    uint32_t text_age = 0;    // ms since the line started
    bool waiting_switch = false;
    int switch_x = 0, switch_y = 0;
    bool note = false;        // the note card is open: draw its text
    int note_x = 0, note_y = 0, note_w = 0, note_h = 0;
    bool closeup = false;
};

// auto_reach: nobody tapped the switch, Sofa reached it herself.
// with_key: the Wi-Fi key scene follows the note (a new keychain).
void prologue_render(Frame &f, uint32_t t, bool auto_reach, bool with_key, uint32_t wall_ms, PrologueView &out);

}  // namespace home
