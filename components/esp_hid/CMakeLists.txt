# Override only Bluedroid BLE HID host teardown handling. All other sources
# and headers come from the installed, pinned ESP-IDF component.
include("$ENV{IDF_PATH}/tools/cmake/version.cmake")
if(NOT "${IDF_VERSION_MAJOR}.${IDF_VERSION_MINOR}.${IDF_VERSION_PATCH}" STREQUAL "5.5.7")
    message(FATAL_ERROR "The local BLE HID host fix requires ESP-IDF 5.5.7; review it before upgrading")
endif()
set(upstream "$ENV{IDF_PATH}/components/esp_hid")
idf_component_register(
    SRCS "ble_hidh.c"
        "${upstream}/src/esp_hidd.c"
        "${upstream}/src/esp_hidh.c"
        "${upstream}/src/esp_hid_common.c"
        "${upstream}/src/ble_hidd.c"
        "${upstream}/src/bt_hidh.c"
        "${upstream}/src/bt_hidd.c"
    INCLUDE_DIRS "${upstream}/include"
    PRIV_INCLUDE_DIRS "${upstream}/private"
    REQUIRES esp_event bt)
target_compile_options(${COMPONENT_LIB} PRIVATE "-Wno-format")
