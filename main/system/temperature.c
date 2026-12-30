#include "temperature.h"

#include <stdint.h>

#include "esp_timer.h"

extern uint8_t temprature_sens_read(void);

#define TEMP_CACHE_PERIOD_US (2LL * 1000LL * 1000LL)

static bool s_valid;
static float s_cached_c;
static int64_t s_read_us;

bool bridge_temperature_read_c(float *out_celsius)
{
    if (!out_celsius) return false;

    int64_t now = esp_timer_get_time();
    if (!s_valid || (now - s_read_us) >= TEMP_CACHE_PERIOD_US) {
        uint8_t raw_f = temprature_sens_read();
        s_cached_c = ((float)raw_f - 32.0f) / 1.8f;
        s_read_us = now;
        s_valid = true;
    }

    *out_celsius = s_cached_c;
    return true;
}
