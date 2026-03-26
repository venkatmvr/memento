idf_component_register(
    SRCS "sleep.c"
    INCLUDE_DIRS "."
    REQUIRES esp_hw_support driver freertos esp_rom
)
