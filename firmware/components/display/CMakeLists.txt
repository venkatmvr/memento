idf_component_register(
    SRCS "display.c"
    INCLUDE_DIRS "."
    REQUIRES driver spi_flash esp_timer
)
