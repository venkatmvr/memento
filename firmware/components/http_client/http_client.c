// http_client.c — blocking HTTP GET wrapper around esp_http_client

#include "http_client.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include <string.h>

static const char *TAG = "http_client";

typedef struct {
    char   *buf;
    size_t  buflen;
    size_t  received;
    bool    error;
} fetch_ctx_t;

static esp_err_t http_event_handler(esp_http_client_event_t *evt) {
    fetch_ctx_t *ctx = evt->user_data;
    switch (evt->event_id) {
        case HTTP_EVENT_ON_DATA:
            if (!ctx->error && evt->data_len > 0) {
                size_t space = ctx->buflen - 1 - ctx->received;
                size_t copy  = evt->data_len < space ? evt->data_len : space;
                memcpy(ctx->buf + ctx->received, evt->data, copy);
                ctx->received += copy;
            }
            break;
        case HTTP_EVENT_ERROR:
            ctx->error = true;
            break;
        case HTTP_EVENT_ON_FINISH:
            ctx->buf[ctx->received] = '\0';
            break;
        default:
            break;
    }
    return ESP_OK;
}

int http_get(const char *url, char *buf, size_t buflen, int timeout_ms) {
    fetch_ctx_t ctx = { .buf = buf, .buflen = buflen, .received = 0, .error = false };
    buf[0] = '\0';

    esp_http_client_config_t cfg = {
        .url            = url,
        .timeout_ms     = timeout_ms,
        .event_handler  = http_event_handler,
        .user_data      = &ctx,
        .buffer_size    = 1024,
    };

    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) return -1;

    esp_err_t err = esp_http_client_perform(client);
    int status    = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);

    if (err != ESP_OK || ctx.error || status != 200) {
        ESP_LOGE(TAG, "GET %s failed: err=%d status=%d", url, err, status);
        return -1;
    }

    ESP_LOGI(TAG, "GET %s → %d bytes", url, (int)ctx.received);
    return (int)ctx.received;
}
