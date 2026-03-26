// sleep.c — deep sleep + GPIO0 (Shutter/Boot) wakeup for Adafruit Memento
//
// GPIO0 is the only direct RTC-capable GPIO wired to a user button.
// The other buttons (AW9523) share GPIO3 with LIS3DH INT1 (push-pull, active-high),
// which drives GPIO3 LOW at rest — making it unusable as a wakeup source.
//
// Spurious wake guard: GPIO0 has no external pull-up; USB disconnect can glitch it
// LOW. On EXT0 wake, we check GPIO0 level — if HIGH, go straight back to sleep.

#include "sleep.h"
#include "esp_sleep.h"
#include "esp_log.h"
#include "esp_cpu.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "soc/gpio_reg.h"
#include "rom/ets_sys.h"

static const char *TAG = "sleep";

#define WAKE_GPIO    GPIO_NUM_0   // Shutter/Boot button, active-low
#define NEOPIXEL_GPIO 1           // WS2812 data line — latches across deep sleep

static bool s_button_wake = false;

// Send 24 zero bits to the NeoPixel (GRB 0,0,0 = off) using direct register
// bit-bang. Called before sleep and on wake so the LED doesn't stay lit.
// WS2812 timing at 240 MHz: T0H=96 cycles (~400ns), T0L=204 cycles (~850ns).
static void neopixel_off(void) {
    // Release any GPIO hold from a previous sleep cycle before reconfiguring.
    gpio_hold_dis(GPIO_NUM_1);

    // Configure GPIO1 as push-pull output
    gpio_config_t cfg = {
        .pin_bit_mask = (1ULL << NEOPIXEL_GPIO),
        .mode         = GPIO_MODE_OUTPUT,
        .pull_up_en   = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    gpio_config(&cfg);
    REG_WRITE(GPIO_OUT_W1TC_REG, 1UL << NEOPIXEL_GPIO);  // force low
    // gpio_config takes many µs during which GPIO1 may float HIGH — the WS2812
    // picks that up as data bits (green channel = 1s). Send a >50µs reset pulse
    // to flush any garbage before transmitting the zero frame.
    esp_rom_delay_us(100);

    // WS2812 timing varies with CPU clock — read actual frequency from ROM.
    // ESP-IDF DFS can run CPU at 80/160/240 MHz; hardcoding cycles for 240 MHz
    // causes T0H to look like T1H at lower frequencies (LED reads all bits as 1 → white).
    uint32_t mhz   = ets_get_cpu_frequency();   // actual MHz right now
    uint32_t t0h   = (400UL * mhz) / 1000;     // cycles for 400 ns
    uint32_t t0l   = (850UL * mhz) / 1000;     // cycles for 850 ns

    portDISABLE_INTERRUPTS();
    for (int i = 0; i < 24; i++) {          // 24 bits, all zero (GRB off)
        // T0H: ~400 ns high
        REG_WRITE(GPIO_OUT_W1TS_REG, 1UL << NEOPIXEL_GPIO);
        uint32_t t = esp_cpu_get_cycle_count();
        while ((esp_cpu_get_cycle_count() - t) < t0h) {}
        // T0L: ~850 ns low
        REG_WRITE(GPIO_OUT_W1TC_REG, 1UL << NEOPIXEL_GPIO);
        t = esp_cpu_get_cycle_count();
        while ((esp_cpu_get_cycle_count() - t) < t0l) {}
    }
    portENABLE_INTERRUPTS();

    // Reset pulse: hold low >50 µs so LED latches the new (zero) value
    esp_rom_delay_us(60);
}

static void gpio0_input_pullup(void) {
    gpio_config_t cfg = {
        .pin_bit_mask = (1ULL << WAKE_GPIO),
        .mode         = GPIO_MODE_INPUT,
        .pull_up_en   = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    gpio_config(&cfg);
}

void sleep_init(void) {
    esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
    switch (cause) {
        case ESP_SLEEP_WAKEUP_EXT0:
            // GPIO0 has no external pull-up; USB disconnect can glitch it low.
            // AW9523 INT keeps GPIO low until registers are read — unrelated.
            // If GPIO0 is HIGH now, it was a spurious wake — go back to sleep.
            gpio0_input_pullup();
            vTaskDelay(pdMS_TO_TICKS(5));
            if (gpio_get_level(WAKE_GPIO) == 1) {
                ESP_LOGI(TAG, "spurious EXT0 wake (GPIO0 HIGH) — returning to sleep");
                esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
                esp_sleep_enable_ext0_wakeup(WAKE_GPIO, 0);
                esp_deep_sleep_start();
                // Does not return.
            }
            s_button_wake = true;
            neopixel_off();  // releases hold, sends zero frame — LED goes dark on wake
            ESP_LOGI(TAG, "woke from deep sleep via GPIO0 (Shutter button)");
            break;
        case ESP_SLEEP_WAKEUP_UNDEFINED:
            ESP_LOGI(TAG, "cold boot");
            break;
        default:
            ESP_LOGI(TAG, "wakeup cause: %d", cause);
            break;
    }
}

void sleep_enter(void) {
    ESP_LOGI(TAG, "entering deep sleep — press Shutter (front button) to wake");
    neopixel_off();          // send zero frame — LED goes dark
    gpio_hold_en(GPIO_NUM_1); // hold GPIO1 LOW during deep sleep so the digital
                              // driver shutdown doesn't float the pin HIGH (WS2812
                              // would latch ghost data if data line floats)

    gpio0_input_pullup();

    // Keep RTC peripherals on so the pull-up stays active during deep sleep.
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);

    // Wait for GPIO0 to be HIGH (not pressed) before arming.
    int waited = 0;
    while (gpio_get_level(WAKE_GPIO) == 0 && waited < 3000) {
        vTaskDelay(pdMS_TO_TICKS(10));
        waited += 10;
    }
    if (gpio_get_level(WAKE_GPIO) == 0) {
        ESP_LOGW(TAG, "GPIO0 stuck LOW — aborting sleep");
        return;
    }

    vTaskDelay(pdMS_TO_TICKS(20));  // settle

    ESP_ERROR_CHECK(esp_sleep_enable_ext0_wakeup(WAKE_GPIO, 0));
    esp_deep_sleep_start();
    // Does not return.
}

bool sleep_was_button_wake(void) {
    return s_button_wake;
}
