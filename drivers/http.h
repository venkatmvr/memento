#pragma once
#include <stddef.h>
#include <stdint.h>

// HTTP GET using lwIP raw TCP API
// Returns bytes received (>0) on success, -1 on timeout/error
int http_fetch(const char *ip, uint16_t port, const char *path,
               char *buf, size_t buflen, uint32_t timeout_ms);
