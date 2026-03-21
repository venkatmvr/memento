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
