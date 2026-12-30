#!/usr/bin/env python3
"""Exercise the actual TX gate with independently controlled SDK credits."""
from pathlib import Path
import os
import subprocess
import tempfile

project = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="tx-gate-test-") as temp:
    p = Path(temp)
    (p / "esp_timer.h").write_text("#include <stdint.h>\nint64_t esp_timer_get_time(void);\n")
    (p / "l2c_int.h").write_text('''
#include <stdint.h>
#include <stddef.h>
typedef struct { unsigned length; } list_t;
typedef list_t fixed_queue_t;
typedef struct { uint16_t sent_not_acked; list_t *link_xmit_data_q; } tL2C_LCB;
typedef struct { tL2C_LCB *p_lcb; fixed_queue_t *xmit_hold_q; } tL2C_CCB;
tL2C_CCB *l2cu_find_ccb_by_cid(tL2C_LCB *, uint16_t);
static inline unsigned list_length(list_t *q) { return q->length; }
static inline unsigned fixed_queue_length(fixed_queue_t *q) { return q->length; }
''')
    source = (project / "main/bt/ps3/ps3_tx_gate.c").read_text().replace(
        '#include "ps3_bt.h"', 'void ps3_bt_notify_input(void);')
    (p / "gate.c").write_text(source)
    (p / "test.c").write_text('''
#include <assert.h>
#include <stdio.h>
#include "ps3_tx_gate.h"
#include "l2c_int.h"
#include "latency.h"
static int64_t now = 1000, busy_duration;
int64_t esp_timer_get_time(void) { return now; }
void latency_sample(latency_metric_t m, int64_t duration) {
    assert(m == LAT_ACL_BUSY); busy_duration = duration;
}
static list_t link_q, channel_q;
static tL2C_LCB link = {0, &link_q};
static tL2C_CCB channel = {&link, &channel_q};
static unsigned wakeups;
static int connected = 1;
void ps3_bt_notify_input(void) { wakeups++; }
tL2C_CCB *l2cu_find_ccb_by_cid(tL2C_LCB *lcb, uint16_t cid) {
    assert(!lcb);
    return connected && cid == 0x40 ? &channel : NULL;
}
void __real_l2c_link_process_num_completed_pkts(uint8_t *event, uint8_t len) {
    /* A different link's completion does not return this link's credits. */
    if (len == 2 && event[0] == 1) link.sent_not_acked -= event[1];
}
void __wrap_l2c_link_process_num_completed_pkts(uint8_t *, uint8_t);
int main(void) {
    uint8_t other[] = {2, 1}, own[] = {1, 1};
    assert(ps3_tx_gate_pending() == 0);
    ps3_tx_gate_begin(0x40);
    assert(ps3_tx_gate_pending() == 1 && wakeups == 0);
    /* The channel queue is empty, but the controller still owns the packet. */
    link.sent_not_acked = 1;
    ps3_tx_gate_update();
    assert(ps3_tx_gate_pending() == 1 && wakeups == 0);
    __wrap_l2c_link_process_num_completed_pkts(other, 2);
    assert(ps3_tx_gate_pending() == 1 && wakeups == 0);
    now += 45000;
    __wrap_l2c_link_process_num_completed_pkts(own, 2);
    assert(ps3_tx_gate_pending() == 0 && wakeups == 1);
    assert(busy_duration == 45000);
    /* Do not release while any software queue remains after a completion. */
    ps3_tx_gate_begin(0x40);
    link.sent_not_acked = 2; link_q.length = 1; channel_q.length = 1;
    ps3_tx_gate_update(); assert(ps3_tx_gate_pending() == 4);
    __wrap_l2c_link_process_num_completed_pkts(own, 2);
    assert(ps3_tx_gate_pending() == 3 && wakeups == 1);
    link.sent_not_acked = 0; link_q.length = 0; channel_q.length = 0;
    ps3_tx_gate_update(); assert(ps3_tx_gate_pending() == 0 && wakeups == 2);
    ps3_tx_gate_begin(0x40); link.sent_not_acked = 1;
    ps3_tx_gate_disconnect(0x41); assert(ps3_tx_gate_pending() == 1);
    ps3_tx_gate_disconnect(0x40); assert(ps3_tx_gate_pending() == 0);
    /* Late completions cannot revive the old channel's backlog. */
    __wrap_l2c_link_process_num_completed_pkts(other, 2);
    assert(ps3_tx_gate_pending() == 0 && wakeups == 3);
    ps3_tx_gate_begin(0x40); connected = 0;
    ps3_tx_gate_update(); assert(ps3_tx_gate_pending() == 0 && wakeups == 4);
    puts("Controller credit and software queue TX gate tests: PASSED");
}
''')
    subprocess.run([os.environ.get("CC", "gcc"), "-std=c11", "-Wall", "-Wextra",
                    "-Werror", "-fsanitize=address,undefined", "-g",
                    "-I" + str(p), "-I" + str(project / "main"),
                    "-I" + str(project / "main/bt/core"),
                    "-I" + str(project / "main/bt/xbox"),
                    "-I" + str(project / "main/bt/ps3"),
                    "-I" + str(project / "main/diag"),
                    "-I" + str(project / "main/system"),
                    str(p / "test.c"), str(p / "gate.c"),
                    "-o", str(p / "test")], check=True)
    subprocess.run([str(p / "test")], check=True)
