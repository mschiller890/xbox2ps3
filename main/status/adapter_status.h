#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "adapter_events.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Shared, thread-safe snapshot of the adapter's real runtime state.
 * Bluetooth callbacks/tasks only update status and post non-blocking events;
 * the OLED and diagnostics read this snapshot. */

typedef enum {
    ADAPTER_BT_STATE_DISABLED = 0,
    ADAPTER_BT_STATE_INITIALIZING,
    ADAPTER_BT_STATE_READY,
    ADAPTER_BT_STATE_ERROR,
} adapter_bt_state_t;

typedef enum {
    ADAPTER_XBOX_STATE_BLUETOOTH_DISABLED = 0,
    ADAPTER_XBOX_STATE_INITIALIZING,
    ADAPTER_XBOX_STATE_DISCOVERING,
    ADAPTER_XBOX_STATE_WAITING,
    ADAPTER_XBOX_STATE_PAIRING,
    ADAPTER_XBOX_STATE_AUTHENTICATING,
    ADAPTER_XBOX_STATE_CONNECTING,
    ADAPTER_XBOX_STATE_CONNECTED,
    ADAPTER_XBOX_STATE_DISCONNECTED,
    ADAPTER_XBOX_STATE_FAILED,
} adapter_xbox_state_t;

typedef enum {
    ADAPTER_PS3_STATE_INITIALIZING = 0,
    ADAPTER_PS3_STATE_DISCOVERABLE,
    ADAPTER_PS3_STATE_WAITING,
    ADAPTER_PS3_STATE_PAIRING,
    ADAPTER_PS3_STATE_CONNECTING,
    ADAPTER_PS3_STATE_CONNECTED,
    ADAPTER_PS3_STATE_DS3_INITIALIZING,
    ADAPTER_PS3_STATE_P2_READY,
    ADAPTER_PS3_STATE_DISCONNECTED,
    ADAPTER_PS3_STATE_FAILED,
} adapter_ps3_state_t;

typedef enum {
    ADAPTER_INIT_PENDING = 0,
    ADAPTER_INIT_OK,
    ADAPTER_INIT_FAILED,
} adapter_init_state_t;

typedef enum {
    ADAPTER_PERIPH_DISABLED = 0,
    ADAPTER_PERIPH_INITIALIZING,
    ADAPTER_PERIPH_OK,
    ADAPTER_PERIPH_ERROR,
} adapter_periph_state_t;

typedef struct {
    adapter_bt_state_t bt_state;
    adapter_init_state_t init_bt;
    adapter_init_state_t init_xbox_host;
    adapter_init_state_t init_ps3_device;

    adapter_periph_state_t oled_state;
    bool oled_enabled;

    adapter_xbox_state_t xbox_state;
    adapter_ps3_state_t ps3_state;
    bool xbox_connected;
    bool xbox_hid_open;
    bool ps3_connected;       /* HID link established */
    bool ds3_enabled;         /* PS3 feature SET 0xF4 received */
    bool p2_ready;            /* DS3 enabled + input reports actually sent */
    uint8_t ps3_port;         /* 1..7 from DS3 LED report, 0 = not known yet */

    char local_mac[18];
    char xbox_mac[18];
    char ps3_mac[18];

    int32_t last_error_code;
    adapter_source_t last_error_source;
    uint32_t xbox_connects;
    uint32_t xbox_disconnects;
    uint32_t ps3_connects;
    uint32_t ps3_disconnects;
    uint32_t pairing_failures;
    uint32_t error_count;

    uint32_t boot_ms;
    bool startup_finished;
    bool startup_ok;
    bool auto_rotate;
} adapter_status_t;

void adapter_status_init(void);
void adapter_status_get(adapter_status_t *out);

/* Display health.  Never affects Bluetooth state. */
void adapter_status_set_oled(adapter_periph_state_t state);

/* Bluetooth stack and host/device initialization stages. */
void adapter_status_on_bt_initializing(void);
void adapter_status_on_bt_ready(void);
void adapter_status_on_bt_failed(int code);
void adapter_status_set_xbox_host_init(bool ok, int code);
void adapter_status_set_ps3_device_init(bool ok, int code);
void adapter_status_set_startup_finished(bool ok);
void adapter_status_set_auto_rotate(bool enabled);
void adapter_status_set_local_mac(const uint8_t bda[6]);
void adapter_status_set_xbox_mac(const uint8_t bda[6]);
void adapter_status_clear_xbox_mac(void);
void adapter_status_set_ps3_mac(const uint8_t bda[6]);
void adapter_status_clear_ps3_mac(void);

/* Xbox link states. */
void adapter_status_on_xbox_discovery_started(void);
void adapter_status_on_xbox_discovery_stopped(void);
void adapter_status_on_xbox_waiting(void);
void adapter_status_on_xbox_pairing_started(void);
void adapter_status_on_xbox_authenticating(void);
void adapter_status_on_xbox_connecting(void);
void adapter_status_on_xbox_connected(void);
void adapter_status_on_xbox_disconnected(int reason);
void adapter_status_on_xbox_failed(int code, bool pairing_failed);

/* PS3 link and DS3 initialization states. */
void adapter_status_on_ps3_waiting(void);
void adapter_status_on_ps3_discoverable(void);
void adapter_status_on_ps3_pairing_started(void);
void adapter_status_on_ps3_connecting(void);
void adapter_status_on_ps3_link_connected(void);
void adapter_status_on_ps3_disconnected(int reason);
void adapter_status_on_ps3_failed(int code, bool pairing_failed);
void adapter_status_on_ds3_enabled(void);
void adapter_status_on_p2_ready(void);
/* Assigned PS3 player port decoded from the DS3 LED output report.  Invalid
 * or unknown masks are ignored so the last valid assignment is retained. */
void adapter_status_on_ps3_port(uint8_t port);
void adapter_status_reset_ps3_port(void);

void adapter_status_note_error(adapter_source_t source, int code, bool pairing_failed);

const char *adapter_xbox_state_label(adapter_xbox_state_t state);
const char *adapter_ps3_state_label(adapter_ps3_state_t state);
const char *adapter_bt_state_label(adapter_bt_state_t state);
/* Formats the PS3 state for display (e.g. "P3 READY" when the port is known,
 * "READY" before the LED assignment arrives). */
void adapter_ps3_state_text(adapter_ps3_state_t state, uint8_t port,
                            char *out, size_t cap);

#ifdef __cplusplus
}
#endif
