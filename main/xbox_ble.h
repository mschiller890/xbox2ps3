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
/* Force 7.5 ms min/max interval, zero latency, 1 s supervision timeout for the
 * given BLE Xbox controller (safe from ESP_HIDH_OPEN_EVENT). */
esp_err_t xbox_ble_request_fast_interval(const uint8_t bda[6]);
