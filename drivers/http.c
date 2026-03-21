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

    char req[128];
    snprintf(req, sizeof(req),
        "GET %s HTTP/1.0\r\nHost: pico\r\nConnection: close\r\n\r\n",
        (const char *)ctx->buf);
    size_t req_len = strlen(req);
    tcp_write(pcb, req, (u16_t)req_len, TCP_WRITE_FLAG_COPY);
    tcp_output(pcb);

    memset(ctx->buf, 0, ctx->buflen);
    ctx->received = 0;
    return ERR_OK;
}

int http_fetch(const char *ip_str, uint16_t port, const char *path,
               char *buf, size_t buflen, uint32_t timeout_ms) {
    ip4_addr_t addr;
    if (!ip4addr_aton(ip_str, &addr)) return -1;

    // Store path in buf temporarily (on_connected sends it then clears buf)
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
