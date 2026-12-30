#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* DS3 output report 0x01 (report ID excluded from the payload) carries the
 * four player LEDs in payload byte 9.  Linux hid-sony maps the PS3 player
 * slots to these LED bitmaps:
 *   P1 0x02 (LED1), P2 0x04 (LED2), P3 0x08 (LED3), P4 0x10 (LED4),
 *   P5 0x12 (LED1+LED4), P6 0x14 (LED2+LED4), P7 0x18 (LED3+LED4).
 * Bit 0 and bit 5 are control/off flags and are ignored. */
#define PS3_OUTPUT_LED_REPORT_ID  0x01u
#define PS3_OUTPUT_LED_OFFSET     9u
#define PS3_OUTPUT_LED_MIN_LEN    (PS3_OUTPUT_LED_OFFSET + 1u)
#define PS3_OUTPUT_LED_MASK       0x1Eu

#define PS3_PORT_UNKNOWN          0u
#define PS3_PORT_MIN              1u
#define PS3_PORT_MAX              7u

/* Decode a DS3 LED bitmap into a player port (1..7) or PS3_PORT_UNKNOWN. */
uint8_t ps3_port_from_led_mask(uint8_t led_mask);

/* Decode a DS3 output report (report ID passed separately, payload excludes
 * the report ID).  Returns 1..7 for a recognised LED assignment or 0. */
uint8_t ps3_port_from_output_report(uint8_t report_id,
                                    const uint8_t *data, size_t len);

bool ps3_port_is_valid(uint8_t port);

/* "P1".."P7"; unknown/invalid ports return the safe fallback label "PS3". */
const char *ps3_port_label(uint8_t port);

#ifdef __cplusplus
}
#endif
