#pragma once

#include <stdbool.h>
#include <stdint.h>

void host_stubs_set_time_us(int64_t us);
void host_stubs_set_free_heap(uint32_t bytes);
void host_stubs_set_chip_revision(int revision);
void host_stubs_set_temperature_c(float celsius);
void host_stubs_set_temperature_available(bool available);
void host_stubs_reset(void);
