#pragma once
#include <stdint.h>
#include <stdbool.h>

// ── Memento I2C bus (shared: AW9523 + LIS3DH) ─────────────────────────────
#define I2C_PORT        0
#define I2C_SDA         34
#define I2C_SCL         33
#define I2C_FREQ_HZ     400000

// ── AW9523 I2C address & registers ────────────────────────────────────────
#define AW9523_ADDR     0x58

#define AW_REG_IN0      0x00   // Input port 0 (read)
#define AW_REG_IN1      0x01   // Input port 1 (read)
#define AW_REG_OUT0     0x02   // Output port 0 (write)
#define AW_REG_OUT1     0x03   // Output port 1 (write)
#define AW_REG_DIR0     0x04   // Direction port 0 (0=output, 1=input)
#define AW_REG_DIR1     0x05   // Direction port 1 (0=output, 1=input)
#define AW_REG_GCR      0x11   // Global config: bit4=0 → P0 open-drain, bit4=1 → push-pull

// ── Speaker mute ───────────────────────────────────────────────────────────
// AW9523 P0_0 = speaker MUTE, active LOW (write 0 to unmute, 1 to mute)
#define AW_SPEAKER_BIT  (1 << 0)   // PORT 0

// ── Button bit positions, active LOW (pressed = 0) ────────────────────────
// PORT 1 buttons:
#define BTN_BIT_UP      (1 << 5)   // P1_5 — D-pad Up
#define BTN_BIT_DOWN    (1 << 7)   // P1_7 — D-pad Down
#define BTN_BIT_LEFT    (1 << 4)   // P1_4 — D-pad Left
#define BTN_BIT_RIGHT   (1 << 6)   // P1_6 — D-pad Right
#define BTN_BIT_OK      (1 << 3)   // P1_3 — OK button (confirm/enter)
// PORT 0 buttons:
#define BTN_BIT_SELECT  (1 << 1)   // P0_1 — Select button

// ── Button IDs ────────────────────────────────────────────────────────────
typedef enum {
    BTN_UP = 0,
    BTN_DOWN,
    BTN_LEFT,
    BTN_RIGHT,
    BTN_OK,
    BTN_SELECT,
    BTN_COUNT,
    BTN_NONE = 0xFF,
} button_id_t;

// ── Events ────────────────────────────────────────────────────────────────
typedef enum {
    BTN_EVT_PRESSED,
    BTN_EVT_RELEASED,
} button_evt_type_t;

typedef struct {
    button_id_t      id;
    button_evt_type_t type;
} button_event_t;

// ── API ───────────────────────────────────────────────────────────────────

// Initialise I2C, AW9523, speaker unmute, start poll task.
void buttons_init(void);

// Call before sleep_enter(). Arms AW9523 interrupt on OK button only so
// GPIO3 (AW9523 /INT) goes LOW when OK is pressed, waking the ESP32.
void buttons_sleep_prepare(void);

// Read one event (blocks up to timeout_ms; pass portMAX_DELAY to wait forever).
// Returns true if an event was received, false on timeout.
bool buttons_get_event(button_event_t *evt, uint32_t timeout_ms);

// True if button is currently held (snapshot, not latched).
bool buttons_is_pressed(button_id_t btn);

// Read raw PORT 1 / PORT 0 bytes from AW9523 (for hardware verification).
uint8_t buttons_debug_raw(void);
uint8_t buttons_debug_raw_port0(void);
// Start background task that continuously refreshes raw register display.
void buttons_debug_task_start(void);
