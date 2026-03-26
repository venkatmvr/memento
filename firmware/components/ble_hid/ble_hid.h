#pragma once
#include <stdbool.h>
#include <stdint.h>

// BLE HID keyboard device (HOGP) for Adafruit Memento
//
// Implements HID Service (0x1812) + Battery (0x180F) + DevInfo (0x180A).
// Bonding stored automatically by NimBLE in NVS.
// WiFi and BLE must not be active simultaneously — init only when deck app is active.

typedef void (*ble_hid_connect_cb_t)(bool connected);

// Init NimBLE stack + GATT services + start advertising.
// Idempotent — safe to call on every app_deck_init().
void ble_hid_init(void);

// Stop advertising and disconnect (called when leaving deck app).
void ble_hid_pause(void);

// Restart advertising (called when re-entering deck app).
void ble_hid_resume(void);

// true = BLE connection is up and HID reports can be sent
bool ble_hid_is_connected(void);

// true = at least one bonded peer exists in NVS
bool ble_hid_is_bonded(void);

// Delete all NVS bonds and restart undirected advertising
void ble_hid_clear_bonds(void);

// Register callback invoked from BLE context on connect/disconnect
void ble_hid_set_connect_cb(ble_hid_connect_cb_t cb);

// Send an 8-byte keyboard HID report (key down)
// modifier: bitmask (0x01=LCtrl, 0x02=LShift, 0x04=LAlt, 0x08=LGui/Cmd, ...)
// keycode:  HID Usage ID (0x3A=F1 .. 0x41=F8)
void ble_hid_send_key(uint8_t modifier, uint8_t keycode);

// Send all-zeros report (key up)
void ble_hid_send_release(void);
