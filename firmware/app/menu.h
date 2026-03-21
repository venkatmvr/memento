#pragma once
#include <stdint.h>
#include <stdbool.h>

#define MENU_ITEM_LEN  21
#define MENU_LIST_CAP  100

#define INGREDIENT_CAP  30
#define INGREDIENT_LEN  18
#define FOODS_PER_CAT   20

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

typedef struct {
    char items[INGREDIENT_CAP][INGREDIENT_LEN];
    int  count;
} BrowseIngredients;

typedef struct {
    char items[FOODS_PER_CAT][MENU_ITEM_LEN];
    int  count;
} BrowseFoods;

typedef enum {
    UI_DAILY_MENU,
    UI_INGREDIENT_LIST,
    UI_CATEGORY_SELECT,
    UI_FOOD_LIST,
} UiState;

// Generate daily menu from live data (if non-NULL + non-empty) or compiled-in fallback
void generate_menu(uint32_t seed, const MenuData *live, DailyMenu *out);

// Parse packed HTTP response body into MenuData (returns true if any items parsed)
bool menu_parse_response(const char *body, MenuData *out);

// Render DailyMenu to OLED
void menu_draw(const DailyMenu *m);

// Parse INGREDIENTS header block from browse/packed response
bool browse_parse_ingredients(const char *body, BrowseIngredients *out);

// Parse foods for a given ingredient + category (0=breakfast,1=curries,2=snacks,3=desserts)
bool browse_parse_foods(const char *body, const char *ingredient, int category, BrowseFoods *out);

// Draw ingredient list (pages 0-7, cursor+scroll)
void browse_draw_ingredients(const BrowseIngredients *list, int cursor, int scroll);

// Draw category selector for a chosen ingredient
void browse_draw_categories(const char *ingredient, int cursor);

// Draw food list for ingredient+category
void browse_draw_foods(const char *title, const BrowseFoods *foods, int cursor, int scroll);
