#pragma once

#include <stdint.h>

void host_stubs_set_time_us(int64_t us);
void host_stubs_set_free_heap(uint32_t bytes);
void host_stubs_set_chip_revision(int revision);
void host_stubs_reset(void);
