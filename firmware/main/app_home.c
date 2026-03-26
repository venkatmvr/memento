// app_home.c — Home screen / app picker for Memento multi-app shell

#include "app_home.h"
#include "app_food.h"
#include "app_meds.h"
#include "app_deck.h"
#include "display.h"
#include "events.h"
#include "esp_log.h"
#include <string.h>
#include <stdio.h>

static const char *TAG = "app_home";

// ── App registry ──────────────────────────────────────────────────────────

typedef struct {
    const char  *name;
    const char  *subtitle;
    const app_t *app;
} home_entry_t;

static const home_entry_t s_entries[] = {
    { "Food Menu",    "Daily menu + browse", &app_food  },
    { "Meds",         "3-period reminder",    &app_meds  },
    { "Stream Deck",  "BLE HID keyboard",    &app_deck  },
};
#define NUM_ENTRIES  (int)(sizeof(s_entries) / sizeof(s_entries[0]))

// ── State ─────────────────────────────────────────────────────────────────

static int            s_cursor    = 0;
static const app_t   *s_selected  = NULL;

// ── Drawing ───────────────────────────────────────────────────────────────

#define ROW_HEADER  0
#define ROW_APPS    2   // apps start here

static void home_draw(void) {
    display_fill(COLOR_BLACK);

    display_str(0, ROW_HEADER,     "    MEMENTO     ", COLOR_CYAN,  COLOR_BLACK);
    display_str(0, ROW_HEADER + 1, "  Select an app ", COLOR_GRAY,  COLOR_BLACK);

    for (int i = 0; i < NUM_ENTRIES; i++) {
        int row = ROW_APPS + (i * 2);
        bool sel = (i == s_cursor);

        uint16_t fg = sel ? COLOR_BLACK : COLOR_WHITE;
        uint16_t bg = sel ? COLOR_CYAN  : COLOR_BLACK;

        char line[16];
        snprintf(line, sizeof(line), " %-13.13s ", s_entries[i].name);
        display_str(0, row, line, fg, bg);

        snprintf(line, sizeof(line), "  %-11.11s  ", s_entries[i].subtitle);
        display_str(0, row + 1, line, COLOR_GRAY, COLOR_BLACK);
    }
}

// ── App interface ─────────────────────────────────────────────────────────

static void home_init(void) {
    s_cursor   = 0;
    s_selected = NULL;
    home_draw();
    ESP_LOGI(TAG, "home screen ready");
}

static void home_on_event(event_id_t event) {
    s_selected = NULL;   // clear any previous selection

    switch (event) {
        case EVT_UP:
            if (s_cursor > 0) { s_cursor--; home_draw(); }
            break;
        case EVT_DOWN:
            if (s_cursor < NUM_ENTRIES - 1) { s_cursor++; home_draw(); }
            break;
        case EVT_OK:
            if (s_entries[s_cursor].app) {
                s_selected = s_entries[s_cursor].app;
                ESP_LOGI(TAG, "launching: %s", s_entries[s_cursor].name);
            } else {
                // Coming soon — show brief message then redraw
                display_str(0, ROW_APPS + (s_cursor * 2) + 1,
                            "  Not yet built  ", COLOR_ORANGE, COLOR_BLACK);
            }
            break;
        default:
            break;
    }
}

static void home_on_tick(uint32_t now_ms) { (void)now_ms; }
static void home_deinit(void) {}

const app_t app_home = {
    .name     = "Home",
    .init     = home_init,
    .on_event = home_on_event,
    .on_tick  = home_on_tick,
    .deinit   = home_deinit,
};

const app_t *app_home_get_selection(void) {
    return s_selected;
}
