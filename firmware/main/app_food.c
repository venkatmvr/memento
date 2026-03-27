// app_food.c — Food Menu app for Adafruit Memento
// FSM states: DAILY_MENU → INGREDIENT_LIST → CATEGORY_SELECT → FOOD_LIST

#include "app_food.h"
#include "display.h"
#include "esp_log.h"
#include <string.h>
#include <stdio.h>
#include "esp_random.h"

static const char *TAG = "app_food";

static food_ctx_t s_ctx;
static fsm_t      s_fsm;
// Raw browse response body — copied on set_live_data, parsed on demand in act_enter_foods
#define BROWSE_BODY_CAP (32 * 1024)
static char s_browse_body[BROWSE_BODY_CAP];

// ── Scroll helpers ────────────────────────────────────────────────────────

static void scroll_up(int *cursor, int *scroll) {
    if (*cursor > 0) {
        (*cursor)--;
        if (*cursor < *scroll) (*scroll)--;
    }
}

static void scroll_down(int *cursor, int *scroll, int count) {
    if (*cursor < count - 1) {
        (*cursor)++;
        if (*cursor >= *scroll + LIST_VISIBLE) (*scroll)++;
    }
}

// ── FSM actions ───────────────────────────────────────────────────────────

static void act_daily_draw(void *ctx) {
    food_ctx_t *c = ctx;
    generate_menu(c->seed, c->has_live_data ? &c->menu_data : NULL, &c->daily);
    menu_draw(&c->daily, c->seed);
}

static void act_seed_dec(void *ctx) {
    food_ctx_t *c = ctx;
    c->seed--;
    act_daily_draw(ctx);
}

static void act_seed_inc(void *ctx) {
    food_ctx_t *c = ctx;
    c->seed++;
    act_daily_draw(ctx);
}

static void act_enter_ingredients(void *ctx) {
    food_ctx_t *c = ctx;
    c->cursor = 0;
    c->scroll = 0;
    if (c->ingredients.count == 0) {
        // No live data yet; show placeholder
        menu_draw_status("Browse needs WiFi", "Connect in Phase 5");
        // Stay on ingredient list state but show message
    } else {
        browse_draw_ingredients(&c->ingredients, c->cursor, c->scroll);
    }
}

static void act_ing_up(void *ctx) {
    food_ctx_t *c = ctx;
    scroll_up(&c->cursor, &c->scroll);
    browse_draw_ingredients(&c->ingredients, c->cursor, c->scroll);
}

static void act_ing_down(void *ctx) {
    food_ctx_t *c = ctx;
    scroll_down(&c->cursor, &c->scroll, c->ingredients.count);
    browse_draw_ingredients(&c->ingredients, c->cursor, c->scroll);
}

static void act_enter_categories(void *ctx) {
    food_ctx_t *c = ctx;
    c->sel_ingredient = c->cursor;
    c->cursor = 0;
    c->scroll = 0;
    browse_draw_categories(c->ingredients.items[c->sel_ingredient], c->cursor);
}

static void act_cat_up(void *ctx) {
    food_ctx_t *c = ctx;
    if (c->cursor > 0) c->cursor--;
    browse_draw_categories(c->ingredients.items[c->sel_ingredient], c->cursor);
}

static void act_cat_down(void *ctx) {
    food_ctx_t *c = ctx;
    if (c->cursor < 3) c->cursor++;
    browse_draw_categories(c->ingredients.items[c->sel_ingredient], c->cursor);
}

static void act_enter_foods(void *ctx) {
    food_ctx_t *c = ctx;
    c->sel_category = c->cursor;
    c->cursor = 0;
    c->scroll = 0;

    static const char *cat_labels[] = {"Breakfast","Curries","Snacks","Desserts"};
    char title[32];
    snprintf(title, sizeof(title), "%.10s>%.9s",
             c->ingredients.items[c->sel_ingredient],
             cat_labels[c->sel_category]);

    // Parse foods on demand from the stored browse body
    memset(&c->foods, 0, sizeof(c->foods));
    if (s_browse_body[0]) {
        browse_parse_foods(s_browse_body,
                           c->ingredients.items[c->sel_ingredient],
                           c->sel_category,
                           &c->foods);
    }
    browse_draw_foods(title, &c->foods, c->cursor, c->scroll);
}

static void act_food_up(void *ctx) {
    food_ctx_t *c = ctx;
    static const char *cat_labels[] = {"Breakfast","Curries","Snacks","Desserts"};
    char title[32];
    snprintf(title, sizeof(title), "%.10s>%.9s",
             c->ingredients.items[c->sel_ingredient],
             cat_labels[c->sel_category]);
    scroll_up(&c->cursor, &c->scroll);
    browse_draw_foods(title, &c->foods, c->cursor, c->scroll);
}

static void act_food_down(void *ctx) {
    food_ctx_t *c = ctx;
    static const char *cat_labels[] = {"Breakfast","Curries","Snacks","Desserts"};
    char title[32];
    snprintf(title, sizeof(title), "%.10s>%.9s",
             c->ingredients.items[c->sel_ingredient],
             cat_labels[c->sel_category]);
    scroll_down(&c->cursor, &c->scroll, c->foods.count);
    browse_draw_foods(title, &c->foods, c->cursor, c->scroll);
}

static void act_back_to_ingredients(void *ctx) {
    food_ctx_t *c = ctx;
    c->cursor = c->sel_ingredient;
    c->scroll = (c->cursor >= LIST_VISIBLE) ? c->cursor - LIST_VISIBLE + 1 : 0;
    browse_draw_ingredients(&c->ingredients, c->cursor, c->scroll);
}

// ── FSM transition table ──────────────────────────────────────────────────

static const fsm_transition_t food_table[] = {
    // Daily menu
    { FOOD_S_DAILY_MENU,      EVT_LEFT,   FOOD_S_DAILY_MENU,      act_seed_dec,         NULL },
    { FOOD_S_DAILY_MENU,      EVT_RIGHT,  FOOD_S_DAILY_MENU,      act_seed_inc,         NULL },
    { FOOD_S_DAILY_MENU,      EVT_OK,     FOOD_S_INGREDIENT_LIST, act_enter_ingredients,NULL },

    // Ingredient list
    { FOOD_S_INGREDIENT_LIST, EVT_UP,     FOOD_S_INGREDIENT_LIST, act_ing_up,           NULL },
    { FOOD_S_INGREDIENT_LIST, EVT_DOWN,   FOOD_S_INGREDIENT_LIST, act_ing_down,         NULL },
    { FOOD_S_INGREDIENT_LIST, EVT_OK,     FOOD_S_CATEGORY_SELECT, act_enter_categories, NULL },
    { FOOD_S_INGREDIENT_LIST, EVT_LEFT,   FOOD_S_DAILY_MENU,      act_daily_draw,       NULL },

    // Category select
    { FOOD_S_CATEGORY_SELECT, EVT_UP,     FOOD_S_CATEGORY_SELECT, act_cat_up,           NULL },
    { FOOD_S_CATEGORY_SELECT, EVT_DOWN,   FOOD_S_CATEGORY_SELECT, act_cat_down,         NULL },
    { FOOD_S_CATEGORY_SELECT, EVT_OK,     FOOD_S_FOOD_LIST,       act_enter_foods,      NULL },
    { FOOD_S_CATEGORY_SELECT, EVT_LEFT,   FOOD_S_INGREDIENT_LIST, act_back_to_ingredients, NULL },

    // Food list
    { FOOD_S_FOOD_LIST,       EVT_UP,     FOOD_S_FOOD_LIST,       act_food_up,          NULL },
    { FOOD_S_FOOD_LIST,       EVT_DOWN,   FOOD_S_FOOD_LIST,       act_food_down,        NULL },
    { FOOD_S_FOOD_LIST,       EVT_LEFT,   FOOD_S_CATEGORY_SELECT, act_enter_categories, NULL },
};

// ── app_t interface ───────────────────────────────────────────────────────

static void food_init(void) {
    // Reset only navigation state — preserve live data (menu_data, ingredients,
    // has_live_data) which are fetched once at boot and must survive re-init
    // when the user switches back to this app from the home screen.
    s_ctx.cursor         = 0;
    s_ctx.scroll         = 0;
    s_ctx.sel_ingredient = 0;
    s_ctx.sel_category   = 0;
    memset(&s_ctx.foods, 0, sizeof(s_ctx.foods));
    if (s_ctx.seed == 0) s_ctx.seed = esp_random() | 1u;

    fsm_init(&s_fsm, FOOD_S_DAILY_MENU,
             food_table, sizeof(food_table) / sizeof(food_table[0]),
             &s_ctx);

    act_daily_draw(&s_ctx);
    ESP_LOGI(TAG, "food app init, seed=%lu live=%d ingr=%d",
             (unsigned long)s_ctx.seed, s_ctx.has_live_data, s_ctx.ingredients.count);
}

static void food_on_event(event_id_t event) {
    fsm_dispatch(&s_fsm, event);
}

static void food_on_tick(uint32_t now_ms) {
    (void)now_ms;
    // Inactivity timeout handled by main.c shell
}

static void food_deinit(void) {
    // Nothing to clean up yet
}

void app_food_set_live_data(const MenuData *menu, const char *browse_body) {
    if (menu) {
        s_ctx.menu_data     = *menu;
        s_ctx.has_live_data = true;
    }
    if (browse_body && browse_body[0]) {
        strlcpy(s_browse_body, browse_body, BROWSE_BODY_CAP);
        bool ok = browse_parse_ingredients(s_browse_body, &s_ctx.ingredients);
        ESP_LOGI(TAG, "ingredients parsed=%d count=%d", ok, s_ctx.ingredients.count);
    }
    // Redraw current state with live data
    if (fsm_state(&s_fsm) == FOOD_S_DAILY_MENU) {
        act_daily_draw(&s_ctx);
    }
}

const app_t app_food = {
    .name     = "Food Menu",
    .init     = food_init,
    .on_event = food_on_event,
    .on_tick  = food_on_tick,
    .deinit   = food_deinit,
};
