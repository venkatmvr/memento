// encoder.c — PIO quadrature decoder on PIO1 SM1
// GP6=A (base), GP7=B (base+1)
// PIO pushes 4-bit transition codes; we decode in C.

#include "encoder.h"
#include "hardware/pio.h"
#include "hardware/gpio.h"
#include "pico/stdlib.h"
#include "quadrature_encoder.pio.h"

#define ENC_PIN_BASE 6   // GP6=A, GP7=B
#define ENC_PIO      pio1
#define ENC_SM       1

// State transition table: index = (prev<<2)|curr, value = delta
// CW:  00→01→11→10→00  (+1 each step)
// CCW: 00→10→11→01→00  (-1 each step)
static const int8_t enc_table[16] = {
     0, -1, +1,  0,
    +1,  0,  0, -1,
    -1,  0,  0, +1,
     0, +1, -1,  0,
};

static int accumulated = 0;

void encoder_init(void) {
    uint offset = pio_add_program(ENC_PIO, &quadrature_encoder_program);
    quadrature_encoder_program_init(ENC_PIO, ENC_SM, offset, ENC_PIN_BASE);
}

void encoder_deinit(void) {
    pio_sm_set_enabled(ENC_PIO, ENC_SM, false);
    pio_sm_unclaim(ENC_PIO, ENC_SM);
    accumulated = 0;
}

int encoder_get_delta(void) {
    // Drain FIFO and accumulate direction
    while (!pio_sm_is_rx_fifo_empty(ENC_PIO, ENC_SM)) {
        uint32_t word = pio_sm_get(ENC_PIO, ENC_SM);
        // PIO: `in pins,2` puts current in ISR[1:0], then `in x,2` shifts
        // left by 2 and places prev in ISR[1:0].
        // Result: bits[3:2] = current, bits[1:0] = previous
        uint8_t cur  = (word >> 2) & 0x3;
        uint8_t prev = word & 0x3;
        accumulated += enc_table[(prev << 2) | cur];
    }
    // 4 transitions per mechanical detent
    int detents = accumulated / 4;
    accumulated -= detents * 4;
    return detents;
}
