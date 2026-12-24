#pragma once
// The update screen: the pet's face in a hard hat bobs in the middle, two
// gears turn beside it and little blocks of data drop into its head while the
// ring along the edge fills; at the end sparkles burst out. Everything is
// drawn with vectors, so it needs no image memory while the update downloads.

#include "lvgl.h"

void update_fx_init(lv_obj_t *panel);
// Starts the scene for the pet's species (genes::Species as int).
void update_fx_start(int species);
void update_fx_progress(int percent);
// Pauses the animation while the screen is dark.
void update_fx_active(bool active);
void update_fx_stop();
