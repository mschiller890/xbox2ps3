#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "controller_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Apply a standard BLE Battery Level value. Reject reserved values >100. */
bool xbox_apply_battery_percent(xbox_raw_state_t *state, uint8_t percent);

/* Report IDs used by the Xbox One S (model 1708) over Bluetooth Classic HID. */
#define XBOX_REPORT_ID_INPUT   1u
#define XBOX_REPORT_ID_GUIDE   2u
#define XBOX_REPORT_ID_BATTERY 4u

/* Minimum payload accepted by the parser (bytes after the report ID).
 * Real Xbox One S Bluetooth payloads are 15 bytes (legacy 16-byte packet)
 * or 16+ bytes (newer 17+ byte packet); 14 is tolerated so the hat/button
 * byte still parses if the trailing L3/R3 byte is missing. */
#define XBOX_INPUT_MIN_LEN     14u

typedef enum {
    XBOX_PARSE_OK = 0,
    XBOX_PARSE_IGNORED,      /* known report but not an input state update */
    XBOX_PARSE_BAD_ARG,
    XBOX_PARSE_SHORT,
} xbox_parse_result_t;

/* Clear all raw state fields. */
void xbox_raw_state_reset(xbox_raw_state_t *state);

/*
 * Parse one HID input report.  `report_id` is supplied separately (esp_hidh
 * strips it from the payload); `data`/`len` contain the payload only.
 * Returns XBOX_PARSE_OK for report ID 1, XBOX_PARSE_IGNORED for valid
 * guide/battery reports that were applied, and an error for short/invalid data.
 */
xbox_parse_result_t xbox_hid_parse_report(uint8_t report_id, const uint8_t *data,
                                          size_t len, xbox_raw_state_t *state);

/* Decode a raw 4-byte D-pad hat value into CTRL_BTN_DPAD_* bits. */
uint32_t xbox_dpad_hat_to_buttons(uint8_t hat);

#ifdef __cplusplus
}
#endif
