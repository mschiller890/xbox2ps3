# BT/PHY require Wi-Fi type headers even for a Bluetooth-only application.
# IDF 5.5.7's disabled-Wi-Fi branch still compiles netif Wi-Fi bindings.
# Provide headers only: no driver, supplicant, binary blobs, or initialization.
idf_component_register(INCLUDE_DIRS "$ENV{IDF_PATH}/components/esp_wifi/include" REQUIRES esp_event esp_netif)
