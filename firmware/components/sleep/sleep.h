#pragma once
#include <stdbool.h>

// WAKE_TIMEOUT_S — inactivity period before deep sleep (default 2 min)
#ifndef WAKE_TIMEOUT_S
#define WAKE_TIMEOUT_S  30    // seconds; change to 120 for production
#endif

// Check and log the wakeup cause. Call once at boot.
void sleep_init(void);

// Enter deep sleep. GPIO0 (Shutter/Boot button, active-low) wakes the device.
// This call does not return — the chip resets on wake.
void sleep_enter(void);

// True if the last boot was triggered by the GPIO0 wakeup (not a cold boot).
bool sleep_was_button_wake(void);
