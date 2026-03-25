#pragma once
#include <stdbool.h>
#include <stdint.h>

// One-time setup: init esp_netif, event loop, load NVS cache.
// Call once in app_main before nvs_flash_init is called separately.
void wifi_mgr_init(void);

// Connect to WiFi.
// Fast path (BSSID + static IP from NVS): ~1-2 s
// Slow path (full SSID scan + DHCP, 3 retries): up to ~30 s
// Returns true on success.
bool wifi_mgr_connect(void);

// Disconnect (cache preserved for next wake).
void wifi_mgr_disconnect(void);

// True if currently connected and has IP.
bool wifi_mgr_is_connected(void);

// Returns dotted-decimal IP string, or "0.0.0.0" if not connected.
const char *wifi_mgr_get_ip(void);

// Erase the NVS BSSID+IP cache (force cold start next time).
void wifi_mgr_cache_clear(void);
