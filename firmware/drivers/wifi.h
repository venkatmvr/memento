#pragma once
#include <stdbool.h>
#include <stdint.h>

// CYW43 WiFi — lazy init on first button press
// Credentials set via cmake target_compile_definitions: WIFI_SSID, WIFI_PASS

// Init CYW43 arch (call once at boot, before connecting)
void wifi_arch_init(void);

// Connect to AP and wait for DHCP (blocking, up to timeout_ms)
// Returns true on success
bool wifi_connect(uint32_t timeout_ms);

// Disconnect from AP (leave); cache preserved for fast reconnect on next wake
void wifi_disconnect(void);

// Load cache from flash (call once at boot before first connect)
void wifi_cache_load(void);

// Persist cache to flash (call at dormant entry — WiFi must already be torn down)
void wifi_cache_persist(void);

// Invalidate RAM + flash cache (call on server-unreachable — forces full reconnect)
void wifi_cache_clear(void);

// Get IP string (valid after wifi_connect returns true)
const char *wifi_get_ip(void);

// Last error code from wifi_connect attempt
extern int wifi_last_err;
