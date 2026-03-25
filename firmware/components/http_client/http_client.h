#pragma once
#include <stddef.h>

// Blocking HTTP GET.
// Stores response body (null-terminated) in buf.
// Returns number of bytes received, or -1 on error.
int http_get(const char *url, char *buf, size_t buflen, int timeout_ms);
