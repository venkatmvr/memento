// wifi.c — CYW43 WiFi connect/disconnect using lwIP threadsafe background arch

#include "wifi.h"
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "lwip/netif.h"
#include <stdio.h>
#include <string.h>

#ifndef WIFI_SSID
#define WIFI_SSID "myssid"
#endif
#ifndef WIFI_PASS
#define WIFI_PASS "mypassword"
#endif

static char ip_str[16] = "0.0.0.0";

void wifi_arch_init(void) {
    cyw43_arch_enable_sta_mode();
}

int wifi_last_err = 0;

bool wifi_connect(uint32_t timeout_ms) {
    int ret = -1;
    for (int i = 0; i < 3 && ret != 0 && ret != 2; i++) {
        if (i > 0) {
            cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);  // clean state before retry
            sleep_ms(500);
        }
        ret = cyw43_arch_wifi_connect_timeout_ms(
            WIFI_SSID, WIFI_PASS, CYW43_AUTH_WPA2_MIXED_PSK, timeout_ms
        );
    }
    wifi_last_err = ret;
    // ret=0 → fully up; ret=2 (CYW43_LINK_NOIP) → joined but DHCP pending — both OK
    if (ret != 0 && ret != 2) return false;

    // Wait for DHCP — poll netif_default for a non-zero IP
    absolute_time_t deadline = make_timeout_time_ms(15000);
    while (!netif_default || ip4_addr_isany_val(*netif_ip4_addr(netif_default))) {
        if (absolute_time_diff_us(get_absolute_time(), deadline) <= 0) {
            wifi_last_err = 2;
            return false;
        }
        sleep_ms(100);
    }
    ip4addr_ntoa_r(netif_ip4_addr(netif_default), ip_str, sizeof(ip_str));
    return true;
}

void wifi_disconnect(void) {
    cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
}

const char *wifi_get_ip(void) {
    return ip_str;
}
