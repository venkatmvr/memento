#pragma once
#include <stdint.h>
#include <stdbool.h>

#define MENU_ITEM_LEN 21
#define MENU_LIST_CAP 30

typedef struct {
    char breakfast[MENU_ITEM_LEN];
    char curry[MENU_ITEM_LEN];
    char condiment[MENU_ITEM_LEN];
    char snack[MENU_ITEM_LEN];
    char dessert[MENU_ITEM_LEN];
} DailyMenu;

typedef struct {
    char breakfast[MENU_LIST_CAP][MENU_ITEM_LEN];
    char curries[MENU_LIST_CAP][MENU_ITEM_LEN];
    char snacks[MENU_LIST_CAP][MENU_ITEM_LEN];
    char desserts[MENU_LIST_CAP][MENU_ITEM_LEN];
    int breakfast_count;
    int curries_count;
    int snacks_count;
    int desserts_count;
} MenuData;

// Generate daily menu from live data (if non-NULL + non-empty) or compiled-in fallback
void generate_menu(uint32_t seed, const MenuData *live, DailyMenu *out);

// Parse packed HTTP response body into MenuData (returns true if any items parsed)
bool menu_parse_response(const char *body, MenuData *out);

// Render DailyMenu to OLED (clears + flushes)
void menu_draw(const DailyMenu *m);
