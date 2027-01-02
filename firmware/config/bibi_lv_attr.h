// LVGL attributes for BIBI (CONFIG_LV_ATTRIBUTE_CUSTOM_INCLUDE).
// The first LVGL pool (64 KB) is a static array. Internal RAM is scarce, so it
// lives in PSRAM like the other four pools from Lvgl_PortInit().
#pragma once
#include "esp_attr.h"
#define LV_ATTRIBUTE_LARGE_RAM_ARRAY EXT_RAM_BSS_ATTR
