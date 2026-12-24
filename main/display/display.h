#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    DISPLAY_SCREEN_DASHBOARD = 0,
    DISPLAY_SCREEN_CONNECTIONS,
    DISPLAY_SCREEN_INPUTS,
    DISPLAY_SCREEN_SYSTEM,
    DISPLAY_SCREEN_COUNT
} display_screen_t;

/* Start the low-priority display task.  When CONFIG_BRIDGE_OLED_ENABLED is
 * not set the call records the disabled state and returns immediately. */
esp_err_t display_start(void);

/* Future physical navigation hooks / serial testing hooks. */
void display_request_screen(display_screen_t screen);
void display_next_screen(void);
void display_set_auto_rotate(bool enabled);
bool display_get_auto_rotate(void);

const char *display_screen_name(display_screen_t screen);

#ifdef __cplusplus
}
#endif
