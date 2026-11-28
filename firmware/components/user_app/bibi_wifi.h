#pragma once

#include <cstddef>

void bibi_wifi_init();
bool bibi_wifi_ready();
void bibi_wifi_try_next();
bool bibi_wifi_has_profiles();
bool bibi_wifi_save(const char *ssid, const char *password, int slot = -1);
void bibi_wifi_status(char *out, size_t capacity);
void bibi_wifi_begin_setup(char (&password)[9]);
void bibi_wifi_end_setup();
