#pragma once
#include <stdint.h>
#include <stdbool.h>

void oled_init(void);
void oled_clear(void);
void oled_flush(void);
void oled_char(int col, int row, char c);
void oled_str(int col, int row, const char *s);

// Print up to 4 lines (clears + flushes)
void oled_print(const char *l0, const char *l1, const char *l2, const char *l3);

// Power OLED on (true) or off (false) via SSD1306 display-on/off command
void oled_power(bool on);
