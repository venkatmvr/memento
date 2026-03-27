// main.c — Adafruit Memento firmware (ESP32-S3)
// Multi-app shell: home screen → Food Menu / Meds / Stream Deck

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "display.h"
#include "buttons.h"
#include "wifi_mgr.h"
#include "http_client.h"
#include "sleep.h"
#include "events.h"
#include "app_food.h"
#include "app_home.h"
#include "app_meds.h"
#include "audio.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "memento";

#ifndef HOST_IP
#define HOST_IP   "192.168.1.100"
#endif
#ifndef HOST_PORT
#define HOST_PORT 9091
#endif

#define MENU_URL   "http://" HOST_IP ":" STRINGIFY(HOST_PORT) "/api/menu/packed"
#define BROWSE_URL "http://" HOST_IP ":" STRINGIFY(HOST_PORT) "/api/browse/packed"
#define STRINGIFY2(x) #x
#define STRINGIFY(x)  STRINGIFY2(x)

// HTTP response buffer — 32 KB (browse/packed can be large)
static char s_http_buf[32 * 1024];

// Button ID → event_id_t
static const event_id_t btn_to_event[BTN_COUNT] = {
    [BTN_UP]     = EVT_UP,
    [BTN_DOWN]   = EVT_DOWN,
    [BTN_LEFT]   = EVT_LEFT,
    [BTN_RIGHT]  = EVT_RIGHT,
    [BTN_OK]     = EVT_OK,
    [BTN_SELECT] = EVT_SELECT,
};

static const app_t *s_app = NULL;  // set in app_main based on wakeup cause

static void switch_app(const app_t *next) {
    if (s_app->deinit) s_app->deinit();
    s_app = next;
    if (s_app->init) s_app->init();
}

// ── Tick timer ────────────────────────────────────────────────────────────

static volatile int s_inactive_secs = 0;

// Apps call this to prevent the inactivity sleep timer from firing
// (e.g. deck app keeps device awake during BLE pairing / key sending)
void shell_reset_activity(void) { s_inactive_secs = 0; }

static void tick_cb(void *arg) {
    (void)arg;
    s_inactive_secs++;
    uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);
    if (s_app->on_tick) s_app->on_tick(now_ms);
}

// ── WiFi + HTTP fetch ─────────────────────────────────────────────────────

static void fetch_live_data(void) {
    char header[COLS + 1];

    // Show connecting status on display
    snprintf(header, sizeof(header), "WiFi: %-9.9s", WIFI_SSID);
    menu_draw_status(header, "Connecting...");

    if (!wifi_mgr_connect()) {
        menu_draw_status("WiFi failed", "Using offline data");
        vTaskDelay(pdMS_TO_TICKS(1500));
        s_app->init();
        return;
    }

    snprintf(header, sizeof(header), "IP: %s", wifi_mgr_get_ip());
    menu_draw_status("WiFi connected", header);

    // Fetch menu data — static: MenuData alone is ~8 KB, would overflow stack
    menu_draw_status("Fetching menu...", NULL);
    static MenuData menu_data;
    memset(&menu_data, 0, sizeof(menu_data));
    bool got_menu = false, got_browse = false;

    if (http_get(MENU_URL, s_http_buf, sizeof(s_http_buf), 8000) > 0) {
        got_menu = menu_parse_response(s_http_buf, &menu_data);
    }

    menu_draw_status("Fetching browse...", NULL);
    int browse_bytes = http_get(BROWSE_URL, s_http_buf, sizeof(s_http_buf), 8000);
    if (browse_bytes > 0) {
        got_browse = true;
        ESP_LOGI(TAG, "browse body: %d bytes, first 80: %.80s", browse_bytes, s_http_buf);
    } else {
        ESP_LOGW(TAG, "browse fetch failed (%d)", browse_bytes);
    }

    ESP_LOGI(TAG, "fetch done: menu=%d browse=%d", got_menu, got_browse);
    // Pass raw browse body — app_food copies it and parses foods on demand
    app_food_set_live_data(got_menu   ? &menu_data  : NULL,
                           got_browse ? s_http_buf  : NULL);

    wifi_mgr_disconnect();
}

// ── Main ──────────────────────────────────────────────────────────────────

void app_main(void) {
    // NVS must be ready before WiFi cache load
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }

    sleep_init();   // log wakeup cause
    display_init();
    buttons_init();
    audio_init();
    wifi_mgr_init();

    // Wake from deep sleep → go straight to Meds (idle state)
    // Cold boot → show app picker
    s_app = sleep_was_button_wake() ? &app_meds : &app_home;
    ESP_LOGI(TAG, "Memento booted (button_wake=%d) -> %s", sleep_was_button_wake(), s_app->name);

    s_app->init();
    s_inactive_secs = 0;

    // 1 Hz tick for inactivity tracking
    esp_timer_handle_t tick;
    esp_timer_create_args_t tcfg = { .callback = tick_cb, .name = "tick" };
    esp_timer_create(&tcfg, &tick);
    esp_timer_start_periodic(tick, 1000000);

    // Event loop
    while (true) {
        button_event_t btn;
        bool got = buttons_get_event(&btn, 500);

        if (s_inactive_secs >= WAKE_TIMEOUT_S) {
            ESP_LOGI(TAG, "inactivity timeout — entering deep sleep");
            display_backlight(false);
            esp_timer_stop(tick);
            sleep_enter();
            // does not return
        }

        if (!got) continue;
        if (btn.type != BTN_EVT_PRESSED) continue;

        s_inactive_secs = 0;
        audio_beep_ok();

        event_id_t evt = btn_to_event[btn.id];

        // Select = global home from any app
        if (evt == EVT_SELECT && s_app != &app_home) {
            switch_app(&app_home);
            continue;
        }

        s_app->on_event(evt);

        // If home app just selected an app, launch it
        if (s_app == &app_home) {
            const app_t *sel = app_home_get_selection();
            if (sel) {
                // Lazy WiFi fetch — only when Food app is opened, first time only
                if (sel == &app_food) fetch_live_data();
                switch_app(sel);
            }
        }
    }
}
