// audio.c — LEDC PWM beep on GPIO46 (Adafruit Memento speaker)

#include "audio.h"
#include "driver/ledc.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define SPEAKER_GPIO    46
#define LEDC_TIMER      LEDC_TIMER_1
#define LEDC_CHANNEL    LEDC_CHANNEL_1
#define LEDC_MODE       LEDC_LOW_SPEED_MODE
#define LEDC_DUTY_RES   LEDC_TIMER_10_BIT   // 0-1023
#define LEDC_DUTY_50PCT 512                  // 50% duty = loudest square wave

void audio_init(void) {
    ledc_timer_config_t timer = {
        .speed_mode      = LEDC_MODE,
        .timer_num       = LEDC_TIMER,
        .duty_resolution = LEDC_DUTY_RES,
        .freq_hz         = 2000,
        .clk_cfg         = LEDC_AUTO_CLK,
    };
    ledc_timer_config(&timer);

    ledc_channel_config_t ch = {
        .speed_mode = LEDC_MODE,
        .channel    = LEDC_CHANNEL,
        .timer_sel  = LEDC_TIMER,
        .intr_type  = LEDC_INTR_DISABLE,
        .gpio_num   = SPEAKER_GPIO,
        .duty       = 0,   // silent at init
        .hpoint     = 0,
    };
    ledc_channel_config(&ch);
}

void audio_beep(uint32_t freq_hz, uint32_t duration_ms) {
    ledc_set_freq(LEDC_MODE, LEDC_TIMER, freq_hz);
    ledc_set_duty(LEDC_MODE, LEDC_CHANNEL, LEDC_DUTY_50PCT);
    ledc_update_duty(LEDC_MODE, LEDC_CHANNEL);

    vTaskDelay(pdMS_TO_TICKS(duration_ms));

    ledc_set_duty(LEDC_MODE, LEDC_CHANNEL, 0);
    ledc_update_duty(LEDC_MODE, LEDC_CHANNEL);
}

void audio_beep_ok(void)    { audio_beep(1800, 80); }
void audio_beep_back(void)  { audio_beep(900,  80); }
void audio_beep_error(void) {
    audio_beep(400, 100);
    vTaskDelay(pdMS_TO_TICKS(50));
    audio_beep(400, 100);
}
