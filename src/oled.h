#pragma once
#include "hardware/i2c.h"
#include "menu.h"

// SSD1306 128x64 I2C OLED driver
// I2C0, SDA=GP16, SCL=GP17, addr=0x3C

void oled_init(void);
void oled_clear(void);
void oled_flush(void);

// Print character at col (0-20), row (0-7)
void oled_char(int col, int row, char c);

// Print string starting at col/row, truncated to screen width
void oled_str(int col, int row, const char *s);

// Clear display and print up to 4 lines (y spaced 16px)
void oled_print(const char *l0, const char *l1, const char *l2, const char *l3);

// Render 6-row daily menu (10px line spacing)
void oled_draw_menu(const DailyMenu *menu);
