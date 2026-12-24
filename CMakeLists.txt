cmake_minimum_required(VERSION 3.16)

# Increase the Bluedroid HID device MTU so feature reports of 65+ bytes
# (e.g. GET_REPORT 0x01/0xEF payload = 2 header bytes + 63 data bytes) fit.
add_compile_definitions(HID_DEV_MTU_SIZE=128)

# Only bridge dependencies: prevent unrelated Wi-Fi components entering the link.
set(COMPONENTS main)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(xbox_ps3_bridge)

if(NOT IDF_TARGET STREQUAL "esp32" OR CONFIG_FREERTOS_UNICORE)
    message(FATAL_ERROR "This bridge requires the original dual-core ESP32 with Classic Bluetooth")
endif()
if(CONFIG_ESP_WIFI_ENABLED OR CONFIG_ESP_HOST_WIFI_ENABLED)
    message(FATAL_ERROR "This Bluetooth-only bridge must not enable Wi-Fi")
endif()
