// main.c — Adafruit Memento firmware (ESP32-S3)
// Phase 4: Food Menu app with FSM, buttons→events

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "display.h"
#include "buttons.h"
#include "events.h"
#include "app_food.h"

static const char *TAG = "memento";

// Button ID → event_id_t (aligned by enum ordering)
static const event_id_t btn_to_event[BTN_COUNT] = {
    [BTN_UP]     = EVT_UP,
    [BTN_DOWN]   = EVT_DOWN,
    [BTN_LEFT]   = EVT_LEFT,
    [BTN_RIGHT]  = EVT_RIGHT,
    [BTN_OK]     = EVT_OK,
    [BTN_SELECT] = EVT_SELECT,
};

// Active app — Phase 8 will add a shell selector
static const app_t *s_app = &app_food;

// 1-second tick: forward EVT_TICK to active app's on_tick
static void tick_cb(void *arg) {
    (void)arg;
    uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);
    if (s_app->on_tick) s_app->on_tick(now_ms);
}

void app_main(void) {
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }

    display_init();
    buttons_init();
    ESP_LOGI(TAG, "Memento booted");

    // Launch active app
    s_app->init();

    // 1 Hz tick
    esp_timer_handle_t tick;
    esp_timer_create_args_t tcfg = { .callback = tick_cb, .name = "tick" };
    esp_timer_create(&tcfg, &tick);
    esp_timer_start_periodic(tick, 1000000);

    // Event loop
    while (true) {
        button_event_t btn;
        if (!buttons_get_event(&btn, 500)) continue;
        if (btn.type != BTN_EVT_PRESSED)  continue;
        s_app->on_event(btn_to_event[btn.id]);
    }
}
