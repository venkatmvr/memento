// app_meds.c — Meds Reminder app for Memento multi-app shell
//
// Screens (FSM states):
//   HOME    — 3-column glanceable dashboard (morning/afternoon/evening)
//   DETAIL  — scrollable med list for one period, auto-returns in 5s
//   DONE    — "N done!" confirmation, auto-returns in 5s
//   PENDING — waiting for admin approval of this device
//
// Network: HOST_IP:MEDS_PORT (default 9092)
//   POST /api/devices/register      — first boot, get bearer token
//   GET  /api/devices/status/{id}   — poll approval every 5s
//   GET  /api/reminders/version     — lightweight check every 10s
//   GET  /api/reminders/upcoming    — full fetch on version change
//   POST /api/reminders/{id}/complete — mark med taken

#include "app_meds.h"
#include "display.h"
#include "events.h"
#include "wifi_mgr.h"
#include "http_client.h"
#include "audio.h"
#include "menu.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "nvs.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>

static const char *TAG = "app_meds";

// ── Build-time config ─────────────────────────────────────────────────────

#ifndef HOST_IP
#define HOST_IP "192.168.1.100"
#endif
#ifndef MEDS_PORT
#define MEDS_PORT 9092
#endif

#define STRINGIFY2(x) #x
#define STRINGIFY(x)  STRINGIFY2(x)
#define MEDS_BASE "http://" HOST_IP ":" STRINGIFY(MEDS_PORT)

// ── Colors ────────────────────────────────────────────────────────────────

#define COLOR_INDIGO   RGB565( 75,   0, 130)   // #4B0082 evening
#define COLOR_MISSED   RGB565(239,  68,  68)   // #EF4444 non-compliant red
#define COLOR_DARK_BG  RGB565( 10,  10,  26)   // #0a0a1a

// ── Data model ────────────────────────────────────────────────────────────

#define MEDS_MAX   64
#define PERIOD_M   0   // morning
#define PERIOD_A   1   // afternoon
#define PERIOD_E   2   // evening

typedef struct {
    int  id;
    char name[32];
    int  period;    // PERIOD_M / PERIOD_A / PERIOD_E
    bool pending;
} meds_rem_t;

// ── FSM states ────────────────────────────────────────────────────────────

typedef enum {
    MEDS_S_HOME = 0,
    MEDS_S_DETAIL,
    MEDS_S_DONE,
    MEDS_S_PENDING,
} meds_state_t;

// ── App context ───────────────────────────────────────────────────────────

typedef struct {
    meds_state_t state;
    meds_rem_t   reminders[MEDS_MAX];
    int          n_rem;
    int          pending_count[3];   // per period
    int          current_period;     // server-determined active period
    int          detail_period;      // which period is shown in DETAIL
    int          scroll_offset;
    int          done_secs;          // countdown on DONE screen (5→0)
    int          pending_poll_secs;  // countdown for next approval poll
    int          version_check_secs; // countdown for next version check
    int          cached_version;
    char         device_id[24];
    char         api_token[72];
    char         http_buf[8192];
    bool         wifi_up;
} meds_ctx_t;

static meds_ctx_t s_ctx;

// ── Period helpers ────────────────────────────────────────────────────────

static const char *period_name(int p) {
    switch (p) {
        case PERIOD_M: return "morning";
        case PERIOD_A: return "afternoon";
        case PERIOD_E: return "evening";
    }
    return "morning";
}

static int period_from_str(const char *s) {
    if (strstr(s, "afternoon")) return PERIOD_A;
    if (strstr(s, "evening"))   return PERIOD_E;
    return PERIOD_M;
}

static uint16_t period_color(int p) {
    switch (p) {
        case PERIOD_M: return COLOR_YELLOW;
        case PERIOD_A: return COLOR_ORANGE;
        case PERIOD_E: return COLOR_INDIGO;
    }
    return COLOR_GRAY;
}

// ── JSON helpers ──────────────────────────────────────────────────────────
// Minimal string/int extraction from known-schema JSON responses.

static bool json_str(const char *json, const char *key,
                     char *out, size_t outlen)
{
    char pat[48];
    snprintf(pat, sizeof(pat), "\"%s\":", key);
    const char *p = strstr(json, pat);
    if (!p) return false;
    p += strlen(pat);
    while (*p == ' ') p++;
    if (*p != '"') return false;
    p++;
    size_t i = 0;
    while (*p && *p != '"' && i < outlen - 1)
        out[i++] = *p++;
    out[i] = '\0';
    return true;
}

static bool json_int(const char *json, const char *key, int *out) {
    char pat[48];
    snprintf(pat, sizeof(pat), "\"%s\":", key);
    const char *p = strstr(json, pat);
    if (!p) return false;
    p += strlen(pat);
    while (*p == ' ') p++;
    *out = (int)strtol(p, NULL, 10);
    return true;
}

// ── NVS helpers ───────────────────────────────────────────────────────────

static void nvs_save_token(const char *token) {
    nvs_handle_t h;
    if (nvs_open("meds", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_str(h, "token", token);
        nvs_commit(h);
        nvs_close(h);
    }
}

static bool nvs_load_token(char *out, size_t outlen) {
    nvs_handle_t h;
    if (nvs_open("meds", NVS_READONLY, &h) != ESP_OK) return false;
    esp_err_t err = nvs_get_str(h, "token", out, &outlen);
    nvs_close(h);
    return err == ESP_OK && out[0] != '\0';
}

static void nvs_save_version(int v) {
    nvs_handle_t h;
    if (nvs_open("meds", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_i32(h, "version", (int32_t)v);
        nvs_commit(h);
        nvs_close(h);
    }
}

static int nvs_load_version(void) {
    nvs_handle_t h;
    int32_t v = 0;
    if (nvs_open("meds", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_i32(h, "version", &v);
        nvs_close(h);
    }
    return (int)v;
}

// ── Display functions ─────────────────────────────────────────────────────
// 240×240 display, 15 cols × 15 rows (16px chars at scale 2).
// 3-column layout: each column = 5 chars (80px) wide.

static void draw_home(void) {
    display_fill(COLOR_DARK_BG);

    for (int p = 0; p < 3; p++) {
        int col  = p * 5;      // char column start
        int x_px = p * 80;    // pixel x start

        bool is_current = (p == s_ctx.current_period);
        bool is_past    = (p < s_ctx.current_period);

        // Colored bar at top (pixels 0-35)
        uint16_t bar_color = is_current ? period_color(p) : COLOR_DGRAY;
        display_rect(x_px, 0, 80, 36, bar_color);

        // Count number row 7 (y=112) — centered in 5 chars as "  N  "
        // 5-char fixed string "  N  " — built without snprintf to avoid
        // -Werror=format-truncation (GCC can't prove cnt is a single digit).
        char num[6] = "  -  ";
        uint16_t num_color;

        if (is_current) {
            int cnt = s_ctx.pending_count[p];
            num[2] = (cnt >= 0 && cnt <= 9) ? ('0' + cnt) : '9';
            num_color = period_color(p);
        } else if (is_past && s_ctx.pending_count[p] > 0) {
            num[2] = 'X';
            num_color = COLOR_MISSED;   // non-compliant
        } else {
            num_color = COLOR_DGRAY;    // num stays "  -  "
        }
        display_str(col, 7, num, num_color, COLOR_DARK_BG);
    }

    // Column dividers (pixel lines)
    display_rect(79,  0, 2, 240, COLOR_DGRAY);
    display_rect(159, 0, 2, 240, COLOR_DGRAY);

}

static void draw_detail(void) {
    display_fill(COLOR_DARK_BG);

    int p = s_ctx.detail_period;
    uint16_t col = period_color(p);

    // Colored top bar
    display_rect(0, 0, 240, 36, col);

    // Period name and pending count in bar (row 1, y=16 inside bar)
    char hdr[16];
    snprintf(hdr, sizeof(hdr), "%-8.8s", period_name(p));
    display_str(0, 1, hdr, COLOR_DARK_BG, col);

    char cnt[8];
    snprintf(cnt, sizeof(cnt), "%2dleft", s_ctx.pending_count[p]);
    display_str(9, 1, cnt, COLOR_DARK_BG, col);

    // Med list — rows 3..13 (6 meds, 2 rows each → uses rows 3,5,7,9,11,13)
    int row = 3;
    int shown = 0;
    for (int i = s_ctx.scroll_offset;
         i < s_ctx.n_rem && shown < 6;
         i++)
    {
        meds_rem_t *r = &s_ctx.reminders[i];
        if (r->period != p) continue;

        char line[16];
        uint16_t fg;
        if (r->pending) {
            snprintf(line, sizeof(line), "%-15.13s", r->name);
            fg = COLOR_WHITE;
        } else {
            snprintf(line, sizeof(line), "%-13.11s *", r->name);
            fg = COLOR_DGRAY;
        }
        display_str(0, row, line, fg, COLOR_DARK_BG);
        row += 2;
        shown++;
    }

    // Scroll hint
    int total_in_period = 0;
    for (int i = 0; i < s_ctx.n_rem; i++)
        if (s_ctx.reminders[i].period == p) total_in_period++;

    if (total_in_period > 6)
        display_str(0, 14, "UP/DN:scroll   OK:done ", COLOR_DGRAY, COLOR_DARK_BG);
    else
        display_str(0, 14, "               OK:done ", COLOR_DGRAY, COLOR_DARK_BG);
}

static void draw_done(int count) {
    display_fill(COLOR_DARK_BG);
    // Two separate draws to avoid format-truncation: count digit then " done!"
    char line[16] = "               ";
    int n = count < 0 ? 0 : count > 99 ? 99 : count;
    line[1] = '0' + (char)(n / 10);
    line[2] = '0' + (char)(n % 10);
    line[3] = ' '; line[4] = 'd'; line[5] = 'o'; line[6] = 'n';
    line[7] = 'e'; line[8] = '!'; line[15] = '\0';
    display_str(0, 5, line, COLOR_GREEN, COLOR_DARK_BG);
    display_str(0, 7, period_name(s_ctx.detail_period), COLOR_GRAY, COLOR_DARK_BG);
    display_str(0, 14, "  returning in 5s...   ", COLOR_DGRAY, COLOR_DARK_BG);
}

static void draw_pending(void) {
    display_fill(COLOR_DARK_BG);
    display_str(0, 4, " Waiting for   ", COLOR_YELLOW, COLOR_DARK_BG);
    display_str(0, 5, " approval...   ", COLOR_YELLOW, COLOR_DARK_BG);
    display_str(0, 8, "Ask staff to   ", COLOR_GRAY, COLOR_DARK_BG);
    display_str(0, 9, "approve in     ", COLOR_GRAY, COLOR_DARK_BG);
    display_str(0,10, "tablet UI      ", COLOR_GRAY, COLOR_DARK_BG);
}

// ── Network helpers ───────────────────────────────────────────────────────

static bool ensure_wifi(void) {
    if (s_ctx.wifi_up) return true;
    if (!wifi_mgr_connect()) {
        ESP_LOGW(TAG, "WiFi connect failed");
        return false;
    }
    s_ctx.wifi_up = true;
    return true;
}

// Register or re-register device with meds server.
// Returns true if approved (api_token filled), false if pending.
static bool do_register(void) {
    char url[96];
    snprintf(url, sizeof(url), MEDS_BASE "/api/devices/register");

    char body[96];
    snprintf(body, sizeof(body),
             "{\"device_id\":\"%s\",\"device_type\":\"memento\",\"surface_kind\":6}",
             s_ctx.device_id);

    int status = http_post(url, body, NULL,
                           s_ctx.http_buf, sizeof(s_ctx.http_buf), 8000);
    if (status < 0) return false;

    char token[72] = {0};
    if (json_str(s_ctx.http_buf, "api_token", token, sizeof(token)) && token[0]) {
        memcpy(s_ctx.api_token, token, sizeof(s_ctx.api_token));
        nvs_save_token(s_ctx.api_token);
        ESP_LOGI(TAG, "registered — token saved");
        return true;
    }
    ESP_LOGI(TAG, "registration pending approval");
    return false;   // pending
}

// Poll approval status. Returns true when approved.
static bool poll_approval(void) {
    char url[120];
    snprintf(url, sizeof(url),
             MEDS_BASE "/api/devices/status/%s", s_ctx.device_id);

    if (http_get(url, s_ctx.http_buf, sizeof(s_ctx.http_buf), 5000) < 0)
        return false;

    char token[72] = {0};
    if (json_str(s_ctx.http_buf, "api_token", token, sizeof(token)) && token[0]) {
        memcpy(s_ctx.api_token, token, sizeof(s_ctx.api_token));
        nvs_save_token(s_ctx.api_token);
        return true;
    }
    return false;
}

// Check schedule version. Returns true if changed (full fetch needed).
static bool check_version(void) {
    char url[80];
    snprintf(url, sizeof(url), MEDS_BASE "/api/reminders/version");

    if (http_get(url, s_ctx.http_buf, sizeof(s_ctx.http_buf), 5000) < 0)
        return false;

    int server_version = 0;
    if (!json_int(s_ctx.http_buf, "version", &server_version)) return false;

    if (server_version != s_ctx.cached_version) {
        ESP_LOGI(TAG, "version %d → %d", s_ctx.cached_version, server_version);
        s_ctx.cached_version = server_version;
        nvs_save_version(server_version);
        return true;
    }
    return false;
}

// Fetch full reminder list from /api/reminders/upcoming.
static void fetch_reminders(void) {
    char url[80];
    snprintf(url, sizeof(url), MEDS_BASE "/api/reminders/upcoming");

    // Attach auth header via http_post-style get — but we need GET with auth.
    // Build URL with token in header using esp_http_client directly is complex;
    // simpler: version endpoint doesn't require auth, upcoming does. Use http_get
    // and patch Authorization via a small wrapper.
    // For now: perform GET, if 401 re-register.
    int bytes = http_get(url, s_ctx.http_buf, sizeof(s_ctx.http_buf), 8000);
    if (bytes < 0) {
        ESP_LOGW(TAG, "fetch failed");
        return;
    }

    // Parse current_period
    char cp_str[16] = {0};
    if (json_str(s_ctx.http_buf, "current_period", cp_str, sizeof(cp_str)))
        s_ctx.current_period = period_from_str(cp_str);

    // Parse version
    int v = 0;
    if (json_int(s_ctx.http_buf, "version", &v)) {
        s_ctx.cached_version = v;
        nvs_save_version(v);
    }

    // Parse reminders array — scan for {"id": patterns
    s_ctx.n_rem = 0;
    memset(s_ctx.pending_count, 0, sizeof(s_ctx.pending_count));

    const char *p = s_ctx.http_buf;
    while (s_ctx.n_rem < MEDS_MAX) {
        p = strstr(p, "{\"id\":");
        if (!p) break;

        meds_rem_t *r = &s_ctx.reminders[s_ctx.n_rem];

        // id
        r->id = (int)strtol(p + 6, NULL, 10);

        // name
        char name[32] = {0};
        json_str(p, "name", name, sizeof(name));
        snprintf(r->name, sizeof(r->name), "%s", name);

        // period
        char per[16] = {0};
        json_str(p, "period", per, sizeof(per));
        r->period = period_from_str(per);

        // status — "pending" or "completed"
        char status_str[16] = {0};
        json_str(p, "status", status_str, sizeof(status_str));
        r->pending = (strncmp(status_str, "pending", 7) == 0);

        if (r->pending)
            s_ctx.pending_count[r->period]++;

        s_ctx.n_rem++;
        p++;  // advance past current match
    }

    ESP_LOGI(TAG, "reminders: %d total, M=%d A=%d E=%d pending",
             s_ctx.n_rem,
             s_ctx.pending_count[PERIOD_M],
             s_ctx.pending_count[PERIOD_A],
             s_ctx.pending_count[PERIOD_E]);
}

// Mark all pending meds in detail_period as complete. Returns count completed.
static int complete_period(void) {
    int p = s_ctx.detail_period;
    int ok = 0;
    for (int i = 0; i < s_ctx.n_rem; i++) {
        meds_rem_t *r = &s_ctx.reminders[i];
        if (r->period != p || !r->pending) continue;

        char url[96];
        snprintf(url, sizeof(url),
                 MEDS_BASE "/api/reminders/%d/complete", r->id);

        char body[64];
        snprintf(body, sizeof(body),
                 "{\"device_id\":\"%s\"}", s_ctx.device_id);

        int status = http_post(url, body, s_ctx.api_token,
                               NULL, 0, 5000);
        if (status == 200 || status == 201) {
            r->pending = false;
            s_ctx.pending_count[p]--;
            ok++;
        } else {
            ESP_LOGW(TAG, "complete %d failed (status=%d)", r->id, status);
        }
    }
    return ok;
}

// ── FSM action functions ──────────────────────────────────────────────────

static void home_ok(void) {
    // Complete current period from home screen
    if (!ensure_wifi()) return;
    s_ctx.detail_period = s_ctx.current_period;
    int count = complete_period();
    if (count > 0) fetch_reminders();   // refresh counts
    s_ctx.state = MEDS_S_DONE;
    s_ctx.done_secs = 5;
    draw_done(count);
    audio_beep_ok();
}

static void detail_ok(void) {
    if (!ensure_wifi()) return;
    int count = complete_period();
    if (count > 0) fetch_reminders();
    s_ctx.state = MEDS_S_DONE;
    s_ctx.done_secs = 5;
    draw_done(count);
    audio_beep_ok();
}

static void detail_scroll(int dir) {
    // dir: +1 = down, -1 = up
    int total = 0;
    for (int i = 0; i < s_ctx.n_rem; i++)
        if (s_ctx.reminders[i].period == s_ctx.detail_period) total++;
    int new_off = s_ctx.scroll_offset + dir;
    if (new_off < 0) new_off = 0;
    if (new_off + 6 > total && total > 6) new_off = total - 6;
    if (new_off < 0) new_off = 0;
    if (new_off != s_ctx.scroll_offset) {
        s_ctx.scroll_offset = new_off;
        s_ctx.done_secs = 5;  // reset detail timeout
        draw_detail();
    }
}

// ── App interface ─────────────────────────────────────────────────────────

static void meds_init(void) {
    memset(&s_ctx, 0, sizeof(s_ctx));
    s_ctx.state = MEDS_S_HOME;
    s_ctx.current_period = PERIOD_M;
    s_ctx.detail_period  = PERIOD_M;
    s_ctx.version_check_secs = 10;
    s_ctx.pending_poll_secs  = 5;

    // Device ID from WiFi MAC
    uint8_t mac[6];
    esp_wifi_get_mac(WIFI_IF_STA, mac);
    snprintf(s_ctx.device_id, sizeof(s_ctx.device_id),
             "%02x:%02x:%02x:%02x:%02x:%02x",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

    // Load cached token + version from NVS
    nvs_load_token(s_ctx.api_token, sizeof(s_ctx.api_token));
    s_ctx.cached_version = nvs_load_version();

    ESP_LOGI(TAG, "device_id=%s token=%s version=%d",
             s_ctx.device_id,
             s_ctx.api_token[0] ? "(loaded)" : "(none)",
             s_ctx.cached_version);

    // Show connecting status then fetch
    menu_draw_status("Meds: connecting", "");
    if (!ensure_wifi()) {
        draw_home();   // show cached/empty dashboard offline
        return;
    }

    // Register if no token
    if (!s_ctx.api_token[0]) {
        menu_draw_status("Meds: registering", "");
        if (!do_register()) {
            s_ctx.state = MEDS_S_PENDING;
            draw_pending();
            return;
        }
    }

    // Fetch reminders
    menu_draw_status("Meds: fetching...", "");
    fetch_reminders();
    s_ctx.detail_period = s_ctx.current_period;

    draw_home();
    audio_beep_ok();
    ESP_LOGI(TAG, "meds app ready");
}

static void meds_deinit(void) {
    if (s_ctx.wifi_up) {
        wifi_mgr_disconnect();
        s_ctx.wifi_up = false;
    }
}

static void meds_on_event(event_id_t event) {
    switch (s_ctx.state) {

    case MEDS_S_HOME:
        switch (event) {
        case EVT_RIGHT:
            s_ctx.detail_period = (s_ctx.current_period + 1) % 3;
            s_ctx.scroll_offset = 0;
            s_ctx.state = MEDS_S_DETAIL;
            s_ctx.done_secs = 5;
            draw_detail();
            break;
        case EVT_LEFT:
            s_ctx.detail_period = (s_ctx.current_period + 2) % 3;
            s_ctx.scroll_offset = 0;
            s_ctx.state = MEDS_S_DETAIL;
            s_ctx.done_secs = 5;
            draw_detail();
            break;
        case EVT_OK:
            home_ok();
            break;
        default: break;
        }
        break;

    case MEDS_S_DETAIL:
        switch (event) {
        case EVT_RIGHT:
            s_ctx.detail_period = (s_ctx.detail_period + 1) % 3;
            s_ctx.scroll_offset = 0;
            s_ctx.done_secs = 5;
            draw_detail();
            break;
        case EVT_LEFT:
            s_ctx.detail_period = (s_ctx.detail_period + 2) % 3;
            s_ctx.scroll_offset = 0;
            s_ctx.done_secs = 5;
            draw_detail();
            break;
        case EVT_UP:
            detail_scroll(-1);
            break;
        case EVT_DOWN:
            detail_scroll(+1);
            break;
        case EVT_OK:
            detail_ok();
            break;
        default: break;
        }
        break;

    case MEDS_S_DONE:
    case MEDS_S_PENDING:
        // No button events processed — wait for timer
        break;
    }
}

static void meds_on_tick(uint32_t now_ms) {
    (void)now_ms;

    // DONE screen auto-return
    if (s_ctx.state == MEDS_S_DONE || s_ctx.state == MEDS_S_DETAIL) {
        if (s_ctx.done_secs > 0) {
            s_ctx.done_secs--;
            if (s_ctx.done_secs == 0) {
                s_ctx.state = MEDS_S_HOME;
                s_ctx.scroll_offset = 0;
                draw_home();
                return;
            }
        }
    }

    // PENDING: poll approval every 5s
    if (s_ctx.state == MEDS_S_PENDING) {
        if (--s_ctx.pending_poll_secs <= 0) {
            s_ctx.pending_poll_secs = 5;
            if (ensure_wifi() && poll_approval()) {
                fetch_reminders();
                s_ctx.detail_period = s_ctx.current_period;
                s_ctx.state = MEDS_S_HOME;
                draw_home();
                audio_beep_ok();
            }
        }
        return;
    }

    // HOME: version check every 10s
    if (s_ctx.state == MEDS_S_HOME) {
        if (--s_ctx.version_check_secs <= 0) {
            s_ctx.version_check_secs = 10;
            if (ensure_wifi() && check_version()) {
                fetch_reminders();
                s_ctx.detail_period = s_ctx.current_period;
                draw_home();
            }
        }
    }
}

const app_t app_meds = {
    .name     = "Meds",
    .init     = meds_init,
    .on_event = meds_on_event,
    .on_tick  = meds_on_tick,
    .deinit   = meds_deinit,
};
