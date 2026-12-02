#pragma once
// Keychain identity, server address and the HTTPS client shared by photo sync
// and over-the-air updates.
//
// Every keychain runs the same firmware. Its code (BIBI-XXXXXX) comes from the
// chip's MAC address, and it creates its own secret key on first use. The
// server learns that key when someone confirms the pairing code shown on the
// screen. BIBI_SERVER_ORIGIN can be overridden from the build environment.

#include <cstddef>
#include <cstdint>
#include "esp_http_client.h"

#ifndef BIBI_SERVER_ORIGIN
#define BIBI_SERVER_ORIGIN "https://bibi.89.108.79.42.nip.io"
#endif

// Raise by one for every firmware that is published for OTA. The server
// offers an update only when its published build is higher than this.
#define BIBI_FIRMWARE_BUILD 11

inline constexpr char BIBI_WEB_URL[] = BIBI_SERVER_ORIGIN "/";

// Let's Encrypt root certificates. Trusting the roots instead of one
// intermediate keeps BIBI online when Let's Encrypt rotates intermediates.
extern const char bibi_server_ca[];
extern const size_t bibi_server_ca_len;

// Reads the keychain code from the MAC address and the key from NVS.
void bibi_identity_init();
// "BIBI-" and six hex digits of the Wi-Fi MAC address.
const char *bibi_device_code();
// Creates and stores the device key if there is none yet. Call once the radio
// is running, so the hardware random generator has true entropy.
bool bibi_identity_ensure_key();
// Writes BIBI_SERVER_ORIGIN/api/devices/<code>/<suffix> into out.
void bibi_device_url(char *out, size_t capacity, const char *suffix);

// HTTPS client for a BIBI device endpoint with the device key attached.
esp_http_client_handle_t bibi_http_client(const char *url, int timeout_ms = 12000);
void bibi_add_device_headers(esp_http_client_handle_t client);
