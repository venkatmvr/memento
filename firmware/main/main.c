// main.c — Adafruit Memento firmware (ESP32-S3)
// Phase 3: FSM engine smoke-test + button→event wiring

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "display.h"
#include "buttons.h"
#include "fsm.h"
#include "app.h"
#include <stdio.h>

static const char *TAG = "memento";

// ── Button ID → event_id_t (1:1 by enum ordering) ─────────────────────────
static const event_id_t btn_to_event[BTN_COUNT] = {
    [BTN_UP]     = EVT_UP,
    [BTN_DOWN]   = EVT_DOWN,
    [BTN_LEFT]   = EVT_LEFT,
    [BTN_RIGHT]  = EVT_RIGHT,
    [BTN_OK]     = EVT_OK,
    [BTN_SELECT] = EVT_SELECT,
};

// ── FSM smoke-test: two-state demo app ────────────────────────────────────

typedef enum { S_IDLE = 0, S_ACTIVE } demo_state_t;

typedef struct {
    int count;
} demo_ctx_t;

static demo_ctx_t s_ctx;

static void act_enter_active(void *ctx) {
    demo_ctx_t *c = ctx;
    c->count++;
    char buf[24];
    snprintf(buf, sizeof(buf), "ACTIVE  #%d", c->count);
    display_fill(COLOR_BLACK);
    display_str(1, 1, "FSM: ACTIVE",    COLOR_GREEN, COLOR_BLACK);
    display_str(1, 3, buf,              COLOR_WHITE, COLOR_BLACK);
    display_str(1, 5, "OK->IDLE",       COLOR_GRAY,  COLOR_BLACK);
    display_str(1, 7, "SELECT->IDLE",   COLOR_GRAY,  COLOR_BLACK);
}

static void act_enter_idle(void *ctx) {
    (void)ctx;
    display_fill(COLOR_BLACK);
    display_str(1, 1, "FSM: IDLE",      COLOR_CYAN,  COLOR_BLACK);
    display_str(1, 3, "OK->ACTIVE",     COLOR_GRAY,  COLOR_BLACK);
    display_str(1, 5, "Any btn: event", COLOR_GRAY,  COLOR_BLACK);
}

static const fsm_transition_t demo_table[] = {
    // from        event        to          action             guard
    { S_IDLE,   EVT_OK,      S_ACTIVE, act_enter_active, NULL },
    { S_ACTIVE, EVT_OK,      S_IDLE,   act_enter_idle,   NULL },
    { S_ACTIVE, EVT_SELECT,  S_IDLE,   act_enter_idle,   NULL },
};

static fsm_t s_fsm;

// ── 1-second tick timer ───────────────────────────────────────────────────

static void tick_cb(void *arg) {
    // Post a tick event into the button queue isn't ideal; for now just
    // log. Phase 4 apps will use on_tick() via the app_t interface.
    (void)arg;
}

// ── Main ──────────────────────────────────────────────────────────────────

void app_main(void) {
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }

    display_init();
    buttons_init();
    ESP_LOGI(TAG, "Memento booted");

    // FSM init
    fsm_init(&s_fsm, S_IDLE, demo_table,
             sizeof(demo_table) / sizeof(demo_table[0]),
             &s_ctx);
    act_enter_idle(&s_ctx);   // draw initial state

    // 1 Hz tick timer
    esp_timer_handle_t tick;
    esp_timer_create_args_t tcfg = { .callback = tick_cb, .name = "tick" };
    esp_timer_create(&tcfg, &tick);
    esp_timer_start_periodic(tick, 1000000);

    // Event loop: buttons → FSM
    static const char *evt_names[] = {
        "UP","DOWN","LEFT","RIGHT","OK","SELECT","TICK"
    };
    char status[24];

    while (true) {
        button_event_t btn;
        if (!buttons_get_event(&btn, 500)) continue;   // 500 ms timeout → loop
        if (btn.type != BTN_EVT_PRESSED)  continue;

        event_id_t ev = btn_to_event[btn.id];
        bool transitioned = fsm_dispatch(&s_fsm, ev);

        snprintf(status, sizeof(status), "ev:%-6s t:%d",
                 evt_names[ev], transitioned ? 1 : 0);
        display_str(1, 13, status, COLOR_YELLOW, COLOR_BLACK);

        ESP_LOGI(TAG, "event=%s transitioned=%d state=%d",
                 evt_names[ev], transitioned, fsm_state(&s_fsm));
    }
}
