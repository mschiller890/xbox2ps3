#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Parse advertising and scan-response AD structures without reading past
 * truncated fields. Require an Xbox name, or Microsoft data plus HID service. */
bool xbox_ble_advertisement_matches(const uint8_t *adv, size_t adv_len,
                                    const uint8_t *response, size_t response_len);
