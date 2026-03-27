#pragma once
#include <stdint.h>
#include <stdbool.h>

// ── Memento display pin map ────────────────────────────────────────────────
#define DISPLAY_MOSI    35
#define DISPLAY_SCK     36
#define DISPLAY_CS      39
#define DISPLAY_DC      40
#define DISPLAY_RST     38
#define DISPLAY_BL      45   // backlight — active high

// ── Screen geometry ────────────────────────────────────────────────────────
#define DISPLAY_W       240
#define DISPLAY_H       240

// ── Packed RGB565 colour helpers ───────────────────────────────────────────
#define RGB565(r, g, b) ((uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)))

#define COLOR_BLACK    RGB565(  0,   0,   0)
#define COLOR_WHITE    RGB565(255, 255, 255)
#define COLOR_RED      RGB565(255,   0,   0)
#define COLOR_GREEN    RGB565(  0, 255,   0)
#define COLOR_BLUE     RGB565(  0,   0, 255)
#define COLOR_YELLOW   RGB565(255, 255,   0)
#define COLOR_CYAN     RGB565(  0, 255, 255)
#define COLOR_ORANGE   RGB565(255, 165,   0)
#define COLOR_GRAY     RGB565(128, 128, 128)
#define COLOR_DGRAY    RGB565( 48,  48,  48)

// ── Text layout constants (8x8 font × 2 scale = 16x16 per glyph) ──────────
// At scale=2: 15 cols × 15 rows on 240×240
#define FONT_W          8    // base glyph width  (pixels)
#define FONT_H          8    // base glyph height (pixels)
#define FONT_SCALE      2    // render scale (1 or 2)
#define CHAR_W          (FONT_W * FONT_SCALE)   // 16
#define CHAR_H          (FONT_H * FONT_SCALE)   // 16
#define COLS            (DISPLAY_W / CHAR_W)    // 15
#define ROWS            (DISPLAY_H / CHAR_H)    // 15

// ── API ────────────────────────────────────────────────────────────────────
void display_init(void);
void display_backlight(bool on);

// Fill entire screen with a colour
void display_fill(uint16_t colour);

// Draw a single character at character-grid position (col, row)
void display_char(int col, int row, char c, uint16_t fg, uint16_t bg);

// Draw a single character at pixel coordinates at arbitrary scale.
// scale=2 → 16×16px (normal), scale=4 → 32×32px, scale=6 → 48×48px
void display_char_large(int x_px, int y_px, char c, uint16_t fg, uint16_t bg, int scale);

// Draw a null-terminated string starting at (col, row); wraps at COLS
void display_str(int col, int row, const char *s, uint16_t fg, uint16_t bg);

// Print up to 4 text rows, clearing unused rows to bg.
// Each line is truncated to COLS chars.
void display_print4(const char *l0, const char *l1,
                    const char *l2, const char *l3,
                    uint16_t fg, uint16_t bg);

// Draw a filled rectangle in pixel coordinates
void display_rect(int x, int y, int w, int h, uint16_t colour);

// Set a pixel window and start bulk-writing RGB565 pixels (MSB first)
// Must be followed by display_pixels() call(s) then display_end_write()
void display_begin_write(int x, int y, int w, int h);
void display_pixels(const uint16_t *buf, int count);
void display_end_write(void);
