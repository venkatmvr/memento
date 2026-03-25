#pragma once
#include "events.h"
#include <stdint.h>

// Every app implements this interface.
// The shell calls these in order: init → on_event/on_tick (loop) → deinit.
typedef struct {
    const char *name;
    void (*init)(void);                      // called once on app launch
    void (*on_event)(event_id_t event);      // button or tick event
    void (*on_tick)(uint32_t now_ms);        // called every ~1 s (inactivity, refresh)
    void (*deinit)(void);                    // called on app exit / switch
} app_t;
