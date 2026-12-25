#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "esp_gap_bt_api.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Initialise the PS3-compatible HID device (Bluedroid HIDD) and tx task.
 * Call once after bt_glue_init(). */
esp_err_t ps3_bt_start(void);
void ps3_bt_notify_input(void);
void ps3_bt_on_input_rejected(void);
void ps3_bt_set_changes_only(bool on);
bool ps3_bt_get_changes_only(void);
bool ps3_bt_set_period(uint32_t ms);
uint32_t ps3_bt_get_period(void);
void ps3_bt_set_bounded(bool on);
bool ps3_bt_get_bounded(void);
typedef struct {
    bool requested, complete;
    uint32_t requested_slots, actual_slots;
    int request_error, status;
} ps3_qos_state_t;
esp_err_t ps3_bt_request_qos(uint32_t slots);
void ps3_bt_get_qos(ps3_qos_state_t *out);
/* Stack-thread callback: L2CAP dequeued our input SDU (not a radio ACK). */
void ps3_bt_on_input_handoff(uint16_t count);

/* Forward Bluetooth GAP events from the central bt_glue callback. */
void ps3_bt_on_gap_event(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param);

void ps3_bt_request_connect(const uint8_t bda[6]);
void ps3_bt_request_forget(void);
void ps3_bt_request_disconnect(void);
bool ps3_bt_is_connected(void);
/* True while PS3 ACL/HID setup or a PS3 HID link is active. Used by Xbox BLE
 * to avoid forcing the coexisting Classic link into a 7.5 ms stall. */
bool ps3_bt_link_active(void);
bool ps3_bt_is_enabled(void);
bool ps3_bt_is_registered(void);
bool ps3_bt_has_target(uint8_t out_bda[6]);
void ps3_bt_get_local_mac(uint8_t out_bda[6]);

#ifdef __cplusplus
}
#endif

void ps3_bt_on_congestion(bool congested);
