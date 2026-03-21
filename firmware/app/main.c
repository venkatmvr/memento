// main.c — PicoMate food menu firmware (C SDK + lwIP)
//
// Encoder (PIO1 SM1, GP6/GP7): rotate to cycle daily menus via LCG seed
// Button  (GP26):              press to fetch live menu over WiFi (lazy init)
// WiFi:   off at boot — STA mode enabled only when button is first pressed

#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "hardware/i2c.h"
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

static bool wifi_inited    = false;
static bool wifi_connected = false;

static char resp_buf[1536];

static bool do_fetch(MenuData *live) {
    int n = http_fetch(HOST_IP, HOST_PORT, "/api/menu/packed",
                       resp_buf, sizeof(resp_buf), FETCH_TIMEOUT);
    if (n <= 0) return false;

    const char *sep = strstr(resp_buf, "\r\n\r\n");
    if (!sep) return false;

    return menu_parse_response(sep + 4, live);
}

int main(void) {
    stdio_init_all();

    // CYW43 arch init — MUST come before any other peripheral init on Pico W
    cyw43_arch_init();

    // I2C0: OLED (SDA=GP16, SCL=GP17)
    i2c_init(i2c0, 400 * 1000);
    gpio_set_function(16, GPIO_FUNC_I2C);
    gpio_set_function(17, GPIO_FUNC_I2C);
    gpio_pull_up(16);
    gpio_pull_up(17);
    oled_init();
    oled_print("Food Menu", "Starting...", "", "");

    rgb_init();
    encoder_init();
    button_init();
    buzzer_init();

    uint32_t seed = 42;
    MenuData live_data;
    memset(&live_data, 0, sizeof(live_data));
    bool has_live = false;

    DailyMenu menu;
    generate_menu(seed, NULL, &menu);
    menu_draw(&menu);

    bool last_pressed = false;

    while (true) {
        sleep_ms(10);

        // Encoder: each detent changes the seed → new menu
        int delta = encoder_get_delta();
        if (delta != 0) {
            seed = (uint32_t)((int32_t)seed + delta);
            generate_menu(seed, has_live ? &live_data : NULL, &menu);
            menu_draw(&menu);
            uint8_t r, g, b;
            rgb_wheel((uint8_t)seed, &r, &g, &b);
            rgb_write(r, g, b);
        }

        // Button falling edge → fetch live menu
        bool pressed = button_is_pressed();
        if (pressed && !last_pressed) {
            buzzer_on();

            if (!wifi_connected) {
                if (!wifi_inited) {
                    cyw43_arch_enable_sta_mode();
                    wifi_inited = true;
                }
                oled_print("Connecting...", "Joining AP...", "", "");
                wifi_connected = wifi_connect(WIFI_TIMEOUT);
                if (wifi_connected) {
                    oled_print("WiFi OK", wifi_get_ip(), "", "");
                    sleep_ms(800);
                } else {
                    char errbuf[20];
                    snprintf(errbuf, sizeof(errbuf), "err=%d", wifi_last_err);
                    oled_print("WiFi failed", errbuf, "", "");
                    sleep_ms(1500);
                    generate_menu(seed, has_live ? &live_data : NULL, &menu);
                    menu_draw(&menu);
                    buzzer_off();
                    last_pressed = pressed;
                    continue;
                }
            }

            bool fetched = false;
            for (int attempt = 1; attempt <= FETCH_ATTEMPTS; attempt++) {
                char msg[24];
                snprintf(msg, sizeof(msg), "Fetch %d/%d  (%ds)",
                         attempt, FETCH_ATTEMPTS, FETCH_TIMEOUT / 1000);
                oled_print(msg, "", "", "");

                MenuData tmp;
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
                oled_print("Server unreach.", "WiFi off", "Offline menu", "");
                sleep_ms(2000);
                generate_menu(seed, has_live ? &live_data : NULL, &menu);
                menu_draw(&menu);
            }

            buzzer_off();
        }
        last_pressed = pressed;
    }
}
