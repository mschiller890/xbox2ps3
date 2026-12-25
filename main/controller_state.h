#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "controller_types.h"
#include "input_mailbox.h"
#include "latency.h"
#include "xbox_hid_parse.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BRIDGE_MAC_STR_LEN 18
#define BRIDGE_LAST_REPORT_MAX 64

typedef struct {
    latency_snapshot_t latency;
    xbox_raw_state_t raw;
    controller_state_t mapped;
    controller_mapping_config_t config;

    bool xbox_connected;
    bool xbox_hid_open;
    bool ps3_connected;
    bool ps3_enabled;
    bool diag_verbose;

    uint32_t xbox_reports;
    uint32_t xbox_reports_bad;
    uint32_t xbox_guide_reports;
    uint32_t xbox_battery_reports;
    uint32_t ps3_reports_sent;
    uint32_t ps3_feature_gets;
    uint32_t ps3_feature_sets;
    uint32_t ps3_output_reports;
    uint32_t ps3_f4_count;

    uint32_t bt_errors;
    uint32_t reconnect_events;
    uint32_t banners;
    uint32_t xbox_connects;
    uint32_t xbox_disconnects;
    uint32_t ps3_connects;
    uint32_t ps3_disconnects;

    int last_bt_error;
    int last_xbox_close_status;
    int last_ps3_close_status;

    char xbox_mac[BRIDGE_MAC_STR_LEN];
    char ps3_mac[BRIDGE_MAC_STR_LEN];

    uint8_t last_report_id;
    uint16_t last_report_len;
    uint8_t last_report[BRIDGE_LAST_REPORT_MAX];
    uint32_t last_report_ms;
    uint32_t last_input_ms;
    uint32_t forwarded_input_sequence;
    uint32_t forwarding_samples;
    uint32_t forwarding_age_last_ms;
    uint32_t forwarding_age_max_ms;
    uint64_t forwarding_age_total_ms;
    uint32_t forwarding_call_max_ms;
    uint16_t ps3_queue_last;
    uint16_t ps3_queue_max;
    uint32_t ps3_congestion_events;
} bridge_snapshot_t;

void bridge_state_init(void);

/* Feed an Xbox HID report into the shared state and return parser result. */
xbox_parse_result_t bridge_submit_xbox_report(uint8_t report_id,
                                              const uint8_t *data, size_t len,
                                              int64_t received_us);

/* Returns whether the sample preserves a queued digital edge. */
bool bridge_peek_input(input_sample_t *out);
void bridge_ack_input(uint32_t sequence);
void bridge_reset_input_mailbox(void);

void bridge_copy_controller_state(controller_state_t *out);
void bridge_get_snapshot(bridge_snapshot_t *out);
/* BLE battery metadata; does not count as a controller-input timing sample. */
void bridge_set_xbox_battery_percent(uint8_t percent);

/* Local RX-to-HID-submission timing, not Bluetooth delivery/PS3 acceptance. */
void bridge_note_ps3_forwarding(uint32_t sequence, uint32_t received_ms,
                                uint32_t submitted_ms, uint32_t call_ms);
void bridge_note_ps3_queue(uint16_t queued);
void bridge_note_ps3_congestion(void);

void bridge_set_config(const controller_mapping_config_t *cfg);
void bridge_get_config(controller_mapping_config_t *out);

void bridge_set_xbox_connected(bool connected);
void bridge_set_xbox_hid_open(bool open);
void bridge_set_ps3_connected(bool connected, bool enabled);
void bridge_set_ps3_enabled(bool enabled);
void bridge_set_xbox_mac(const uint8_t bda[6]);
void bridge_set_ps3_mac(const uint8_t bda[6]);
void bridge_note_bt_error(int code);
void bridge_note_reconnect(void);
void bridge_note_banner(void);
void bridge_note_ps3_feature_get(void);
void bridge_note_ps3_feature_set(void);
void bridge_note_ps3_output_report(void);
void bridge_note_ps3_f4(void);
void bridge_note_ps3_report_sent(void);
void bridge_note_ps3_close_status(int status);
void bridge_note_xbox_close_status(int status);
void bridge_set_diag_verbose(bool verbose);
bool bridge_get_diag_verbose(void);

/* Format a Bluetooth address as "aa:bb:cc:dd:ee:ff" (bda order as ESP-IDF). */
void bridge_bda_to_str(const uint8_t bda[6], char out[BRIDGE_MAC_STR_LEN]);

#ifdef __cplusplus
}
#endif
