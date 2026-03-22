#pragma once
#include <stdint.h>

// PIO quadrature encoder on PIO1 SM1, GP6=CLK, GP7=DT
// Call encoder_init() once, then encoder_get_delta() each loop.

void encoder_init(void);
void encoder_deinit(void);

// Returns accumulated delta since last call (positive=CW, negative=CCW)
int encoder_get_delta(void);
