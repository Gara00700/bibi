#pragma once

#include "bibi_server.h"

void photo_sync_init(void);
void photo_sync_ui_init(void);
bool photo_sync_is_open(void);
void photo_sync_toggle(void);
bool photo_pairing_locked(void);
bool photo_pairing_reset_pending(void);
bool photo_pairing_request_reset(void);

// Called on the LVGL thread or with the LVGL lock held.
void bibi_photo_visibility_changed(bool open);
bool bibi_pairing_code_changed(const char *code);
bool bibi_pairing_confirmed(void);
void bibi_couple_status(unsigned surprises, int days);
bool bibi_couple_notify(const char *kind);
bool bibi_photo_auto_ready();
// Thread-safe: true while the screen sleeps and nothing is open.
bool bibi_ui_resting();

