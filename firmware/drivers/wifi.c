// wifi.c — CYW43 WiFi connect/disconnect using lwIP threadsafe background arch

#include "wifi.h"
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "lwip/netif.h"
#include "lwip/dhcp.h"
#include "hardware/flash.h"
#include "hardware/sync.h"
#include <stdio.h>
#include <string.h>

#ifndef WIFI_SSID
#define WIFI_SSID "myssid"
#endif
#ifndef WIFI_PASS
#define WIFI_PASS "mypassword"
#endif

static char ip_str[16] = "0.0.0.0";

// ── Fast-reconnect cache ───────────────────────────────────────────────────────
// RAM portion survives dormant sleep (clocks stop, RAM stays powered).
// Flash portion survives power reset.
//
// First ever connect: full scan + DHCP (~35s cold).
// After that (any wake): BSSID-direct join + static IP → ~1-2s.

typedef struct {
    bool       valid;
    uint8_t    bssid[6];
    ip4_addr_t ip;
    ip4_addr_t netmask;
    ip4_addr_t gw;
} WifiCache;

static WifiCache cache = { .valid = false };

// ── Flash persistence ─────────────────────────────────────────────────────────
// Last 4KB sector of flash reserved for wifi cache.
// Written at dormant entry (WiFi already torn down — safe to disable interrupts).

#define CACHE_FLASH_OFFSET  (PICO_FLASH_SIZE_BYTES - FLASH_SECTOR_SIZE)
#define CACHE_MAGIC         0xC4C4E001u

typedef struct {
    uint32_t   magic;
    uint8_t    bssid[6];
    uint8_t    _pad[2];          // align to 4 bytes
    uint32_t   ip;
    uint32_t   netmask;
    uint32_t   gw;
} WifiCacheFlash;                // 24 bytes, fits in one FLASH_PAGE_SIZE (256)

void wifi_cache_load(void) {
    const WifiCacheFlash *f = (const WifiCacheFlash *)(XIP_BASE + CACHE_FLASH_OFFSET);
    if (f->magic != CACHE_MAGIC) return;
    memcpy(cache.bssid, f->bssid, 6);
    cache.ip.addr      = f->ip;
    cache.netmask.addr = f->netmask;
    cache.gw.addr      = f->gw;
    cache.valid        = true;
}

void wifi_cache_persist(void) {
    if (!cache.valid) return;

    static uint8_t page[FLASH_PAGE_SIZE];   // zero-init at first use
    memset(page, 0xff, FLASH_PAGE_SIZE);    // flash erases to 0xFF

    WifiCacheFlash *f = (WifiCacheFlash *)page;
    f->magic   = CACHE_MAGIC;
    memcpy(f->bssid, cache.bssid, 6);
    f->ip      = cache.ip.addr;
    f->netmask = cache.netmask.addr;
    f->gw      = cache.gw.addr;

    // Interrupts must be disabled during flash erase/program.
    // Call only when WiFi is already torn down (enter_dormant / power-off path).
    uint32_t ints = save_and_disable_interrupts();
    flash_range_erase(CACHE_FLASH_OFFSET, FLASH_SECTOR_SIZE);
    flash_range_program(CACHE_FLASH_OFFSET, page, FLASH_PAGE_SIZE);
    restore_interrupts(ints);
}

void wifi_cache_clear(void) {
    cache.valid = false;
    // Overwrite flash magic so next boot starts fresh
    static uint8_t blank[FLASH_PAGE_SIZE];
    memset(blank, 0xff, FLASH_PAGE_SIZE);
    uint32_t ints = save_and_disable_interrupts();
    flash_range_erase(CACHE_FLASH_OFFSET, FLASH_SECTOR_SIZE);
    flash_range_program(CACHE_FLASH_OFFSET, blank, FLASH_PAGE_SIZE);
    restore_interrupts(ints);
}

// ── Internal helpers ──────────────────────────────────────────────────────────

static void cache_save_ram(void) {
    cyw43_wifi_get_bssid(&cyw43_state, cache.bssid);
    cyw43_arch_lwip_begin();
    cache.ip      = *netif_ip4_addr(netif_default);
    cache.netmask = *netif_ip4_netmask(netif_default);
    cache.gw      = *netif_ip4_gw(netif_default);
    cyw43_arch_lwip_end();
    cache.valid = true;
}

static void cache_apply(void) {
    cyw43_arch_lwip_begin();
    dhcp_stop(netif_default);
    netif_set_addr(netif_default, &cache.ip, &cache.netmask, &cache.gw);
    cyw43_arch_lwip_end();
    ip4addr_ntoa_r(&cache.ip, ip_str, sizeof(ip_str));
}

// ── Public API ────────────────────────────────────────────────────────────────

int wifi_last_err = 0;

bool wifi_connect(uint32_t timeout_ms) {
    int ret = -1;

    if (cache.valid) {
        // Fast path: join via BSSID (skip scan), apply static IP (skip DHCP)
        ret = cyw43_wifi_join(&cyw43_state,
                              strlen(WIFI_SSID), (const uint8_t *)WIFI_SSID,
                              strlen(WIFI_PASS), (const uint8_t *)WIFI_PASS,
                              CYW43_AUTH_WPA2_MIXED_PSK,
                              cache.bssid, CYW43_CHANNEL_NONE);
        if (ret == 0) {
            absolute_time_t deadline = make_timeout_time_ms(8000);
            while (cyw43_wifi_link_status(&cyw43_state, CYW43_ITF_STA) < CYW43_LINK_JOIN) {
                if (absolute_time_diff_us(get_absolute_time(), deadline) <= 0) {
                    ret = -1;
                    break;
                }
                sleep_ms(50);
            }
            if (ret == 0 && cyw43_wifi_link_status(&cyw43_state, CYW43_ITF_STA) >= CYW43_LINK_JOIN) {
                cache_apply();
                wifi_last_err = 0;
                return true;
            }
        }
        // Fast path failed — invalidate and fall through to slow path
        cache.valid = false;
        cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
        sleep_ms(200);
    }

    // Slow path: full SSID scan + DHCP
    ret = -1;
    for (int i = 0; i < 3 && ret != 0 && ret != 2; i++) {
        if (i > 0) {
            cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
            sleep_ms(500);
        }
        ret = cyw43_arch_wifi_connect_timeout_ms(
            WIFI_SSID, WIFI_PASS, CYW43_AUTH_WPA2_MIXED_PSK, timeout_ms);
    }
    wifi_last_err = ret;
    if (ret != 0 && ret != 2) return false;

    absolute_time_t deadline = make_timeout_time_ms(25000);
    while (!netif_default || ip4_addr_isany_val(*netif_ip4_addr(netif_default))) {
        if (absolute_time_diff_us(get_absolute_time(), deadline) <= 0) {
            wifi_last_err = 2;
            return false;
        }
        sleep_ms(100);
    }

    ip4addr_ntoa_r(netif_ip4_addr(netif_default), ip_str, sizeof(ip_str));
    cache_save_ram();     // RAM cache for dormant wakes this session
    wifi_cache_persist(); // flash cache — survives power cut at any time
    return true;
}

void wifi_disconnect(void) {
    cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
    // cache preserved — reused on next wake
}

const char *wifi_get_ip(void) {
    return ip_str;
}
