#pragma once
// Over-the-air updates. The server publishes one firmware build; BIBI checks
// it after start-up and then every few hours, installs a newer build into the
// spare OTA slot and restarts. A new build has to reach the server within a
// few minutes of being on Wi-Fi, otherwise BIBI returns to the previous firmware.

// Call once at start-up, before networking.
void bibi_ota_init();
// Call after any successful request to the BIBI server.
void bibi_ota_server_reached();
// Call regularly from the network task. Blocks while an update downloads.
// An unconfirmed build that stays on Wi-Fi for 5 minutes without reaching
// the server rolls back to the previous firmware.
void bibi_ota_tick();

// Implemented by the UI. Both are called with the LVGL lock held.
// Returns true when nobody is looking at a photo, menu or setup screen.
bool bibi_update_may_start();
// percent 0..100 shows the update screen, a negative value hides it.
void bibi_update_progress(int percent);
