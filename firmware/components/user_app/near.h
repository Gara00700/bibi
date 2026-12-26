#pragma once

#include <cstdint>

// «Рядом»: the two keychains of a couple notice each other over Bluetooth.
// Each one sends six bytes once a second that the server gives it for the
// Moscow day (GET pet/near), and listens for a moment for the partner's six
// bytes: 1.2 s every 20 s while the screen is on, every minute while it
// sleeps. The bytes and the Bluetooth address change every day, so a stranger
// can neither recognise nor follow a keychain. Everything Bluetooth runs in
// the NimBLE host task; the Wi-Fi setup over Bluetooth pauses it.

// --- sync task
bool near_tokens_due();               // time to ask the server for the day's bytes
void near_set_tokens(const char *reply);  // the reply of GET pet/near, nullptr when it failed

// --- NimBLE host task (photo_sync.cpp, once the host is in sync)
void near_ble_start();

// --- any task
void near_enable(bool on);            // settings «Рядом»
bool near_enabled();
bool near_partner_here();             // heard within the last four minutes
