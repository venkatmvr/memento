#pragma once
#include <stddef.h>

// Blocking HTTP GET.
// Stores response body (null-terminated) in buf.
// Returns number of bytes received, or -1 on error.
int http_get(const char *url, char *buf, size_t buflen, int timeout_ms);

// Blocking HTTP POST with JSON body.
// bearer_token: added as "Authorization: Bearer <token>" — pass NULL to skip.
// response_buf: receives response body (null-terminated) — may be NULL.
// Returns HTTP status code (200, 201, …), or -1 on network error.
int http_post(const char *url,
              const char *json_body,
              const char *bearer_token,
              char *response_buf, size_t response_buflen,
              int timeout_ms);
