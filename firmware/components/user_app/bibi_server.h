#pragma once
// Device identity, server address and the HTTPS client shared by photo sync
// and over-the-air updates. BIBI_DEVICE_CODE and BIBI_SERVER_ORIGIN can be
// overridden from the build environment (see CMakeLists.txt); the defaults are
// the first BIBI keychain.

#include <cstddef>
#include <cstdint>
#include "esp_http_client.h"

#ifndef BIBI_DEVICE_CODE
#define BIBI_DEVICE_CODE "BIBI-7K2P9"
#endif
#ifndef BIBI_SERVER_ORIGIN
#define BIBI_SERVER_ORIGIN "https://bibi.89.108.79.42.nip.io"
#endif

// Raise by one for every firmware that is published for OTA. The server
// offers an update only when its published build is higher than this.
#define BIBI_FIRMWARE_BUILD 2

#define BIBI_DEVICE_API BIBI_SERVER_ORIGIN "/api/devices/" BIBI_DEVICE_CODE

inline constexpr char BIBI_WEB_URL[] = BIBI_SERVER_ORIGIN "/";

// Let's Encrypt root certificates. Trusting the roots instead of one
// intermediate keeps BIBI online when Let's Encrypt rotates intermediates.
extern const char bibi_server_ca[];
extern const size_t bibi_server_ca_len;

// HTTPS client for a BIBI device endpoint with the device key attached.
esp_http_client_handle_t bibi_http_client(const char *url, int timeout_ms = 12000);
void bibi_add_device_headers(esp_http_client_handle_t client);
