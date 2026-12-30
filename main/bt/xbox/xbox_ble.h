#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

esp_err_t xbox_ble_init(void);
bool xbox_ble_ready(void);
esp_err_t xbox_ble_scan_start(void);
esp_err_t xbox_ble_scan_stop(void);
/* Ordinary BLE connection interval request, in 1.25 ms units. */
esp_err_t xbox_ble_request_interval(uint16_t units);
/* Ordinary interval for an explicit BLE peer address (safe from GAP/HID
 * callbacks before xbox_bt reports the controller connected). */
esp_err_t xbox_ble_request_interval_for(const uint8_t bda[6], uint16_t units);
