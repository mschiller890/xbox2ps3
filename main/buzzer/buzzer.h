#pragma once

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Start the dedicated buzzer notification task (low priority, never called
 * from Bluetooth callbacks).  Returns ESP_OK when disabled at build time or
 * when the output was configured, and an error when the output could not be
 * configured (the rest of the bridge continues to work). */
esp_err_t buzzer_start(void);

/* Global runtime sound enable.  Disabling immediately silences the output
 * and discards further notification events until re-enabled. */
void buzzer_set_sounds_enabled(bool enabled);
bool buzzer_get_sounds_enabled(void);

/* Queue one short test beep (used by the serial 'beep' command). */
void buzzer_request_test_tone(void);

#ifdef __cplusplus
}
#endif
