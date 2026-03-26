#pragma once
#include "app.h"

// Meds Reminder app — glanceable 3-period dashboard.
// Fetches /api/reminders/upcoming from the meds server (HOST_IP:MEDS_PORT).
// Periods: morning (yellow) / afternoon (orange) / evening (indigo).
// Left/Right browse periods, OK completes all pending in current period.
// Select is consumed by the shell (returns to home screen).

extern const app_t app_meds;
