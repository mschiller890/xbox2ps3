#include "adapter_status.h"

#include <stdio.h>
#include <string.h>

#include "adapter_events.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static SemaphoreHandle_t s_lock;
static adapter_status_t s_status;
static bool s_xbox_error_streak;
static bool s_ps3_error_streak;
static bool s_bt_error_streak;

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000ULL);
}

static void lock(void)
{
    if (s_lock) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }
}

static void unlock(void)
{
    if (s_lock) {
        xSemaphoreGive(s_lock);
    }
}

static void format_mac(const uint8_t bda[6], char out[18])
{
    if (!out) return;
    if (!bda) {
        strcpy(out, "--");
        return;
    }
    snprintf(out, 18, "%02X:%02X:%02X:%02X:%02X:%02X",
             bda[0], bda[1], bda[2], bda[3], bda[4], bda[5]);
}

void adapter_status_init(void)
{
    if (!s_lock) {
        s_lock = xSemaphoreCreateMutex();
    }
    lock();
    memset(&s_status, 0, sizeof(s_status));
    s_status.bt_state = ADAPTER_BT_STATE_INITIALIZING;
    s_status.init_bt = ADAPTER_INIT_PENDING;
    s_status.init_xbox_host = ADAPTER_INIT_PENDING;
    s_status.init_ps3_device = ADAPTER_INIT_PENDING;
#ifdef CONFIG_BRIDGE_OLED_ENABLED
    s_status.oled_enabled = true;
    s_status.oled_state = ADAPTER_PERIPH_INITIALIZING;
#else
    s_status.oled_enabled = false;
    s_status.oled_state = ADAPTER_PERIPH_DISABLED;
#endif
#ifdef CONFIG_BRIDGE_BUZZER_ENABLED
    s_status.buzzer_enabled = true;
    s_status.buzzer_state = ADAPTER_PERIPH_INITIALIZING;
#else
    s_status.buzzer_enabled = false;
    s_status.buzzer_state = ADAPTER_PERIPH_DISABLED;
#endif
#ifdef CONFIG_BRIDGE_BUZZER_TYPE_ACTIVE
    s_status.buzzer_passive = false;
#else
    s_status.buzzer_passive = true;
#endif
#ifdef CONFIG_BRIDGE_BUZZER_SOUNDS_ENABLED
    s_status.sounds_enabled = true;
#else
    s_status.sounds_enabled = false;
#endif
#ifdef CONFIG_BRIDGE_SCREEN_ROTATE
    s_status.auto_rotate = true;
#else
    s_status.auto_rotate = false;
#endif
    s_status.xbox_state = ADAPTER_XBOX_STATE_INITIALIZING;
    s_status.ps3_state = ADAPTER_PS3_STATE_INITIALIZING;
    strcpy(s_status.local_mac, "--");
    strcpy(s_status.xbox_mac, "--");
    strcpy(s_status.ps3_mac, "--");
    s_status.last_error_source = ADAPTER_SOURCE_BT;
    s_status.boot_ms = now_ms();
#ifndef CONFIG_BRIDGE_OLED_ENABLED
    /* No physical way to show startup progress; the interface is disabled. */
    s_status.startup_finished = true;
    s_status.startup_ok = true;
#endif
    s_xbox_error_streak = false;
    s_ps3_error_streak = false;
    s_bt_error_streak = false;
    unlock();
}

void adapter_status_get(adapter_status_t *out)
{
    if (!out) return;
    lock();
    *out = s_status;
    unlock();
}

void adapter_status_set_oled(adapter_periph_state_t state)
{
    lock();
    s_status.oled_state = state;
    unlock();
}

void adapter_status_set_buzzer(adapter_periph_state_t state, bool passive, bool enabled)
{
    lock();
    s_status.buzzer_state = state;
    s_status.buzzer_enabled = enabled;
    s_status.buzzer_passive = passive;
    unlock();
}

void adapter_status_set_sounds_enabled(bool enabled)
{
    lock();
    s_status.sounds_enabled = enabled;
    unlock();
}

void adapter_status_on_bt_initializing(void)
{
    lock();
    s_status.bt_state = ADAPTER_BT_STATE_INITIALIZING;
    s_status.init_bt = ADAPTER_INIT_PENDING;
    unlock();
    adapter_events_post(ADAPTER_EVT_BT_INITIALIZING, ADAPTER_SOURCE_BT, 0);
}

void adapter_status_on_bt_ready(void)
{
    lock();
    s_status.bt_state = ADAPTER_BT_STATE_READY;
    s_status.init_bt = ADAPTER_INIT_OK;
    if (s_status.xbox_state == ADAPTER_XBOX_STATE_BLUETOOTH_DISABLED ||
        s_status.xbox_state == ADAPTER_XBOX_STATE_INITIALIZING) {
        s_status.xbox_state = ADAPTER_XBOX_STATE_INITIALIZING;
    }
    if (s_status.ps3_state == ADAPTER_PS3_STATE_FAILED) {
        s_status.ps3_state = ADAPTER_PS3_STATE_INITIALIZING;
    }
    s_bt_error_streak = false;
    unlock();
    adapter_events_post(ADAPTER_EVT_BT_READY, ADAPTER_SOURCE_BT, 0);
}

void adapter_status_on_bt_failed(int code)
{
    lock();
    s_status.bt_state = ADAPTER_BT_STATE_ERROR;
    s_status.init_bt = ADAPTER_INIT_FAILED;
    s_status.init_xbox_host = ADAPTER_INIT_FAILED;
    s_status.init_ps3_device = ADAPTER_INIT_FAILED;
    s_status.xbox_state = ADAPTER_XBOX_STATE_BLUETOOTH_DISABLED;
    s_status.ps3_state = ADAPTER_PS3_STATE_FAILED;
    s_status.xbox_connected = false;
    s_status.xbox_hid_open = false;
    s_status.ps3_connected = false;
    s_status.ds3_enabled = false;
    s_status.p2_ready = false;
    s_status.last_error_code = code;
    s_status.last_error_source = ADAPTER_SOURCE_BT;
    s_status.error_count++;
    bool notify = !s_bt_error_streak;
    s_bt_error_streak = true;
    unlock();
    if (notify) {
        adapter_events_post(ADAPTER_EVT_BT_ERROR, ADAPTER_SOURCE_BT, code);
    }
}

void adapter_status_set_xbox_host_init(bool ok, int code)
{
    bool notify = false;
    lock();
    s_status.init_xbox_host = ok ? ADAPTER_INIT_OK : ADAPTER_INIT_FAILED;
    if (!ok) {
        s_status.xbox_state = ADAPTER_XBOX_STATE_FAILED;
        s_status.last_error_source = ADAPTER_SOURCE_XBOX;
        s_status.last_error_code = code;
        s_status.error_count++;
        notify = !s_xbox_error_streak;
        s_xbox_error_streak = true;
    } else if (s_status.xbox_state == ADAPTER_XBOX_STATE_INITIALIZING ||
               s_status.xbox_state == ADAPTER_XBOX_STATE_FAILED) {
        s_status.xbox_state = ADAPTER_XBOX_STATE_WAITING;
    }
    unlock();
    if (notify) {
        adapter_events_post(ADAPTER_EVT_CONNECTION_ERROR, ADAPTER_SOURCE_XBOX, code);
    }
}

void adapter_status_set_ps3_device_init(bool ok, int code)
{
    bool notify = false;
    lock();
    s_status.init_ps3_device = ok ? ADAPTER_INIT_OK : ADAPTER_INIT_FAILED;
    if (!ok) {
        s_status.ps3_state = ADAPTER_PS3_STATE_FAILED;
        s_status.last_error_source = ADAPTER_SOURCE_PS3;
        s_status.last_error_code = code;
        s_status.error_count++;
        notify = !s_ps3_error_streak;
        s_ps3_error_streak = true;
    } else if (s_status.ps3_state == ADAPTER_PS3_STATE_INITIALIZING) {
        s_status.ps3_state = ADAPTER_PS3_STATE_DISCOVERABLE;
    }
    unlock();
    if (notify) {
        adapter_events_post(ADAPTER_EVT_CONNECTION_ERROR, ADAPTER_SOURCE_PS3, code);
    }
}

void adapter_status_set_startup_finished(bool ok)
{
    lock();
    s_status.startup_finished = true;
    s_status.startup_ok = ok;
    unlock();
}

void adapter_status_set_auto_rotate(bool enabled)
{
    lock();
    s_status.auto_rotate = enabled;
    unlock();
}

void adapter_status_set_local_mac(const uint8_t bda[6])
{
    if (!bda) return;
    char mac[18];
    format_mac(bda, mac);
    lock();
    memcpy(s_status.local_mac, mac, sizeof(mac));
    unlock();
}

void adapter_status_set_xbox_mac(const uint8_t bda[6])
{
    if (!bda) return;
    char mac[18];
    format_mac(bda, mac);
    lock();
    memcpy(s_status.xbox_mac, mac, sizeof(mac));
    unlock();
}

void adapter_status_clear_xbox_mac(void)
{
    lock();
    strcpy(s_status.xbox_mac, "--");
    unlock();
}

void adapter_status_set_ps3_mac(const uint8_t bda[6])
{
    if (!bda) return;
    char mac[18];
    format_mac(bda, mac);
    lock();
    memcpy(s_status.ps3_mac, mac, sizeof(mac));
    unlock();
}

void adapter_status_clear_ps3_mac(void)
{
    lock();
    strcpy(s_status.ps3_mac, "--");
    unlock();
}

void adapter_status_on_xbox_discovery_started(void)
{
    bool post = false;
    lock();
    if (!s_status.xbox_connected && s_status.xbox_state != ADAPTER_XBOX_STATE_DISCOVERING) {
        s_status.xbox_state = ADAPTER_XBOX_STATE_DISCOVERING;
        s_xbox_error_streak = false;
        post = true;
    }
    unlock();
    if (post) {
        adapter_events_post(ADAPTER_EVT_XBOX_DISCOVERY_STARTED, ADAPTER_SOURCE_XBOX, 0);
    }
}

void adapter_status_on_xbox_discovery_stopped(void)
{
    lock();
    if (!s_status.xbox_connected && s_status.xbox_state == ADAPTER_XBOX_STATE_DISCOVERING) {
        s_status.xbox_state = ADAPTER_XBOX_STATE_WAITING;
    }
    unlock();
}

void adapter_status_on_xbox_waiting(void)
{
    lock();
    if (!s_status.xbox_connected && s_status.xbox_state != ADAPTER_XBOX_STATE_DISCOVERING) {
        s_status.xbox_state = ADAPTER_XBOX_STATE_WAITING;
    }
    unlock();
}

void adapter_status_on_xbox_pairing_started(void)
{
    bool post = false;
    lock();
    if (!s_status.xbox_connected && s_status.xbox_state != ADAPTER_XBOX_STATE_PAIRING) {
        s_status.xbox_state = ADAPTER_XBOX_STATE_PAIRING;
        s_xbox_error_streak = false;
        post = true;
    }
    unlock();
    if (post) {
        adapter_events_post(ADAPTER_EVT_XBOX_PAIRING_STARTED, ADAPTER_SOURCE_XBOX, 0);
    }
}

void adapter_status_on_xbox_authenticating(void)
{
    bool post = false;
    lock();
    if (!s_status.xbox_connected && s_status.xbox_state != ADAPTER_XBOX_STATE_AUTHENTICATING) {
        s_status.xbox_state = ADAPTER_XBOX_STATE_AUTHENTICATING;
        post = true;
    }
    unlock();
    if (post) {
        adapter_events_post(ADAPTER_EVT_XBOX_AUTHENTICATING, ADAPTER_SOURCE_XBOX, 0);
    }
}

void adapter_status_on_xbox_connecting(void)
{
    lock();
    if (!s_status.xbox_connected) {
        s_status.xbox_state = ADAPTER_XBOX_STATE_CONNECTING;
    }
    unlock();
}

void adapter_status_on_xbox_connected(void)
{
    bool post = false;
    lock();
    if (!s_status.xbox_connected) {
        s_status.xbox_connected = true;
        s_status.xbox_hid_open = true;
        s_status.xbox_state = ADAPTER_XBOX_STATE_CONNECTED;
        s_status.xbox_connects++;
        s_xbox_error_streak = false;
        post = true;
    } else {
        s_status.xbox_hid_open = true;
    }
    unlock();
    if (post) {
        adapter_events_post(ADAPTER_EVT_XBOX_CONNECTED, ADAPTER_SOURCE_XBOX, 0);
    }
}

void adapter_status_on_xbox_disconnected(int reason)
{
    bool post = false;
    lock();
    bool was = s_status.xbox_connected;
    s_status.xbox_connected = false;
    s_status.xbox_hid_open = false;
    if (was) {
        s_status.xbox_state = ADAPTER_XBOX_STATE_DISCONNECTED;
        s_status.xbox_disconnects++;
        s_xbox_error_streak = false;
        post = true;
    } else if (s_status.xbox_state != ADAPTER_XBOX_STATE_FAILED &&
               s_status.xbox_state != ADAPTER_XBOX_STATE_BLUETOOTH_DISABLED) {
        s_status.xbox_state = ADAPTER_XBOX_STATE_DISCONNECTED;
    }
    unlock();
    if (post) {
        adapter_events_post(ADAPTER_EVT_XBOX_DISCONNECTED, ADAPTER_SOURCE_XBOX, reason);
    }
}

void adapter_status_on_xbox_failed(int code, bool pairing_failed)
{
    bool post = false;
    lock();
    s_status.xbox_state = ADAPTER_XBOX_STATE_FAILED;
    s_status.last_error_code = code;
    s_status.last_error_source = ADAPTER_SOURCE_XBOX;
    s_status.error_count++;
    if (pairing_failed) s_status.pairing_failures++;
    if (!s_xbox_error_streak) {
        s_xbox_error_streak = true;
        post = true;
    }
    unlock();
    if (post) {
        adapter_events_post(pairing_failed ? ADAPTER_EVT_XBOX_PAIRING_FAILED
                                           : ADAPTER_EVT_CONNECTION_ERROR,
                            ADAPTER_SOURCE_XBOX, code);
    }
}

void adapter_status_on_ps3_waiting(void)
{
    lock();
    if (!s_status.ps3_connected && s_status.ps3_state != ADAPTER_PS3_STATE_FAILED) {
        s_status.ps3_state = ADAPTER_PS3_STATE_WAITING;
    }
    unlock();
}

void adapter_status_on_ps3_discoverable(void)
{
    bool post = false;
    lock();
    bool was_ok = (s_status.init_ps3_device == ADAPTER_INIT_OK);
    s_status.init_ps3_device = ADAPTER_INIT_OK;
    if (!s_status.ps3_connected) {
        if (!was_ok) {
            s_status.ps3_state = ADAPTER_PS3_STATE_DISCOVERABLE;
            post = true;
        } else if (s_status.ps3_state != ADAPTER_PS3_STATE_DISCOVERABLE &&
                   s_status.ps3_state != ADAPTER_PS3_STATE_PAIRING &&
                   s_status.ps3_state != ADAPTER_PS3_STATE_CONNECTING) {
            s_status.ps3_state = ADAPTER_PS3_STATE_DISCOVERABLE;
        }
    }
    unlock();
    if (post) {
        adapter_events_post(ADAPTER_EVT_PS3_DISCOVERY_STARTED, ADAPTER_SOURCE_PS3, 0);
    }
}

void adapter_status_on_ps3_pairing_started(void)
{
    bool post = false;
    lock();
    if (!s_status.ps3_connected && s_status.ps3_state != ADAPTER_PS3_STATE_PAIRING) {
        s_status.ps3_state = ADAPTER_PS3_STATE_PAIRING;
        s_ps3_error_streak = false;
        post = true;
    }
    unlock();
    if (post) {
        adapter_events_post(ADAPTER_EVT_PS3_PAIRING_STARTED, ADAPTER_SOURCE_PS3, 0);
    }
}

void adapter_status_on_ps3_connecting(void)
{
    bool post = false;
    lock();
    if (!s_status.ps3_connected && s_status.ps3_state != ADAPTER_PS3_STATE_CONNECTING) {
        adapter_ps3_state_t prev = s_status.ps3_state;
        s_status.ps3_state = ADAPTER_PS3_STATE_CONNECTING;
        /* Only show the connecting notification for the first attempt after
         * pairing/discoverability, not for every silent retry. */
        if (prev == ADAPTER_PS3_STATE_PAIRING ||
            prev == ADAPTER_PS3_STATE_DISCOVERABLE ||
            prev == ADAPTER_PS3_STATE_INITIALIZING ||
            prev == ADAPTER_PS3_STATE_DISCONNECTED) {
            post = true;
        }
    }
    unlock();
    if (post) {
        adapter_events_post(ADAPTER_EVT_PS3_CONNECTING, ADAPTER_SOURCE_PS3, 0);
    }
}

void adapter_status_on_ps3_link_connected(void)
{
    bool post_link = false;
    bool post_init = false;
    lock();
    if (!s_status.ps3_connected) {
        s_status.ps3_connected = true;
        s_status.ds3_enabled = false;
        s_status.p2_ready = false;
        s_status.ps3_state = ADAPTER_PS3_STATE_CONNECTED;
        s_status.ps3_connects++;
        s_ps3_error_streak = false;
        post_link = true;
        s_status.ps3_state = ADAPTER_PS3_STATE_DS3_INITIALIZING;
        post_init = true;
    }
    unlock();
    if (post_link) {
        adapter_events_post(ADAPTER_EVT_PS3_CONNECTED, ADAPTER_SOURCE_PS3, 0);
    }
    if (post_init) {
        adapter_events_post(ADAPTER_EVT_DS3_INITIALIZATION_STARTED, ADAPTER_SOURCE_PS3, 0);
    }
}

void adapter_status_on_ps3_disconnected(int reason)
{
    bool post = false;
    lock();
    bool was = s_status.ps3_connected || s_status.ds3_enabled || s_status.p2_ready;
    s_status.ps3_connected = false;
    s_status.ds3_enabled = false;
    s_status.p2_ready = false;
    if (was) {
        s_status.ps3_state = ADAPTER_PS3_STATE_DISCONNECTED;
        s_status.ps3_disconnects++;
        s_ps3_error_streak = false;
        post = true;
    } else if (s_status.ps3_state != ADAPTER_PS3_STATE_FAILED) {
        s_status.ps3_state = ADAPTER_PS3_STATE_DISCONNECTED;
    }
    unlock();
    if (post) {
        adapter_events_post(ADAPTER_EVT_PS3_DISCONNECTED, ADAPTER_SOURCE_PS3, reason);
    }
}

void adapter_status_on_ps3_failed(int code, bool pairing_failed)
{
    bool post = false;
    lock();
    s_status.ps3_state = ADAPTER_PS3_STATE_FAILED;
    s_status.ps3_connected = false;
    s_status.ds3_enabled = false;
    s_status.p2_ready = false;
    s_status.last_error_code = code;
    s_status.last_error_source = ADAPTER_SOURCE_PS3;
    s_status.error_count++;
    if (pairing_failed) s_status.pairing_failures++;
    if (!s_ps3_error_streak) {
        s_ps3_error_streak = true;
        post = true;
    }
    unlock();
    if (post) {
        adapter_events_post(pairing_failed ? ADAPTER_EVT_PAIRING_FAILED
                                           : ADAPTER_EVT_CONNECTION_ERROR,
                            ADAPTER_SOURCE_PS3, code);
    }
}

void adapter_status_on_ds3_enabled(void)
{
    bool post = false;
    lock();
    if (s_status.ps3_connected && !s_status.ds3_enabled) {
        s_status.ds3_enabled = true;
        s_status.ps3_state = ADAPTER_PS3_STATE_DS3_INITIALIZING;
        post = true;
    }
    unlock();
    if (post) {
        adapter_events_post(ADAPTER_EVT_DS3_ENABLED, ADAPTER_SOURCE_PS3, 0);
    }
}

void adapter_status_on_p2_ready(void)
{
    bool post = false;
    lock();
    if (s_status.ps3_connected && s_status.ds3_enabled && !s_status.p2_ready) {
        s_status.p2_ready = true;
        s_status.ps3_state = ADAPTER_PS3_STATE_P2_READY;
        post = true;
    }
    unlock();
    if (post) {
        adapter_events_post(ADAPTER_EVT_P2_READY, ADAPTER_SOURCE_PS3, 0);
    }
}

void adapter_status_note_error(adapter_source_t source, int code, bool pairing_failed)
{
    bool post = false;
    adapter_event_type_t ev = ADAPTER_EVT_CONNECTION_ERROR;
    lock();
    s_status.last_error_code = code;
    s_status.last_error_source = source;
    s_status.error_count++;
    if (pairing_failed) s_status.pairing_failures++;
    if (source == ADAPTER_SOURCE_BT) {
        if (!s_bt_error_streak) {
            s_bt_error_streak = true;
            ev = ADAPTER_EVT_BT_ERROR;
            post = true;
        }
    } else if (source == ADAPTER_SOURCE_PS3) {
        if (!s_ps3_error_streak) {
            s_ps3_error_streak = true;
            ev = pairing_failed ? ADAPTER_EVT_PAIRING_FAILED : ADAPTER_EVT_CONNECTION_ERROR;
            post = true;
        }
    } else {
        if (!s_xbox_error_streak) {
            s_xbox_error_streak = true;
            ev = pairing_failed ? ADAPTER_EVT_XBOX_PAIRING_FAILED : ADAPTER_EVT_CONNECTION_ERROR;
            post = true;
        }
    }
    unlock();
    if (post) {
        adapter_events_post(ev, source, code);
    }
}

const char *adapter_xbox_state_label(adapter_xbox_state_t state)
{
    switch (state) {
    case ADAPTER_XBOX_STATE_BLUETOOTH_DISABLED: return "BT DISABLED";
    case ADAPTER_XBOX_STATE_INITIALIZING: return "INITIALIZING";
    case ADAPTER_XBOX_STATE_DISCOVERING: return "DISCOVERING";
    case ADAPTER_XBOX_STATE_WAITING: return "WAITING";
    case ADAPTER_XBOX_STATE_PAIRING: return "PAIRING";
    case ADAPTER_XBOX_STATE_AUTHENTICATING: return "AUTHENTICATING";
    case ADAPTER_XBOX_STATE_CONNECTING: return "CONNECTING";
    case ADAPTER_XBOX_STATE_CONNECTED: return "CONNECTED";
    case ADAPTER_XBOX_STATE_DISCONNECTED: return "DISCONNECTED";
    case ADAPTER_XBOX_STATE_FAILED: return "CONN FAILED";
    default: return "UNKNOWN";
    }
}

const char *adapter_ps3_state_label(adapter_ps3_state_t state)
{
    switch (state) {
    case ADAPTER_PS3_STATE_INITIALIZING: return "INITIALIZING";
    case ADAPTER_PS3_STATE_DISCOVERABLE: return "DISCOVERABLE";
    case ADAPTER_PS3_STATE_WAITING: return "WAITING";
    case ADAPTER_PS3_STATE_PAIRING: return "PAIRING";
    case ADAPTER_PS3_STATE_CONNECTING: return "CONNECTING";
    case ADAPTER_PS3_STATE_CONNECTED: return "CONNECTED";
    case ADAPTER_PS3_STATE_DS3_INITIALIZING: return "DS3 INIT";
    case ADAPTER_PS3_STATE_P2_READY: return "P2 READY";
    case ADAPTER_PS3_STATE_DISCONNECTED: return "DISCONNECTED";
    case ADAPTER_PS3_STATE_FAILED: return "CONN FAILED";
    default: return "UNKNOWN";
    }
}

const char *adapter_bt_state_label(adapter_bt_state_t state)
{
    switch (state) {
    case ADAPTER_BT_STATE_DISABLED: return "OFF";
    case ADAPTER_BT_STATE_INITIALIZING: return "INIT";
    case ADAPTER_BT_STATE_READY: return "READY";
    case ADAPTER_BT_STATE_ERROR: return "ERROR";
    default: return "?";
    }
}
