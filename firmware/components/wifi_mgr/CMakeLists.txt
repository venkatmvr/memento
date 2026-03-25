idf_component_register(
    SRCS "wifi_mgr.c"
    INCLUDE_DIRS "."
    REQUIRES esp_wifi esp_netif nvs_flash esp_event
)

# WiFi credentials — override at build time via env vars:
#   WIFI_SSID=mynet WIFI_PASS=mypass ./flash.sh
foreach(VAR WIFI_SSID WIFI_PASS HOST_IP HOST_PORT)
    if(DEFINED ENV{${VAR}})
        target_compile_definitions(${COMPONENT_LIB} PUBLIC ${VAR}="$ENV{${VAR}}")
    endif()
endforeach()

if(NOT DEFINED ENV{WIFI_SSID})
    target_compile_definitions(${COMPONENT_LIB} PUBLIC WIFI_SSID="myssid")
endif()
if(NOT DEFINED ENV{WIFI_PASS})
    target_compile_definitions(${COMPONENT_LIB} PUBLIC WIFI_PASS="mypassword")
endif()
if(NOT DEFINED ENV{HOST_IP})
    target_compile_definitions(${COMPONENT_LIB} PUBLIC HOST_IP="192.168.1.100")
endif()
if(NOT DEFINED ENV{HOST_PORT})
    target_compile_definitions(${COMPONENT_LIB} PUBLIC HOST_PORT=9091)
endif()
