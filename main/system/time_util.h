#pragma once

#include <stdint.h>

#include "esp_timer.h"

/* Millisecond tick shared by the Bluetooth, status and display modules. */
static inline uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000ULL);
}
