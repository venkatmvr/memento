#pragma once
#include "menu.h"
#include <stddef.h>
#include <stdbool.h>

// HTTP GET using lwIP raw TCP API
// Returns bytes read (>0) on success, -1 on timeout/error
int http_fetch(const char *ip, uint16_t port, const char *path,
               char *buf, size_t buflen, uint32_t timeout_ms);

// Parse packed menu response body into MenuData
// Returns true if at least one breakfast item was parsed
bool http_parse_menu(const char *body, MenuData *out);
