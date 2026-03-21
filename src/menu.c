#include "menu.h"
#include "food_data.h"
#include <string.h>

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
