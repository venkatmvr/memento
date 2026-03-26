#pragma once
#include <stdint.h>

// audio.h — LEDC PWM beep on GPIO46 (Memento speaker)
// AW9523 P0_0 (speaker MUTE) is already cleared (unmuted) by buttons_init().

// Initialise LEDC timer + channel. Call once at boot.
void audio_init(void);

// Blocking beep: frequency in Hz, duration in ms.
void audio_beep(uint32_t freq_hz, uint32_t duration_ms);

// Short UI feedback tones (non-blocking feel — 80ms).
void audio_beep_ok(void);      // confirm / enter
void audio_beep_back(void);    // back / cancel
void audio_beep_error(void);   // error / rejected
