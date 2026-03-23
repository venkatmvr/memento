#pragma once
#include <stdint.h>

// WS2812 single-pixel driver on PIO1 SM0, GP22
void rgb_init(void);
void rgb_deinit(void);
void rgb_write(uint8_t r, uint8_t g, uint8_t b);

// 256-step hue wheel → r,g,b
void rgb_wheel(uint8_t pos, uint8_t *r, uint8_t *g, uint8_t *b);
