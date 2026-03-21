#pragma once
#include <stdint.h>
#include <stddef.h>

#define MENU_ITEM_LEN 21

typedef struct {
    char breakfast[MENU_ITEM_LEN];
    char curry[MENU_ITEM_LEN];
    char condiment[MENU_ITEM_LEN];
    char snack[MENU_ITEM_LEN];
    char dessert[MENU_ITEM_LEN];
} DailyMenu;

// Live menu data fetched from server (up to 30 items per category)
#define MENU_LIST_CAP 30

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

// Generate a daily menu using live data if available (non-NULL and non-empty), else compiled-in
void generate_menu(uint32_t seed, const MenuData *live, DailyMenu *out);
