#!/usr/bin/env python3
"""Exercise production poll scheduling and asynchronous result accounting."""
from pathlib import Path
import os
import subprocess
import tempfile

project = Path(__file__).resolve().parents[1]
source = (project / "main/bt/ps3/ps3_bt.c").read_text()


def function(signature):
    start = source.index(signature)
    opening = source.index("{", start)
    depth, end = 1, opening + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


header = (project / "main/bt/ps3/ps3_bt.h").read_text()
qos_type = header[header.index("typedef struct {"):header.index("} ps3_qos_state_t;") + len("} ps3_qos_state_t;")]
with tempfile.TemporaryDirectory(prefix="ps3-qos-test-") as temp:
    p = Path(temp)
    (p / "sdkconfig.h").write_text("")
    prefix = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include "config.h"
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_ERR_INVALID_ARG 1
#define ESP_ERR_INVALID_STATE 2
#define portENTER_CRITICAL(p) ((void)(p))
#define portEXIT_CRITICAL(p) ((void)(p))
static int s_mux;
static struct {
    bool connected, has_target;
    uint8_t target[6];
    uint32_t connected_ms;
} s_ctx;
'''
    stubs = r'''
static ps3_qos_state_t s_qos;
static int requests, api_result;
static uint32_t requested_slots;
static esp_err_t esp_bt_gap_set_qos(uint8_t *bda, uint32_t slots) {
    assert(!memcmp(bda, s_ctx.target, 6));
    requests++; requested_slots = slots; return api_result;
}
'''
    actual = "\n".join(function(s) for s in (
        "void ps3_bt_get_qos(", "esp_err_t ps3_bt_request_qos(",
        "static void record_qos_result(", "static void request_link_qos_if_due("))
    test = r'''
int main(void) {
    ps3_qos_state_t q;
    uint8_t other[6] = {0xFF};
    s_ctx.has_target = true; s_ctx.target[0] = 0x12;
    s_ctx.connected_ms = 1000;
    request_link_qos_if_due(2000); assert(requests == 0);
    assert(ps3_bt_request_qos(8) == ESP_ERR_INVALID_STATE);
    s_ctx.connected = true;
    assert(ps3_bt_request_qos(7) == ESP_ERR_INVALID_ARG && requests == 0);
    request_link_qos_if_due(1199); assert(requests == 0);
    request_link_qos_if_due(1200); assert(requests == 1 && requested_slots == 8);
    ps3_bt_get_qos(&q); assert(q.requested && !q.complete && q.request_error == 0);
    for (unsigned i = 0; i < 1000; i++) request_link_qos_if_due(1201 + i);
    assert(requests == 1); /* Never flood the controller with QoS requests. */
    record_qos_result(other, 0, 8);
    ps3_bt_get_qos(&q); assert(!q.complete);
    record_qos_result(s_ctx.target, 0, 16);
    ps3_bt_get_qos(&q);
    assert(q.complete && q.status == 0 && q.actual_slots == 16 && q.requested_slots == 8);
    /* A rejected request is reported and leaves the link connected. */
    assert(ps3_bt_request_qos(8) == ESP_OK);
    record_qos_result(s_ctx.target, 4, 0);
    ps3_bt_get_qos(&q); assert(q.complete && q.status == 4 && s_ctx.connected);
    request_link_qos_if_due(9000); assert(requests == 2);
    api_result = 9;
    assert(ps3_bt_request_qos(16) == 9);
    ps3_bt_get_qos(&q); assert(q.request_error == 9 && !q.complete);
    request_link_qos_if_due(10000); assert(requests == 3 && s_ctx.connected);
    /* A reconnect can start a fresh request, including clock rollover. */
    memset(&s_qos, 0, sizeof(s_qos)); api_result = 0;
    s_ctx.connected_ms = UINT32_MAX - 99;
    request_link_qos_if_due(99); assert(requests == 3);
    request_link_qos_if_due(100); assert(requests == 4);
    s_ctx.connected = false;
    record_qos_result(s_ctx.target, 0, 8);
    ps3_bt_get_qos(&q); assert(!q.complete);
    puts("PS3 polling request, rejection, peer isolation and reconnect tests: PASSED");
}
'''
    (p / "test.c").write_text(prefix + qos_type + stubs + actual + test)
    subprocess.run([os.environ.get("CC", "gcc"), "-std=c11", "-Wall", "-Wextra",
                    "-Werror", "-fsanitize=address,undefined", "-g",
                    "-I" + str(p), "-I" + str(project / "main"),
                    "-I" + str(project / "main/bt/core"),
                    "-I" + str(project / "main/bt/xbox"),
                    "-I" + str(project / "main/bt/ps3"),
                    "-I" + str(project / "main/input"),
                    "-I" + str(project / "main/diag"),
                    "-I" + str(project / "main/system"),
                    str(p / "test.c"), "-o", str(p / "test")], check=True)
    subprocess.run([str(p / "test")], check=True)
