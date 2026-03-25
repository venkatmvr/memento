#pragma once
#include "app.h"
#include "fsm.h"
#include "menu.h"

// ── Food app FSM states ───────────────────────────────────────────────────
typedef enum {
    FOOD_S_DAILY_MENU = 0,
    FOOD_S_INGREDIENT_LIST,
    FOOD_S_CATEGORY_SELECT,
    FOOD_S_FOOD_LIST,
} food_state_t;

// ── Food app context ──────────────────────────────────────────────────────
typedef struct {
    DailyMenu         daily;
    MenuData          menu_data;      // live data from server (empty = offline)
    BrowseIngredients ingredients;
    BrowseFoods       foods;
    uint32_t          seed;
    int               cursor;
    int               scroll;
    int               sel_ingredient; // index into ingredients.items
    int               sel_category;   // 0-3
    bool              has_live_data;
} food_ctx_t;

// app_t instance — pass to shell
extern const app_t app_food;
