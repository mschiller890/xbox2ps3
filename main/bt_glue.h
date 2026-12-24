#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Initialise ESP32 Classic Bluetooth controller, Bluedroid, GAP security,
 * device identity (COD/name) and the SDP DIP record. */
esp_err_t bt_glue_init(void);

#ifdef __cplusplus
}
#endif
