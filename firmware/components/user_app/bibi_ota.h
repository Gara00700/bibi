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

// Checks the server at the next network tick (Settings → «Обновление»).
void bibi_ota_check_now();

// Implemented by the UI. All are called with the LVGL lock held.
// Returns true when nobody is looking at a photo, menu or setup screen; asked:
// the keychain's holder tapped «Обновление», so the settings may be closed.
bool bibi_update_may_start(bool asked);
// After a check that was asked for: whether a newer build was found.
void bibi_update_checked(bool newer);
// percent 0..100 shows the update screen, a negative value hides it.
void bibi_update_progress(int percent);
