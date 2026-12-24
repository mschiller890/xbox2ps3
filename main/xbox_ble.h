#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

esp_err_t xbox_ble_init(void);
bool xbox_ble_ready(void);
esp_err_t xbox_ble_scan_start(void);
void xbox_ble_scan_stop(void);
/* Ordinary BLE connection interval request, in 1.25 ms units. */
esp_err_t xbox_ble_request_interval(uint16_t units);
