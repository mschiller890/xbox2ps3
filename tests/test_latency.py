#!/usr/bin/env python3
"""Exercise the actual rolling recorder with a deterministic clock."""
from pathlib import Path
import os
import subprocess
import tempfile
project = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="latency-test-") as temp:
    p = Path(temp)
    (p / "freertos").mkdir()
    (p / "freertos/FreeRTOS.h").write_text('''
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(p) ((void)(p))
#define portEXIT_CRITICAL(p) ((void)(p))
''')
    (p / "esp_timer.h").write_text('#include <stdint.h>\nint64_t esp_timer_get_time(void);\n')
    router = (project / 'main/bt/core/hid_l2cap_router.c').read_text()
    hook = router[router.index('extern uint8_t __real_HID_DevSendReport'): ]
    (p / 'hook.c').write_text('#include <stdint.h>\n#include \"latency.h\"\nstatic void observe_ps3_radio(void) {}\nstatic void ps3_bt_on_input_rejected(void) {}\n' + hook)
    (p / "test.c").write_text('''
#include <assert.h>
#include <stdio.h>
#include "latency.h"
static int64_t now;
static uint8_t hid_result;
uint8_t __real_HID_DevSendReport(uint8_t channel, uint8_t type,
                                uint8_t id, uint16_t len, uint8_t *data) {
    (void)channel; (void)type; (void)id; (void)len; (void)data;
    return hid_result;
}
uint8_t __wrap_HID_DevSendReport(uint8_t, uint8_t, uint8_t, uint16_t, uint8_t *);
int64_t esp_timer_get_time(void) { return now; }
int main(void) {
    latency_snapshot_t s;
    now = 1000000; latency_reset();
    latency_sample(LAT_PARSE, 8); latency_sample(LAT_PARSE, 12);
    latency_get(&s);
    assert(latency_avg(&s, LAT_PARSE) == 10 && s.metric[LAT_PARSE].max == 12);
    assert(latency_begin_send(now, true));
    assert(!latency_begin_send(now, true));
    now += 400; latency_handoff(1); latency_get(&s);
    assert(s.pending == 0 && s.submitted == 1 && s.handed_off == 1);
    assert(latency_avg(&s, LAT_STACK) == 400);
    assert(latency_begin_send(now, true)); latency_send_failed();
    latency_get(&s); assert(s.failures == 1 && s.pending == 0);
    assert(latency_begin_send(now, true)); latency_reset(); latency_get(&s);
    assert(s.pending == 1 && s.submitted == 0 && s.submitted_us == now);
    now += 100; latency_handoff(1); latency_get(&s);
    assert(s.pending == 0 && latency_avg(&s, LAT_STACK) == 100);
    now += 6000000; latency_get(&s);
    assert(s.metric[LAT_STACK].count == 0 && s.handed_off == 1);
    assert(latency_begin_send(now, false)); assert(latency_begin_send(now, false));
    latency_handoff(2); latency_get(&s);
    assert(s.pending == 0 && s.metric[LAT_STACK].count == 0);
    assert(s.coalesced == 0 && s.dropped == 0 && s.edge_overflows == 0);
    assert(latency_begin_send(now, true)); latency_link_reset(); latency_get(&s);
    assert(s.dropped == 1 && s.pending == 0);
    /* Buckets must expire even when nothing else is received. */
    for (unsigned i = 0; i < 10; i++) {
        now += 1000000; latency_sample(LAT_BUILD, i);
    }
    latency_get(&s);
    assert(s.metric[LAT_BUILD].count == 5 && s.metric[LAT_BUILD].max == 9);
    assert(latency_avg(&s, LAT_BUILD) == 7);
    latency_reset();
    now += 1000;
    latency_record_input(now, now + 5, now + 8, 1);
    latency_get(&s);
    assert(s.received == 1 && s.coalesced == 1);
    assert(latency_avg(&s, LAT_PARSE) == 5 && latency_avg(&s, LAT_UPDATE) == 3);
    now += 8000;
    latency_record_input(now, now + 5, now + 8, 0);
    latency_get(&s);
    assert(s.received == 2 && s.coalesced == 1);
    assert(latency_avg(&s, LAT_RX_INTERVAL) == 8000);
    latency_tx_state_t tx;
    assert(latency_begin_send(now, true)); latency_get_tx_state(&tx);
    assert(tx.pending == 1 && tx.submitted_us == now);
    latency_send_failed(); latency_suppressed(); latency_get(&s);
    assert(s.suppressed == 1);
    latency_reset();
    assert(latency_begin_send(now, true)); hid_result = 8;
    assert(__wrap_HID_DevSendReport(1, 1, 1, 48, 0) == 8); // control, ignore
    latency_get(&s); assert(s.pending == 1 && s.failures == 0);
    assert(__wrap_HID_DevSendReport(0, 1, 1, 48, 0) == 8); // async congestion
    latency_get(&s); assert(s.pending == 0 && s.failures == 1);
    assert(latency_begin_send(now, true)); hid_result = 0;
    assert(__wrap_HID_DevSendReport(0, 1, 1, 48, 0) == 0);
    latency_get(&s); assert(s.pending == 1 && s.failures == 1);
    latency_handoff(1); latency_get(&s); assert(s.pending == 0);
    puts("Rolling latency, backpressure, async failure and reset tests: PASSED");
}
''')
    subprocess.run([os.environ.get('CC', 'gcc'), '-std=c11', '-Wall', '-Wextra',
                    '-Werror', '-fsanitize=address,undefined', '-g',
                    '-I' + str(p), '-I' + str(project / 'main'),
                    '-I' + str(project / 'main/diag'),
                    str(p / 'test.c'), str(p / 'hook.c'),
                    str(project / 'main/diag/latency.c'),
                    '-o', str(p / 'test')], check=True)
    subprocess.run([str(p / 'test')], check=True)
