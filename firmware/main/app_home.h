#pragma once
#include "app.h"

// Home screen — app picker shell.
// Up/Down scrolls the app list. OK launches the highlighted app.
// Select is consumed by the shell globally (returns here from any app).

extern const app_t app_home;

// Returns the app the user just selected (OK pressed), or NULL if none yet.
// Shell calls this after every event dispatch; non-NULL means launch it.
const app_t *app_home_get_selection(void);
