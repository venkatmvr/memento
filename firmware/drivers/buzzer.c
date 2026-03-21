// buzzer.c — 2kHz PWM tone on GP27 (PWM slice 5, channel B)

#include "buzzer.h"
#include "hardware/pwm.h"
#include "hardware/gpio.h"
#include "hardware/clocks.h"

#define BUZZER_PIN  27
#define BUZZER_FREQ 2000

void buzzer_init(void) {
    gpio_set_function(BUZZER_PIN, GPIO_FUNC_PWM);
    uint slice = pwm_gpio_to_slice_num(BUZZER_PIN);

    // wrap = sys_clk / freq - 1, divider = 1
    uint32_t wrap = clock_get_hz(clk_sys) / BUZZER_FREQ - 1;
    pwm_set_wrap(slice, (uint16_t)wrap);
    pwm_set_clkdiv(slice, 1.0f);
    pwm_set_gpio_level(BUZZER_PIN, 0); // off initially
    pwm_set_enabled(slice, true);
}

void buzzer_on(void) {
    uint slice = pwm_gpio_to_slice_num(BUZZER_PIN);
    uint32_t wrap = clock_get_hz(clk_sys) / BUZZER_FREQ - 1;
    pwm_set_gpio_level(BUZZER_PIN, (uint16_t)(wrap / 2)); // 50% duty
}

void buzzer_off(void) {
    pwm_set_gpio_level(BUZZER_PIN, 0);
}
