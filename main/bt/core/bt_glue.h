#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Initialise ESP32 Classic Bluetooth controller, Bluedroid, GAP security,
 * device identity (COD/name) and the SDP DIP record. */
esp_err_t bt_glue_init(void);

/* Once both the Xbox and PS3 links are up, disable Classic inquiry/page scan
 * and stop BLE scanning so the single radio no longer time-slices discovery.
 * Restores the connectable/discoverable scan policy when either link drops. */
void bt_glue_update_radio_scan(void);

#ifdef __cplusplus
}
#endif
