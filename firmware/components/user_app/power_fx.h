#pragma once
// Battery moments on screen:
//   plugged in — a cable rises from the bottom edge and energy runs up it into
//                a battery that fills up, with a glow and a bolt
//   unplugged  — the cable drops away
//   full       — the battery shines with sparkles
//   low        — an empty red battery blinks and a plug outline asks for the cable
// While charging, a spark runs along the battery arc of the home screen; with
// little charge left its end blinks red. LVGL only.

#include "lvgl.h"

void power_fx_init(lv_obj_t *screen);
void power_fx_plugged(int percent);
void power_fx_unplugged(int percent);
void power_fx_full();
void power_fx_low(int percent);
bool power_fx_showing();
void power_fx_hide();
// The home screen's battery arc: charging, the charge in percent (-1 unknown).
void power_fx_home(bool charging, int percent, bool visible);
