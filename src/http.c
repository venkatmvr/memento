// http.c — HTTP GET via lwIP raw TCP API + blocking wrapper
//
// lwIP raw API is callback-driven (no threads needed).
// We wrap it in a blocking loop: main polls sleep_ms(10) while callbacks
// set volatile flags. lwIP background IRQ keeps running during sleep.

#include "http.h"
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "lwip/tcp.h"
#include "lwip/ip4_addr.h"
#include <string.h>
#include <stdio.h>

typedef struct {
    struct tcp_pcb *pcb;
    char           *buf;
    size_t          buflen;
    size_t          received;
    volatile bool   done;
    volatile bool   error;
} FetchCtx;

static err_t on_recv(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err) {
    FetchCtx *ctx = (FetchCtx *)arg;
    if (!p || err != ERR_OK) {
        ctx->done = true;
        if (p) pbuf_free(p);
        return ERR_OK;
    }
    // Copy data into buffer
    size_t to_copy = p->tot_len;
    if (ctx->received + to_copy > ctx->buflen - 1)
        to_copy = ctx->buflen - 1 - ctx->received;
    pbuf_copy_partial(p, ctx->buf + ctx->received, (u16_t)to_copy, 0);
    ctx->received += to_copy;
    tcp_recved(pcb, p->tot_len);
    pbuf_free(p);
    return ERR_OK;
}

static void on_err(void *arg, err_t err) {
    (void)err;
    FetchCtx *ctx = (FetchCtx *)arg;
    ctx->error = true;
    ctx->done  = true;
}

static err_t on_connected(void *arg, struct tcp_pcb *pcb, err_t err) {
    FetchCtx *ctx = (FetchCtx *)arg;
    if (err != ERR_OK) { ctx->error = true; ctx->done = true; return err; }

    tcp_recv(pcb, on_recv);

    // Build and send request
    char req[128];
    // Path is stored in pcb's remote_hostname slot (not available here); passed via ctx
    // We embed the request in ctx->buf temporarily (first 128 bytes)
    // Actually: req is local, send it immediately
    snprintf(req, sizeof(req),
        "GET %s HTTP/1.0\r\nHost: food\r\nConnection: close\r\n\r\n",
        (const char *)ctx->buf); // ctx->buf holds path before receive
    // Save path length so we know where receive starts
    size_t path_len = strlen(req);
    tcp_write(pcb, req, (u16_t)path_len, TCP_WRITE_FLAG_COPY);
    tcp_output(pcb);

    // Clear buffer for response data
    memset(ctx->buf, 0, ctx->buflen);
    ctx->received = 0;
    return ERR_OK;
}

int http_fetch(const char *ip_str, uint16_t port, const char *path,
               char *buf, size_t buflen, uint32_t timeout_ms) {
    ip4_addr_t addr;
    if (!ip4addr_aton(ip_str, &addr)) return -1;

    // Store path in buf temporarily (on_connected will send it then clear buf)
    strncpy(buf, path, buflen - 1);
    buf[buflen - 1] = '\0';

    FetchCtx ctx = {
        .buf      = buf,
        .buflen   = buflen,
        .received = 0,
        .done     = false,
        .error    = false,
    };

    cyw43_arch_lwip_begin();
    struct tcp_pcb *pcb = tcp_new_ip_type(IPADDR_TYPE_V4);
    if (!pcb) { cyw43_arch_lwip_end(); return -1; }

    tcp_arg(pcb, &ctx);
    tcp_err(pcb, on_err);
    err_t err = tcp_connect(pcb, &addr, port, on_connected);
    cyw43_arch_lwip_end();

    if (err != ERR_OK) return -1;
    ctx.pcb = pcb;

    // Poll until done or timeout
    absolute_time_t deadline = make_timeout_time_ms(timeout_ms);
    while (!ctx.done) {
        if (absolute_time_diff_us(get_absolute_time(), deadline) <= 0) {
            cyw43_arch_lwip_begin();
            tcp_abort(pcb);
            cyw43_arch_lwip_end();
            return -1;
        }
        sleep_ms(10);
    }

    if (ctx.error) return -1;

    cyw43_arch_lwip_begin();
    tcp_close(pcb);
    cyw43_arch_lwip_end();

    buf[ctx.received] = '\0';
    return (int)ctx.received;
}

bool http_parse_menu(const char *body, MenuData *out) {
    memset(out, 0, sizeof(*out));

    // Format (same as Rust):
    //   category_name\n
    //   item1\n
    //   item2\n
    //   |\n        ← category separator
    //   ---END---
    int cat = 0;
    bool first_line = true;

    const char *p = body;
    while (*p && cat < 4) {
        // Find end of line
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);

        // Strip trailing \r
        char line[MENU_ITEM_LEN + 2];
        size_t copy = len < sizeof(line) - 1 ? len : sizeof(line) - 1;
        memcpy(line, p, copy);
        // Remove trailing \r if present
        while (copy > 0 && (line[copy-1] == '\r' || line[copy-1] == ' '))
            copy--;
        line[copy] = '\0';

        if (strcmp(line, "---END---") == 0) break;

        if (first_line) {
            first_line = false; // skip category header
        } else if (strcmp(line, "|") == 0) {
            cat++;
            first_line = true;
        } else if (copy > 0) {
            char (*list)[MENU_ITEM_LEN] = NULL;
            int  *count = NULL;
            switch (cat) {
                case 0: list = out->breakfast; count = &out->breakfast_count; break;
                case 1: list = out->curries;   count = &out->curries_count;   break;
                case 2: list = out->snacks;    count = &out->snacks_count;    break;
                case 3: list = out->desserts;  count = &out->desserts_count;  break;
            }
            if (list && *count < MENU_LIST_CAP) {
                strncpy(list[*count], line, MENU_ITEM_LEN - 1);
                list[*count][MENU_ITEM_LEN - 1] = '\0';
                (*count)++;
            }
        }

        if (!nl) break;
        p = nl + 1;
    }

    return out->breakfast_count > 0;
}
