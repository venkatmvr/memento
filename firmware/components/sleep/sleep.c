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
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "sleep";

#define WAKE_GPIO  GPIO_NUM_0   // Shutter/Boot button, active-low

static bool s_button_wake = false;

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
