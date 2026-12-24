#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "controller_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PS3_INPUT_REPORT_LEN    49u   /* report ID + 48 data bytes */
#define PS3_FEATURE_REPORT_LEN  64u   /* canonical feature size */

/* Feature report IDs used by the PS3 when talking to a DualShock 3. */
#define PS3_FEATURE_CAPABILITIES 0x01u
#define PS3_FEATURE_PAIRING      0x02u
#define PS3_FEATURE_CALIBRATION  0xEFu
#define PS3_FEATURE_MAC          0xF2u
#define PS3_FEATURE_ENABLE       0xF4u
#define PS3_FEATURE_HOST_MAC     0xF5u
#define PS3_FEATURE_CALIB_F7     0xF7u
#define PS3_FEATURE_STATUS       0xF8u
#define PS3_FEATURE_CONFIG_EE    0xEEu

typedef struct {
    uint8_t local_mac[6];       /* ESP32 Bluetooth MAC (controller MAC) */
    uint8_t host_mac[6];        /* PS3 MAC learned through F5 SET_REPORT */
    bool    host_mac_valid;
    uint8_t ef_selector;        /* 0xA0 default, may be switched to 0xB0 */
    bool    enabled;            /* PS3 sent F4 enable report */
    uint32_t enable_count;
    uint32_t set_report_count;
    uint32_t get_report_count;
} ps3_protocol_ctx_t;

/* DS3-sized descriptor extended with feature IDs and a generic-HID D-pad hat. */
extern const uint8_t ps3_hid_report_descriptor[];
extern const size_t ps3_hid_report_descriptor_len;

void ps3_protocol_init(ps3_protocol_ctx_t *ctx, const uint8_t local_mac[6]);

/* Build the 49-byte DS3 input report (byte 0 is report ID 1). */
void ps3_protocol_build_input_report(const controller_state_t *state,
                                     uint8_t out[PS3_INPUT_REPORT_LEN]);

/* Generic-HID numbering and hat for hosts that have not enabled native DS3. */
void ps3_protocol_build_generic_input_report(const controller_state_t *state,
                                             uint8_t out[PS3_INPUT_REPORT_LEN]);

/*
 * Build the payload (excluding the report ID) for a GET_REPORT feature
 * request.  Returns the payload length, or 0 if the report ID is unsupported.
 */
size_t ps3_protocol_build_feature_report(const ps3_protocol_ctx_t *ctx,
                                         uint8_t report_id,
                                         uint8_t *out, size_t out_cap);

/*
 * Handle a SET_REPORT feature request payload (excluding report ID).
 * Returns true if the report was understood and should be ACKed.
 */
bool ps3_protocol_handle_set_report(ps3_protocol_ctx_t *ctx,
                                    uint8_t report_id,
                                    const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif
