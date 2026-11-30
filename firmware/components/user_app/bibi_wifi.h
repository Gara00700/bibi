#pragma once

#include <cstddef>

enum class BibiWifiSetup {
    starting, waiting, connecting, connected, bad_network, save_failed
};

void bibi_wifi_init();
bool bibi_wifi_ready();
void bibi_wifi_try_next();
bool bibi_wifi_has_profiles();
bool bibi_wifi_save(const char *ssid, const char *password, int slot = -1);
enum class BibiWifiSubmit { queued, busy, choose_slot, invalid };
// Hands a network to the open setup screen. It is tested first and saved only
// after BIBI gets an address. slot -1 picks the slot automatically; when both
// slots hold other networks, replace_backup overwrites the backup network
// instead of returning choose_slot.
BibiWifiSubmit bibi_wifi_submit(const char *ssid, const char *password, int slot, bool replace_backup);
// "<state>:<network>" for the open setup screen, e.g. "connected:Home".
void bibi_wifi_setup_status(char *out, size_t capacity);
void bibi_wifi_status(char *out, size_t capacity);
void bibi_wifi_begin_setup(char (&password)[9]);
void bibi_wifi_end_setup();
BibiWifiSetup bibi_wifi_setup_state();
bool bibi_wifi_setup_phone_joined();
bool bibi_wifi_setup_active();
