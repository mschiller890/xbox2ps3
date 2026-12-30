#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "rumble.h"
#include "esp_err.h"
#include "esp_gap_bt_api.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Initialise esp_hidh host layer and the reconnect/scan task. Call once after
 * bt_glue_init() (Bluedroid enabled). */
esp_err_t xbox_bt_start(void);

/* Forward Bluetooth GAP events from the central bt_glue callback. */
void xbox_bt_on_gap_event(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param);
void xbox_bt_on_ble_candidate(const uint8_t bda[6], uint8_t addr_type);
void xbox_bt_on_ble_scan_done(void);

/* Serial diagnostic commands */
typedef enum {
    XBOX_TRANSPORT_AUTO = 0,   /* keep saved transport for a known peer */
    XBOX_TRANSPORT_CLASSIC,
    XBOX_TRANSPORT_BLE,
} xbox_transport_req_t;

void xbox_bt_request_scan(void);
void xbox_bt_request_connect(const uint8_t bda[6],
                             xbox_transport_req_t transport, uint8_t addr_type);
void xbox_bt_request_forget(void);
void xbox_bt_request_disconnect(void);
bool xbox_bt_is_connected(void);
bool xbox_bt_has_target(uint8_t out_bda[6]);
bool xbox_bt_bda_is_target(const uint8_t bda[6]);

/* Temporarily hold off Xbox Classic inquiry while a PS3 registration/HID
 * handshake is in progress.  The inquiry scan shares the single BR/EDR radio
 * and was delaying PS3 L2CAP setup by several seconds. */
void xbox_bt_set_inquiry_paused(bool paused);
/* Task-side temporary BLE close for initial PS3 setup; bonds are retained. */
void xbox_bt_prepare_ps3_registration(void);
bool xbox_bt_submit_rumble(uint8_t report_id, const uint8_t *data, size_t len);
void xbox_bt_stop_rumble(void);
void xbox_bt_get_rumble(rumble_state_t *out);

#ifdef __cplusplus
}
#endif
