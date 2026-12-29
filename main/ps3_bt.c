#include "ps3_bt.h"

#include <stdio.h>
#include <string.h>

#include "adapter_status.h"
#include "bt_glue.h"
#include "bt_state_machine.h"
#include "config.h"
#include "controller_state.h"
#include "diagnostics.h"
#include "latency.h"
#include "latency_trace.h"
#include "report_pacing.h"
#include "ps3_tx_gate.h"
#include "nvs_config.h"
#include "ps3_protocol.h"
#include "ps3_setup_policy.h"
#include "xbox_bt.h"
#include "xbox_ble.h"
#include "sdkconfig.h"

#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_hid_common.h"
#include "esp_hidd.h"
#include "esp_hidd_api.h"
#include "esp_bt_device.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "ps3_bt";

static esp_hid_raw_report_map_t s_report_map = {
    .data = ps3_hid_report_descriptor,
    .len = 0, /* set at runtime from ps3_hid_report_descriptor_len */
};

static esp_hid_device_config_t s_device_config = {
    .vendor_id = PS3_VENDOR_ID,
    .product_id = PS3_PRODUCT_ID,
    .version = PS3_VERSION,
    .device_name = PS3_SDP_NAME,
    .manufacturer_name = PS3_SDP_PROVIDER,
    .serial_number = "000000000001",
    .report_maps = &s_report_map,
    .report_maps_len = 1,
};

typedef struct {
    bool running;
    bool connected;
    bool enabled;
    bool connecting;
    bool f4_timeout_fired;
    bool registered;
    bool want_connect;
    bool incoming_acl;
    bool manual_connect;
    esp_hidd_dev_t *dev;
    ps3_protocol_ctx_t proto;
    uint8_t target[6];
    bool has_target;
    uint32_t connected_ms;
    uint32_t last_attempt_ms;
    uint32_t retry_delay_ms;
    uint32_t last_send_ms;
    uint32_t reconnect_count;
    uint32_t connect_count;
    uint32_t disconnect_count;
    uint32_t input_send_errors;
    uint32_t post_f4_sent;
    bool p2_signaled;
} ps3_ctx_t;

static ps3_ctx_t s_ctx;
static link_sm_t s_sm;
static TaskHandle_t s_task;
static esp_timer_handle_t s_pace_timer;
static uint32_t s_period_ms = PS3_INPUT_PERIOD_MS;
#ifdef CONFIG_BRIDGE_EXP_UNBOUNDED
static bool s_bounded = false;
#else
static bool s_bounded = true;
#endif
static int64_t s_last_submit_us;
static uint32_t s_last_input_sequence;
static uint32_t s_last_submitted_sequence;
static bool s_tx_stalled;
static uint32_t s_pending_sequence;
static portMUX_TYPE s_input_meta_mux = portMUX_INITIALIZER_UNLOCKED;
static int64_t s_pending_received_us;
static uint32_t s_last_handoff_sequence;
static report_pacer_t s_pacer;
static bool s_changes_only = true;
static bool s_retry_input;
static int64_t s_next_tx_check_us;

void ps3_bt_notify_input(void)
{
    if (s_task) xTaskNotifyGive(s_task);
}
void ps3_bt_on_input_rejected(void)
{
    __atomic_store_n(&s_retry_input, true, __ATOMIC_RELAXED);
    ps3_bt_notify_input();
}
void ps3_bt_set_changes_only(bool on)
{
    __atomic_store_n(&s_changes_only, on, __ATOMIC_RELAXED);
    ps3_bt_notify_input();
}
bool ps3_bt_get_changes_only(void)
{
    return __atomic_load_n(&s_changes_only, __ATOMIC_RELAXED);
}

void ps3_bt_on_input_handoff(uint16_t count)
{
    if (ps3_bt_get_bounded() && count == 1) {
        uint32_t sequence;
        int64_t received;
        portENTER_CRITICAL(&s_input_meta_mux);
        sequence = s_pending_sequence;
        received = s_pending_received_us;
        portEXIT_CRITICAL(&s_input_meta_mux);
        bridge_ack_input(sequence);
        if (sequence && sequence != s_last_handoff_sequence &&
            received / 1000 >= s_ctx.connected_ms) {
            s_last_handoff_sequence = sequence;
            latency_sample(LAT_RX_HANDOFF, esp_timer_get_time() - received);
        }
    }
    latency_handoff(count);
    if (s_task) xTaskNotifyGive(s_task);
}

static void pace_wakeup(void *arg)
{
    (void)arg;
    if (s_task) xTaskNotifyGive(s_task);
}

bool ps3_bt_set_period(uint32_t ms)
{
    if (ms != 8 && ms != 10 && ms != 40) return false;
    __atomic_store_n(&s_period_ms, ms, __ATOMIC_RELAXED);
    if (s_task) xTaskNotifyGive(s_task);
    return true;
}
uint32_t ps3_bt_get_period(void) { return __atomic_load_n(&s_period_ms, __ATOMIC_RELAXED); }
void ps3_bt_set_bounded(bool on) { __atomic_store_n(&s_bounded, on, __ATOMIC_RELAXED); }
bool ps3_bt_get_bounded(void) { return __atomic_load_n(&s_bounded, __ATOMIC_RELAXED); }
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static ps3_qos_state_t s_qos;

void ps3_bt_get_qos(ps3_qos_state_t *out)
{
    portENTER_CRITICAL(&s_mux);
    *out = s_qos;
    portEXIT_CRITICAL(&s_mux);
}

esp_err_t ps3_bt_request_qos(uint32_t slots)
{
    if (slots != 8 && slots != 16 && slots != 64) return ESP_ERR_INVALID_ARG;
    uint8_t target[6];
    portENTER_CRITICAL(&s_mux);
    if (!s_ctx.connected || !s_ctx.has_target) {
        portEXIT_CRITICAL(&s_mux);
        return ESP_ERR_INVALID_STATE;
    }
    memcpy(target, s_ctx.target, sizeof(target));
    s_qos = (ps3_qos_state_t){ .requested = true, .requested_slots = slots };
    portEXIT_CRITICAL(&s_mux);
    esp_err_t err = esp_bt_gap_set_qos(target, slots);
    portENTER_CRITICAL(&s_mux);
    s_qos.request_error = err;
    portEXIT_CRITICAL(&s_mux);
    return err;
}

static void record_qos_result(const uint8_t bda[6], int status, uint32_t slots)
{
    portENTER_CRITICAL(&s_mux);
    if (s_ctx.connected && s_ctx.has_target && s_qos.requested &&
        memcmp(s_ctx.target, bda, 6) == 0) {
        s_qos.complete = true;
        s_qos.status = status;
        s_qos.actual_slots = slots;
    }
    portEXIT_CRITICAL(&s_mux);
}

static void request_link_qos_if_due(uint32_t now)
{
    ps3_qos_state_t qos;
    ps3_bt_get_qos(&qos);
    if (s_ctx.connected && !qos.requested &&
        now - s_ctx.connected_ms >= PS3_QOS_SETTLE_MS) {
        /* Request once; rejection never drops the link or starts a retry loop. */
        (void)ps3_bt_request_qos(PS3_POLL_INTERVAL_SLOTS);
    }
}

static volatile bool s_req_connect;
static uint8_t s_req_bda[6];
static volatile bool s_req_forget;
static volatile bool s_req_disconnect;
static volatile bool s_hidd_connected;
static volatile bool s_hidd_disconnected;
static volatile bool s_registered_pending;
static volatile int s_disconnect_status;
static volatile bool s_started;
static volatile bool s_acl_setup_failed;
static volatile int s_acl_setup_reason;

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000ULL);
}

static void copy_local_mac(uint8_t out[6])
{
    const uint8_t *bda = esp_bt_dev_get_address();
    if (bda) {
        memcpy(out, bda, 6);
    } else {
        memset(out, 0, 6);
    }
}

void ps3_bt_get_local_mac(uint8_t out_bda[6])
{
    if (out_bda) copy_local_mac(out_bda);
}

/* A forced 7.5 ms BLE interval starves Classic LMP page/feature exchange on the
 * shared radio: PS3 ACL setup can stall until the supervision timeout. Keep
 * the Xbox link at an ordinary interval while a PS3 ACL/HID setup is active,
 * then restore the forced 7.5 ms interval once the HID link is established. */
static void relax_xbox_ble_for_ps3_setup(void)
{
    if (xbox_bt_is_connected()) {
        (void)xbox_ble_request_interval(BRIDGE_BLE_INTERVAL_UNITS);
    }
}

static void restore_xbox_ble_fast_interval(void)
{
    uint8_t xbox_bda[6];
    if (xbox_bt_is_connected() && xbox_bt_has_target(xbox_bda)) {
        (void)xbox_ble_request_fast_interval(xbox_bda);
    }
}

static void ps3_hidd_event(void *handler_args, esp_event_base_t base, int32_t id, void *event_data)
{
    (void)handler_args;
    (void)base;
    esp_hidd_event_t event = (esp_hidd_event_t)id;
    esp_hidd_event_data_t *param = (esp_hidd_event_data_t *)event_data;

    switch (event) {
    case ESP_HIDD_START_EVENT:
        s_started = param->start.status == ESP_OK;
        ESP_LOGI(TAG, "HID device stack started status=%d", param->start.status);
        if (s_task) xTaskNotifyGive(s_task);
        break;

    case ESP_HIDD_CONNECT_EVENT:
        if (param->connect.status == ESP_OK) {
            /* HIDD events are ordered on its event loop. Reset here, before
             * a subsequent FEATURE event can enable the new connection.
             * Resetting in ps3_task loses F4 if that task wakes up late. */
            portENTER_CRITICAL(&s_mux);
            s_ctx.proto.enabled = false;
            s_ctx.enabled = false;
            s_registered_pending = false;
            portEXIT_CRITICAL(&s_mux);
            s_ctx.dev = param->connect.dev;
            s_hidd_connected = true;
            if (s_task) xTaskNotifyGive(s_task);
        } else {
            ESP_LOGW(TAG, "HIDD connect failed status=%d", param->connect.status);
            bridge_note_bt_error((int)param->connect.status);
            adapter_status_note_error(ADAPTER_SOURCE_PS3, (int)param->connect.status, false);
            s_hidd_disconnected = true;
            s_disconnect_status = (int)param->connect.status;
            if (s_task) xTaskNotifyGive(s_task);
        }
        break;

    case ESP_HIDD_DISCONNECT_EVENT:
        s_ctx.dev = NULL;
        s_disconnect_status = param->disconnect.reason;
        s_hidd_disconnected = true;
        if (s_task) xTaskNotifyGive(s_task);
        break;

    case ESP_HIDD_FEATURE_EVENT: {
        uint8_t report_id = (uint8_t)param->feature.report_id;
        uint8_t trans = param->feature.trans_type;
        uint8_t rtype = param->feature.report_type;

        if (trans == ESP_HID_TRANS_GET_REPORT) {
            bridge_note_ps3_feature_get();
            uint8_t buf[PS3_FEATURE_REPORT_LEN + 8];
            size_t n;
            portENTER_CRITICAL(&s_mux);
            n = ps3_protocol_build_feature_report(&s_ctx.proto, report_id, buf, sizeof(buf));
            portEXIT_CRITICAL(&s_mux);
            ESP_LOGI(TAG, "PS3 GET_REPORT id=0x%02X buf_size=%u -> %u bytes",
                     report_id, (unsigned)param->feature.length, (unsigned)n);
            if (n == 0) {
                esp_bt_hid_device_report_error(ESP_HID_PAR_HANDSHAKE_RSP_ERR_INVALID_REP_ID);
            } else if (param->feature.dev) {
                esp_err_t err = esp_hidd_dev_feature_set(param->feature.dev,
                                                         param->feature.map_index,
                                                         report_id, buf, n);
                if (err != ESP_OK) {
                    ESP_LOGW(TAG, "feature_set(0x%02X) failed: %s", report_id, esp_err_to_name(err));
                    bridge_note_bt_error((int)err);
                }
            }
            diag_log_ps3_feature(report_id, true, param->feature.data, param->feature.length, buf, n);
        } else if (trans == ESP_HID_TRANS_SET_REPORT) {
            if (rtype == ESP_HID_REPORT_TYPE_OUTPUT) {
                bridge_note_ps3_output_report();
                (void)xbox_bt_submit_rumble(report_id, param->feature.data, param->feature.length);
                if (bridge_get_diag_verbose()) ESP_LOGI(TAG, "PS3 SET_REPORT output id=0x%02X len=%u",
                         report_id, (unsigned)param->feature.length);
                esp_bt_hid_device_report_error(ESP_HID_PAR_HANDSHAKE_RSP_SUCCESS);
                break;
            }
            bridge_note_ps3_feature_set();
            bool ok;
            portENTER_CRITICAL(&s_mux);
            ok = ps3_protocol_handle_set_report(&s_ctx.proto, report_id,
                                                param->feature.data, param->feature.length);
            s_ctx.enabled = s_ctx.proto.enabled;
            portEXIT_CRITICAL(&s_mux);
            if (report_id == PS3_FEATURE_ENABLE) {
                bridge_note_ps3_f4();
            }
            ESP_LOGI(TAG, "PS3 SET_REPORT feature id=0x%02X len=%u -> %s",
                     report_id, (unsigned)param->feature.length,
                     ok ? "ACK" : "unsupported");
            diag_log_ps3_feature(report_id, false, param->feature.data, param->feature.length, NULL, 0);
            if (ok && report_id == PS3_FEATURE_ENABLE) {
                /* The PS3 only sends F4 after it accepted the emulated DS3.
                 * Persist that registration from the task, never here in the
                 * Bluedroid callback. */
                s_registered_pending = true;
            }
            esp_bt_hid_device_report_error(ok ? ESP_HID_PAR_HANDSHAKE_RSP_SUCCESS
                                              : ESP_HID_PAR_HANDSHAKE_RSP_ERR_INVALID_REP_ID);
            if (s_task) xTaskNotifyGive(s_task);
        }
        break;
    }

    case ESP_HIDD_OUTPUT_EVENT:
        bridge_note_ps3_output_report();
        (void)xbox_bt_submit_rumble((uint8_t)param->output.report_id,
                                    param->output.data, param->output.length);
        if (bridge_get_diag_verbose()) ESP_LOGI(TAG, "PS3 output report id=0x%02X len=%u",
                 param->output.report_id, (unsigned)param->output.length);
        diag_log_ps3_feature((uint8_t)param->output.report_id, false,
                             param->output.data, param->output.length, NULL, 0);
        break;

    case ESP_HIDD_PROTOCOL_MODE_EVENT:
        ESP_LOGI(TAG, "PS3 protocol mode: %u", param->protocol_mode.protocol_mode);
        break;

    case ESP_HIDD_CONTROL_EVENT:
        ESP_LOGI(TAG, "PS3 control point: 0x%02X", param->control.control);
        break;

    default:
        break;
    }
}

void ps3_bt_on_gap_event(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param)
{
    if (!s_ctx.running) {
        return;
    }
    if (event == ESP_BT_GAP_QOS_CMPL_EVT) {
        record_qos_result(param->qos_cmpl.bda, param->qos_cmpl.stat,
                          param->qos_cmpl.t_poll);
        return;
    }
    if (event == ESP_BT_GAP_ACL_CONN_CMPL_STAT_EVT &&
        param->acl_conn_cmpl_stat.stat == ESP_BT_STATUS_SUCCESS) {
        const uint8_t *bda = param->acl_conn_cmpl_stat.bda;
        uint8_t xbox_target[6];
        bool is_xbox = xbox_bt_has_target(xbox_target) &&
                       memcmp(xbox_target, bda, 6) == 0;
        if (!is_xbox) {
            s_acl_setup_failed = false;
            /* Keep the radio free of Xbox inquiry while the PS3 performs
             * L2CAP/HIDP registration; the inquiry scan delayed the HIDD
             * open by several seconds and prevented the F4 handshake. */
            xbox_bt_set_inquiry_paused(true);
            /* A Classic ACL connection that is not our paired Xbox is almost
             * certainly the PS3. Remember it so the last PS3 is paged
             * automatically after link loss or reboot, whether or not F4
             * registration has been confirmed. */
            portENTER_CRITICAL(&s_mux);
            bool changed = !s_ctx.has_target || memcmp(s_ctx.target, bda, 6) != 0;
            if (changed) {
                memcpy(s_ctx.target, bda, 6);
                s_ctx.has_target = true;
                s_ctx.registered = false;
                s_ctx.want_connect = true;
                s_ctx.retry_delay_ms = PS3_RECONNECT_DELAY_MS;
            }
            /* The PS3 opened this ACL. Do not start our own outbound HID
             * connection while the PS3 owns the link: it may take tens of
             * seconds to finish authentication, SDP and its incoming HID
             * channel setup, and a simultaneous connect is rejected. */
            s_ctx.incoming_acl = true;
            s_ctx.last_attempt_ms = now_ms();
            s_ctx.manual_connect = false;
            bool known_registered = s_ctx.registered;
            portEXIT_CRITICAL(&s_mux);
            relax_xbox_ble_for_ps3_setup();
#if CONFIG_BRIDGE_PS3_QUIESCE_XBOX_BLE
            if (!known_registered) xbox_bt_prepare_ps3_registration();
#endif
            if (changed) {
                nvs_config_save_ps3_mac(bda);
                nvs_config_save_ps3_registered(false);
                bridge_set_ps3_mac(bda);
                adapter_status_set_ps3_mac(bda);
                link_sm_set_target(&s_sm, bda);
                adapter_status_on_ps3_pairing_started();
                ESP_LOGI(TAG, "Incoming PS3 address " ESP_BD_ADDR_STR " (registration mode)",
                         ESP_BD_ADDR_HEX(bda));
            } else if (known_registered) {
                adapter_status_on_ps3_connecting();
            } else {
                adapter_status_on_ps3_pairing_started();
            }
        }
    } else if (event == ESP_BT_GAP_ACL_DISCONN_CMPL_STAT_EVT) {
        if (!xbox_bt_bda_is_target(param->acl_disconn_cmpl_stat.bda)) {
            portENTER_CRITICAL(&s_mux);
            if (s_ctx.incoming_acl &&
                memcmp(s_ctx.target, param->acl_disconn_cmpl_stat.bda, 6) == 0) {
                s_ctx.incoming_acl = false;
                s_ctx.last_attempt_ms = now_ms();
            }
            portEXIT_CRITICAL(&s_mux);
            if (!s_ctx.connected) {
                restore_xbox_ble_fast_interval();
            }
            xbox_bt_set_inquiry_paused(false);
            /* An ACL can fail before HIDD ever opens. In that case there
             * is no HIDD_DISCONNECT event to clear the PAIRING display. */
            if (!s_ctx.connected && s_ctx.has_target &&
                memcmp(s_ctx.target, param->acl_disconn_cmpl_stat.bda, 6) == 0) {
                s_acl_setup_reason = param->acl_disconn_cmpl_stat.reason;
                s_acl_setup_failed = true;
                if (s_task) xTaskNotifyGive(s_task);
            }
        }
    }
}

static bool s_congested;
void ps3_bt_on_congestion(bool congested)
{
    __atomic_store_n(&s_congested, congested, __ATOMIC_RELAXED);
    if (!congested) ps3_bt_notify_input();
}
static bool send_input_report(bool pre_enable)
{
    if (!s_ctx.connected || !s_ctx.dev || s_tx_stalled ||
        __atomic_load_n(&s_congested, __ATOMIC_RELAXED)) {
        return false;
    }
    if (!pre_enable && !s_ctx.enabled) {
        return false;
    }
    if (ps3_bt_get_bounded() && ps3_tx_gate_pending()) return false;
    latency_tx_state_t timing;
    latency_get_tx_state(&timing);
    if (ps3_bt_get_bounded() && timing.pending) return false;
    input_sample_t input;
    bool edge = bridge_peek_input(&input);
    if (!report_schedule_due(esp_timer_get_time(), s_last_submit_us,
                             ps3_bt_get_period(),
                             input.sequence != s_last_submitted_sequence,
                             ps3_bt_get_bounded(), ps3_bt_get_changes_only())) {
        return false;
    }
    controller_state_t state = input.state;
    int64_t build_started_us = esp_timer_get_time();
    uint8_t report[PS3_INPUT_REPORT_LEN];
    if (pre_enable) ps3_protocol_build_generic_input_report(&state, report);
    else ps3_protocol_build_input_report(&state, report);

    int64_t built_us = esp_timer_get_time();
    latency_built(built_us);
    latency_sample(LAT_BUILD, built_us - build_started_us);
    int64_t submitted_us = esp_timer_get_time();
    bool retry = __atomic_exchange_n(&s_retry_input, false, __ATOMIC_RELAXED);
#if CONFIG_BRIDGE_LATENCY_TRACE && CONFIG_BRIDGE_LATENCY_STICK_LOG
    int64_t stick_at = esp_timer_get_time();
    trace_stick_sample(stick_at, input.received_us,
                       input.state.lx, input.state.ly, input.state.rx, input.state.ry, 0);
#endif
    if (!report_pacer_due(&s_pacer, report, submitted_us, edge,
                          ps3_bt_get_changes_only(), retry, PS3_IDLE_HEARTBEAT_MS)) {
        latency_suppressed();
        bridge_ack_input(input.sequence); /* identical analog sample, no edge */
        s_next_tx_check_us = s_pacer.accepted_us + (int64_t)PS3_IDLE_HEARTBEAT_MS * 1000;
        return false;
    }
#if CONFIG_BRIDGE_LATENCY_TRACE && CONFIG_BRIDGE_LATENCY_STICK_LOG
    trace_stick_mark_sent(stick_at);
#endif
    uint32_t submitted_ms = submitted_us / 1000;
    portENTER_CRITICAL(&s_input_meta_mux);
    s_pending_sequence = input.sequence;
    s_pending_received_us = input.received_us;
    portEXIT_CRITICAL(&s_input_meta_mux);
    if (!latency_begin_send(submitted_us, ps3_bt_get_bounded())) return false;
#if CONFIG_BRIDGE_LATENCY_TRACE
    trace_event(TRACE_SOURCE, input.received_us, input.sequence);
#endif
    s_last_submit_us = submitted_us;
    s_next_tx_check_us = submitted_us + (int64_t)ps3_bt_get_period() * 1000;
    esp_err_t err = esp_hidd_dev_input_set(s_ctx.dev, 0, 1, &report[1], PS3_INPUT_REPORT_LEN - 1);
    latency_sample(LAT_API, esp_timer_get_time() - submitted_us);
    if (err != ESP_OK) {
        latency_send_failed();
        s_ctx.input_send_errors++;
        ESP_LOGW(TAG, "input_set failed: %s", esp_err_to_name(err));
        bridge_note_bt_error((int)err);
        adapter_status_note_error(ADAPTER_SOURCE_PS3, (int)err, false);
        return false;
    }
    report_pacer_accepted(&s_pacer, report, submitted_us);
    s_last_submitted_sequence = input.sequence;
    bridge_note_ps3_report_sent();
    if (!ps3_bt_get_bounded()) bridge_ack_input(input.sequence);
    if (input.sequence && input.sequence != s_last_input_sequence &&
        input.received_us / 1000 >= s_ctx.connected_ms) {
        s_last_input_sequence = input.sequence;
        latency_sample(LAT_RX_SUBMIT, submitted_us - input.received_us);
        bridge_note_ps3_forwarding(input.sequence, input.received_us / 1000,
                                   submitted_ms, (esp_timer_get_time() - submitted_us) / 1000);
    }
    if (!pre_enable) {
        s_ctx.post_f4_sent++;
        if (!s_ctx.p2_signaled && s_ctx.post_f4_sent >= PS3_INITIAL_BURST_COUNT) {
            s_ctx.p2_signaled = true;
            adapter_status_on_p2_ready();
        }
    }
    diag_record_ps3_input(report);
    s_ctx.last_send_ms = now_ms();
    return true;
}

static void bump_retry_backoff(void)
{
    uint32_t d = s_ctx.retry_delay_ms;
    if (d < PS3_RECONNECT_DELAY_MS) {
        d = PS3_RECONNECT_DELAY_MS;
    }
    d *= 2;
    if (d > PS3_CONNECT_BACKOFF_MAX_MS) {
        d = PS3_CONNECT_BACKOFF_MAX_MS;
    }
    s_ctx.retry_delay_ms = d;
}

static void start_outbound_connect(void)
{
    uint8_t target[6];
    portENTER_CRITICAL(&s_mux);
    memcpy(target, s_ctx.target, 6);
    portEXIT_CRITICAL(&s_mux);

    s_ctx.connecting = true;
    s_ctx.manual_connect = false;
    s_ctx.last_attempt_ms = now_ms();
    s_ctx.reconnect_count++;
    adapter_status_on_ps3_connecting();
    ESP_LOGI(TAG, "Connecting to PS3 " ESP_BD_ADDR_STR " (attempt %u)",
             ESP_BD_ADDR_HEX(target), s_ctx.reconnect_count);
    relax_xbox_ble_for_ps3_setup();
    esp_err_t err = esp_bt_hid_device_connect(target);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "esp_bt_hid_device_connect failed: %s", esp_err_to_name(err));
        s_ctx.connecting = false;
        bump_retry_backoff();
        bridge_note_bt_error((int)err);
        adapter_status_note_error(ADAPTER_SOURCE_PS3, (int)err, false);
        adapter_status_on_ps3_waiting();
        restore_xbox_ble_fast_interval();
    }
}

static void handle_acl_setup_failure(uint32_t t)
{
    if (!s_acl_setup_failed) return;
    s_acl_setup_failed = false;
    if (!s_ctx.connected && !s_hidd_connected) {
        int reason = s_acl_setup_reason;
        s_ctx.connecting = false;
        s_ctx.last_attempt_ms = t;
        adapter_status_on_ps3_failed(reason, !s_ctx.registered);
        ESP_LOGW(TAG, "PS3 ACL lost before HID setup, reason=0x%x; registration not complete",
                 reason);
    }
}

static void ps3_task(void *arg)
{
    (void)arg;
    uint32_t last_tick = now_ms();
    bool burst_started = false;
    uint32_t initial_burst = 0;
    uint32_t pre_f4_burst = 0;

    while (s_ctx.running) {
        uint32_t t = now_ms();
        uint32_t dt = t - last_tick;
        last_tick = t;

        handle_acl_setup_failure(t);

        if (s_hidd_connected) {
            s_hidd_connected = false;
            s_ctx.connected = true;
            portENTER_CRITICAL(&s_mux);
            memset(&s_qos, 0, sizeof(s_qos));
            portEXIT_CRITICAL(&s_mux);
            latency_link_reset();
            ps3_bt_on_congestion(false);
            bridge_reset_input_mailbox();
            s_last_input_sequence = 0;
            s_last_submitted_sequence = 0;
            s_last_handoff_sequence = 0;
            s_tx_stalled = false;
            memset(&s_pacer, 0, sizeof(s_pacer));
            __atomic_store_n(&s_retry_input, false, __ATOMIC_RELAXED);
            s_next_tx_check_us = 0;
            s_ctx.connecting = false;
            s_ctx.f4_timeout_fired = false;
            s_ctx.connected_ms = t;
            s_ctx.last_attempt_ms = t;
            s_ctx.incoming_acl = false;
            s_ctx.manual_connect = false;
            s_ctx.retry_delay_ms = PS3_RECONNECT_DELAY_MS;
            s_ctx.connect_count++;
            burst_started = false;
            pre_f4_burst = PS3_INITIAL_BURST_COUNT;
            s_ctx.last_send_ms = t - PS3_INPUT_PERIOD_MS;
            s_ctx.post_f4_sent = 0;
            s_ctx.p2_signaled = false;
            bridge_set_ps3_connected(true, false);
            adapter_status_on_ps3_link_connected();
            bt_glue_update_radio_scan();
            /* Keep the ordinary BLE interval while the PS3 HID link is up.
             * A forced 7.5 ms interval stalls Classic L2CAP TX handoff. */
            link_sm_handle(&s_sm, LINK_EV_CONNECT_OK);
            ESP_LOGI(TAG, "PS3 HID connected; sending initial input, waiting for F4 (timeout %d ms)",
                     PS3_F4_TIMEOUT_MS);

        }

        if (s_hidd_disconnected) {
            s_hidd_disconnected = false;
            xbox_bt_stop_rumble();
            bool was_connected = s_ctx.connected;
            s_ctx.connected = false;
            latency_link_reset();
            ps3_bt_on_congestion(false);
            (void)xbox_ble_request_interval(BRIDGE_BLE_INTERVAL_UNITS);
            s_registered_pending = false;
            s_ctx.enabled = false;
            s_ctx.connecting = false;
            s_ctx.manual_connect = false;
            s_ctx.dev = NULL;
            s_ctx.disconnect_count++;
            s_ctx.last_attempt_ms = t;
            burst_started = false;
            pre_f4_burst = 0;
            s_ctx.post_f4_sent = 0;
            s_ctx.p2_signaled = false;
            portENTER_CRITICAL(&s_mux);
            s_ctx.proto.enabled = false;
            portEXIT_CRITICAL(&s_mux);
            bridge_note_ps3_close_status(s_disconnect_status);
            bridge_set_ps3_connected(false, false);
            xbox_bt_set_inquiry_paused(false);
            bt_glue_update_radio_scan();
            adapter_status_on_ps3_disconnected(s_disconnect_status);
            if (was_connected) {
                s_ctx.retry_delay_ms = PS3_RECONNECT_DELAY_MS;
                bridge_note_reconnect();
            } else {
                bump_retry_backoff();
            }
            if (!s_ctx.registered && !s_ctx.want_connect) {
                /* No reconnect requested (for example after a manual
                 * disconnect): stay passively discoverable. */
                adapter_status_on_ps3_discoverable();
            }
            ESP_LOGW(TAG, "PS3 HID disconnected reason=%d", s_disconnect_status);
            link_sm_result_t r = link_sm_handle(&s_sm, LINK_EV_DISCONNECT);
            if (r.action == LINK_ACTION_SCHEDULE_RETRY) {
                s_ctx.last_attempt_ms = t;
            }
        }

        /* Process link-up first: F4 may already have arrived before this
         * task consumes the connection notification. Disconnect wins over
         * registration when both notifications are pending. */
        if (s_registered_pending) {
            s_registered_pending = false;
            if (s_ctx.connected && s_ctx.enabled) {
                bool first = !s_ctx.registered;
                s_ctx.registered = true;
                s_ctx.want_connect = true;
                s_ctx.retry_delay_ms = PS3_RECONNECT_DELAY_MS;
                if (first) {
                    esp_err_t nerr = nvs_config_save_ps3_registered(true);
                    ESP_LOGI(TAG, "PS3 registration confirmed (F4); saved=%s",
                             esp_err_to_name(nerr));
                }
            }
        }

        if (s_req_forget) {
            s_req_forget = false;
            bool had_link = s_ctx.connected || s_ctx.connecting;
            nvs_config_forget_ps3_mac();
            portENTER_CRITICAL(&s_mux);
            memset(s_ctx.target, 0, 6);
            s_ctx.has_target = false;
            s_ctx.registered = false;
            s_ctx.want_connect = false;
            s_ctx.incoming_acl = false;
            s_ctx.manual_connect = false;
            s_ctx.retry_delay_ms = PS3_RECONNECT_DELAY_MS;
            portEXIT_CRITICAL(&s_mux);
            s_ctx.connecting = false;
            s_ctx.last_attempt_ms = t;
            link_sm_clear_target(&s_sm);
            adapter_status_clear_ps3_mac();
            adapter_status_on_ps3_discoverable();
            xbox_bt_set_inquiry_paused(false);
            if (had_link) {
                esp_bt_hid_device_disconnect();
            }
            ESP_LOGI(TAG, "PS3 pairing forgotten");
        }

        if (s_req_connect) {
            s_req_connect = false;
            uint8_t bda[6];
            portENTER_CRITICAL(&s_mux);
            memcpy(bda, s_req_bda, 6);
            portEXIT_CRITICAL(&s_mux);
            portENTER_CRITICAL(&s_mux);
            bool changed = !s_ctx.has_target || memcmp(s_ctx.target, bda, 6) != 0;
            memcpy(s_ctx.target, bda, 6);
            s_ctx.has_target = true;
            if (changed) {
                s_ctx.registered = false;
            }
            s_ctx.want_connect = true;
            s_ctx.manual_connect = true;
            s_ctx.retry_delay_ms = PS3_RECONNECT_DELAY_MS;
            portEXIT_CRITICAL(&s_mux);
            if (changed) {
                nvs_config_save_ps3_mac(bda);
                nvs_config_save_ps3_registered(false);
            }
            bridge_set_ps3_mac(bda);
            adapter_status_set_ps3_mac(bda);
            link_sm_set_target(&s_sm, bda);
            if (!s_ctx.connected) {
                s_ctx.last_attempt_ms = 0;
            }
            ESP_LOGI(TAG, "Manual PS3 connect requested for " ESP_BD_ADDR_STR,
                     ESP_BD_ADDR_HEX(bda));
        }

        if (s_req_disconnect) {
            s_req_disconnect = false;
            s_ctx.want_connect = false;
            s_ctx.connecting = false;
            s_ctx.manual_connect = false;
            s_ctx.last_attempt_ms = t;
            xbox_bt_set_inquiry_paused(false);
            if (s_ctx.connected) {
                esp_bt_hid_device_disconnect();
            }
        }

        if (s_ctx.connected) {
            /* Application wakeups cannot change the PS3 master's polling. */
            request_link_qos_if_due(t);
            portENTER_CRITICAL(&s_mux);
            bool enabled = s_ctx.enabled;
            portEXIT_CRITICAL(&s_mux);

            if (enabled && !burst_started) {
                burst_started = true;
                pre_f4_burst = 0;
                initial_burst = PS3_INITIAL_BURST_COUNT;
                /* Bluedroid is now fully connected; make sure the PS3 sees
                 * the reports immediately as well as after F4. */
                s_ctx.last_send_ms = t - PS3_INPUT_PERIOD_MS;
                ESP_LOGI(TAG, "PS3 enabled (F4); starting input reports");
                adapter_status_on_ds3_enabled();
                link_sm_handle(&s_sm, LINK_EV_ENABLE);
                /* Registration completed; let Xbox inquiry resume. */
                xbox_bt_set_inquiry_paused(false);

            }

            if (enabled) {
                if (send_input_report(false) && initial_burst > 0) initial_burst--;
            } else {
                /* Generic HID hosts need not send Sony's vendor-specific
                 * F4. Keep standard HID reports flowing for that case, while
                 * retaining the distinction from native DS3 enable/P2 state. */
#if CONFIG_BRIDGE_PS3_HID_STREAM_BEFORE_F4
                /* Let the Classic link settle and the BLE controller finish
                 * reconnecting before streaming idle frames continuously.
                 * No mapped input is available while Xbox is disconnected. */
                if (ps3_setup_input_due(xbox_bt_is_connected(), pre_f4_burst,
                    t - s_ctx.last_send_ms, 0)) {
                    if (send_input_report(true) && pre_f4_burst > 0) pre_f4_burst--;
                }
#else
                if (pre_f4_burst > 0 &&
                    (t - s_ctx.last_send_ms) >= PS3_PRE_INPUT_PERIOD_MS) {
                    if (send_input_report(true)) {
                        pre_f4_burst--;
                    }
                }
#endif
                ps3_setup_action_t action = ps3_setup_action(enabled,
                    s_ctx.registered, t - s_ctx.connected_ms, PS3_F4_TIMEOUT_MS);
                if (!s_ctx.f4_timeout_fired && action != PS3_SETUP_WAIT) {
                    s_ctx.f4_timeout_fired = true;
                    if (action == PS3_SETUP_RETRY) {
                        bridge_note_reconnect();
                        ESP_LOGW(TAG, "Registered PS3 sent no F4 within %d ms; disconnecting for retry",
                                 PS3_F4_TIMEOUT_MS);
                        adapter_status_note_error(ADAPTER_SOURCE_PS3, -5, false);
                        esp_bt_hid_device_disconnect();
                    } else {
                        ESP_LOGW(TAG, "PS3 HID linked but no F4 after %d ms; keeping registration link open (DS3 enable unconfirmed)",
                                 PS3_F4_TIMEOUT_MS);
                        /* Registration may remain idle indefinitely. Do not
                         * starve Xbox discovery while waiting for the host. */
                        xbox_bt_set_inquiry_paused(false);
                    }
                }
            }
        } else if (!s_ctx.connecting) {
            bool has_target;
            bool want_connect;
            bool incoming_acl;
            bool manual_connect;
            uint32_t last_attempt_ms;
            portENTER_CRITICAL(&s_mux);
            has_target = s_ctx.has_target;
            want_connect = s_ctx.want_connect;
            incoming_acl = s_ctx.incoming_acl;
            manual_connect = s_ctx.manual_connect;
            last_attempt_ms = s_ctx.last_attempt_ms;
            portEXIT_CRITICAL(&s_mux);
            uint32_t delay = s_ctx.retry_delay_ms;
            if (delay < PS3_RECONNECT_DELAY_MS) {
                delay = PS3_RECONNECT_DELAY_MS;
            }
            if (want_connect && has_target && s_started &&
                (manual_connect || !incoming_acl) &&
                (manual_connect || (t - last_attempt_ms) >= delay)) {
                start_outbound_connect();
            }
        } else if (s_ctx.connecting && (t - s_ctx.last_attempt_ms) > 12000) {
            ESP_LOGW(TAG, "PS3 connect attempt timed out");
            s_ctx.connecting = false;
            s_ctx.last_attempt_ms = t;
            bump_retry_backoff();
            relax_xbox_ble_for_ps3_setup();
            /* Best-effort cancellation; Bluedroid may still be finishing the
             * pending L2CAP channel and reject this as busy. */
            esp_bt_hid_device_disconnect();
            bridge_note_bt_error(-4);
            adapter_status_note_error(ADAPTER_SOURCE_PS3, -4, false);
            adapter_status_on_ps3_waiting();
        }

        /* Feed the generic link state machine timer (logs/actions only here). */
        (void)link_sm_tick(&s_sm, dt);

        /* A high-resolution one-shot avoids the 10 ms FreeRTOS tick rounding
         * an 8 ms interval, and never catches up with a burst after a delay. */
        if (s_ctx.connected) {
            latency_tx_state_t tx;
            latency_get_tx_state(&tx);
            if (ps3_bt_get_bounded() && tx.pending && !s_tx_stalled &&
                esp_timer_get_time() - tx.submitted_us > 1000000) {
                s_tx_stalled = true;
                latency_send_failed();
                bridge_note_bt_error(-6);
                ESP_LOGW(TAG, "Input stuck before L2CAP handoff; reconnecting without queueing more reports");
                esp_bt_hid_device_disconnect();
            }
            int64_t due = s_last_submit_us + (int64_t)ps3_bt_get_period() * 1000;
            if (s_next_tx_check_us > due) due = s_next_tx_check_us;
            int64_t wait_us = due - esp_timer_get_time();
            if (ps3_bt_get_bounded() && (tx.pending || ps3_tx_gate_pending())) wait_us = 8000;
            if (s_tx_stalled || (!s_ctx.enabled && pre_f4_burst == 0 &&
                                 !xbox_bt_is_connected())) wait_us = 40000;
            if (wait_us < 1000) wait_us = 1000;
            if (wait_us > 40000) wait_us = 40000;
            esp_timer_stop(s_pace_timer);
            esp_timer_start_once(s_pace_timer, wait_us);
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        } else {
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(10));
        }
    }
    vTaskDelete(NULL);
}

esp_err_t ps3_bt_start(void)
{
    memset(&s_ctx, 0, sizeof(s_ctx));
    s_ctx.running = true;
    s_report_map.len = (uint16_t)ps3_hid_report_descriptor_len;

    uint8_t local_mac[6];
    copy_local_mac(local_mac);
    ps3_protocol_init(&s_ctx.proto, local_mac);
    adapter_status_set_local_mac(local_mac);

    controller_mapping_config_t cfg;
    bool has_xbox = false, has_ps3 = false;
    uint8_t xmac[6] = {0}, pmac[6] = {0};
    controller_mapping_default_config(&cfg);
    bool registered = nvs_config_ps3_registered();
    if (nvs_config_load(&cfg, &has_xbox, xmac, &has_ps3, pmac) == ESP_OK && has_ps3) {
        memcpy(s_ctx.target, pmac, 6);
        s_ctx.has_target = true;
        s_ctx.registered = registered;
        s_ctx.want_connect = true;
        s_ctx.retry_delay_ms = PS3_RECONNECT_DELAY_MS;
        bridge_set_ps3_mac(pmac);
        adapter_status_set_ps3_mac(pmac);
        if (registered) {
            ESP_LOGI(TAG, "Stored PS3 address " ESP_BD_ADDR_STR
                     " (registered; will reconnect automatically)",
                     ESP_BD_ADDR_HEX(pmac));
        } else {
            ESP_LOGI(TAG, "Stored PS3 address " ESP_BD_ADDR_STR
                     " (not F4-confirmed; will reconnect automatically)",
                     ESP_BD_ADDR_HEX(pmac));
        }
    }

    /* PS3 setup/reconnect timers are owned by this task. A second generic
     * enable timeout would falsely move a still-linked session to DISCONNECTED. */
    link_sm_init(&s_sm, 0, PS3_RECONNECT_DELAY_MS, 0);
    if (s_ctx.has_target) {
        link_sm_set_target(&s_sm, s_ctx.target);
    }

    esp_err_t err = esp_hidd_dev_init(&s_device_config, ESP_HID_TRANSPORT_BT,
                                      ps3_hidd_event, &s_ctx.dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_hidd_dev_init failed: %s", esp_err_to_name(err));
        bridge_note_bt_error((int)err);
        adapter_status_set_ps3_device_init(false, (int)err);
        return err;
    }

    const esp_timer_create_args_t timer_args = {
        .callback = pace_wakeup, .name = "ps3_pace",
    };
    err = esp_timer_create(&timer_args, &s_pace_timer);
    if (err != ESP_OK) return err;

    BaseType_t ok = xTaskCreatePinnedToCore(ps3_task, "ps3_bt", PS3_TX_TASK_STACK, NULL,
                                PS3_TX_TASK_PRIO, &s_task, BRIDGE_APP_TASK_CORE);
    if (ok != pdPASS) {
        esp_timer_delete(s_pace_timer);
        adapter_status_set_ps3_device_init(false, ESP_ERR_NO_MEM);
        return ESP_ERR_NO_MEM;
    }
    adapter_status_on_ps3_discoverable();
    ESP_LOGI(TAG, "PS3 HID device started, local MAC " ESP_BD_ADDR_STR,
             ESP_BD_ADDR_HEX(local_mac));
    return ESP_OK;
}

void ps3_bt_request_connect(const uint8_t bda[6])
{
    portENTER_CRITICAL(&s_mux);
    memcpy(s_req_bda, bda, 6);
    portEXIT_CRITICAL(&s_mux);
    s_req_connect = true;
    if (s_task) xTaskNotifyGive(s_task);
}

void ps3_bt_request_forget(void)
{
    s_req_forget = true;
    if (s_task) xTaskNotifyGive(s_task);
}

void ps3_bt_request_disconnect(void)
{
    s_req_disconnect = true;
    if (s_task) xTaskNotifyGive(s_task);
}

bool ps3_bt_is_connected(void)
{
    bool v;
    portENTER_CRITICAL(&s_mux);
    v = s_ctx.connected;
    portEXIT_CRITICAL(&s_mux);
    return v;
}

bool ps3_bt_link_active(void)
{
    bool v;
    portENTER_CRITICAL(&s_mux);
    v = s_ctx.connected || s_ctx.connecting || s_ctx.incoming_acl;
    portEXIT_CRITICAL(&s_mux);
    return v || s_hidd_connected;
}

bool ps3_bt_is_enabled(void)
{
    bool v;
    portENTER_CRITICAL(&s_mux);
    v = s_ctx.enabled;
    portEXIT_CRITICAL(&s_mux);
    return v;
}

bool ps3_bt_is_registered(void)
{
    bool v;
    portENTER_CRITICAL(&s_mux);
    v = s_ctx.registered;
    portEXIT_CRITICAL(&s_mux);
    return v;
}

bool ps3_bt_has_target(uint8_t out_bda[6])
{
    bool v;
    portENTER_CRITICAL(&s_mux);
    v = s_ctx.has_target;
    if (v && out_bda) memcpy(out_bda, s_ctx.target, 6);
    portEXIT_CRITICAL(&s_mux);
    return v;
}
