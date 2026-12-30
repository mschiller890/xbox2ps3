#!/usr/bin/env python3
"""Exercise the stack-thread HIDD teardown trap used for pending PS3 setup.

The production router section is compiled with mocked Bluedroid/HCI calls so
the matching, mismatch, restore-plug, forwarding and completion paths are all
checked on the host without ESP-IDF or a board.
"""
from pathlib import Path
import os
import re
import subprocess
import tempfile

project = Path(__file__).resolve().parents[1]
router = (project / "main/bt/core/hid_l2cap_router.c").read_text()
ps3 = (project / "main/bt/ps3/ps3_bt.c").read_text()
cmake = (project / "main/CMakeLists.txt").read_text()

start = router.index("/* ---- Stack-thread HIDD teardown ----")
end = router.index("/* Trace standard Classic capability exchange")
teardown = router[start:end]

# Guard the PS3 connection fix's key wiring at the source level as well.
assert "BTA_HdConnect(target);" in ps3
assert not re.search(r"^\s*esp_bt_hid_device_connect\s*\(", ps3, re.M)
assert "relax_xbox_ble_for_ps3_setup" not in ps3
assert "restore_xbox_ble_fast_interval" not in ps3
for token in (
    "ps3_peer_action(",
    "ps3_timeout_expired(",
    "hid_l2cap_request_teardown(",
    "PS3_CONNECT_TIMEOUT_MS",
    "PS3_INCOMING_ACL_TIMEOUT_MS",
    "PS3_TEARDOWN_GRACE_MS",
    "PS3_BOOT_RECONNECT_DELAY_MS",
):
    assert token in ps3, token
# Before the first successful PS3 link after boot, retries must not back off.
assert "s_ctx.connect_count == 0" in ps3
# The new-peer NVS write must run in ps3_task, not the GAP callback.
gap_start = ps3.index("void ps3_bt_on_gap_event(")
gap_brace = ps3.index("{", gap_start)
depth, gap_end = 1, gap_brace + 1
while depth:
    depth += (ps3[gap_end] == "{") - (ps3[gap_end] == "}")
    gap_end += 1
assert "nvs_config_save_ps3" not in ps3[gap_start:gap_end]
assert "s_peer_save_pending" in ps3
assert "-Wl,--wrap=HID_DevPlugDevice" in cmake

prefix = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(p) ((void)(p))
#define portEXIT_CRITICAL(p) ((void)(p))
static const char *TAG = "router";
static int log_warnings;
#define ESP_LOGW(...) do { (void)TAG; log_warnings++; } while (0)

static uint8_t added[16][6];
static int added_count;
static uint8_t plugged[6];
static int unplug_calls;
static uint8_t unplugged[6];
static int hidd_disconnect_calls;
static int idle_calls;
static uint8_t idle_bda[6];
static uint16_t idle_value;
static uint8_t idle_transport;
static int handle_calls;
static uint8_t handle_bda[6];
static uint8_t handle_transport;
static uint16_t handle_result;
static int hci_disconnect_calls;
static uint16_t hci_disconnect_handle;
static uint8_t hci_disconnect_reason;
static int real_plug_calls;
static uint8_t real_plug_bda[6];
static uint8_t real_plug_result;

static void reset_stubs(void)
{
    memset(added, 0, sizeof(added));
    added_count = 0;
    memset(plugged, 0, sizeof(plugged));
    unplug_calls = 0;
    memset(unplugged, 0, sizeof(unplugged));
    hidd_disconnect_calls = 0;
    idle_calls = 0;
    memset(idle_bda, 0, sizeof(idle_bda));
    idle_value = 0;
    idle_transport = 0;
    handle_calls = 0;
    memset(handle_bda, 0, sizeof(handle_bda));
    handle_transport = 0;
    handle_result = 0xFFFF;
    hci_disconnect_calls = 0;
    hci_disconnect_handle = 0;
    hci_disconnect_reason = 0;
    real_plug_calls = 0;
    memset(real_plug_bda, 0, sizeof(real_plug_bda));
    real_plug_result = 0;
}

void BTA_HdAddDevice(uint8_t *addr)
{
    assert(addr && added_count < 16);
    memcpy(added[added_count++], addr, 6);
}

uint8_t HID_DevGetDevice(uint8_t (*addr)[6])
{
    assert(addr);
    memcpy(*addr, plugged, 6);
    return 0;
}

uint8_t HID_DevUnplugDevice(uint8_t *addr)
{
    assert(addr);
    unplug_calls++;
    memcpy(unplugged, addr, 6);
    return 0;
}

uint8_t hidd_conn_disconnect(void)
{
    hidd_disconnect_calls++;
    return 0;
}

bool L2CA_SetIdleTimeoutByBdAddr(uint8_t *bd_addr, uint16_t timeout,
                                 uint8_t transport)
{
    assert(bd_addr);
    idle_calls++;
    memcpy(idle_bda, bd_addr, 6);
    idle_value = timeout;
    idle_transport = transport;
    return true;
}

uint16_t BTM_GetHCIConnHandle(uint8_t *remote_bda, uint8_t transport)
{
    assert(remote_bda);
    handle_calls++;
    memcpy(handle_bda, remote_bda, 6);
    handle_transport = transport;
    return handle_result;
}

bool btsnd_hcic_disconnect(uint16_t handle, uint8_t reason)
{
    hci_disconnect_calls++;
    hci_disconnect_handle = handle;
    hci_disconnect_reason = reason;
    return true;
}

uint8_t __real_HID_DevPlugDevice(uint8_t *addr)
{
    assert(addr);
    real_plug_calls++;
    memcpy(real_plug_bda, addr, 6);
    return real_plug_result;
}
'''

suffix = r'''
static void fill_bda(uint8_t bda[6], uint8_t base)
{
    for (int i = 0; i < 6; i++) bda[i] = (uint8_t)(base + i);
}

int main(void)
{
    uint8_t a[6], b[6], foreign[6];
    fill_bda(a, 0x10);
    fill_bda(b, 0x20);
    fill_bda(foreign, 0x30);
    uint32_t seq, last_seq = 0;

    /* No pending teardown request: forward the plug call unchanged. */
    reset_stubs();
    real_plug_result = 7;
    assert(__wrap_HID_DevPlugDevice(a) == 7);
    assert(real_plug_calls == 1 && memcmp(real_plug_bda, a, 6) == 0);
    assert(unplug_calls == 0 && hidd_disconnect_calls == 0 &&
           idle_calls == 0 && handle_calls == 0 && hci_disconnect_calls == 0);
    assert(!hid_l2cap_teardown_done(0));
    assert(hid_l2cap_request_teardown(NULL, false) == 0 && added_count == 0);

    /* Matching pending target: reset HIDD, unplug it, clear idle timeout and
     * force the ACL down; leave the virtual cable unplugged when not asked. */
    reset_stubs();
    memcpy(plugged, a, 6);
    handle_result = 0x0042;
    seq = hid_l2cap_request_teardown(a, false);
    assert(seq != 0 && seq > last_seq);
    last_seq = seq;
    assert(added_count == 1 && memcmp(added[0], a, 6) == 0);
    assert(!hid_l2cap_teardown_done(seq));
    assert(__wrap_HID_DevPlugDevice(a) == 0);
    assert(hidd_disconnect_calls == 1);
    assert(unplug_calls == 1 && memcmp(unplugged, a, 6) == 0);
    assert(idle_calls == 1 && memcmp(idle_bda, a, 6) == 0 &&
           idle_value == 0 && idle_transport == 1);
    assert(handle_calls == 1 && memcmp(handle_bda, a, 6) == 0 &&
           handle_transport == 1);
    assert(hci_disconnect_calls == 1 && hci_disconnect_handle == 0x0042 &&
           hci_disconnect_reason == 0x13);
    assert(real_plug_calls == 0);
    assert(hid_l2cap_teardown_done(seq));

    /* Different HIDD device plugged: do not touch it, but still drop the ACL
     * for the rejected pending peer. Invalid HCI handle skips HCI disconnect. */
    reset_stubs();
    memcpy(plugged, b, 6);
    handle_result = 0xFFFF;
    seq = hid_l2cap_request_teardown(a, false);
    assert(seq > last_seq);
    last_seq = seq;
    assert(__wrap_HID_DevPlugDevice(a) == 0);
    assert(hidd_disconnect_calls == 0 && unplug_calls == 0);
    assert(idle_calls == 1 && memcmp(idle_bda, a, 6) == 0);
    assert(handle_calls == 1 && hci_disconnect_calls == 0);
    assert(real_plug_calls == 0);
    assert(hid_l2cap_teardown_done(seq));

    /* restore_plug re-establishes the virtual cable after resetting HIDD. */
    reset_stubs();
    memcpy(plugged, a, 6);
    handle_result = 0x0001;
    real_plug_result = 5;
    seq = hid_l2cap_request_teardown(a, true);
    assert(seq > last_seq);
    last_seq = seq;
    assert(__wrap_HID_DevPlugDevice(a) == 0);
    assert(hidd_disconnect_calls == 1 && unplug_calls == 1);
    assert(hci_disconnect_calls == 1 && hci_disconnect_handle == 0x0001);
    assert(real_plug_calls == 1 && memcmp(real_plug_bda, a, 6) == 0);
    assert(hid_l2cap_teardown_done(seq));

    /* A plug call for a foreign BDA forwards to the real hook and does not
     * consume or complete another peer's pending teardown. */
    reset_stubs();
    memcpy(plugged, a, 6);
    handle_result = 0x0002;
    seq = hid_l2cap_request_teardown(a, false);
    assert(seq > last_seq);
    last_seq = seq;
    real_plug_result = 9;
    assert(__wrap_HID_DevPlugDevice(foreign) == 9);
    assert(real_plug_calls == 1 && memcmp(real_plug_bda, foreign, 6) == 0);
    assert(hidd_disconnect_calls == 0 && unplug_calls == 0 && idle_calls == 0);
    assert(!hid_l2cap_teardown_done(seq));
    assert(__wrap_HID_DevPlugDevice(a) == 0);
    assert(hidd_disconnect_calls == 1 && unplug_calls == 1);
    assert(hid_l2cap_teardown_done(seq));

    /* The request ring is bounded at four pending teardowns. */
    reset_stubs();
    log_warnings = 0;
    uint8_t q[5][6];
    uint32_t qseq[5];
    for (int i = 0; i < 5; i++) fill_bda(q[i], (uint8_t)(0x40 + i * 0x10));
    for (int i = 0; i < 4; i++) {
        qseq[i] = hid_l2cap_request_teardown(q[i], false);
        assert(qseq[i] != 0 && qseq[i] > last_seq);
        last_seq = qseq[i];
    }
    assert(hid_l2cap_request_teardown(q[4], false) == 0 && log_warnings == 1);
    assert(added_count == 4);
    for (int i = 0; i < 4; i++) {
        assert(!hid_l2cap_teardown_done(qseq[i]));
        assert(__wrap_HID_DevPlugDevice(q[i]) == 0);
        assert(hid_l2cap_teardown_done(qseq[i]));
    }
    /* Queue space is available again after the requests complete. */
    qseq[4] = hid_l2cap_request_teardown(q[4], false);
    assert(qseq[4] > last_seq);
    assert(__wrap_HID_DevPlugDevice(q[4]) == 0);
    assert(hid_l2cap_teardown_done(qseq[4]));

    puts("PS3 stack-thread teardown trap tests: PASSED");
    return 0;
}
'''

with tempfile.TemporaryDirectory(prefix="ps3-teardown-test-") as temp:
    path = Path(temp)
    (path / "test.c").write_text(prefix + teardown + suffix)
    subprocess.run([os.environ.get("CC", "gcc"), "-std=c11", "-Wall", "-Wextra",
                    "-Werror", "-fsanitize=address,undefined", "-g",
                    str(path / "test.c"), "-o", str(path / "test")], check=True)
    subprocess.run([str(path / "test")], check=True)
