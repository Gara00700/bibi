#pragma once

#include "lvgl.h"

void pixel_dog_init(lv_obj_t *screen);
void pixel_dog_set_visible(bool visible);
void pixel_dog_update(uint32_t now, bool sleepy, bool playful);
