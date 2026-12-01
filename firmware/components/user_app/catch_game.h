#pragma once
// "Ловля": bones fall from the top, the bowl at the bottom follows the tilt of
// the keychain. Twenty seconds; catching most of the bones wins.
// LVGL only, so the desktop preview can play it too.

#include "lvgl.h"

using catch_game_done_cb = void (*)(int caught, int dropped);
using catch_game_catch_cb = void (*)();

void catch_game_init(lv_obj_t *screen);
void catch_game_start(catch_game_done_cb done, catch_game_catch_cb caught);
// Tilt to the side, -100 (left) .. 100 (right).
void catch_game_tilt(int x);
bool catch_game_running();
// Ends the game early without a result.
void catch_game_stop();
