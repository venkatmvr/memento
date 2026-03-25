// main.c — PicoMate food menu firmware (C SDK + lwIP)
//
// Encoder (PIO1 SM1, GP6/GP7): rotate to cycle daily menus via LCG seed
// Encoder SW (GP26):           short press = fetch live menu over WiFi
//                              long press  = enter ingredient browser
// WiFi: off at boot — STA mode enabled only when first needed

#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "lwip/netif.h"
#include "hardware/i2c.h"
#include "hardware/xosc.h"
#include "hardware/clocks.h"
#include "hardware/pio.h"
#include "pico/runtime_init.h"
#include <stdio.h>
#include <string.h>

#include "oled.h"
#include "encoder.h"
#include "button.h"
#include "buzzer.h"
#include "rgb.h"
#include "wifi.h"
#include "http.h"
#include "menu.h"

#ifndef HOST_IP
#define HOST_IP   "192.168.1.100"
#endif
#ifndef HOST_PORT
#define HOST_PORT 9091
#endif

#define FETCH_ATTEMPTS  3
#define FETCH_TIMEOUT   4000   // ms per attempt
#define WIFI_TIMEOUT    10000  // ms for initial connect
#define LONG_PRESS_MS   500    // ms threshold for long press
#define BEEP_MS         80     // quick beep duration
#define PIR_PIN         28     // AS312 PIR sensor, active-high
#define OLED_TIMEOUT_MS   (2 * 60 * 1000)  // 2 minutes → dormant
#define BROWSE_TIMEOUT_MS (30 * 1000)      // 30s inactivity → back to daily menu

static bool wifi_inited    = false;
static bool wifi_connected = false;

static char resp_buf[10240];

// ─── WiFi helpers ──────────────────────────────────────────────────────────────

// Ensure WiFi is connected; shows status on OLED. Returns true on success.
static bool ensure_wifi(void) {
    if (wifi_connected) return true;

    if (!wifi_inited) {
        cyw43_arch_enable_sta_mode();
        wifi_inited = true;
    }

    oled_print("WiFi", "Connecting...", "", "");
    wifi_connected = wifi_connect(WIFI_TIMEOUT);
    if (wifi_connected) {
        oled_print("WiFi OK", wifi_get_ip(), "", "");
        sleep_ms(800);
    } else {
        char errbuf[24];
        snprintf(errbuf, sizeof(errbuf), "err=%d netif=%s", wifi_last_err,
                 netif_default ? "ok" : "null");
        oled_print("WiFi failed", errbuf, "", "");
        sleep_ms(1500);
    }
    return wifi_connected;
}

// ─── Daily menu fetch ──────────────────────────────────────────────────────────

static MenuData live_data;
static bool     has_live = false;

static bool do_fetch(MenuData *out) {
    int n = http_fetch(HOST_IP, HOST_PORT, "/api/menu/packed",
                       resp_buf, sizeof(resp_buf), FETCH_TIMEOUT);
    if (n <= 0) return false;
    const char *sep = strstr(resp_buf, "\r\n\r\n");
    if (!sep) return false;
    return menu_parse_response(sep + 4, out);
}

// ─── Browse fetch ──────────────────────────────────────────────────────────────

static BrowseIngredients browse_ingr;
static BrowseFoods       browse_foods;
static const char       *browse_raw = NULL;  // points into resp_buf after HTTP headers

static bool do_fetch_browse(void) {
    int n = http_fetch(HOST_IP, HOST_PORT, "/api/browse/packed",
                       resp_buf, sizeof(resp_buf), FETCH_TIMEOUT);
    if (n <= 0) return false;
    const char *sep = strstr(resp_buf, "\r\n\r\n");
    if (!sep) return false;
    browse_raw = sep + 4;
    return browse_parse_ingredients(browse_raw, &browse_ingr);
}

// ─── Dormant mode (XOSC dormant, PIR GP28 rising edge wakeup) ─────────────────

static void enter_dormant(void) {
    // 1. Tear down WiFi (biggest power draw)
    if (wifi_connected) { wifi_disconnect(); }
    wifi_connected = false;
    wifi_inited    = false;
    wifi_cache_persist();   // save BSSID+IP to flash before deinit — survives power reset
    cyw43_arch_deinit();

    // 2. Silence outputs
    oled_power(false);
    buzzer_off();
    rgb_write(0, 0, 0);

    // 3. Stop PIO state machines and unclaim them
    rgb_deinit();
    encoder_deinit();
    pio_clear_instruction_memory(pio1);   // free slots so re-add works on wake

    // 4. Switch clk_sys off PLL to XOSC directly — REQUIRED before xosc_dormant().
    //    xosc_dormant() just stops XOSC with no pre-flight; if clk_sys is still
    //    sourced from pll_sys (which needs XOSC), the PLL glitches and clock state
    //    corrupts over repeated sleep/wake cycles causing eventual hang.
    clock_configure(clk_ref,
        CLOCKS_CLK_REF_CTRL_SRC_VALUE_XOSC_CLKSRC, 0,
        XOSC_MHZ * MHZ, XOSC_MHZ * MHZ);
    clock_configure(clk_sys,
        CLOCKS_CLK_SYS_CTRL_SRC_VALUE_CLK_REF, 0,
        XOSC_MHZ * MHZ, XOSC_MHZ * MHZ);

    // 5. Configure GP28 rising edge as dormant wakeup source
    gpio_set_dormant_irq_enabled(PIR_PIN, GPIO_IRQ_EDGE_RISE, true);

    // 6. Enter dormant — CPU halts here until PIR fires (~1mA total)
    xosc_dormant();
}

static void exit_dormant(void) {
    // 1. Full clock restore — PLLs + all derived clocks (clk_sys, clk_peri,
    //    clk_usb, clk_adc). Using clocks_init() is critical: manual pll_init +
    //    set_sys_clock_pll only restores clk_sys and leaves clk_peri/clk_usb
    //    running at wrong frequencies after repeated wake cycles.
    clocks_init();

    // 2. Clear dormant IRQ
    gpio_acknowledge_irq(PIR_PIN, GPIO_IRQ_EDGE_RISE);
    gpio_set_dormant_irq_enabled(PIR_PIN, GPIO_IRQ_EDGE_RISE, false);

    // 3. CYW43 MUST be first peripheral re-init on Pico W
    cyw43_arch_init();

    // 4. I2C0 (OLED)
    i2c_init(i2c0, 400 * 1000);
    gpio_set_function(16, GPIO_FUNC_I2C);
    gpio_set_function(17, GPIO_FUNC_I2C);
    gpio_pull_up(16);
    gpio_pull_up(17);

    // 5. All other peripherals
    oled_init();
    rgb_init();
    encoder_init();
    button_init();
    buzzer_init();

    // 6. PIR pin
    gpio_init(PIR_PIN);
    gpio_set_dir(PIR_PIN, GPIO_IN);
    gpio_pull_down(PIR_PIN);
}

// ─── Main ──────────────────────────────────────────────────────────────────────

int main(void) {
    stdio_init_all();

    // CYW43 arch init — MUST come before any other peripheral init on Pico W
    cyw43_arch_init();
    wifi_cache_load();   // restore BSSID+IP from flash → fast reconnect on first press

    // I2C0: OLED (SDA=GP16, SCL=GP17)
    i2c_init(i2c0, 400 * 1000);
    gpio_set_function(16, GPIO_FUNC_I2C);
    gpio_set_function(17, GPIO_FUNC_I2C);
    gpio_pull_up(16);
    gpio_pull_up(17);
    oled_init();
    oled_print("Food Menu", "Starting...", "", "");

    rgb_init();
    rgb_write(0, 0, 0);  // keep LED off
    encoder_init();
    button_init();
    buzzer_init();

    // PIR sensor: GP28, active-high, no pull (AS312 drives the pin)
    gpio_init(PIR_PIN);
    gpio_set_dir(PIR_PIN, GPIO_IN);
    gpio_pull_down(PIR_PIN);

    uint32_t seed = 42;
    memset(&live_data, 0, sizeof(live_data));

    DailyMenu menu;
    generate_menu(seed, NULL, &menu);
    menu_draw(&menu);

    // UI state
    UiState ui_state          = UI_DAILY_MENU;
    int     browse_cursor     = 0;
    int     browse_scroll     = 0;
    int     selected_ingr     = 0;
    int     selected_cat      = 0;

    // Button press timing
    bool     last_pressed    = false;
    bool     press_active    = false;
    uint32_t press_start_ms  = 0;

    // OLED timeout
    bool     oled_on         = true;
    uint32_t last_activity_ms = to_ms_since_boot(get_absolute_time());

    // Category title snippets for food list header
    static const char *cat_short[4] = {"Bkfst", "Curry", "Snack", "Dsrt"};

    while (true) {
        sleep_ms(10);
        uint32_t now_ms = to_ms_since_boot(get_absolute_time());

        // ── Browse sub-screen timeout → back to daily menu ────────────────────
        if (ui_state != UI_DAILY_MENU && (now_ms - last_activity_ms) >= BROWSE_TIMEOUT_MS) {
            ui_state = UI_DAILY_MENU;
            menu_draw(&menu);
        }

        // ── OLED timeout → dormant sleep, wake on PIR ─────────────────────────
        if (oled_on && (now_ms - last_activity_ms) >= OLED_TIMEOUT_MS) {
            oled_on = false;
            enter_dormant();        // halts here until PIR fires
            exit_dormant();         // clocks + peripherals restored
            oled_on = true;
            last_activity_ms = to_ms_since_boot(get_absolute_time());
            menu_draw(&menu);
        }

        // ── Encoder rotation ───────────────────────────────────────────────────
        int delta = encoder_get_delta();
        if (delta != 0) {
            last_activity_ms = now_ms;
            if (!oled_on) { oled_power(true); oled_on = true; menu_draw(&menu); }
            switch (ui_state) {
                case UI_DAILY_MENU: {
                    seed = (uint32_t)((int32_t)seed + delta);
                    generate_menu(seed, has_live ? &live_data : NULL, &menu);
                    menu_draw(&menu);
                    break;
                }
                case UI_INGREDIENT_LIST: {
                    browse_cursor += delta;
                    if (browse_cursor < 0) browse_cursor = 0;
                    if (browse_cursor >= browse_ingr.count) browse_cursor = browse_ingr.count - 1;
                    // scroll window: keep cursor visible in pages 1-7 (7 slots)
                    if (browse_cursor < browse_scroll) browse_scroll = browse_cursor;
                    if (browse_cursor >= browse_scroll + 7) browse_scroll = browse_cursor - 6;
                    browse_draw_ingredients(&browse_ingr, browse_cursor, browse_scroll);
                    break;
                }
                case UI_CATEGORY_SELECT: {
                    selected_cat += delta;
                    if (selected_cat < 0) selected_cat = 0;
                    if (selected_cat > 3) selected_cat = 3;
                    browse_draw_categories(browse_ingr.items[selected_ingr], selected_cat);
                    break;
                }
                case UI_FOOD_LIST: {
                    browse_cursor += delta;
                    if (browse_cursor < 0) browse_cursor = 0;
                    if (browse_cursor >= browse_foods.count && browse_foods.count > 0)
                        browse_cursor = browse_foods.count - 1;
                    if (browse_cursor < browse_scroll) browse_scroll = browse_cursor;
                    if (browse_cursor >= browse_scroll + 7) browse_scroll = browse_cursor - 6;
                    char title[22];
                    snprintf(title, sizeof(title), "%.10s>%s",
                             browse_ingr.items[selected_ingr], cat_short[selected_cat]);
                    browse_draw_foods(title, &browse_foods, browse_cursor, browse_scroll);
                    break;
                }
            }
        }

        // ── Button press detection ─────────────────────────────────────────────
        bool pressed = button_is_pressed();

        // Rising edge: start timing
        if (pressed && !last_pressed) {
            press_start_ms = to_ms_since_boot(get_absolute_time());
            press_active   = true;
        }

        // Falling edge: classify and dispatch
        if (!pressed && last_pressed && press_active) {
            press_active = false;
            uint32_t held_ms = now_ms - press_start_ms;
            bool is_long = (held_ms >= LONG_PRESS_MS);
            last_activity_ms = now_ms;
            if (!oled_on) { oled_power(true); oled_on = true; menu_draw(&menu); }

            // Quick beep
            buzzer_on(); sleep_ms(BEEP_MS); buzzer_off();

            if (is_long) {
                // ── Long press: enter browse or return to daily menu ───────────
                if (ui_state == UI_DAILY_MENU) {
                    if (!ensure_wifi()) {
                        generate_menu(seed, has_live ? &live_data : NULL, &menu);
                        menu_draw(&menu);
                        last_pressed = pressed;
                        continue;
                    }
                    if (browse_raw == NULL) oled_print("Browse", "Fetching...", "", "");
                    if (browse_raw != NULL || do_fetch_browse()) {
                        browse_cursor = 0;
                        browse_scroll = 0;
                        ui_state = UI_INGREDIENT_LIST;
                        browse_draw_ingredients(&browse_ingr, browse_cursor, browse_scroll);
                    } else {
                        oled_print("Browse failed", "Check server", "", "");
                        sleep_ms(1500);
                        menu_draw(&menu);
                    }
                } else {
                    // Any sub-screen: go back to daily menu
                    ui_state = UI_DAILY_MENU;
                    menu_draw(&menu);
                }

            } else {
                // ── Short press: context-dependent action ─────────────────────
                switch (ui_state) {
                    case UI_DAILY_MENU: {
                        if (!ensure_wifi()) {
                            generate_menu(seed, has_live ? &live_data : NULL, &menu);
                            menu_draw(&menu);
                            break;
                        }
                        bool fetched = false;
                        for (int attempt = 1; attempt <= FETCH_ATTEMPTS; attempt++) {
                            char msg[24];
                            snprintf(msg, sizeof(msg), "Fetch %d/%d  (%ds)",
                                     attempt, FETCH_ATTEMPTS, FETCH_TIMEOUT / 1000);
                            oled_print(msg, "", "", "");
                            static MenuData tmp;
                            if (do_fetch(&tmp)) {
                                live_data = tmp;
                                has_live  = true;
                                fetched   = true;
                                break;
                            }
                        }
                        if (fetched) {
                            char ok[24];
                            snprintf(ok, sizeof(ok), "B:%d C:%d S:%d D:%d",
                                     live_data.breakfast_count, live_data.curries_count,
                                     live_data.snacks_count,    live_data.desserts_count);
                            oled_print("Live menu OK!", ok, "", "");
                            sleep_ms(2000);
                            generate_menu(seed, &live_data, &menu);
                            menu_draw(&menu);
                        } else {
                            wifi_disconnect();
                            wifi_connected = false;
                            wifi_cache_clear();   // stale IP likely — force full reconnect
                            oled_print("Server unreach.", "WiFi off", "Offline menu", "");
                            sleep_ms(2000);
                            generate_menu(seed, has_live ? &live_data : NULL, &menu);
                            menu_draw(&menu);
                        }
                        break;
                    }
                    case UI_INGREDIENT_LIST: {
                        selected_ingr = browse_cursor;
                        selected_cat  = 0;
                        ui_state = UI_CATEGORY_SELECT;
                        browse_draw_categories(browse_ingr.items[selected_ingr], selected_cat);
                        break;
                    }
                    case UI_CATEGORY_SELECT: {
                        // Parse foods for selected ingredient + category
                        browse_parse_foods(browse_raw, browse_ingr.items[selected_ingr],
                                           selected_cat, &browse_foods);
                        browse_cursor = 0;
                        browse_scroll = 0;
                        ui_state = UI_FOOD_LIST;
                        char title[22];
                        snprintf(title, sizeof(title), "%.10s>%s",
                                 browse_ingr.items[selected_ingr], cat_short[selected_cat]);
                        browse_draw_foods(title, &browse_foods, browse_cursor, browse_scroll);
                        break;
                    }
                    case UI_FOOD_LIST: {
                        if (browse_foods.count > 0) {
                            // Set selected food as today's pick for that category
                            const char *food = browse_foods.items[browse_cursor];
                            switch (selected_cat) {
                                case 0: strncpy(menu.breakfast, food, MENU_ITEM_LEN - 1); break;
                                case 1: strncpy(menu.curry,     food, MENU_ITEM_LEN - 1); break;
                                case 2: strncpy(menu.snack,     food, MENU_ITEM_LEN - 1); break;
                                case 3: strncpy(menu.dessert,   food, MENU_ITEM_LEN - 1); break;
                            }
                        }
                        ui_state = UI_DAILY_MENU;
                        menu_draw(&menu);
                        break;
                    }
                }
            }
        }

        last_pressed = pressed;
    }
}
