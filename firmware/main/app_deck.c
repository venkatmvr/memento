// app_deck.c — Stream Deck app for Adafruit Memento
//
// 8 configurable slots mapped to Ctrl+Cmd+F1..F8 (matches RP2040 reference).
// macOS side: configure skhd / Keyboard Maestro to trigger scripts on those shortcuts.
//
// Navigation:
//   Up/Down  — scroll slots
//   OK       — send HID keycode for highlighted slot (key down + up)
//   Left     — no-op (use Select for global home)
//   Select   — intercepted by shell, returns to home screen
//
// BLE states:
//   DECK_S_PAIRING   — advertising, waiting for first Mac connection
//   DECK_S_CONNECTED — slot menu active, OK sends keys
//   DECK_S_DISCONNECTED — was bonded, lost link, re-advertising

#include "app_deck.h"
#include "ble_hid.h"
#include "display.h"
#include "events.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>
#include <stdio.h>

static const char *TAG = "app_deck";

// ── Slot table (matches rp2040-streamdeck/src/buttons.rs) ─────────────────

#define NUM_SLOTS 8

static const struct {
    const char *label;      // display label (max 10 chars)
    uint8_t     modifier;   // HID modifier byte (0x09 = LCtrl+LGui)
    uint8_t     keycode;    // HID key usage ID (F1=0x3A .. F8=0x41)
} s_slots[NUM_SLOTS] = {
    { "VSCode",     0x09, 0x3A },  // Ctrl+Cmd+F1
    { "iTerm",      0x09, 0x3B },  // Ctrl+Cmd+F2
    { "Chrome",     0x09, 0x3C },  // Ctrl+Cmd+F3
    { "Passwords",  0x09, 0x3D },  // Ctrl+Cmd+F4
    { "Brave",      0x09, 0x3E },  // Ctrl+Cmd+F5
    { "Notes",      0x09, 0x3F },  // Ctrl+Cmd+F6
    { "Mail",       0x09, 0x40 },  // Ctrl+Cmd+F7
    { "Safari",     0x09, 0x41 },  // Ctrl+Cmd+F8
};

// ── FSM states ────────────────────────────────────────────────────────────

typedef enum {
    DECK_S_PAIRING,       // no bond yet, advertising
    DECK_S_CONNECTED,     // BLE connected, slot menu active
    DECK_S_DISCONNECTED,  // bonded but link lost, re-advertising
} deck_state_t;

// ── App state ─────────────────────────────────────────────────────────────

static deck_state_t s_state  = DECK_S_PAIRING;
static int          s_cursor = 0;
static bool         s_sent   = false;  // brief visual feedback flag

// ── Display helpers ───────────────────────────────────────────────────────

// Short F-key label for rightmost column: "F1".."F8"
static void fkey_str(int slot, char *out) {
    out[0] = 'F';
    out[1] = '0' + (char)(slot + 1);
    out[2] = '\0';
}

static void draw_status_row(void) {
    const char *status;
    uint16_t fg, bg;
    switch (s_state) {
        case DECK_S_CONNECTED:
            status = "  Memento Deck  ";
            fg = COLOR_BLACK; bg = RGB565(0, 200, 0);
            break;
        case DECK_S_DISCONNECTED:
            status = " Reconnecting.. ";
            fg = COLOR_BLACK; bg = COLOR_ORANGE;
            break;
        default:
            status = "  Pairing BLE.. ";
            fg = COLOR_BLACK; bg = COLOR_CYAN;
            break;
    }
    display_str(0, 0, status, fg, bg);
}

static void draw_slots(void) {
    bool connected = (s_state == DECK_S_CONNECTED);

    for (int i = 0; i < NUM_SLOTS; i++) {
        int row = i + 1;  // row 0 is status bar, rows 1-8 are slots
        bool sel = (i == s_cursor);

        uint16_t fg, bg;
        if (!connected) {
            fg = COLOR_DGRAY; bg = COLOR_BLACK;
        } else if (sel) {
            // Highlight current slot: bright blue background
            fg = COLOR_WHITE; bg = RGB565(0, 80, 200);
        } else {
            fg = COLOR_WHITE; bg = COLOR_BLACK;
        }

        // Format: "[>/ ][label padded to 11][F1..F8][ ]"  = 15 chars
        char line[COLS + 1];
        char fk[4];
        fkey_str(i, fk);
        snprintf(line, sizeof(line), "%c%-11.11s%2s ",
                 sel ? '>' : ' ',
                 s_slots[i].label,
                 fk);
        display_str(0, row, line, fg, bg);
    }
}

static void draw_footer(void) {
    // Row 9: blank
    display_str(0, 9, "               ", COLOR_BLACK, COLOR_BLACK);
    // Rows 10-11: instructions
    if (s_state == DECK_S_CONNECTED) {
        display_str(0, 10, " OK=Send key    ", COLOR_DGRAY, COLOR_BLACK);
        display_str(0, 11, " Sel=Home       ", COLOR_DGRAY, COLOR_BLACK);
    } else if (s_state == DECK_S_PAIRING) {
        display_str(0, 10, " Go to          ", COLOR_DGRAY, COLOR_BLACK);
        display_str(0, 11, " Bluetooth pref ", COLOR_DGRAY, COLOR_BLACK);
        display_str(0, 12, " pair Memento   ", COLOR_DGRAY, COLOR_BLACK);
        display_str(0, 13, " Deck on Mac    ", COLOR_DGRAY, COLOR_BLACK);
    } else {
        display_str(0, 10, " Reconnecting.. ", COLOR_DGRAY, COLOR_BLACK);
        display_str(0, 11, "                ", COLOR_BLACK, COLOR_BLACK);
    }
}

static void draw_all(void) {
    draw_status_row();
    draw_slots();
    draw_footer();
}

// ── BLE connection callback (called from BLE task context) ────────────────

static void on_ble_connect(bool connected) {
    if (connected) {
        ESP_LOGI(TAG, "BLE connected");
        s_state = DECK_S_CONNECTED;
    } else {
        ESP_LOGI(TAG, "BLE disconnected");
        s_state = ble_hid_is_bonded() ? DECK_S_DISCONNECTED : DECK_S_PAIRING;
    }
    draw_all();
}

// ── App interface ─────────────────────────────────────────────────────────

static void deck_init(void) {
    s_cursor = 0;
    s_sent   = false;
    // Init BLE first — ble_hid_is_bonded() requires NimBLE store to be ready
    ble_hid_set_connect_cb(on_ble_connect);
    ble_hid_init();

    s_state = ble_hid_is_connected() ? DECK_S_CONNECTED :
              ble_hid_is_bonded()    ? DECK_S_DISCONNECTED :
                                       DECK_S_PAIRING;

    display_fill(COLOR_BLACK);
    draw_all();

    ESP_LOGI(TAG, "deck app init, state=%d bonded=%d", s_state, ble_hid_is_bonded());
}

static void deck_on_event(event_id_t event) {
    if (event == EVT_UP) {
        if (s_cursor > 0) {
            s_cursor--;
            draw_status_row();
            draw_slots();
        }
        return;
    }

    if (event == EVT_DOWN) {
        if (s_cursor < NUM_SLOTS - 1) {
            s_cursor++;
            draw_status_row();
            draw_slots();
        }
        return;
    }

    if (event == EVT_OK && s_state == DECK_S_CONNECTED) {
        // Send key down, brief flash, then key up
        ESP_LOGI(TAG, "sending slot %d: modifier=0x%02X key=0x%02X",
                 s_cursor, s_slots[s_cursor].modifier, s_slots[s_cursor].keycode);

        // Flash row green to confirm send
        char line[COLS + 1];
        char fk[4];
        fkey_str(s_cursor, fk);
        snprintf(line, sizeof(line), ">%-11.11s%2s ", s_slots[s_cursor].label, fk);
        display_str(0, s_cursor + 1, line, COLOR_BLACK, COLOR_GREEN);

        ble_hid_send_key(s_slots[s_cursor].modifier, s_slots[s_cursor].keycode);
        vTaskDelay(pdMS_TO_TICKS(80));
        ble_hid_send_release();

        // Restore normal highlight
        draw_slots();
        s_sent = true;
        return;
    }

    if (event == EVT_RIGHT) {
        // Clear bond + re-pair
        if (ble_hid_is_bonded()) {
            display_str(0, 10, " Clearing bond  ", COLOR_ORANGE, COLOR_BLACK);
            display_str(0, 11, " Repairing...   ", COLOR_ORANGE, COLOR_BLACK);
            ble_hid_clear_bonds();
            s_state = DECK_S_PAIRING;
            draw_all();
        }
        return;
    }
    // EVT_LEFT and EVT_SELECT handled by shell
}

// Declared in main.c — resets the inactivity sleep timer
extern void shell_reset_activity(void);

static void deck_on_tick(uint32_t now_ms) {
    (void)now_ms;
    // Deck app stays awake indefinitely: user may be pairing, connected, or
    // about to send a key. Sleep only resumes after returning to home screen.
    shell_reset_activity();
    draw_status_row();
}

static void deck_deinit(void) {
    ble_hid_set_connect_cb(NULL);
    ble_hid_pause();  // stop advertising / disconnect
}

const app_t app_deck = {
    .name     = "Stream Deck",
    .init     = deck_init,
    .on_event = deck_on_event,
    .on_tick  = deck_on_tick,
    .deinit   = deck_deinit,
};
