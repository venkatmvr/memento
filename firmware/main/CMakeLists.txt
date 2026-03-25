idf_component_register(
    SRCS "main.c" "fsm.c" "menu.c" "app_food.c"
    INCLUDE_DIRS "."
    REQUIRES display buttons wifi_mgr http_client sleep esp_timer nvs_flash
)
