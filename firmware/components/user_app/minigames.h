#pragma once
// More games with the pet, each on its own screen:
//   train   — "Дрессировка": tap when the shrinking ring meets the circle
//   bubbles — "Пузыри": pop the rising bubbles, 20 seconds
//   jump    — "Прыжки": the pet runs, tap to jump over the logs
//   hide    — "Прятки": guess where the pet hid, five rounds
//   memory  — "Память": repeat the colours and sounds, one more each round
// LVGL only, so the desktop preview can play them too.

#include "lvgl.h"
#include "pet.h"

enum class MiniGame : uint8_t { train, bubbles, jump, hide, memory };

using minigame_done_cb = void (*)(MiniGame game, int score, bool won);
enum class GameSound : uint8_t { pop, jump, point, miss, crash, found, tick, pad0, pad1, pad2, pad3 };
using minigame_sound_cb = void (*)(GameSound sound);

void minigames_init(lv_obj_t *screen);
// subtitle: e.g. the trick being taught.
void minigame_start(MiniGame game, const PetLook &look, const char *subtitle, minigame_done_cb done,
                    minigame_sound_cb sound);
bool minigame_running();
// Ends the game early without a result.
void minigame_stop();
