idf_component_register(
    SRCS "main.c" "fsm.c"
    INCLUDE_DIRS "."
    REQUIRES display buttons esp_timer nvs_flash
)
