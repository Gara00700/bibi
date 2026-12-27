#pragma once
// Small icons drawn with LVGL primitives: the «Вместе» menu, the heart pad and
// the update screen.

#include <cstdint>
#include "lvgl.h"

namespace icons {

enum class Icon : uint8_t { heart, house, hand, pencil, mood };

constexpr uint32_t health_color = 0xFF6F86;

// size is the side of the square the icon fills; behind is the colour under it.
void draw(lv_layer_t *layer, Icon icon, float cx, float cy, float size, uint32_t behind,
          lv_opa_t opa = LV_OPA_COVER);

}  // namespace icons
