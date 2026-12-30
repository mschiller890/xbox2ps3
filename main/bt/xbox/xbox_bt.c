#include "latency_trace.h"
#include "xbox_bt.h"

#include <string.h>

#include "adapter_status.h"
#include "bt_glue.h"
#include "config.h"
#include "controller_state.h"
#include "diagnostics.h"
#include "nvs_config.h"
#include "time_util.h"
#include "xbox_hid_parse.h"
#include "xbox_ble.h"

#include "esp_hidh.h"
#include "esp_hidh_api.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "xbox_bt";

typedef struct {
    bool running;
    bool want_connect;
    bool discovering;
    bool connected;
    bool connecting;
    bool pairing;
    bool input_warning_shown;
    bool closed_pending;
    esp_hidh_dev_t *dev;
    uint8_t target[6];
    bool has_target;
    bool target_ble;
    uint8_t addr_type;
    uint32_t last_attempt_ms;
    uint32_t last_scan_ms;
    uint32_t connected_ms;
    uint32_t last_report_ms;
    uint32_t retry_count;
    uint32_t open_count;
    uint32_t close_count;
} xbox_ctx_t;

static xbox_ctx_t s_ctx;
static TaskHandle_t s_task;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static portMUX_TYPE s_rumble_mux = portMUX_INITIALIZER_UNLOCKED;
static rumble_state_t s_rumble;

bool xbox_bt_submit_rumble(uint8_t id, const uint8_t *data, size_t len)
{
    portENTER_CRITICAL(&s_rumble_mux);
    bool ok = rumble_parse(&s_rumble, id, data, len, esp_timer_get_time() / 1000);
    portEXIT_CRITICAL(&s_rumble_mux);
    if (ok && s_task) xTaskNotifyGive(s_task);
    return ok;
}
void xbox_bt_stop_rumble(void)
{
    portENTER_CRITICAL(&s_rumble_mux);
    rumble_stop(&s_rumble);
    portEXIT_CRITICAL(&s_rumble_mux);
    if (s_task) xTaskNotifyGive(s_task);
}
void xbox_bt_get_rumble(rumble_state_t *out)
{
    portENTER_CRITICAL(&s_rumble_mux);
    *out = s_rumble;
    portEXIT_CRITICAL(&s_rumble_mux);
}
/* Strong implementation of the local BLE component's optional write hook. */
void bridge_hidh_output_complete(void *dev, uint8_t id, int status)
{
    if (dev != s_ctx.dev || id != 3) return;
    portENTER_CRITICAL(&s_rumble_mux);
    rumble_complete(&s_rumble, status == ESP_OK);
    portEXIT_CRITICAL(&s_rumble_mux);
    if (s_task) xTaskNotifyGive(s_task);
}
static void reset_rumble_link(void)
{
    portENTER_CRITICAL(&s_rumble_mux);
    memset(&s_rumble, 0, sizeof(s_rumble));
    portEXIT_CRITICAL(&s_rumble_mux);
}
static void handle_rumble(void)
{
    if (!s_ctx.connected || !s_ctx.dev) return;
    uint8_t packet[8];
    portENTER_CRITICAL(&s_rumble_mux);
    bool due = rumble_prepare(&s_rumble, esp_timer_get_time() / 1000, packet);
    portEXIT_CRITICAL(&s_rumble_mux);
    if (!due) return;
    esp_hidh_dev_t *dev = s_ctx.dev;
    esp_err_t err = esp_hidh_dev_output_set(dev, 0, 3, packet, sizeof(packet));
    if (err != ESP_OK) bridge_hidh_output_complete(dev, 3, err);
}

/* Requests posted from other contexts/tasks */
static volatile bool s_req_scan;
static volatile bool s_req_forget;
static volatile bool s_req_disconnect;
static volatile bool s_req_connect;
static uint8_t s_req_bda[6];
static volatile xbox_transport_req_t s_req_transport;
static volatile uint8_t s_req_addr_type;
static volatile bool s_candidate_valid;
static uint8_t s_candidate_bda[6];
static char s_candidate_name[32];
static volatile bool s_disc_stopped;
static volatile bool s_open_ok;
static volatile bool s_open_failed;
static volatile int s_open_status;
static volatile bool s_close_evt;
static volatile int s_close_status;
static volatile bool s_inquiry_paused;
static volatile bool s_received_input;
static volatile bool s_req_ps3_setup;
static volatile bool s_scanning_ble;
static bool s_next_scan_ble = true;
static bool s_scan_stopping;
static uint32_t s_scan_stop_ms;
static bool s_candidate_ble;
static uint8_t s_candidate_addr_type;

static bool contains_ci(const char *hay, const char *needle)
{
    if (!hay || !needle) return false;
    size_t nlen = strlen(needle);
    if (nlen == 0) return true;
    for (const char *p = hay; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] &&
               ((p[i] >= 'A' && p[i] <= 'Z') ? (p[i] + 32) : p[i]) == needle[i]) {
            i++;
        }
        if (i == nlen) return true;
    }
    return false;
}

static bool eir_contains_microsoft(const uint8_t *eir, int len)
{
    int i = 0;
    while (i + 1 < len) {
        uint8_t alen = eir[i];
        if (alen == 0) break;
        if (i + 1 + alen > len) break;
        uint8_t type = eir[i + 1];
        if (type == 0xFF && alen >= 3 && eir[i + 2] == 0x06 && eir[i + 3] == 0x00) {
            return true;
        }
        i += alen + 1;
    }
    return false;
}

static bool eir_extract_name(const uint8_t *eir, int len, char *out, size_t cap)
{
    int i = 0;
    while (i + 1 < len) {
        uint8_t alen = eir[i];
        if (alen == 0) break;
        if (i + 1 + alen > len) break;
        uint8_t type = eir[i + 1];
        if ((type == 0x08 || type == 0x09) && alen >= 2) {
            int n = alen - 1;
            if ((size_t)n >= cap) n = (int)cap - 1;
            memcpy(out, &eir[i + 2], (size_t)n);
            out[n] = '\0';
            return true;
        }
        i += alen + 1;
    }
    return false;
}

static void on_disc_result(const struct disc_res_param *res)
{
    if (!s_ctx.discovering || s_scanning_ble || s_ctx.connected || s_ctx.connecting) return;
    char name[64] = {0};
    bool ms_eir = false;
    bool has_eir = false;
    bool has_cod = false;
    uint32_t cod = 0;
    bool is_xbox = false;

    for (int i = 0; i < res->num_prop; i++) {
        esp_bt_gap_dev_prop_t *prop = &res->prop[i];
        if (!prop->val || prop->len <= 0) continue;
        if (prop->type == ESP_BT_GAP_DEV_PROP_BDNAME) {
            int n = prop->len;
            if (n > (int)sizeof(name) - 1) n = (int)sizeof(name) - 1;
            memcpy(name, prop->val, (size_t)n);
            name[n] = '\0';
        } else if (prop->type == ESP_BT_GAP_DEV_PROP_COD && prop->len >= 4) {
            memcpy(&cod, prop->val, sizeof(cod));
            has_cod = true;
        } else if (prop->type == ESP_BT_GAP_DEV_PROP_EIR) {
            has_eir = true;
            if (eir_contains_microsoft((const uint8_t *)prop->val, prop->len)) {
                ms_eir = true;
            }
            if (name[0] == '\0') {
                eir_extract_name((const uint8_t *)prop->val, prop->len, name, sizeof(name));
            }
        }
    }

    /* Log every inquiry response while scanning so missing controllers can be
     * distinguished from controllers that respond with an unexpected name or
     * EIR layout. */
    if (has_cod) {
        ESP_LOGI(TAG, "Inquiry result " ESP_BD_ADDR_STR " name='%s' cod=0x%06lX major=%lu minor=%lu eir=%s",
                 ESP_BD_ADDR_HEX(res->bda), name,
                 (unsigned long)(cod & 0x00FFFFFFu),
                 (unsigned long)((cod >> 8) & 0x1Fu),
                 (unsigned long)((cod >> 2) & 0x3Fu),
                 ms_eir ? "microsoft" : (has_eir ? "yes" : "no"));
    } else {
        ESP_LOGI(TAG, "Inquiry result " ESP_BD_ADDR_STR " name='%s' cod=-- eir=%s",
                 ESP_BD_ADDR_HEX(res->bda), name,
                 ms_eir ? "microsoft" : (has_eir ? "yes" : "no"));
    }

    if (contains_ci(name, "xbox") || contains_ci(name, "x-box")) {
        is_xbox = true;
    }
    if (!is_xbox && name[0] != '\0' && (contains_ci(name, "microsoft") || contains_ci(name, "wireless controller"))) {
        /* "Wireless Controller" is also the PS3/DS3 name; only accept it when
         * Microsoft manufacturer data is present. */
        if (ms_eir || contains_ci(name, "microsoft")) {
            is_xbox = true;
        }
    }
    if (!is_xbox && ms_eir && !contains_ci(name, "wireless controller")) {
        /* Microsoft manufacturer-specific EIR data; do not require a name
         * because some firmware revisions omit it from the inquiry response. */
        is_xbox = true;
    }
    if (!is_xbox && name[0] == '\0' && has_cod &&
        ((cod >> 8) & 0x1Fu) == 5 && ((cod >> 2) & 0x3Fu) == 2) {
        /* Anonymous gamepad-class device (peripheral/gamepad): some Xbox
         * firmware only exposes the class of device in the inquiry response. */
        is_xbox = true;
    }

    if (!is_xbox) {
        return;
    }

    ESP_LOGI(TAG, "Found Xbox controller " ESP_BD_ADDR_STR " name='%s'", ESP_BD_ADDR_HEX(res->bda), name);
    portENTER_CRITICAL(&s_mux);
    if (s_candidate_valid) {
        portEXIT_CRITICAL(&s_mux);
        return;
    }
    memcpy(s_candidate_bda, res->bda, 6);
    s_candidate_ble = false;
    s_candidate_addr_type = 0;
    strncpy(s_candidate_name, name[0] ? name : "Xbox Controller", sizeof(s_candidate_name) - 1);
    s_candidate_name[sizeof(s_candidate_name) - 1] = '\0';
    s_candidate_valid = true;
    portEXIT_CRITICAL(&s_mux);
    if (s_task) xTaskNotifyGive(s_task);
}

void xbox_bt_on_gap_event(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param)
{
    if (!s_ctx.running) {
        return;
    }
    switch (event) {
    case ESP_BT_GAP_DISC_RES_EVT:
        on_disc_result(&param->disc_res);
        break;
    case ESP_BT_GAP_DISC_STATE_CHANGED_EVT:
        if (param->disc_st_chg.state == ESP_BT_GAP_DISCOVERY_STOPPED && !s_scanning_ble) {
            s_disc_stopped = true;
            if (s_task) xTaskNotifyGive(s_task);
        }
        break;
    case ESP_BT_GAP_ACL_DISCONN_CMPL_STAT_EVT:
        ESP_LOGI(TAG, "ACL disconnected: " ESP_BD_ADDR_STR " reason=0x%x",
                 ESP_BD_ADDR_HEX(param->acl_disconn_cmpl_stat.bda),
                 param->acl_disconn_cmpl_stat.reason);
        break;
    default:
        break;
    }
}

void xbox_bt_on_ble_candidate(const uint8_t bda[6], uint8_t addr_type)
{
    if (!s_ctx.running || !s_ctx.discovering || !s_scanning_ble ||
        s_ctx.connected || s_ctx.connecting) return;
    portENTER_CRITICAL(&s_mux);
    if (!s_candidate_valid) {
        memcpy(s_candidate_bda, bda, 6);
        s_candidate_ble = true;
        s_candidate_addr_type = addr_type;
        s_candidate_valid = true;
    }
    portEXIT_CRITICAL(&s_mux);
    if (s_task) xTaskNotifyGive(s_task);
}

void xbox_bt_on_ble_scan_done(void)
{
    if (s_scanning_ble) {
        s_disc_stopped = true;
        if (s_task) xTaskNotifyGive(s_task);
    }
}

static void xbox_hidh_event(void *handler_args, esp_event_base_t base, int32_t id, void *event_data)
{
    esp_hidh_event_t event = (esp_hidh_event_t)id;
    esp_hidh_event_data_t *param = (esp_hidh_event_data_t *)event_data;

    switch (event) {
    case ESP_HIDH_OPEN_EVENT:
        s_open_status = param->open.status;
        if (param->open.status == ESP_OK) {
            /* Reset on the ordered HID event loop before INPUT can arrive;
             * the worker may consume OPEN after the first input event. */
            s_received_input = false;
            s_ctx.dev = param->open.dev;
            if (esp_hidh_dev_transport_get(param->open.dev) == ESP_HID_TRANSPORT_BLE) {
                const uint8_t *bda = esp_hidh_dev_bda_get(param->open.dev);
                uint8_t target[6];
                if (!bda && xbox_bt_has_target(target)) bda = target;
                if (bda) {
                    /* Keep the ordinary interval on every automatic transition.
                     * The 7.5 ms interval experiment regressed input and the
                     * explicit `xbox interval 6` command remains opt-in only. */
                    esp_err_t err = xbox_ble_request_interval_for(
                        bda, BRIDGE_BLE_INTERVAL_UNITS);
                    if (err != ESP_OK) {
                        ESP_LOGW(TAG, "Xbox BLE interval request failed: %s",
                                 esp_err_to_name(err));
                    }
                }
            }
            s_open_ok = true;
        } else {
            s_open_failed = true;
        }
        if (s_task) xTaskNotifyGive(s_task);
        break;

    case ESP_HIDH_CLOSE_EVENT:
        s_close_status = param->close.status;
        if (s_ctx.dev == param->close.dev) {
            s_ctx.dev = NULL;
        }
        s_close_evt = true;
        if (s_task) xTaskNotifyGive(s_task);
        break;

    case ESP_HIDH_INPUT_EVENT: {
        int64_t received_us = esp_timer_get_time();
#if CONFIG_BRIDGE_LATENCY_TRACE
        if (esp_hidh_dev_transport_get(param->input.dev) == ESP_HID_TRANSPORT_BLE &&
            (!param->input.length || param->input.data))
            memcpy(&received_us, (uint8_t *)param + sizeof(*param) + param->input.length,
                   sizeof(received_us));
#endif
        trace_event(TRACE_RX, received_us, param->input.report_id);
        uint32_t t = received_us / 1000;
        xbox_parse_result_t res = bridge_submit_xbox_report(
            (uint8_t)param->input.report_id, param->input.data,
            param->input.length, received_us);
        s_ctx.last_report_ms = t;
        if (res == XBOX_PARSE_OK) s_received_input = true;
        if (res == XBOX_PARSE_BAD_ARG || res == XBOX_PARSE_SHORT) {
            ESP_LOGW(TAG, "Short/bad Xbox report id=%u len=%u", param->input.report_id, param->input.length);
        }

        break;
    }

    case ESP_HIDH_BATTERY_EVENT:
        bridge_set_xbox_battery_percent(param->battery.level);
        break;

    case ESP_HIDH_FEATURE_EVENT:
        if (param->feature.trans_type == ESP_HID_TRANS_SET_REPORT)
            bridge_hidh_output_complete(param->feature.dev, 3, param->feature.status);
        break;

    default:
        break;
    }
}

static void start_scan(void)
{
    if (s_ctx.discovering || s_inquiry_paused) return;
    s_scanning_ble = s_next_scan_ble && xbox_ble_ready();
    s_next_scan_ble = !s_scanning_ble;
    s_scan_stopping = false;
    s_disc_stopped = false;
    /* Publish before starting: callbacks can arrive on another core. */
    s_ctx.discovering = true;
    esp_err_t err = s_scanning_ble ? xbox_ble_scan_start() :
        esp_bt_gap_start_discovery(ESP_BT_INQ_MODE_GENERAL_INQUIRY,
            (uint8_t)((XBOX_INQUIRY_SECONDS * 100) / 128), 0);
    if (err != ESP_OK) {
        s_ctx.discovering = false;
        ESP_LOGW(TAG, "Xbox scan start failed: %s", esp_err_to_name(err));
        bridge_note_bt_error((int)err);
        adapter_status_note_error(ADAPTER_SOURCE_XBOX, (int)err, false);
        s_ctx.last_scan_ms = now_ms();
        return;
    }
    s_ctx.discovering = true;
    s_ctx.last_scan_ms = now_ms();
    adapter_status_on_xbox_discovery_started();
    ESP_LOGI(TAG, "Scanning for Xbox controllers (%s)...",
             s_scanning_ble ? "BLE, 8 s" : "Classic, 10 s");
}

static void stop_scan(void)
{
    if (!s_ctx.discovering || s_scan_stopping) return;
    s_scan_stopping = true;
    s_scan_stop_ms = now_ms();
    esp_err_t err = s_scanning_ble ? xbox_ble_scan_stop() : esp_bt_gap_cancel_discovery();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Xbox scan stop failed: %s", esp_err_to_name(err));
        /* If the stop request was rejected, no completion callback will
         * arrive; clear scanning now so connecting does not stall. */
        s_disc_stopped = true;
        if (s_task) xTaskNotifyGive(s_task);
    }
    /* Keep discovering set until the stop callback. Starting a connection
     * while scan cancellation is still pending races the controller. */
}

static void try_connect(const uint8_t bda[6])
{
    uint32_t t = now_ms();
    s_ctx.last_attempt_ms = t;
    s_ctx.connecting = true;
    s_ctx.retry_count++;
    bridge_set_xbox_mac(bda);
    adapter_status_set_xbox_mac(bda);
    if (s_ctx.pairing) {
        adapter_status_on_xbox_pairing_started();
    } else {
        adapter_status_on_xbox_connecting();
    }
    ESP_LOGI(TAG, "Connecting to Xbox controller " ESP_BD_ADDR_STR " via %s (attempt %u)",
             ESP_BD_ADDR_HEX(bda), s_ctx.target_ble ? "BLE" : "Classic", s_ctx.retry_count);

    esp_hidh_dev_t *dev = esp_hidh_dev_open((uint8_t *)bda,
        s_ctx.target_ble ? ESP_HID_TRANSPORT_BLE : ESP_HID_TRANSPORT_BT, s_ctx.addr_type);
    /* BLE setup can block for several seconds before returning; start the
     * connect timeout from its return so a slow-but-successful open does not
     * trip the task's timeout check first. */
    s_ctx.last_attempt_ms = now_ms();
    if (dev == NULL) {
        ESP_LOGW(TAG, "esp_hidh_dev_open failed immediately");
        s_ctx.connecting = false;
        bool was_pairing = s_ctx.pairing;
        s_ctx.pairing = false;
        bridge_note_bt_error(-1);
        bridge_note_reconnect();
        adapter_status_on_xbox_failed(-1, was_pairing);
    }
}

static void clear_pending_events(void)
{
    s_open_ok = false;
    s_open_failed = false;
    s_close_evt = false;
}

static void handle_connected_state(void)
{
    if (!s_ctx.connected) return;

    uint32_t t = now_ms();
    /* HID notifications may be change-driven: a quiet controller is not a
     * dead Bluetooth link. Supervision/HID CLOSE handles real link loss.
     * Warn only when setup has never produced a valid input report. */
    if (!s_received_input && !s_ctx.input_warning_shown &&
        (t - s_ctx.connected_ms) >= XBOX_FIRST_INPUT_WARNING_MS) {
        s_ctx.input_warning_shown = true;
        ESP_LOGW(TAG, "Xbox HID is open but no input report yet; press a button (link retained)");
    }
}

static void handle_ps3_setup_pause(void)
{
    if (!s_req_ps3_setup) return;
    s_req_ps3_setup = false;
    if (s_inquiry_paused && s_ctx.target_ble && s_ctx.connected && s_ctx.dev) {
        ESP_LOGI(TAG, "Temporarily closing Xbox BLE for initial PS3 HID setup; pairing retained");
        esp_hidh_dev_close(s_ctx.dev);
    }
}

static void handle_events(void)
{
    if (s_open_ok) {
        s_open_ok = false;
        s_ctx.connecting = false;
        s_ctx.connected = true;
        s_ctx.retry_count = 0;
        s_ctx.open_count++;
        s_ctx.connected_ms = now_ms();
        reset_rumble_link();
        s_ctx.input_warning_shown = false;
        s_ctx.last_report_ms = now_ms();
        s_ctx.discovering = false;
        s_ctx.pairing = false;
        esp_err_t save_err = nvs_config_save_xbox_peer(s_ctx.target,
            s_ctx.target_ble, s_ctx.addr_type);
        if (save_err != ESP_OK)
            ESP_LOGW(TAG, "Could not save Xbox peer: %s", esp_err_to_name(save_err));
        bridge_set_xbox_connected(true);
        bridge_set_xbox_hid_open(true);
        adapter_status_on_xbox_connected();
        bt_glue_update_radio_scan();
        ESP_LOGI(TAG, "Xbox HID open (HID reports flowing; first report may take a moment)");

    }

    if (s_open_failed) {
        s_open_failed = false;
        s_ctx.connecting = false;
        s_ctx.connected = false;
        bool was_pairing = s_ctx.pairing;
        s_ctx.pairing = false;
        bridge_note_bt_error(s_open_status);
        bridge_note_reconnect();
        adapter_status_on_xbox_failed(s_open_status, was_pairing);
        ESP_LOGW(TAG, "Xbox open failed status=%d", s_open_status);
        clear_pending_events();
    }

    if (s_close_evt) {
        s_close_evt = false;
        bool was_connected = s_ctx.connected;
        s_ctx.connected = false;
        s_ctx.connecting = false;
        s_ctx.dev = NULL;
        reset_rumble_link();
        s_ctx.close_count++;
        s_ctx.pairing = false;
        if (was_connected) {
            bridge_note_reconnect();
        }
        bridge_note_xbox_close_status(s_close_status);
        bridge_set_xbox_hid_open(false);
        bridge_set_xbox_connected(false);
        adapter_status_on_xbox_disconnected(s_close_status);
        bt_glue_update_radio_scan();
        ESP_LOGW(TAG, "Xbox HID closed status=%d", s_close_status);
        s_ctx.last_report_ms = 0;
    }

    /* Candidate discovered during inquiry */
    bool have_candidate;
    uint8_t cand[6];
    bool cand_ble = false;
    uint8_t cand_addr_type = 0;
    portENTER_CRITICAL(&s_mux);
    have_candidate = s_candidate_valid;
    if (have_candidate) {
        memcpy(cand, s_candidate_bda, 6);
        cand_ble = s_candidate_ble;
        cand_addr_type = s_candidate_addr_type;
        s_candidate_valid = false;
    }
    portEXIT_CRITICAL(&s_mux);

    if (have_candidate && !s_ctx.connected && !s_ctx.connecting) {
        if (s_ctx.discovering) {
            stop_scan();
        }
        memcpy(s_ctx.target, cand, 6);
        s_ctx.has_target = true;
        s_ctx.want_connect = true;
        s_ctx.target_ble = cand_ble;
        s_ctx.addr_type = cand_addr_type;
        s_ctx.retry_count = 0;
        s_ctx.pairing = true;
        bridge_set_xbox_mac(cand);
        adapter_status_set_xbox_mac(cand);
        adapter_status_on_xbox_pairing_started();
        ESP_LOGI(TAG, "Selected Xbox controller " ESP_BD_ADDR_STR " via %s for pairing",
                 ESP_BD_ADDR_HEX(cand), cand_ble ? "BLE" : "Classic");
        s_ctx.last_attempt_ms = 0;
    }

    /* Discovery stopped */
    if (!s_disc_stopped && s_ctx.discovering && s_scan_stopping &&
        (now_ms() - s_scan_stop_ms) >= XBOX_SCAN_STOP_TIMEOUT_MS) {
        ESP_LOGW(TAG, "Xbox scan stop callback timed out; clearing scan state");
        s_disc_stopped = true;
    }
    if (s_disc_stopped) {
        s_disc_stopped = false;
        s_ctx.discovering = false;
        adapter_status_on_xbox_discovery_stopped();
        s_scan_stopping = false;
        ESP_LOGI(TAG, "Xbox %s scan complete", s_scanning_ble ? "BLE" : "Classic");
    }

    /* Pause inquiry for PS3 handshake/retry.  Bluedroid's inquiry uses the same
     * radio as the PS3 ACL/L2CAP setup and caused multi-second handshake
     * delays. */
    if (s_inquiry_paused && s_ctx.discovering && !s_scan_stopping) {
        stop_scan();
        ESP_LOGI(TAG, "Pausing Xbox scan for PS3 handshake");
        adapter_status_on_xbox_discovery_stopped();
    }

    handle_ps3_setup_pause();

    /* Serial request: forget controller */
    if (s_req_forget) {
        s_req_forget = false;
        if (s_ctx.connected && s_ctx.dev) {
            esp_hidh_dev_close(s_ctx.dev);
        } else if (s_ctx.connecting && !s_ctx.target_ble) {
            esp_bt_hid_host_disconnect(s_ctx.target);
        }
        nvs_config_forget_xbox_mac();
        memset(s_ctx.target, 0, sizeof(s_ctx.target));
        s_ctx.has_target = false;
        s_ctx.want_connect = true;
        s_ctx.target_ble = false;
        s_ctx.addr_type = 0;
        s_ctx.retry_count = 0;
        s_ctx.connecting = false;
        s_ctx.pairing = false;
        bridge_set_xbox_mac((const uint8_t[6]){0});
        adapter_status_clear_xbox_mac();
        ESP_LOGI(TAG, "Xbox controller pairing forgotten");
    }

    /* Serial request: explicit connect */
    if (s_req_connect) {
        s_req_connect = false;
        if (!s_ctx.connected) {
            uint8_t bda[6];
            xbox_transport_req_t req_transport;
            uint8_t req_addr_type;
            portENTER_CRITICAL(&s_mux);
            memcpy(bda, s_req_bda, 6);
            req_transport = s_req_transport;
            req_addr_type = s_req_addr_type;
            portEXIT_CRITICAL(&s_mux);
            if (s_ctx.discovering) {
                stop_scan();
            }
            bool new_target = !s_ctx.has_target || memcmp(s_ctx.target, bda, 6) != 0;
            if (req_transport == XBOX_TRANSPORT_BLE) {
                s_ctx.target_ble = true;
                s_ctx.addr_type = req_addr_type;
            } else if (req_transport == XBOX_TRANSPORT_CLASSIC) {
                s_ctx.target_ble = false;
                s_ctx.addr_type = 0;
            } else if (new_target) {
                s_ctx.target_ble = false;
                s_ctx.addr_type = 0;
            }
            memcpy(s_ctx.target, bda, 6);
            s_ctx.has_target = true;
            s_ctx.want_connect = true;
            s_ctx.retry_count = 0;
            s_ctx.pairing = new_target;
            s_ctx.last_attempt_ms = 0;
            nvs_config_save_xbox_peer(bda, s_ctx.target_ble, s_ctx.addr_type);
            bridge_set_xbox_mac(bda);
            adapter_status_set_xbox_mac(bda);
        }
    }

    /* Serial request: disconnect */
    if (s_req_disconnect) {
        s_req_disconnect = false;
        s_ctx.want_connect = false;
        if (s_ctx.discovering && !s_scan_stopping) {
            stop_scan();
        }
        if (s_ctx.dev) {
            esp_hidh_dev_close(s_ctx.dev);
        } else if (s_ctx.target_ble == false &&
                   (s_ctx.connected || s_ctx.connecting)) {
            esp_bt_hid_host_disconnect(s_ctx.target);
        }
        ESP_LOGI(TAG, "Xbox disconnected manually; automatic reconnect paused");
    }

    /* Serial request: scan now */
    if (s_req_scan) {
        s_req_scan = false;
        if (s_ctx.connected || s_ctx.connecting) {
            ESP_LOGI(TAG, "Xbox scan ignored while connected/connecting");
        } else if (!s_ctx.discovering && !s_inquiry_paused) {
            s_ctx.want_connect = true;
            start_scan();
        }
    }
}

static void xbox_task(void *arg)
{
    (void)arg;
    while (s_ctx.running) {
        uint32_t t = now_ms();
        handle_events();
        handle_rumble();

        if (s_ctx.want_connect && !s_ctx.connected && !s_ctx.connecting &&
            !s_inquiry_paused) {
            if (s_ctx.has_target) {
                /* If the stored controller is unreachable for several retries,
                 * periodically scan so a new controller in pairing mode can be
                 * picked up. */
                if (s_ctx.retry_count >= 3 && !s_ctx.discovering &&
                    (t - s_ctx.last_scan_ms) > 15000) {
                    start_scan();
                } else if (!s_ctx.discovering &&
                           (t - s_ctx.last_attempt_ms) > XBOX_RECONNECT_DELAY_MS) {
                    try_connect(s_ctx.target);
                }
            } else if (!s_ctx.discovering &&
                       (t - s_ctx.last_scan_ms) > 2000) {
                start_scan();
            }
        } else if (s_ctx.connecting) {
            if ((t - s_ctx.last_attempt_ms) > 12000) {
                ESP_LOGW(TAG, "Xbox connect attempt timed out");
                s_ctx.connecting = false;
                bool was_pairing = s_ctx.pairing;
                s_ctx.pairing = false;
                bridge_note_bt_error(-3);
                bridge_note_reconnect();
                adapter_status_on_xbox_failed(-3, was_pairing);
                if (s_ctx.has_target && !s_ctx.target_ble) {
                    esp_bt_hid_host_disconnect(s_ctx.target);
                }
                s_ctx.last_attempt_ms = t;
            }
        }

        handle_connected_state();

        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(50));
    }
    vTaskDelete(NULL);
}

esp_err_t xbox_bt_start(void)
{
    memset(&s_ctx, 0, sizeof(s_ctx));
    s_ctx.running = true;
    s_ctx.want_connect = true;

    /* Restore previously paired Xbox MAC from NVS. */
    controller_mapping_config_t cfg;
    bool has_xbox = false, has_ps3 = false;
    uint8_t xmac[6] = {0}, pmac[6] = {0};
    controller_mapping_default_config(&cfg);
    if (nvs_config_load(&cfg, &has_xbox, xmac, &has_ps3, pmac) == ESP_OK && has_xbox) {
        memcpy(s_ctx.target, xmac, 6);
        s_ctx.has_target = true;
        nvs_config_load_xbox_transport(&s_ctx.target_ble, &s_ctx.addr_type);
        bridge_set_xbox_mac(xmac);
        adapter_status_set_xbox_mac(xmac);
        ESP_LOGI(TAG, "Stored Xbox controller " ESP_BD_ADDR_STR " transport=%s addr_type=%u",
                 ESP_BD_ADDR_HEX(xmac), s_ctx.target_ble ? "BLE" : "Classic", s_ctx.addr_type);
    }

    esp_err_t err = xbox_ble_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Xbox BLE init failed: %s", esp_err_to_name(err));
        adapter_status_set_xbox_host_init(false, err);
        return err;
    }
    esp_hidh_config_t hidh_cfg = {
        .callback = xbox_hidh_event,
        .event_stack_size = 4096,
        .callback_arg = NULL,
    };
    err = esp_hidh_init(&hidh_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_hidh_init failed: %s", esp_err_to_name(err));
        bridge_note_bt_error((int)err);
        adapter_status_set_xbox_host_init(false, (int)err);
        return err;
    }

    BaseType_t ok = xTaskCreatePinnedToCore(xbox_task, "xbox_bt", XBOX_TASK_STACK, NULL,
                                XBOX_TASK_PRIO, &s_task, BRIDGE_APP_TASK_CORE);
    if (ok != pdPASS) {
        adapter_status_set_xbox_host_init(false, ESP_ERR_NO_MEM);
        return ESP_ERR_NO_MEM;
    }
    adapter_status_set_xbox_host_init(true, 0);
    adapter_status_on_xbox_waiting();
    ESP_LOGI(TAG, "Xbox HID host started");
    return ESP_OK;
}

void xbox_bt_request_scan(void)
{
    s_req_scan = true;
    s_ctx.last_scan_ms = 0;
    if (s_task) xTaskNotifyGive(s_task);
}

void xbox_bt_request_connect(const uint8_t bda[6],
                             xbox_transport_req_t transport, uint8_t addr_type)
{
    portENTER_CRITICAL(&s_mux);
    memcpy(s_req_bda, bda, 6);
    s_req_transport = transport;
    s_req_addr_type = addr_type;
    portEXIT_CRITICAL(&s_mux);
    s_req_connect = true;
    if (s_task) xTaskNotifyGive(s_task);
}

void xbox_bt_request_forget(void)
{
    s_req_forget = true;
    if (s_task) xTaskNotifyGive(s_task);
}

void xbox_bt_request_disconnect(void)
{
    s_req_disconnect = true;
    if (s_task) xTaskNotifyGive(s_task);
}

bool xbox_bt_is_connected(void)
{
    return s_ctx.connected;
}

bool xbox_bt_has_target(uint8_t out_bda[6])
{
    if (!s_ctx.has_target) return false;
    if (out_bda) memcpy(out_bda, s_ctx.target, 6);
    return true;
}

bool xbox_bt_bda_is_target(const uint8_t bda[6])
{
    if (!bda) return false;
    bool match = false;
    portENTER_CRITICAL(&s_mux);
    if (s_ctx.has_target && memcmp(s_ctx.target, bda, 6) == 0) {
        match = true;
    } else if (s_candidate_valid && memcmp(s_candidate_bda, bda, 6) == 0) {
        match = true;
    }
    portEXIT_CRITICAL(&s_mux);
    return match;
}

void xbox_bt_set_inquiry_paused(bool paused)
{
    if (s_inquiry_paused == paused) return;
    s_inquiry_paused = paused;
    if (!paused) {
        /* Give the radio a short breather before resuming discovery. */
        s_ctx.last_scan_ms = now_ms();
    }
    if (s_task) xTaskNotifyGive(s_task);
}

void xbox_bt_prepare_ps3_registration(void)
{
    s_req_ps3_setup = true;
    if (s_task) xTaskNotifyGive(s_task);
}
