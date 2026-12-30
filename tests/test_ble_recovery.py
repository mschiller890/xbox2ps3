#!/usr/bin/env python3
"""Fault-inject the actual patched setup functions with mocked GATT APIs.

This verifies local failure/ownership sequencing, not Bluetooth or concurrency.
It needs a host C compiler, but no ESP-IDF headers or board.
"""
from pathlib import Path
import os
import subprocess
import tempfile

source = (Path(__file__).resolve().parents[1] /
          "components/esp_hid/ble_hidh.c").read_text()


def function(signature, text=source):
    start = text.index(signature)
    brace = text.index("{", start)
    depth = 1
    end = brace + 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]


prefix = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
typedef int esp_err_t;
typedef int esp_gatt_if_t;
typedef int esp_gatt_status_t;
typedef int esp_gatt_write_type_t;
typedef int esp_gatt_auth_req_t;
typedef uint8_t esp_ble_addr_type_t;
typedef uint8_t esp_bd_addr_t[6];
typedef struct device {
    bool in_use, connected;
    int transport, status;
    struct { uint8_t bda[6]; } addr;
    struct { int conn_id, address_type, appearance; } ble;
    void *reports;
    void (*close)(void), (*report_write)(void), (*report_read)(void), (*dump)(void);
} esp_hidh_dev_t;
typedef struct {
    uint8_t remote_bda[6], remote_addr_type, own_addr_type;
    bool is_direct, is_aux;
    int phy_mask;
} esp_ble_gatt_creat_conn_params_t;
typedef struct { int gattc_if; uint8_t remote_bda[6]; } esp_ble_gattc_cancel_open_params_t;
typedef struct { struct { int status; esp_hidh_dev_t *dev; } open; } esp_hidh_event_data_t;
#define ESP_OK 0
#define ESP_GATT_OK 0
#define ESP_GATT_ERROR 1
#define ESP_BD_ADDR_LEN 6
#define ESP_HID_TRANSPORT_BLE 0
#define ESP_HID_APPEARANCE_GENERIC 0
#define BLE_ADDR_TYPE_PUBLIC 0
#define ESP_HIDH_EVENTS 0
#define ESP_HIDH_OPEN_EVENT 0
#define portMAX_DELAY 0xffffffffu
#define pdTRUE 1
#define pdMS_TO_TICKS(x) (x)
#define ESP_LOGE(...) ((void)0)
static int warning_count;
#define ESP_LOGW(...) ((void)warning_count++)
#define ESP_LOGI(...) ((void)0)
#define XBOX_FIRST_INPUT_WARNING_MS 10000
static struct {
    bool connected, input_warning_shown, connecting, registered, target_ble, enabled, p2_signaled;
    bool has_target, incoming_acl, acl_up;
    uint32_t connected_ms, last_attempt_ms, last_send_ms, post_f4_sent, input_send_errors;
    uint8_t target[6], acl_bda[6];
    uint32_t acl_setup_ms;
    esp_hidh_dev_t *dev;
} s_ctx;
static bool s_received_input;
static bool s_req_ps3_setup, s_inquiry_paused;
static int temporary_closes;
static void esp_hidh_dev_close(esp_hidh_dev_t *dev) { assert(dev); temporary_closes++; }
static bool s_acl_setup_failed, s_hidd_connected, failed_pairing, s_abort_active;
static int s_acl_setup_reason, failed_calls, failed_reason;
static int s_mux;
static void adapter_status_on_ps3_failed(int reason, bool pairing) {
    failed_calls++; failed_reason = reason; failed_pairing = pairing;
}
static int teardown_calls, ble_policy_calls;
static uint8_t teardown_bda[6];
static bool teardown_restore;
static uint32_t teardown_at;
static void start_teardown_abort(const uint8_t bda[6], bool restore_plug, uint32_t t) {
    teardown_calls++; memcpy(teardown_bda, bda, 6);
    teardown_restore = restore_plug; teardown_at = t;
}
static void apply_xbox_ble_policy(void) { ble_policy_calls++; }
#define ESP_ERR_INVALID_ARG -10
#define ESP_ERR_INVALID_STATE -11
typedef struct { uint8_t bda[6]; uint16_t min_int, max_int, latency, timeout; } esp_ble_conn_update_params_t;
static bool timing_connected = true, timing_target = true;
static int timing_requests, timing_result;
static esp_ble_conn_update_params_t last_timing;
static bool xbox_bt_is_connected(void) { return timing_connected; }
static bool xbox_bt_has_target(uint8_t *bda) { memset(bda, 0x42, 6); return timing_target; }
static esp_err_t esp_ble_gap_update_conn_params(esp_ble_conn_update_params_t *p) {
    last_timing = *p; timing_requests++; return timing_result;
}
static uint32_t fake_now;
static uint32_t now_ms(void) { return fake_now; }
#define PS3_INPUT_REPORT_LEN 49
#define PS3_INITIAL_BURST_COUNT 3
#define ADAPTER_SOURCE_PS3 1
#include "input_mailbox.h"
#include "latency.h"
#include "report_pacing.h"
static int input_writes, reports_sent, ready_events, native_builds, generic_builds;
typedef struct {
    controller_state_t mapped;
    uint32_t xbox_reports, last_input_ms, forwarded_input_sequence, forwarding_samples;
    uint32_t forwarding_age_last_ms, forwarding_age_max_ms, forwarding_call_max_ms;
    uint64_t forwarding_age_total_ms;
} bridge_snapshot_t;
static bridge_snapshot_t s_state;
static void lock(void) {}
static void unlock(void) {}
static bool s_tx_stalled;
static bool s_congested;
static uint32_t s_pending_sequence, s_last_input_sequence, s_last_submitted_sequence;
static int64_t s_pending_received_us, s_next_tx_check_us;
static bool s_retry_input;
static int s_input_meta_mux;
#define portENTER_CRITICAL(p) ((void)(p))
#define portEXIT_CRITICAL(p) ((void)(p))
#define PS3_IDLE_HEARTBEAT_MS 100
static report_pacer_t s_pacer;
static bool test_changes, test_edge;
static bool ps3_bt_get_changes_only(void) { return test_changes; }
static uint32_t ps3_bt_get_period(void) { return 8; }
static int suppressed_count;
static void latency_suppressed_stub(void) { suppressed_count++; }
#define latency_suppressed latency_suppressed_stub
static int64_t s_last_submit_us;
static int64_t esp_timer_get_time(void) { return (int64_t)fake_now * 1000; }
static bool test_bounded;
static bool ps3_bt_get_bounded(void) { return test_bounded; }
static uint32_t test_controller_pending;
static uint32_t ps3_tx_gate_pending(void) { return test_controller_pending; }
void latency_get_tx_state(latency_tx_state_t *out) { memset(out, 0, sizeof(*out)); }
void latency_built(int64_t at) { (void)at; }
void latency_sample(latency_metric_t m, int64_t us) { (void)m; (void)us; }
bool latency_begin_send(int64_t at, bool bounded) { (void)at; (void)bounded; return true; }
void latency_send_failed(void) {}
static bool bridge_peek_input(input_sample_t *out) {
    *out = (input_sample_t){s_state.mapped, (int64_t)s_state.last_input_ms * 1000, s_state.xbox_reports};
    return test_edge;
}
static void bridge_ack_input(uint32_t sequence) { (void)sequence; }
static void ps3_protocol_build_input_report(const controller_state_t *state, uint8_t *out) {
    (void)state; memset(out, 0, PS3_INPUT_REPORT_LEN); out[0] = 1; native_builds++;
}
static void ps3_protocol_build_generic_input_report(const controller_state_t *state, uint8_t *out) {
    (void)state; memset(out, 0, PS3_INPUT_REPORT_LEN); out[0] = 1; generic_builds++;
}
static int esp_hidd_dev_input_set(esp_hidh_dev_t *dev, int map, int id, const uint8_t *data, size_t len) {
    (void)map; (void)data; assert(dev && id == 1 && len == 48); input_writes++; return 0;
}
#define esp_err_to_name(code) "error"
static void bridge_note_bt_error(int code) { (void)code; }
static void adapter_status_note_error(int source, int code, bool pairing) {
    (void)source; (void)code; (void)pairing;
}
static void bridge_note_ps3_report_sent(void) { reports_sent++; }
static void adapter_status_on_p2_ready(void) { ready_events++; }
static void diag_record_ps3_input(const uint8_t *report) { (void)report; }
enum { NORMAL, OPEN_API_FAIL, OPEN_TIMEOUT, READ_DISCONNECT, SUBSCRIBE_FAIL };
static int mode, waits, frees, posted, attaches, api_result, callback_status;
static int s_ble_hidh_cb_semaphore = 1, hid_gattc_if = 1, event_loop_handle = 1;
static bool s_setup_aborted;
static esp_gatt_status_t s_operation_status;
static esp_hidh_dev_t *s_opening_dev;
static int xSemaphoreTake(int sem, unsigned ticks) {
    (void)sem;
    if (!ticks) return 0;
    waits++;
    return mode == OPEN_TIMEOUT ? 0 : 1;
}
static esp_hidh_dev_t *esp_hidh_dev_malloc(void) { return calloc(1, sizeof(esp_hidh_dev_t)); }
static void esp_hidh_dev_free_inner(esp_hidh_dev_t *dev) { frees++; free(dev); }
static void esp_ble_hidh_dev_close(void) {}
static void esp_ble_hidh_dev_report_write(void) {}
static void esp_ble_hidh_dev_report_read(void) {}
static void esp_ble_hidh_dev_dump(void) {}
static int esp_ble_gattc_enh_open(int iface, const esp_ble_gatt_creat_conn_params_t *p) {
    (void)iface; (void)p;
    if (mode == OPEN_API_FAIL) return 1;
    if (mode != OPEN_TIMEOUT) { s_opening_dev->connected = true; s_opening_dev->ble.conn_id = 3; }
    return 0;
}
static int esp_ble_gattc_close(int iface, int conn) { (void)iface; (void)conn; return 0; }
static int esp_ble_gattc_cancel_open(const esp_ble_gattc_cancel_open_params_t *params) {
    (void)params; return 0;
}
static void read_device_services(int iface, esp_hidh_dev_t *dev) {
    (void)iface;
    if (mode == READ_DISCONNECT) { s_setup_aborted = true; dev->connected = false; dev->ble.conn_id = -1; }
    else dev->reports = dev;
}
static bool attach_report_listeners(int iface, esp_hidh_dev_t *dev) {
    (void)iface; (void)dev; attaches++; return mode != SUBSCRIBE_FAIL;
}
static int esp_event_post_to(int loop, int base, int id, const void *data, size_t size, unsigned ticks) {
    (void)loop; (void)base; (void)id; (void)data; (void)size; (void)ticks;
    assert(attaches == 1); posted++; return 0;
}
static int esp_ble_gattc_register_for_notify(int iface, const uint8_t *bda, uint16_t handle) {
    (void)iface; (void)bda; (void)handle; s_operation_status = callback_status; return api_result;
}
static int esp_ble_gattc_write_char_descr(int iface, uint16_t conn, uint16_t handle,
        uint16_t len, uint8_t *value, int type, int auth) {
    (void)iface; (void)conn; (void)handle; (void)len; (void)value; (void)type; (void)auth;
    s_operation_status = callback_status; return api_result;
}
'''

suffix = r'''
static void reset(int scenario) {
    mode = scenario; waits = frees = posted = attaches = api_result = callback_status = 0;
    s_setup_aborted = false; s_opening_dev = NULL;
}
int main(void) {
    uint8_t bda[6] = {1,2,3,4,5,6};
    for (int scenario = OPEN_API_FAIL; scenario <= SUBSCRIBE_FAIL; scenario++) {
        reset(scenario);
        assert(esp_ble_hidh_dev_open(bda, 0) == NULL);
        assert(frees == 1 && posted == 0 && s_opening_dev == NULL);
        if (scenario == READ_DISCONNECT) assert(attaches == 0);
    }
    reset(NORMAL);
    esp_hidh_dev_t *dev = esp_ble_hidh_dev_open(bda, 0);
    assert(dev && posted == 1 && frees == 0 && attaches == 1 && s_opening_dev == NULL);
    esp_hidh_dev_free_inner(dev);
    reset(NORMAL); api_result = 1;
    assert(!register_for_notify(1, bda, 1) && waits == 0);
    assert(!write_char_descr(1, 1, 1, 1, bda, 0, 0) && waits == 0);
    reset(NORMAL); s_setup_aborted = true;
    assert(!register_for_notify(1, bda, 1) && waits == 0);
    assert(!write_char_descr(1, 1, 1, 1, bda, 0, 0) && waits == 0);
    reset(NORMAL); callback_status = ESP_GATT_ERROR;
    assert(!register_for_notify(1, bda, 1));
    assert(!write_char_descr(1, 1, 1, 1, bda, 0, 0));
    reset(NORMAL);
    assert(register_for_notify(1, bda, 1));
    assert(write_char_descr(1, 1, 1, 1, bda, 0, 0));
    /* A healthy controller may remain silent indefinitely while idle. */
    s_ctx.connected = true; s_ctx.connected_ms = 0;
    s_ctx.input_warning_shown = false; s_received_input = true;
    warning_count = 0; fake_now = 600000;
    handle_connected_state();
    assert(s_ctx.connected && warning_count == 0);
    /* Missing first input is diagnostic only, warns once, and retains link. */
    s_received_input = false; fake_now = 9999;
    handle_connected_state();
    assert(s_ctx.connected && warning_count == 0);
    fake_now = 10000; handle_connected_state();
    assert(s_ctx.connected && warning_count == 1);
    fake_now = 600000; handle_connected_state();
    assert(s_ctx.connected && warning_count == 1);
    /* A lost PS3 ACL must clear pending setup even if HIDD never opened, and
     * request a stack-thread teardown of any pending HIDD/L2CAP setup. */
    s_ctx.connected = false; s_ctx.connecting = true; s_ctx.registered = false;
    s_ctx.has_target = true; memset(s_ctx.target, 0x55, 6);
    s_acl_setup_failed = true; s_acl_setup_reason = 0x108; s_abort_active = false;
    handle_acl_setup_failure(12345);
    assert(!s_acl_setup_failed && !s_ctx.connecting && s_ctx.last_attempt_ms == 12345);
    assert(failed_calls == 1 && failed_reason == 0x108 && failed_pairing);
    assert(teardown_calls == 1 && teardown_restore && teardown_at == 12345);
    assert(memcmp(teardown_bda, s_ctx.target, 6) == 0 && ble_policy_calls == 1);
    handle_acl_setup_failure(12346);
    assert(failed_calls == 1 && teardown_calls == 1);
    s_ctx.connected = true; s_acl_setup_failed = true;
    handle_acl_setup_failure(12347);
    assert(failed_calls == 1 && teardown_calls == 1);
    s_ctx.connected = false; s_hidd_connected = true; s_acl_setup_failed = true;
    handle_acl_setup_failure(12348);
    assert(failed_calls == 1 && teardown_calls == 1);
    s_hidd_connected = false; s_ctx.registered = true; s_acl_setup_failed = true;
    handle_acl_setup_failure(12349);
    assert(failed_calls == 2 && !failed_pairing && teardown_calls == 2);
    assert(ble_policy_calls == 2);
    /* Stale failure callbacks during an active teardown abort are ignored. */
    s_ctx.registered = false; s_ctx.connecting = true; s_abort_active = true;
    s_acl_setup_failed = true;
    handle_acl_setup_failure(12350);
    assert(!s_acl_setup_failed && failed_calls == 2 && teardown_calls == 2);
    assert(s_ctx.connecting); /* the abort owner clears setup flags */
    s_abort_active = false;
    /* Only a requested pause with reconnect held closes an active BLE pad. */
    esp_hidh_dev_t pad = {0};
    s_ctx.dev = &pad; s_ctx.connected = true; s_ctx.target_ble = true;
    s_inquiry_paused = true; s_req_ps3_setup = true;
    handle_ps3_setup_pause();
    assert(temporary_closes == 1 && !s_req_ps3_setup);
    handle_ps3_setup_pause(); assert(temporary_closes == 1);
    s_req_ps3_setup = true; s_inquiry_paused = false;
    handle_ps3_setup_pause(); assert(temporary_closes == 1);
    s_req_ps3_setup = true; s_inquiry_paused = true; s_ctx.target_ble = false;
    handle_ps3_setup_pause(); assert(temporary_closes == 1);
    s_req_ps3_setup = true; s_ctx.target_ble = true; s_ctx.dev = NULL;
    handle_ps3_setup_pause(); assert(temporary_closes == 1);
    /* Real interval request helper: validate without mutating a down link,
     * submit standard latency/timeout parameters, propagate SDK failures. */
    assert(xbox_ble_request_interval(5) == ESP_ERR_INVALID_ARG);
    assert(xbox_ble_request_interval(25) == ESP_ERR_INVALID_ARG);
    timing_connected = false;
    assert(xbox_ble_request_interval(6) == ESP_ERR_INVALID_STATE);
    timing_connected = true; timing_target = false;
    assert(xbox_ble_request_interval(6) == ESP_ERR_INVALID_STATE && timing_requests == 0);
    timing_target = true;
    const uint16_t intervals[] = {6, 12, 24};
    for (unsigned i = 0; i < 3; ++i) {
        assert(xbox_ble_request_interval(intervals[i]) == ESP_OK);
        assert(last_timing.min_int == intervals[i] && last_timing.max_int == intervals[i]);
        assert(last_timing.latency == 0 && last_timing.timeout == 600 && last_timing.bda[0] == 0x42);
    }
    timing_result = -7;
    assert(xbox_ble_request_interval(6) == -7 && timing_requests == 4);
    /* Explicit-BDA ordinary requests work before xbox_bt reports the pad
     * connected (used from GAP/HID callbacks during PS3 setup). */
    uint8_t ordinary_bda[6] = {3,1,4,1,5,9};
    timing_result = 0;
    assert(xbox_ble_request_interval_for(NULL, 24) == ESP_ERR_INVALID_ARG);
    assert(xbox_ble_request_interval_for(ordinary_bda, 25) == ESP_ERR_INVALID_ARG);
    assert(timing_requests == 4);
    timing_connected = false; timing_target = false;
    assert(xbox_ble_request_interval_for(ordinary_bda, 24) == ESP_OK);
    assert(timing_requests == 5 && last_timing.min_int == 24 && last_timing.max_int == 24);
    assert(last_timing.latency == 0 && last_timing.timeout == 600);
    assert(memcmp(last_timing.bda, ordinary_bda, 6) == 0);
    timing_result = -9;
    assert(xbox_ble_request_interval_for(ordinary_bda, 12) == -9);
    assert(timing_requests == 6);
    timing_connected = true; timing_target = true; timing_result = 0;
    /* Local timing samples each input once and handles millisecond wrap. */
    bridge_note_ps3_forwarding(0, 0, 200, 1);
    assert(s_state.forwarding_samples == 0);
    bridge_note_ps3_forwarding(1, 100, 107, 2);
    bridge_note_ps3_forwarding(1, 100, 400, 0);
    assert(s_state.forwarding_samples == 1 && s_state.forwarding_age_total_ms == 7);
    bridge_note_ps3_forwarding(2, UINT32_MAX - 2, 4, 3);
    assert(s_state.forwarding_samples == 2 && s_state.forwarding_age_last_ms == 7);
    assert(s_state.forwarding_age_max_ms == 7 && s_state.forwarding_call_max_ms == 3);
    memset(&s_state, 0, sizeof(s_state));
    s_state.xbox_reports = 1; s_state.last_input_ms = fake_now - 2;
    /* Standard pre-F4 reports are real transmissions, never DS3/P2 enable. */
    s_ctx.dev = &pad; s_ctx.connected = true; s_ctx.enabled = false;
    s_ctx.post_f4_sent = 0; s_ctx.p2_signaled = false;
    s_congested = true;
    assert(!send_input_report(true) && input_writes == 0);
    s_congested = false;
    for (int i = 0; i < 10; i++) { assert(send_input_report(true)); fake_now += 8; }
    assert(input_writes == 10 && reports_sent == 10 && ready_events == 0);
    assert(generic_builds == 10 && native_builds == 0);
    assert(s_state.forwarding_samples == 1 && s_state.forwarding_age_last_ms == 2);
    assert(s_ctx.post_f4_sent == 0 && !s_ctx.p2_signaled);
    assert(!send_input_report(false) && input_writes == 10);
    s_ctx.enabled = true;
    for (int i = 0; i < 3; i++) { assert(send_input_report(false)); fake_now += 8; }
    assert(ready_events == 1 && s_ctx.post_f4_sent == 3);
    assert(generic_builds == 10 && native_builds == 3);
    s_ctx.connected = false;
    assert(!send_input_report(true) && input_writes == 13);
    s_ctx.connected = true;
    test_changes = true;
    fake_now += 1;
    assert(!send_input_report(false) && input_writes == 13 && suppressed_count == 1);
    test_edge = true;
    assert(send_input_report(false) && input_writes == 14);
    test_edge = false; s_retry_input = true; fake_now += 8;
    assert(send_input_report(false) && input_writes == 15 && !s_retry_input);
    fake_now += PS3_IDLE_HEARTBEAT_MS;
    assert(send_input_report(false) && input_writes == 16);
    /* Fresh samples bypass pacing after just 1 ms, including before F4. */
    test_bounded = true;
    for (int pre = 0; pre < 2; pre++) {
        fake_now += 1; s_state.xbox_reports++;
        memset(&s_pacer, 0, sizeof(s_pacer));
        assert(send_input_report(pre) && input_writes == 17 + pre);
        assert(!send_input_report(pre)); /* no fresh sample, preserve cadence */
    }
    /* A software handoff must not allow reports to accumulate in HCI. */
    test_controller_pending = 1;
    for (int i = 0; i < 1000; i++) {
        fake_now++; s_state.xbox_reports++;
        assert(!send_input_report(true) && input_writes == 18);
    }
    test_controller_pending = 0;
    memset(&s_pacer, 0, sizeof(s_pacer));
    assert(send_input_report(true) && input_writes == 19);
    puts("HID recovery, Xbox idle, and PS3 setup regression tests: PASSED");
}
'''

actual = "\n".join(function(sig) for sig in (
    "static inline bool WAIT_CB(",
    "static bool register_for_notify(",
    "static bool write_char_descr(",
    "esp_hidh_dev_t *esp_ble_hidh_dev_open(",
))
actual += "\n" + function("static void handle_connected_state(",
    (Path(__file__).resolve().parents[1] / "main/bt/xbox/xbox_bt.c").read_text())
actual += "\n" + function("static void handle_acl_setup_failure(",
    (Path(__file__).resolve().parents[1] / "main/bt/ps3/ps3_bt.c").read_text())
actual += "\n" + function("static void handle_ps3_setup_pause(",
    (Path(__file__).resolve().parents[1] / "main/bt/xbox/xbox_bt.c").read_text())
actual += "\n" + function("esp_err_t xbox_ble_request_interval_for(",
    (Path(__file__).resolve().parents[1] / "main/bt/xbox/xbox_ble.c").read_text())
actual += "\n" + function("esp_err_t xbox_ble_request_interval(",
    (Path(__file__).resolve().parents[1] / "main/bt/xbox/xbox_ble.c").read_text())
actual += "\n" + function("void bridge_note_ps3_forwarding(",
    (Path(__file__).resolve().parents[1] / "main/input/controller_state.c").read_text())
actual += "\n" + function("static bool send_input_report(",
    (Path(__file__).resolve().parents[1] / "main/bt/ps3/ps3_bt.c").read_text())
with tempfile.TemporaryDirectory(prefix="ble-recovery-test-") as temp:
    path = Path(temp)
    (path / "test.c").write_text(prefix + actual + suffix)
    subprocess.run([os.environ.get("CC", "gcc"), "-std=c11", "-Wall", "-Wextra",
                    "-Werror", "-fsanitize=address,undefined", "-g",
                    "-I" + str(Path(__file__).resolve().parents[1] / "main"),
                    "-I" + str(Path(__file__).resolve().parents[1] / "main/input"),
                    "-I" + str(Path(__file__).resolve().parents[1] / "main/bt/core"),
                    "-I" + str(Path(__file__).resolve().parents[1] / "main/bt/xbox"),
                    "-I" + str(Path(__file__).resolve().parents[1] / "main/bt/ps3"),
                    "-I" + str(Path(__file__).resolve().parents[1] / "main/diag"),
                    "-I" + str(Path(__file__).resolve().parents[1] / "main/system"),
                    str(path / "test.c"), "-o", str(path / "test")], check=True)
    subprocess.run([str(path / "test")], check=True)
