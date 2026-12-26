#pragma once
// "Ловля": bones fall from the top, the bowl at the bottom follows the tilt of
// the keychain. Twenty seconds; catching most of the bones wins.
// LVGL only, so the desktop preview can play it too.

#include "lvgl.h"

using catch_game_done_cb = void (*)(int caught, int dropped);
using catch_game_catch_cb = void (*)();

void catch_game_init(lv_obj_t *screen);
// seed 0: bones fall at random. Two keychains with the same seed see the same
// bones, for "Ловля" together.
void catch_game_start(catch_game_done_cb done, catch_game_catch_cb caught, uint32_t seed = 0);
// Waits for the partner's keychain before a game together; a tap plays alone.
using catch_game_tap_cb = void (*)();
void catch_game_wait(catch_game_tap_cb alone);
// The partner's bones during a game together; -1 hides them.
void catch_game_partner(int caught, bool done);
int catch_game_caught();
bool catch_game_waiting();
// Tilt to the side, -100 (left) .. 100 (right).
void catch_game_tilt(int x);
bool catch_game_running();
// Ends the game early without a result.
void catch_game_stop();
