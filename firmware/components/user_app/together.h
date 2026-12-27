#pragma once
// "Вместе": things for the couple, opened by swiping down on the home screen.
//   «Сердце»     — tap the heart: the partner's keychain beats with every tap,
//                  in the same rhythm; hold it: while both of you hold, the
//                  keychains vibrate like a heartbeat
//   «Рисунок»    — draw with a finger; the drawing goes to the partner's
//                  keychain as a photo
//   «Настроение» — how you feel; the partner's keychain shows it
//   «Скучаю»     — «думаю о тебе» to the partner
// LVGL only; the app sends things to the server through the hooks.

#include <cstddef>
#include <cstdint>
#include "lvgl.h"

struct TogetherHooks {
    void (*hand)(bool holding);                          // the finger went down or up on the heart
    void (*tap)();                                       // a short tap on the heart
    void (*send_drawing)(const uint8_t *data, size_t size);
    void (*mood)(int mood);                              // 1..mood_count
    void (*wave)();
    void (*open_hand)();                                 // «Рука» in the menu: call together_open_hand()
    void (*touched)();                                   // any touch, to keep the screen awake
};

constexpr int mood_count = 8;
// "Радуюсь", "Люблю", ...: first person, the same for anyone.
const char *mood_word(int mood);

// Drawings travel as: 'B' 'D' 1, then strokes: colour index (u8), point count
// (u16 LE), points (x, y as u16 LE), on the 466 x 466 screen.
constexpr int drawing_colors = 6;
uint32_t drawing_color(int index);

void together_init(lv_obj_t *screen, const TogetherHooks &hooks);
void together_open();
void together_open_draw();
void together_open_mood();
void together_open_hand();
bool together_open_now();
bool together_holding();   // a finger is on the heart now
void together_close();
// The hand screen: whether the partner holds too.
void together_hand_partner(bool holding);
// One beat of the heart: the partner tapped.
void together_heart_beat();
// A line in the open screen, e.g. "Летит к половинке!".
void together_say(const char *text);
