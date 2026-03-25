// wifi_mgr.c — ESP32-S3 WiFi STA with NVS-persisted BSSID+IP cache
//
// Fast path:  L2 join by BSSID, apply static IP (no DHCP) → ~1-2 s
// Slow path:  SSID scan + DHCP, 3 retries                 → up to ~30 s
// On success: save BSSID+IP to NVS immediately (not at sleep entry).

#include "wifi_mgr.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "esp_log.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include <string.h>
#include <stdio.h>

static const char *TAG = "wifi_mgr";

#ifndef WIFI_SSID
#define WIFI_SSID "myssid"
#endif
#ifndef WIFI_PASS
#define WIFI_PASS "mypassword"
#endif

// Event group bits
#define BIT_IP_GOT      BIT0   // IP_EVENT_STA_GOT_IP   (slow path, DHCP done)
#define BIT_DISCONN     BIT1   // WIFI_EVENT_STA_DISCONNECTED
#define BIT_L2_CONN     BIT2   // WIFI_EVENT_STA_CONNECTED (fast path, L2 only)

#define SLOW_TIMEOUT_MS  12000
#define FAST_TIMEOUT_MS   5000

#define NVS_NS        "wifi_cache"
#define NVS_KEY_BSSID "bssid"
#define NVS_KEY_IP    "ip"
#define NVS_KEY_NM    "netmask"
#define NVS_KEY_GW    "gw"

typedef struct {
    bool     valid;
    uint8_t  bssid[6];
    uint32_t ip;
    uint32_t netmask;
    uint32_t gw;
} wifi_cache_t;

static EventGroupHandle_t s_eg;
static esp_netif_t       *s_netif  = NULL;
static bool               s_connected = false;
static char               s_ip_str[16] = "0.0.0.0";
static wifi_cache_t       s_cache  = { .valid = false };

// ── NVS cache ─────────────────────────────────────────────────────────────

static void cache_load(void) {
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) return;
    size_t len = 6;
    bool ok = (nvs_get_blob(h, NVS_KEY_BSSID, s_cache.bssid, &len) == ESP_OK) &&
              (nvs_get_u32 (h, NVS_KEY_IP,  &s_cache.ip)      == ESP_OK) &&
              (nvs_get_u32 (h, NVS_KEY_NM,  &s_cache.netmask) == ESP_OK) &&
              (nvs_get_u32 (h, NVS_KEY_GW,  &s_cache.gw)      == ESP_OK);
    nvs_close(h);
    if (ok) {
        s_cache.valid = true;
        ESP_LOGI(TAG, "cache loaded: BSSID=%02x:%02x:%02x:%02x:%02x:%02x",
                 s_cache.bssid[0], s_cache.bssid[1], s_cache.bssid[2],
                 s_cache.bssid[3], s_cache.bssid[4], s_cache.bssid[5]);
    } else {
        ESP_LOGI(TAG, "no valid cache in NVS");
    }
}

static void cache_save(void) {
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_blob(h, NVS_KEY_BSSID, s_cache.bssid, 6);
    nvs_set_u32 (h, NVS_KEY_IP,  s_cache.ip);
    nvs_set_u32 (h, NVS_KEY_NM,  s_cache.netmask);
    nvs_set_u32 (h, NVS_KEY_GW,  s_cache.gw);
    nvs_commit(h);
    nvs_close(h);
    ESP_LOGI(TAG, "cache saved: IP=%s BSSID=%02x:%02x:%02x:%02x:%02x:%02x",
             s_ip_str,
             s_cache.bssid[0], s_cache.bssid[1], s_cache.bssid[2],
             s_cache.bssid[3], s_cache.bssid[4], s_cache.bssid[5]);
}

void wifi_mgr_cache_clear(void) {
    s_cache.valid = false;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_erase_all(h);
    nvs_commit(h);
    nvs_close(h);
}

// ── Event handlers ────────────────────────────────────────────────────────

static void on_wifi_event(void *arg, esp_event_base_t base,
                          int32_t id, void *data) {
    if (id == WIFI_EVENT_STA_CONNECTED) {
        xEventGroupSetBits(s_eg, BIT_L2_CONN);
    } else if (id == WIFI_EVENT_STA_DISCONNECTED) {
        s_connected = false;
        xEventGroupSetBits(s_eg, BIT_DISCONN);
    }
}

static void on_ip_event(void *arg, esp_event_base_t base,
                        int32_t id, void *data) {
    if (id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *ev = data;
        snprintf(s_ip_str, sizeof(s_ip_str), IPSTR, IP2STR(&ev->ip_info.ip));
        s_connected = true;
        xEventGroupSetBits(s_eg, BIT_IP_GOT);
    }
}

// ── Capture current IP + BSSID, persist to NVS ───────────────────────────

static void capture_and_save(void) {
    wifi_ap_record_t ap;
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK)
        memcpy(s_cache.bssid, ap.bssid, 6);

    esp_netif_ip_info_t info;
    esp_netif_get_ip_info(s_netif, &info);
    s_cache.ip      = info.ip.addr;
    s_cache.netmask = info.netmask.addr;
    s_cache.gw      = info.gw.addr;
    s_cache.valid   = true;
    cache_save();
}

// ── Public API ────────────────────────────────────────────────────────────

void wifi_mgr_init(void) {
    s_eg = xEventGroupCreate();

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    s_netif = esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));

    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID,    on_wifi_event, NULL);
    esp_event_handler_register(IP_EVENT,   IP_EVENT_STA_GOT_IP, on_ip_event,   NULL);

    cache_load();
}

bool wifi_mgr_connect(void) {
    xEventGroupClearBits(s_eg, BIT_IP_GOT | BIT_DISCONN | BIT_L2_CONN);

    // ── Fast path: BSSID-targeted join + static IP ─────────────────────
    if (s_cache.valid) {
        ESP_LOGI(TAG, "fast path: BSSID %02x:%02x:%02x:%02x:%02x:%02x",
                 s_cache.bssid[0], s_cache.bssid[1], s_cache.bssid[2],
                 s_cache.bssid[3], s_cache.bssid[4], s_cache.bssid[5]);

        wifi_config_t wcfg = {
            .sta = {
                .bssid_set = true,
                .threshold.authmode = WIFI_AUTH_WPA2_PSK,
            }
        };
        strlcpy((char *)wcfg.sta.ssid,    WIFI_SSID, sizeof(wcfg.sta.ssid));
        strlcpy((char *)wcfg.sta.password, WIFI_PASS, sizeof(wcfg.sta.password));
        memcpy(wcfg.sta.bssid, s_cache.bssid, 6);

        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wcfg));
        ESP_ERROR_CHECK(esp_wifi_start());
        ESP_ERROR_CHECK(esp_wifi_connect());

        // Wait for L2 connected (WIFI_EVENT_STA_CONNECTED), then apply static IP
        EventBits_t bits = xEventGroupWaitBits(s_eg,
                           BIT_L2_CONN | BIT_DISCONN,
                           pdFALSE, pdFALSE,
                           pdMS_TO_TICKS(FAST_TIMEOUT_MS));

        if (bits & BIT_L2_CONN) {
            // Apply static IP — skip DHCP entirely
            esp_netif_dhcpc_stop(s_netif);
            esp_netif_ip_info_t ip_info = {
                .ip.addr      = s_cache.ip,
                .netmask.addr = s_cache.netmask,
                .gw.addr      = s_cache.gw,
            };
            esp_netif_set_ip_info(s_netif, &ip_info);
            snprintf(s_ip_str, sizeof(s_ip_str), IPSTR, IP2STR(&ip_info.ip));
            s_connected = true;
            ESP_LOGI(TAG, "fast reconnect OK, IP=%s", s_ip_str);
            return true;
        }

        ESP_LOGW(TAG, "fast path failed — falling back to slow path");
        s_cache.valid = false;
        esp_wifi_disconnect();
        esp_wifi_stop();
        vTaskDelay(pdMS_TO_TICKS(300));
        xEventGroupClearBits(s_eg, BIT_IP_GOT | BIT_DISCONN | BIT_L2_CONN);
    }

    // ── Slow path: SSID scan + DHCP, 3 retries ────────────────────────
    wifi_config_t wcfg = {
        .sta = { .threshold.authmode = WIFI_AUTH_WPA2_PSK }
    };
    strlcpy((char *)wcfg.sta.ssid,    WIFI_SSID, sizeof(wcfg.sta.ssid));
    strlcpy((char *)wcfg.sta.password, WIFI_PASS, sizeof(wcfg.sta.password));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wcfg));

    for (int attempt = 1; attempt <= 3; attempt++) {
        ESP_LOGI(TAG, "slow path attempt %d/3", attempt);
        xEventGroupClearBits(s_eg, BIT_IP_GOT | BIT_DISCONN | BIT_L2_CONN);

        esp_wifi_start();
        esp_wifi_connect();

        EventBits_t bits = xEventGroupWaitBits(s_eg,
                           BIT_IP_GOT | BIT_DISCONN,
                           pdFALSE, pdFALSE,
                           pdMS_TO_TICKS(SLOW_TIMEOUT_MS));

        if (bits & BIT_IP_GOT) {
            capture_and_save();
            ESP_LOGI(TAG, "connected, IP=%s", s_ip_str);
            return true;
        }

        ESP_LOGW(TAG, "attempt %d failed", attempt);
        esp_wifi_disconnect();
        esp_wifi_stop();
        vTaskDelay(pdMS_TO_TICKS(500));
    }

    ESP_LOGE(TAG, "all WiFi attempts failed");
    return false;
}

void wifi_mgr_disconnect(void) {
    esp_wifi_disconnect();
}

bool wifi_mgr_is_connected(void) {
    return s_connected;
}

const char *wifi_mgr_get_ip(void) {
    return s_ip_str;
}
