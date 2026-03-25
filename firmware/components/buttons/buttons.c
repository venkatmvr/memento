// buttons.c — AW9523 6-button driver for Adafruit Memento (ESP32-S3)
// I2C0, SDA=34, SCL=33, AW9523 addr=0x58
// Buttons are on PORT 1, active LOW. Speaker enable on PORT 0 bit 0.

#include "buttons.h"
#include "driver/i2c.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include <string.h>

static const char *TAG = "buttons";
static QueueHandle_t s_evt_queue;

// Snapshot of current pressed state (bit per button_id_t)
static volatile uint8_t s_state;   // bit N = BTN_N pressed

// ── AW9523 I2C helpers ────────────────────────────────────────────────────

static esp_err_t aw_write(uint8_t reg, uint8_t val) {
    uint8_t buf[2] = { reg, val };
    return i2c_master_write_to_device(I2C_PORT, AW9523_ADDR,
                                      buf, sizeof(buf),
                                      pdMS_TO_TICKS(10));
}

static esp_err_t aw_read(uint8_t reg, uint8_t *val) {
    return i2c_master_write_read_device(I2C_PORT, AW9523_ADDR,
                                        &reg, 1, val, 1,
                                        pdMS_TO_TICKS(10));
}

// ── Button maps per port (active LOW — pressed = 0) ───────────────────────

typedef struct { uint8_t bit; button_id_t id; } btn_entry_t;

static const btn_entry_t btn_map_p1[] = {
    { BTN_BIT_UP,    BTN_UP    },
    { BTN_BIT_DOWN,  BTN_DOWN  },
    { BTN_BIT_LEFT,  BTN_LEFT  },
    { BTN_BIT_RIGHT, BTN_RIGHT },
    { BTN_BIT_OK,    BTN_OK    },
};
#define P1_MAP_LEN  (sizeof(btn_map_p1) / sizeof(btn_map_p1[0]))

static const btn_entry_t btn_map_p0[] = {
    { BTN_BIT_SELECT, BTN_SELECT },
};
#define P0_MAP_LEN  (sizeof(btn_map_p0) / sizeof(btn_map_p0[0]))

static uint8_t raw_to_mask_p1(uint8_t raw) {
    uint8_t mask = 0;
    for (int i = 0; i < P1_MAP_LEN; i++)
        if (!(raw & btn_map_p1[i].bit))
            mask |= (1 << btn_map_p1[i].id);
    return mask;
}

static uint8_t raw_to_mask_p0(uint8_t raw) {
    uint8_t mask = 0;
    for (int i = 0; i < P0_MAP_LEN; i++)
        if (!(raw & btn_map_p0[i].bit))
            mask |= (1 << btn_map_p0[i].id);
    return mask;
}

// ── Poll task — runs every 10 ms, debounces, emits events ─────────────────

static void buttons_task(void *arg) {
    (void)arg;
    uint8_t prev = 0;

    // Two consecutive matching reads = stable (debounce ~20 ms)
    uint8_t candidate = 0;
    uint8_t stable    = 0;

    while (true) {
        vTaskDelay(pdMS_TO_TICKS(10));

        uint8_t r0 = 0xFF, r1 = 0xFF;
        aw_read(AW_REG_IN0, &r0);
        aw_read(AW_REG_IN1, &r1);
        uint8_t cur = raw_to_mask_p1(r1) | raw_to_mask_p0(r0);

        if (cur == candidate) {
            stable = cur;
        } else {
            candidate = cur;
            continue;   // wait for second matching read
        }

        uint8_t changed = stable ^ prev;
        if (!changed) continue;

        // Emit events for each changed button (iterate all known IDs)
        for (button_id_t id = 0; id < BTN_COUNT; id++) {
            uint8_t bit = (1 << id);
            if (changed & bit) {
                button_event_t evt = {
                    .id   = id,
                    .type = (stable & bit) ? BTN_EVT_PRESSED : BTN_EVT_RELEASED,
                };
                xQueueSend(s_evt_queue, &evt, 0);
                ESP_LOGD(TAG, "btn %d %s", evt.id,
                         evt.type == BTN_EVT_PRESSED ? "DOWN" : "UP");
            }
        }

        s_state = stable;
        prev    = stable;
    }
}

// ── Public API ────────────────────────────────────────────────────────────

void buttons_init(void) {
    // I2C master init
    i2c_config_t cfg = {
        .mode             = I2C_MODE_MASTER,
        .sda_io_num       = I2C_SDA,
        .scl_io_num       = I2C_SCL,
        .sda_pullup_en    = GPIO_PULLUP_ENABLE,
        .scl_pullup_en    = GPIO_PULLUP_ENABLE,
        .master.clk_speed = I2C_FREQ_HZ,
    };
    ESP_ERROR_CHECK(i2c_param_config(I2C_PORT, &cfg));
    ESP_ERROR_CHECK(i2c_driver_install(I2C_PORT, cfg.mode, 0, 0, 0));

    // AW9523 init sequence
    // GCR: bit 4 = 1 → PORT 0 push-pull output (needed for speaker enable)
    aw_write(AW_REG_GCR, 0x10);

    // PORT 0 direction: bit 0 = output (speaker), rest = input
    aw_write(AW_REG_DIR0, ~AW_SPEAKER_BIT);

    // PORT 1: P1_1 = SD power output, rest = inputs (buttons + card detect)
    aw_write(AW_REG_DIR1, ~(1 << 1));

    // Unmute speaker: P0_0 is MUTE pin, active LOW → write 0
    aw_write(AW_REG_OUT0, 0x00);

    ESP_LOGI(TAG, "AW9523 init OK, speaker unmuted");

    s_evt_queue = xQueueCreate(16, sizeof(button_event_t));
    xTaskCreate(buttons_task, "buttons", 2048, NULL, 5, NULL);
}

void buttons_sleep_prepare(void) {
    // AW9523 INT register: 0=interrupt enabled, 1=masked.
    aw_write(0x06, 0xFF);           // mask all PORT 0 interrupts
    aw_write(0x07, ~BTN_BIT_OK);   // enable only OK (P1_3), mask rest

    // Reading input registers clears any pending interrupt (deasserts /INT).
    uint8_t dummy;
    aw_read(AW_REG_IN0, &dummy);
    aw_read(AW_REG_IN1, &dummy);
    ESP_LOGI(TAG, "sleep: AW9523 INT armed for OK button, pending INT cleared");
}

bool buttons_get_event(button_event_t *evt, uint32_t timeout_ms) {
    TickType_t ticks = (timeout_ms == UINT32_MAX)
                       ? portMAX_DELAY
                       : pdMS_TO_TICKS(timeout_ms);
    return xQueueReceive(s_evt_queue, evt, ticks) == pdTRUE;
}

bool buttons_is_pressed(button_id_t btn) {
    return (s_state >> btn) & 1;
}

uint8_t buttons_debug_raw(void) {
    uint8_t raw = 0xFF;
    aw_read(AW_REG_IN1, &raw);
    return raw;
}

uint8_t buttons_debug_raw_port0(void) {
    uint8_t raw = 0xFF;
    aw_read(AW_REG_IN0, &raw);
    return raw;
}

// Live raw display task — writes P0/P1 to row 5 every 150ms so user can
// watch which bit changes when an unmapped button is held.
// display.h is included via the component dependency chain; declare extern.
extern void display_str(int col, int row, const char *s,
                        uint16_t fg, uint16_t bg);

static void debug_raw_task(void *arg) {
    (void)arg;
    char buf[20];
    uint8_t prev0 = 0xFF, prev1 = 0xFF;
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(150));
        uint8_t p0 = 0xFF, p1 = 0xFF;
        aw_read(AW_REG_IN0, &p0);
        aw_read(AW_REG_IN1, &p1);
        if (p0 != prev0 || p1 != prev1) {
            snprintf(buf, sizeof(buf), "P0:%02X P1:%02X", p0, p1);
            display_str(1, 5, buf, 0x07FF /* cyan */, 0x0000 /* black */);
            ESP_LOGI(TAG, "raw P0=0x%02X P1=0x%02X", p0, p1);
            prev0 = p0;
            prev1 = p1;
        }
    }
}

void buttons_debug_task_start(void) {
    xTaskCreate(debug_raw_task, "btn_dbg", 2048, NULL, 3, NULL);
}
