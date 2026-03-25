cmake_minimum_required(VERSION 3.13)

set(CMAKE_C_STANDARD 11)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT DEFINED ENV{PICO_SDK_PATH})
    set(PICO_SDK_PATH "$ENV{HOME}/.pico-sdk/sdk/2.2.0" CACHE PATH "Pico SDK path")
else()
    set(PICO_SDK_PATH "$ENV{PICO_SDK_PATH}" CACHE PATH "Pico SDK path")
endif()

set(PICO_BOARD pico_w CACHE STRING "Board type")

include(pico_sdk_import.cmake)

project(picomate C CXX ASM)

pico_sdk_init()

# ── Drivers library — reusable hardware layer ─────────────────────────────────
add_library(drivers STATIC
    drivers/oled.c
    drivers/encoder.c
    drivers/button.c
    drivers/buzzer.c
    drivers/rgb.c
    drivers/wifi.c
    drivers/http.c
)

pico_generate_pio_header(drivers ${CMAKE_CURRENT_SOURCE_DIR}/pio/ws2812.pio)
pico_generate_pio_header(drivers ${CMAKE_CURRENT_SOURCE_DIR}/pio/quadrature_encoder.pio)

target_include_directories(drivers PUBLIC
    drivers/
    ${CMAKE_CURRENT_BINARY_DIR}   # generated PIO headers
    ${CMAKE_CURRENT_SOURCE_DIR}   # lwipopts.h
)

target_link_libraries(drivers PUBLIC
    pico_stdlib
    hardware_i2c
    hardware_pio
    hardware_pwm
    hardware_xosc
    hardware_pll
    hardware_clocks
    hardware_flash
    hardware_sync
    pico_cyw43_arch_lwip_threadsafe_background
)

# ── Application — food menu ───────────────────────────────────────────────────
add_executable(picomate
    app/main.c
    app/menu.c
)

target_include_directories(picomate PRIVATE
    app/
)

target_link_libraries(picomate drivers)

# ── WiFi credentials (pass via cmake -D or flash.sh) ─────────────────────────
# Hard error on placeholders — prevents silent wrong-credential builds.
# Flash with: WIFI_SSID="..." WIFI_PASS="..." HOST_IP="..." ./flash.sh
if(NOT DEFINED WIFI_SSID OR WIFI_SSID STREQUAL "myssid")
    message(FATAL_ERROR "WIFI_SSID not set.\n  Run: WIFI_SSID=\"hunter-2.4\" WIFI_PASS=\"<password>\" HOST_IP=\"192.168.1.195\" ./flash.sh")
endif()
if(NOT DEFINED WIFI_PASS OR WIFI_PASS STREQUAL "mypassword")
    message(FATAL_ERROR "WIFI_PASS not set.\n  Run: WIFI_SSID=\"hunter-2.4\" WIFI_PASS=\"<password>\" HOST_IP=\"192.168.1.195\" ./flash.sh")
endif()
if(NOT DEFINED HOST_IP OR HOST_IP STREQUAL "192.168.1.100")
    message(FATAL_ERROR "HOST_IP not set.\n  Run: WIFI_SSID=\"hunter-2.4\" WIFI_PASS=\"<password>\" HOST_IP=\"192.168.1.195\" ./flash.sh")
endif()
if(NOT DEFINED HOST_PORT)
    set(HOST_PORT "9091")
endif()

# Credentials must reach drivers (wifi.c) AND picomate (main.c)
target_compile_definitions(drivers PUBLIC
    WIFI_SSID="${WIFI_SSID}"
    WIFI_PASS="${WIFI_PASS}"
)

target_compile_definitions(picomate PRIVATE
    HOST_IP="${HOST_IP}"
    HOST_PORT=${HOST_PORT}
    PICO_STDIO_USB_CONNECT_WAIT_TIMEOUT_MS=2000
)

# ── USB stdio ─────────────────────────────────────────────────────────────────
pico_enable_stdio_usb(picomate 1)
pico_enable_stdio_uart(picomate 0)

pico_add_extra_outputs(picomate)
