#pragma once

void photo_sync_init(void);
void photo_sync_ui_init(void);
bool photo_sync_is_open(void);
void photo_sync_toggle(void);

// Called on the LVGL thread or with the LVGL lock held.
void bibi_photo_visibility_changed(bool open);

