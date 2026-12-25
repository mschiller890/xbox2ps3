/*
 * Portable controller data types shared by the pure protocol modules and the
 * ESP-IDF glue.  This header must only depend on standard C headers so that
 * the host test-suite can compile the protocol modules with gcc.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Logical (Xbox-style) button bits.  The PS3 formatter maps these to DS3. */
typedef enum {
    CTRL_BTN_A      = (1u << 0),  /* Cross     */
    CTRL_BTN_B      = (1u << 1),  /* Circle    */
    CTRL_BTN_X      = (1u << 2),  /* Square    */
    CTRL_BTN_Y      = (1u << 3),  /* Triangle  */
    CTRL_BTN_LB     = (1u << 4),  /* L1        */
    CTRL_BTN_RB     = (1u << 5),  /* R1        */
    CTRL_BTN_VIEW   = (1u << 6),  /* Select    */
    CTRL_BTN_MENU   = (1u << 7),  /* Start     */
    CTRL_BTN_GUIDE  = (1u << 8),  /* PS button */
    CTRL_BTN_L3     = (1u << 9),
    CTRL_BTN_R3     = (1u << 10),
    CTRL_BTN_DPAD_UP    = (1u << 11),
    CTRL_BTN_DPAD_RIGHT = (1u << 12),
    CTRL_BTN_DPAD_DOWN  = (1u << 13),
    CTRL_BTN_DPAD_LEFT  = (1u << 14),
    CTRL_BTN_SHARE  = (1u << 15), /* Xbox Share / extra button (unused by DS3) */
    CTRL_BTN_LT     = (1u << 16),
    CTRL_BTN_RT     = (1u << 17),
} controller_button_t;

typedef struct {
    uint16_t lx;              /* 0..65535, 0 = up/left, center ~32768 */
    uint16_t ly;
    uint16_t rx;
    uint16_t ry;
    uint16_t lt_raw;          /* 0..1023 */
    uint16_t rt_raw;          /* 0..1023 */
    uint8_t  dpad_hat;        /* 0 = neutral, 1..8 clockwise from up */
    uint32_t buttons;         /* CTRL_BTN_* bits (dpad already expanded) */
    bool     guide;
    bool     valid;           /* at least one input report parsed */

    /* Battery service percentage or coarse HID report 4 (optional). */
    bool     battery_valid;
    uint8_t  battery_capacity; /* 0..3 (critical, low, medium, full) */
    uint8_t  battery_percent;  /* 0..100; report 4 uses a coarse estimate */
    bool     battery_percent_exact;
    bool     battery_power_known;
    bool     battery_charging;
    bool     battery_online;
} xbox_raw_state_t;

typedef struct {
    uint8_t trigger_threshold; /* 0..255, default 24 */
    bool    swap_triggers;
} controller_mapping_config_t;

/* Final normalized controller state (0..255 axes/triggers, center 128). */
typedef struct {
    uint8_t lx;
    uint8_t ly;
    uint8_t rx;
    uint8_t ry;
    uint8_t lt;
    uint8_t rt;
    uint32_t buttons;         /* CTRL_BTN_* bits */
    uint8_t battery_status;   /* DS3: 0..5, 0xEE charging, 0xEF charged; 0 unknown */
} controller_state_t;

void controller_mapping_default_config(controller_mapping_config_t *cfg);
void xbox_raw_state_reset(xbox_raw_state_t *state);

#ifdef __cplusplus
}
#endif
