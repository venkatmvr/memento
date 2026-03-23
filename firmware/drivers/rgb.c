// rgb.c — WS2812 single-pixel driver via PIO1 SM0, GP22

#include "rgb.h"
#include "hardware/pio.h"
#include "hardware/clocks.h"
#include "ws2812.pio.h"

#define RGB_PIN      22
#define RGB_PIO      pio1
#define RGB_SM       0
#define RGB_FREQ     800000.f
#define BRIGHTNESS   32   // ~12% of full brightness

static inline uint8_t dim(uint8_t v) {
    return (uint8_t)((uint16_t)v * BRIGHTNESS / 255u);
}

void rgb_init(void) {
    uint offset = pio_add_program(RGB_PIO, &ws2812_program);
    ws2812_program_init(RGB_PIO, RGB_SM, offset, RGB_PIN, RGB_FREQ, false);
}

void rgb_deinit(void) {
    pio_sm_set_enabled(RGB_PIO, RGB_SM, false);
    pio_sm_unclaim(RGB_PIO, RGB_SM);
}

void rgb_write(uint8_t r, uint8_t g, uint8_t b) {
    // WS2812 expects GRB byte order, top 24 bits of 32-bit word
    uint32_t word = ((uint32_t)dim(g) << 24)
                  | ((uint32_t)dim(r) << 16)
                  | ((uint32_t)dim(b) <<  8);
    pio_sm_put_blocking(RGB_PIO, RGB_SM, word);
}

void rgb_wheel(uint8_t pos, uint8_t *r, uint8_t *g, uint8_t *b) {
    uint16_t p = pos;
    if (p < 85) {
        *r = 255 - p * 3; *g = p * 3;       *b = 0;
    } else if (p < 170) {
        p -= 85;
        *r = 0;           *g = 255 - p * 3; *b = p * 3;
    } else {
        p -= 170;
        *r = p * 3;       *g = 0;            *b = 255 - p * 3;
    }
}
