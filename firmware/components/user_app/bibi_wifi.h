#pragma once

#include <cstddef>
#include <cstdint>

enum class BibiWifiSetup {
    starting, waiting, connecting, connected, bad_network, save_failed
};

// Two saved networks with roles: the phone's hotspot comes first whenever it is
// around, the home Wi-Fi otherwise. A role nobody chose is guessed from the
// access point: phones send a random ("locally administered") address and
// usually a name like iPhone or Galaxy.
enum class WifiKind : uint8_t { automatic, hotspot, home };

void bibi_wifi_init();
bool bibi_wifi_ready();
void bibi_wifi_try_next();
bool bibi_wifi_has_profiles();
bool bibi_wifi_save(const char *ssid, const char *password, int slot = -1, WifiKind kind = WifiKind::automatic);
enum class BibiWifiSubmit { queued, busy, choose_slot, invalid };
// Hands a network to the open setup screen. It is tested first and saved only
// after BIBI gets an address. A network with the same name or a free slot is
// used first; when both slots hold other networks, the one with the given role
// is replaced. Without a role it returns choose_slot, or with replace_backup
// overwrites the home network (the second slot when no role is known).
BibiWifiSubmit bibi_wifi_submit(const char *ssid, const char *password, WifiKind kind, bool replace_backup);
// For the settings: "Телефон: <name>", "Дом: <name>", "Ищем сеть…" or "Не настроен".
void bibi_wifi_describe(char *out, size_t capacity);
// "<state>:<network>" for the open setup screen, e.g. "connected:Home".
void bibi_wifi_setup_status(char *out, size_t capacity);
void bibi_wifi_status(char *out, size_t capacity);
void bibi_wifi_begin_setup(char (&password)[9]);
void bibi_wifi_end_setup();
BibiWifiSetup bibi_wifi_setup_state();
bool bibi_wifi_setup_phone_joined();
bool bibi_wifi_setup_active();
