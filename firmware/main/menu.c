// menu.c — menu logic + TFT draw functions for Adafruit Memento

#include "menu.h"
#include "food_data.h"
#include "display.h"
#include <string.h>
#include <stdio.h>

// ── LCG (must match Rust server) ─────────────────────────────────────────

static uint32_t lcg(uint32_t seed) {
    return seed * 1664525u + 1013904223u;
}

static void copy_item(char *dst, const char *src) {
    strncpy(dst, src, MENU_ITEM_LEN - 1);
    dst[MENU_ITEM_LEN - 1] = '\0';
}

// ── generate_menu ─────────────────────────────────────────────────────────

void generate_menu(uint32_t seed, const MenuData *live, DailyMenu *out) {
    if (live && live->breakfast_count > 0) {
        uint32_t s1 = lcg(seed);
        uint32_t s2 = lcg(s1);
        uint32_t s3 = lcg(s2);
        uint32_t s4 = lcg(s3);
        copy_item(out->breakfast, live->breakfast[s1 % live->breakfast_count]);
        copy_item(out->curry,     live->curries  [s2 % live->curries_count]);
        copy_item(out->snack,     live->snacks   [s3 % live->snacks_count]);
        copy_item(out->dessert,   live->desserts [s4 % live->desserts_count]);
        uint32_t sc = lcg(seed);
        copy_item(out->condiment, CONDIMENTS[sc % CONDIMENTS_COUNT]);
    } else {
        uint32_t s1 = lcg(seed);
        uint32_t s2 = lcg(s1);
        uint32_t s3 = lcg(s2);
        uint32_t s4 = lcg(s3);
        uint32_t s5 = lcg(s4);
        copy_item(out->breakfast, BREAKFAST [s1 % BREAKFAST_COUNT]);
        copy_item(out->curry,     CURRIES   [s2 % CURRIES_COUNT]);
        copy_item(out->condiment, CONDIMENTS[s3 % CONDIMENTS_COUNT]);
        copy_item(out->snack,     SNACKS    [s4 % SNACKS_COUNT]);
        copy_item(out->dessert,   DESSERTS  [s5 % DESSERTS_COUNT]);
    }
}

// ── Parse helpers ─────────────────────────────────────────────────────────

static int next_line(const char **p, char *buf, int buflen) {
    if (!**p) return -1;
    const char *nl = strchr(*p, '\n');
    int len  = nl ? (int)(nl - *p) : (int)strlen(*p);
    int copy = len < buflen - 1 ? len : buflen - 1;
    memcpy(buf, *p, copy);
    while (copy > 0 && (buf[copy-1] == '\r' || buf[copy-1] == ' ')) copy--;
    buf[copy] = '\0';
    *p = nl ? nl + 1 : *p + len;
    return copy;
}

bool menu_parse_response(const char *body, MenuData *out) {
    memset(out, 0, sizeof(*out));
    int  cat        = 0;
    bool first_line = true;
    const char *p   = body;

    while (*p && cat < 4) {
        const char *nl  = strchr(p, '\n');
        size_t      len = nl ? (size_t)(nl - p) : strlen(p);
        char   line[MENU_ITEM_LEN + 2];
        size_t copy = len < sizeof(line) - 1 ? len : sizeof(line) - 1;
        memcpy(line, p, copy);
        while (copy > 0 && (line[copy-1] == '\r' || line[copy-1] == ' ')) copy--;
        line[copy] = '\0';

        if (strcmp(line, "---END---") == 0) break;
        if (first_line) {
            first_line = false;
        } else if (strcmp(line, "|") == 0) {
            cat++;
            first_line = true;
        } else if (copy > 0) {
            char (*list)[MENU_ITEM_LEN] = NULL;
            int  *count = NULL;
            switch (cat) {
                case 0: list = out->breakfast; count = &out->breakfast_count; break;
                case 1: list = out->curries;   count = &out->curries_count;   break;
                case 2: list = out->snacks;    count = &out->snacks_count;    break;
                case 3: list = out->desserts;  count = &out->desserts_count;  break;
            }
            if (list && *count < MENU_LIST_CAP) {
                strncpy(list[*count], line, MENU_ITEM_LEN - 1);
                list[*count][MENU_ITEM_LEN - 1] = '\0';
                (*count)++;
            }
        }
        if (!nl) break;
        p = nl + 1;
    }
    return out->breakfast_count > 0;
}

bool browse_parse_ingredients(const char *body, BrowseIngredients *out) {
    memset(out, 0, sizeof(*out));
    const char *p = body;
    char line[INGREDIENT_LEN + 4];
    if (next_line(&p, line, sizeof(line)) < 0) return false;
    if (strcmp(line, "INGREDIENTS") != 0) return false;
    while (out->count < INGREDIENT_CAP) {
        int n = next_line(&p, line, sizeof(line));
        if (n < 0) break;
        if (strcmp(line, "|") == 0) break;
        if (n > 0) {
            strncpy(out->items[out->count], line, INGREDIENT_LEN - 1);
            out->items[out->count][INGREDIENT_LEN - 1] = '\0';
            out->count++;
        }
    }
    return out->count > 0;
}

bool browse_parse_foods(const char *body, const char *ingredient,
                        int category, BrowseFoods *out) {
    memset(out, 0, sizeof(*out));
    const char *p = body;
    char line[MENU_ITEM_LEN + 4];

    // Skip INGREDIENTS header block
    bool in_header = false;
    while (true) {
        int n = next_line(&p, line, sizeof(line));
        if (n < 0) return false;
        if (strcmp(line, "INGREDIENTS") == 0) { in_header = true; continue; }
        if (in_header && strcmp(line, "|") == 0) break;
    }

    // Find ingredient block
    bool found = false;
    while (true) {
        int n = next_line(&p, line, sizeof(line));
        if (n < 0) return false;
        if (strcmp(line, "---END---") == 0) return false;
        if (strcmp(line, "~") == 0) continue;
        if (n > 0 && strcmp(line, ingredient) == 0) { found = true; break; }
        while (true) {
            int m = next_line(&p, line, sizeof(line));
            if (m < 0) return false;
            if (strcmp(line, "~") == 0 || strcmp(line, "---END---") == 0) break;
        }
    }
    if (!found) return false;

    // Skip to correct category
    int cur_cat = -1;
    while (cur_cat < category) {
        int n = next_line(&p, line, sizeof(line));
        if (n < 0) return false;
        if      (strcmp(line, "BREAKFAST") == 0) cur_cat = 0;
        else if (strcmp(line, "CURRIES")   == 0) cur_cat = 1;
        else if (strcmp(line, "SNACKS")    == 0) cur_cat = 2;
        else if (strcmp(line, "DESSERTS")  == 0) cur_cat = 3;
        if (cur_cat == category) break;
        if (cur_cat >= 0) {
            while (true) {
                int m = next_line(&p, line, sizeof(line));
                if (m < 0) return false;
                if (strcmp(line, "|") == 0) break;
            }
            cur_cat = -1;
        }
    }

    // Collect foods
    while (out->count < FOODS_PER_CAT) {
        int n = next_line(&p, line, sizeof(line));
        if (n < 0) break;
        if (strcmp(line, "|") == 0 || strcmp(line, "~") == 0 ||
            strcmp(line, "---END---") == 0) break;
        if (n > 0) {
            strncpy(out->items[out->count], line, MENU_ITEM_LEN - 1);
            out->items[out->count][MENU_ITEM_LEN - 1] = '\0';
            out->count++;
        }
    }
    return true;
}

// ── TFT draw helpers ──────────────────────────────────────────────────────

// Print a row truncated to COLS chars; pad remainder with bg colour.
static void draw_row(int row, const char *text, uint16_t fg, uint16_t bg) {
    char buf[COLS + 1];
    int len = 0;
    while (text[len] && len < COLS) len++;
    memcpy(buf, text, len);
    // Pad to COLS so previous content is overwritten
    while (len < COLS) buf[len++] = ' ';
    buf[COLS] = '\0';
    display_str(0, row, buf, fg, bg);
}


// ── Public draw functions ─────────────────────────────────────────────────

// Category background colors — signify meal type at a glance, no labels needed
#define COLOR_PEACH   RGB565(255, 180, 140)   // Snack
#define COLOR_PURPLE  RGB565(128,   0, 192)   // Dessert

void menu_draw(const DailyMenu *m, uint32_t seed) {
    display_fill(COLOR_BLACK);

    // Row 0: header
    char header[COLS + 1];
    snprintf(header, sizeof(header), "Daily Menu  #%lu", (unsigned long)seed);
    draw_row(0, header, COLOR_CYAN, COLOR_BLACK);

    // Rows 1-3: Breakfast — yellow background
    draw_row(1, m->breakfast, COLOR_BLACK, COLOR_YELLOW);
    draw_row(2, "",           COLOR_BLACK, COLOR_YELLOW);
    draw_row(3, "",           COLOR_BLACK, COLOR_YELLOW);

    // Rows 4-6: Lunch — orange background (curry + condiment)
    draw_row(4, m->curry,     COLOR_BLACK, COLOR_ORANGE);
    draw_row(5, m->condiment, COLOR_BLACK, COLOR_ORANGE);
    draw_row(6, "",           COLOR_BLACK, COLOR_ORANGE);

    // Rows 7-9: Snack — peach background
    draw_row(7, m->snack, COLOR_BLACK, COLOR_PEACH);
    draw_row(8, "",       COLOR_BLACK, COLOR_PEACH);
    draw_row(9, "",       COLOR_BLACK, COLOR_PEACH);

    // Rows 10-12: Dessert — purple background
    draw_row(10, m->dessert, COLOR_WHITE, COLOR_PURPLE);
    draw_row(11, "",         COLOR_WHITE, COLOR_PURPLE);
    draw_row(12, "",         COLOR_WHITE, COLOR_PURPLE);

    // Row 14: hint
    draw_row(14, "<seed>  OK:browse", COLOR_DGRAY, COLOR_BLACK);
}

void browse_draw_ingredients(const BrowseIngredients *list, int cursor, int scroll) {
    display_fill(COLOR_BLACK);
    draw_row(0, "By Ingredient", COLOR_CYAN, COLOR_BLACK);

    char line[COLS + 1];
    for (int i = 0; i < LIST_VISIBLE; i++) {
        int idx = scroll + i;
        if (idx >= list->count) {
            draw_row(2 + i, "", COLOR_BLACK, COLOR_BLACK);
            continue;
        }
        snprintf(line, sizeof(line), "%c%-13s", idx == cursor ? '>' : ' ',
                 list->items[idx]);
        uint16_t fg = (idx == cursor) ? COLOR_GREEN : COLOR_WHITE;
        draw_row(2 + i, line, fg, COLOR_BLACK);
    }
    draw_row(14, "OK:select  SEL:back", COLOR_DGRAY, COLOR_BLACK);
}

void browse_draw_categories(const char *ingredient, int cursor) {
    static const char cats[4][MENU_ITEM_LEN] = {
        "Breakfast", "Curries", "Snacks", "Desserts"
    };
    display_fill(COLOR_BLACK);
    draw_row(0, ingredient, COLOR_CYAN, COLOR_BLACK);

    for (int i = 0; i < 4; i++) {
        char line[COLS + 1];
        snprintf(line, sizeof(line), "%c%.14s", i == cursor ? '>' : ' ', cats[i]);
        uint16_t fg = (i == cursor) ? COLOR_GREEN : COLOR_WHITE;
        draw_row(2 + i, line, fg, COLOR_BLACK);
    }
    draw_row(14, "OK:select  SEL:back", COLOR_DGRAY, COLOR_BLACK);
}

void browse_draw_foods(const char *title, const BrowseFoods *foods,
                       int cursor, int scroll) {
    display_fill(COLOR_BLACK);
    draw_row(0, title, COLOR_CYAN, COLOR_BLACK);

    if (foods->count == 0) {
        draw_row(4,  "(none)",   COLOR_GRAY,  COLOR_BLACK);
        draw_row(14, "SEL:back", COLOR_DGRAY, COLOR_BLACK);
        return;
    }

    char line[COLS + 1];
    for (int i = 0; i < LIST_VISIBLE; i++) {
        int idx = scroll + i;
        if (idx >= foods->count) {
            draw_row(2 + i, "", COLOR_BLACK, COLOR_BLACK);
            continue;
        }
        snprintf(line, sizeof(line), "%c%-13s", idx == cursor ? '>' : ' ',
                 foods->items[idx]);
        uint16_t fg = (idx == cursor) ? COLOR_GREEN : COLOR_WHITE;
        draw_row(2 + i, line, fg, COLOR_BLACK);
    }
    draw_row(14, "SEL:back", COLOR_DGRAY, COLOR_BLACK);
}

void menu_draw_status(const char *line1, const char *line2) {
    display_fill(COLOR_BLACK);
    if (line1) draw_row(5, line1, COLOR_YELLOW, COLOR_BLACK);
    if (line2) draw_row(7, line2, COLOR_WHITE,  COLOR_BLACK);
}
