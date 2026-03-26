idf_component_register(
    SRCS "ble_hid.c"
    INCLUDE_DIRS "."
    REQUIRES bt nvs_flash log
)
