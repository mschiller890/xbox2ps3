#pragma once

#include <stdint.h>
#include "controller_types.h"

#ifdef __cplusplus
extern "C" {
#endif

void controller_mapping_default_config(controller_mapping_config_t *cfg);

/* PS3 wire-width conversion only: retain raw bits 15..8. */
uint8_t controller_map_axis(uint16_t raw);

/* Convert raw 10-bit trigger value to 0..255. */
uint8_t controller_map_trigger(uint16_t raw_10bit);

/* Map raw Xbox state to normalized controller state using config. */
void controller_map_state(const xbox_raw_state_t *raw,
                          const controller_mapping_config_t *cfg,
                          controller_state_t *out);

#ifdef __cplusplus
}
#endif
