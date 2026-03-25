#pragma once
#include <stdint.h>

// Shared event IDs — buttons map 1:1 to the first six.
// EVT_TICK is fired every second for inactivity timeouts.
typedef enum {
    EVT_UP = 0,
    EVT_DOWN,
    EVT_LEFT,
    EVT_RIGHT,
    EVT_OK,
    EVT_SELECT,
    EVT_TICK,
    EVT_COUNT,
    EVT_NONE = 0xFF,
} event_id_t;
