idf_component_register(
    SRCS "main.c" "fsm.c" "menu.c" "app_food.c" "app_home.c" "app_meds.c" "app_deck.c"
    INCLUDE_DIRS "."
    REQUIRES display buttons wifi_mgr http_client sleep audio ble_hid esp_timer nvs_flash
)

# Mirror credentials here so main.c display strings pick up env-var overrides.
foreach(VAR WIFI_SSID WIFI_PASS HOST_IP HOST_PORT)
    if(DEFINED ENV{${VAR}})
        target_compile_definitions(${COMPONENT_LIB} PRIVATE ${VAR}="$ENV{${VAR}}")
    endif()
endforeach()
if(NOT DEFINED ENV{WIFI_SSID})
    target_compile_definitions(${COMPONENT_LIB} PRIVATE WIFI_SSID="myssid")
endif()
if(NOT DEFINED ENV{HOST_IP})
    target_compile_definitions(${COMPONENT_LIB} PRIVATE HOST_IP="192.168.1.100")
endif()
if(NOT DEFINED ENV{HOST_PORT})
    target_compile_definitions(${COMPONENT_LIB} PRIVATE HOST_PORT=9091)
endif()
# Meds server is always on port 9092
target_compile_definitions(${COMPONENT_LIB} PRIVATE MEDS_PORT=9092)
