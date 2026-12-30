#!/usr/bin/env python3
"""Battery metadata publication and optional BAS subscription fault injection."""
from pathlib import Path
import os
import subprocess
import tempfile

project = Path(__file__).resolve().parents[1]


def function(source, signature):
    start = source.index(signature)
    opening = source.index("{", start)
    depth, end = 1, opening + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


ble = (project / "components/esp_hid/ble_hidh.c").read_text()
state = (project / "main/input/controller_state.c").read_text()
prefix = r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "controller_state.h"
#include "controller_mapping.h"
static bridge_snapshot_t s_state;
static uint32_t s_input_sequence;
static int64_t s_last_input_us;
static input_sample_t latest;
static int wakeups, publications;
static void lock(void) {}
static void unlock(void) {}
static void hid_l2cap_router_post_latest_input(const input_sample_t *sample) {
    latest = *sample; publications++;
}
static void ps3_bt_notify_input(void) { wakeups++; }
typedef int esp_gatt_if_t;
typedef struct report {
    unsigned permissions, protocol_mode, report_type;
    uint16_t handle, ccc_handle;
    struct report *next;
} esp_hidh_dev_report_t;
typedef struct {
    bool connected;
    struct { uint8_t bda[6]; } addr;
    struct { uint16_t conn_id, battery_handle, battery_ccc_handle; } ble;
    esp_hidh_dev_report_t *reports;
} esp_hidh_dev_t;
typedef struct { struct { esp_hidh_dev_t *dev; uint8_t level; } battery; } esp_hidh_event_data_t;
#define ESP_GATT_AUTH_REQ_NO_MITM 0
#define ESP_GATT_OK 0
#define ESP_HIDH_EVENTS 0
#define ESP_HIDH_BATTERY_EVENT 1
#define ESP_GATT_WRITE_TYPE_NO_RSP 0
#define ESP_GATT_CHAR_PROP_BIT_NOTIFY 1
#define ESP_HID_PROTOCOL_MODE_REPORT 1
#define ESP_HID_REPORT_TYPE_INPUT 1
#define portMAX_DELAY 0
static bool s_setup_aborted;
static int event_loop_handle = 1;
static int mode, registered_battery, registered_input, posted, reads, warnings;
static uint8_t battery_value = 57;
static uint16_t battery_len = 1;
#define ESP_LOGW(...) ((void)warnings++)
static int read_char(int iface, uint16_t conn, uint16_t handle, int auth,
                     uint8_t **data, uint16_t *len) {
    (void)iface; (void)conn; (void)handle; (void)auth; reads++;
    *len = battery_len; *data = calloc(2, 1); (*data)[0] = battery_value;
    return mode == 5 ? 1 : ESP_GATT_OK;
}
static int esp_event_post_to(int loop, int base, int event, const void *p, size_t n, int wait) {
    (void)loop; (void)base; (void)event; (void)wait;
    assert(n == sizeof(esp_hidh_event_data_t));
    assert(((const esp_hidh_event_data_t *)p)->battery.level == battery_value);
    posted++; return 0;
}
static bool register_for_notify(int iface, const uint8_t *bda, uint16_t handle) {
    (void)iface; (void)bda;
    if (handle == 42) { registered_battery++; return mode != 1; }
    assert(handle == 44); registered_input++; return mode != 3;
}
static bool write_char_descr(int iface, uint16_t conn, uint16_t handle, uint16_t n,
                             uint8_t *data, int type, int auth) {
    (void)iface; (void)conn; (void)n; (void)data; (void)type; (void)auth;
    return !((mode == 2 && handle == 43) || (mode == 4 && handle == 45));
}
'''
actual = "\n".join([
    function(ble, "static bool battery_level_valid("),
    function(ble, "static bool attach_report_listeners("),
    function(state, "void bridge_set_xbox_battery_percent("),
    function(state, "void bridge_set_xbox_connected("),
])
test = r'''
int main(void) {
    esp_hidh_dev_report_t report = {1, 1, 1, 44, 45, NULL};
    esp_hidh_dev_t dev = {.connected=true, .ble={1,42,43}, .reports=&report};
    for (mode = 0; mode <= 5; mode++) {
        registered_battery = registered_input = posted = reads = warnings = 0;
        bool result = attach_report_listeners(1, &dev);
        assert(result == (mode != 3 && mode != 4));
        assert(registered_input == 1 && reads == 1);
        assert(posted == (mode == 5 ? 0 : 1));
        if (mode == 1 || mode == 2) assert(warnings == 1);
    }
    mode = 0; dev.ble.battery_ccc_handle = 0; registered_battery = 0;
    assert(attach_report_listeners(1, &dev) && registered_battery == 0);
    battery_value = 101; posted = 0;
    assert(attach_report_listeners(1, &dev) && posted == 0);
    battery_value = 57; battery_len = 0;
    assert(attach_report_listeners(1, &dev) && posted == 0);
    battery_len = 2;
    assert(attach_report_listeners(1, &dev) && posted == 0);
    assert(!battery_level_valid(NULL, 1));
    dev.connected = false; assert(!attach_report_listeners(1, &dev));
    dev.connected = true; s_setup_aborted = true;
    assert(!attach_report_listeners(1, &dev));

    controller_mapping_default_config(&s_state.config);
    xbox_raw_state_reset(&s_state.raw);
    s_state.raw.valid = true; s_state.raw.lx = 0x1234;
    s_state.raw.buttons = CTRL_BTN_A;
    s_state.xbox_reports = 42; s_state.last_input_ms = 9;
    s_input_sequence = 10; s_last_input_us = 9000;
    bridge_set_xbox_battery_percent(57);
    assert(s_state.raw.battery_valid && s_state.raw.battery_percent == 57);
    assert(latest.sequence == 11 && latest.received_us == 0);
    assert(latest.state.battery_status == 4 && latest.state.lx == 0x12);
    assert(latest.state.buttons & CTRL_BTN_A);
    assert(s_state.xbox_reports == 42 && s_state.last_input_ms == 9 && s_last_input_us == 9000);
    assert(publications == 1 && wakeups == 1);
    bridge_set_xbox_battery_percent(57);
    assert(publications == 1 && wakeups == 1 && s_state.xbox_battery_reports == 2);
    bridge_set_xbox_battery_percent(255);
    assert(publications == 1 && s_state.xbox_battery_reports == 2);
    bridge_set_xbox_connected(true);
    bridge_set_xbox_connected(false);
    assert(!s_state.raw.battery_valid && latest.state.battery_status == 0);
    assert(latest.state.buttons == 0 && latest.state.lx == 128);
    /* Initial BAS read is posted before OPEN; opening must not erase it. */
    bridge_set_xbox_battery_percent(70);
    bridge_set_xbox_connected(true);
    assert(s_state.raw.battery_valid && s_state.raw.battery_percent == 70);
    puts("BLE battery metadata, malformed values, optional subscriptions and reconnect tests: PASSED");
}
'''
with tempfile.TemporaryDirectory(prefix="battery-test-") as temp:
    p = Path(temp)
    (p / "test.c").write_text(prefix + actual + test)
    subprocess.run([os.environ.get("CC", "gcc"), "-std=c11", "-Wall", "-Wextra",
                    "-Werror", "-fsanitize=address,undefined", "-g",
                    "-I" + str(project / "main"),
                    "-I" + str(project / "main/input"),
                    "-I" + str(project / "main/bt/core"),
                    "-I" + str(project / "main/bt/xbox"),
                    "-I" + str(project / "main/bt/ps3"),
                    "-I" + str(project / "main/diag"),
                    "-I" + str(project / "main/system"),
                    str(p / "test.c"),
                    str(project / "main/input/xbox_hid_parse.c"),
                    str(project / "main/input/controller_mapping.c"),
                    "-o", str(p / "test")], check=True)
    subprocess.run([str(p / "test")], check=True)
