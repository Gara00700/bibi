#pragma once
// More games with the pet, each on its own screen:
//   train   — "Дрессировка": tap when the shrinking ring meets the circle
//   bubbles — "Пузыри": pop the rising bubbles, 20 seconds
//   jump    — "Прыжки": the pet runs, tap to jump over the logs
//   hide    — "Прятки": the pet hides under one of three things, they swap
//             places, then guess where it is; five rounds
//   memory  — "Память": repeat the colours, one more each round
//   fishing — "Рыбалка": tilt the keychain to steer the hook to the fish
//   maze    — "Лабиринт": tilt to roll the ball to the bone, three mazes
//   snake   — "Змейка": tilt (or tap a side) to steer, eat the treats
// LVGL only, so the desktop preview can play them too. The keychain has no
// speaker: every game shows what happened on screen.

#include "lvgl.h"
#include "pet.h"

enum class MiniGame : uint8_t { train, bubbles, jump, hide, memory, fishing, maze, snake };
constexpr int minigame_count = 8;

using minigame_done_cb = void (*)(MiniGame game, int score, bool won);

void minigames_init(lv_obj_t *screen);
// subtitle: e.g. the trick being taught.
void minigame_start(MiniGame game, const PetLook &look, const char *subtitle, minigame_done_cb done);
bool minigame_running();
// The games played by tilting read this: -100..100 each way, x to the right
// and y down the screen.
void minigame_tilt(int x, int y);
bool minigame_uses_tilt();
// Ends the game early without a result.
void minigame_stop();
const char *minigame_name(MiniGame game);
