#include "menu.h"
#include "food_data.h"
#include "oled.h"
#include <string.h>
#include <stdio.h>

// LCG: same constants as Rust version
static uint32_t lcg(uint32_t seed) {
    return seed * 1664525u + 1013904223u;
}

static void copy_item(char *dst, const char *src) {
    strncpy(dst, src, MENU_ITEM_LEN - 1);
    dst[MENU_ITEM_LEN - 1] = '\0';
}

void generate_menu(uint32_t seed, const MenuData *live, DailyMenu *out) {
    if (live && live->breakfast_count > 0) {
        uint32_t s1 = lcg(seed);
        uint32_t s2 = lcg(s1);
        uint32_t s3 = lcg(s2);
        uint32_t s4 = lcg(s3);
        copy_item(out->breakfast, live->breakfast[s1 % live->breakfast_count]);
        copy_item(out->curry,     live->curries[s2  % live->curries_count]);
        copy_item(out->snack,     live->snacks[s3   % live->snacks_count]);
        copy_item(out->dessert,   live->desserts[s4 % live->desserts_count]);
        uint32_t sc = lcg(seed);
        copy_item(out->condiment, CONDIMENTS[sc % CONDIMENTS_COUNT]);
    } else {
        uint32_t s1 = lcg(seed);
        uint32_t s2 = lcg(s1);
        uint32_t s3 = lcg(s2);
        uint32_t s4 = lcg(s3);
        uint32_t s5 = lcg(s4);
        copy_item(out->breakfast, BREAKFAST[s1  % BREAKFAST_COUNT]);
        copy_item(out->curry,     CURRIES[s2    % CURRIES_COUNT]);
        copy_item(out->condiment, CONDIMENTS[s3 % CONDIMENTS_COUNT]);
        copy_item(out->snack,     SNACKS[s4     % SNACKS_COUNT]);
        copy_item(out->dessert,   DESSERTS[s5   % DESSERTS_COUNT]);
    }
}

bool menu_parse_response(const char *body, MenuData *out) {
    memset(out, 0, sizeof(*out));

    // Format: category_name\n  item\n  item\n  |\n  ---END---
    int  cat        = 0;
    bool first_line = true;
    const char *p   = body;

    while (*p && cat < 4) {
        const char *nl  = strchr(p, '\n');
        size_t      len = nl ? (size_t)(nl - p) : strlen(p);

        char   line[MENU_ITEM_LEN + 2];
        size_t copy = len < sizeof(line) - 1 ? len : sizeof(line) - 1;
        memcpy(line, p, copy);
        while (copy > 0 && (line[copy-1] == '\r' || line[copy-1] == ' '))
            copy--;
        line[copy] = '\0';

        if (strcmp(line, "---END---") == 0) break;

        if (first_line) {
            first_line = false; // skip category header line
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

void menu_draw(const DailyMenu *m) {
    char line[24];
    oled_clear();
    oled_str(0, 0, "Daily Menu");
    snprintf(line, sizeof(line), "M: %.17s", m->breakfast); oled_str(0, 1, line);
    snprintf(line, sizeof(line), "L: %.17s", m->curry);     oled_str(0, 2, line);
    snprintf(line, sizeof(line), "   %.17s", m->condiment); oled_str(0, 3, line);
    snprintf(line, sizeof(line), "S: %.17s", m->snack);     oled_str(0, 5, line);
    snprintf(line, sizeof(line), "D: %.17s", m->dessert);   oled_str(0, 6, line);
    oled_flush();
}

// ─── Browse helpers ────────────────────────────────────────────────────────────

// Read one trimmed line from *p, store in buf (max buflen-1 chars), advance *p past '\n'.
// Returns length of line (0 = empty line, -1 = end of string).
static int next_line(const char **p, char *buf, int buflen) {
    if (!**p) return -1;
    const char *nl = strchr(*p, '\n');
    int len = nl ? (int)(nl - *p) : (int)strlen(*p);
    int copy = len < buflen - 1 ? len : buflen - 1;
    memcpy(buf, *p, copy);
    // trim trailing \r and spaces
    while (copy > 0 && (buf[copy-1] == '\r' || buf[copy-1] == ' ')) copy--;
    buf[copy] = '\0';
    *p = nl ? nl + 1 : *p + len;
    return copy;
}

bool browse_parse_ingredients(const char *body, BrowseIngredients *out) {
    memset(out, 0, sizeof(*out));
    const char *p = body;
    char line[INGREDIENT_LEN + 4];

    // Expect "INGREDIENTS" header first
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

bool browse_parse_foods(const char *body, const char *ingredient, int category, BrowseFoods *out) {
    memset(out, 0, sizeof(*out));
    const char *p = body;
    char line[MENU_ITEM_LEN + 4];

    // Skip past the INGREDIENTS header block (ends with "|\n")
    bool in_header = false;
    while (true) {
        int n = next_line(&p, line, sizeof(line));
        if (n < 0) return false;
        if (strcmp(line, "INGREDIENTS") == 0) { in_header = true; continue; }
        if (in_header && strcmp(line, "|") == 0) break;
    }

    // Find the ingredient block
    bool found = false;
    while (true) {
        int n = next_line(&p, line, sizeof(line));
        if (n < 0) return false;
        if (strcmp(line, "---END---") == 0) return false;
        if (strcmp(line, "~") == 0) continue;
        if (n > 0 && strcmp(line, ingredient) == 0) { found = true; break; }
        // skip this ingredient's 4 category blocks + "~"
        while (true) {
            int m = next_line(&p, line, sizeof(line));
            if (m < 0) return false;
            if (strcmp(line, "~") == 0 || strcmp(line, "---END---") == 0) break;
        }
    }
    if (!found) return false;

    // We're now inside the ingredient block. Skip to the right category.
    // Categories come in order: BREAKFAST(0), CURRIES(1), SNACKS(2), DESSERTS(3)
    int cur_cat = -1;
    while (cur_cat < category) {
        int n = next_line(&p, line, sizeof(line));
        if (n < 0) return false;
        if (strcmp(line, "BREAKFAST") == 0) cur_cat = 0;
        else if (strcmp(line, "CURRIES") == 0) cur_cat = 1;
        else if (strcmp(line, "SNACKS") == 0) cur_cat = 2;
        else if (strcmp(line, "DESSERTS") == 0) cur_cat = 3;
        if (cur_cat == category) break;
        // skip this category's foods (until "|")
        if (cur_cat >= 0) {
            while (true) {
                int m = next_line(&p, line, sizeof(line));
                if (m < 0) return false;
                if (strcmp(line, "|") == 0) break;
            }
            cur_cat = -1; // reset to keep searching
        }
    }

    // Collect foods until "|" or "~" or "---END---"
    while (out->count < FOODS_PER_CAT) {
        int n = next_line(&p, line, sizeof(line));
        if (n < 0) break;
        if (strcmp(line, "|") == 0 || strcmp(line, "~") == 0 || strcmp(line, "---END---") == 0) break;
        if (n > 0) {
            strncpy(out->items[out->count], line, MENU_ITEM_LEN - 1);
            out->items[out->count][MENU_ITEM_LEN - 1] = '\0';
            out->count++;
        }
    }
    return true;  // success even if count==0 (valid ingredient+category with no foods)
}

// ─── Browse draw functions ─────────────────────────────────────────────────────

// Show up to 7 items (pages 1-7), page 0 = title, cursor shows ">"
void browse_draw_ingredients(const BrowseIngredients *list, int cursor, int scroll) {
    char line[24];
    oled_clear();
    oled_str(0, 0, "By Ingredient");
    for (int i = 0; i < 7; i++) {
        int idx = scroll + i;
        if (idx >= list->count) break;
        snprintf(line, sizeof(line), "%c%.18s", idx == cursor ? '>' : ' ', list->items[idx]);
        oled_str(0, i + 1, line);
    }
    oled_flush();
}

void browse_draw_categories(const char *ingredient, int cursor) {
    const char *labels[4] = {"Breakfast", "Curries", "Snacks", "Desserts"};
    char line[24];
    oled_clear();
    snprintf(line, sizeof(line), "%.20s", ingredient);
    oled_str(0, 0, line);
    for (int i = 0; i < 4; i++) {
        snprintf(line, sizeof(line), "%c%s", i == cursor ? '>' : ' ', labels[i]);
        oled_str(0, i + 2, line);
    }
    oled_flush();
}

void browse_draw_foods(const char *title, const BrowseFoods *foods, int cursor, int scroll) {
    char line[24];
    oled_clear();
    snprintf(line, sizeof(line), "%.20s", title);
    oled_str(0, 0, line);
    if (foods->count == 0) {
        oled_str(0, 2, "(none)");
        oled_flush();
        return;
    }
    for (int i = 0; i < 7; i++) {
        int idx = scroll + i;
        if (idx >= foods->count) break;
        snprintf(line, sizeof(line), "%c%.18s", idx == cursor ? '>' : ' ', foods->items[idx]);
        oled_str(0, i + 1, line);
    }
    oled_flush();
}
