#!/usr/bin/env python3
"""Host tests for the ESP32 latency trace worker and wrappers.

The production worker is extracted from main/diag/latency_trace.c and compiled
against tiny deterministic FreeRTOS/timer stubs. vTaskDelay() drives scenario
phases so the worker runs in a single thread with exact, repeatable timestamps.
"""
from pathlib import Path
import os
import re
import subprocess
import tempfile

PROJECT = Path(__file__).resolve().parents[1]

CAP = 512
SUCCESS = 0
ERROR = 1


def build_harness(stick_log=True):
    temp = tempfile.TemporaryDirectory(prefix="latency-trace-test-")
    p = Path(temp.name)
    (p / "freertos").mkdir()
    (p / "freertos/FreeRTOS.h").write_text(
        """#pragma once
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(p) ((void)(p))
#define portEXIT_CRITICAL(p) ((void)(p))
"""
    )
    (p / "freertos/task.h").write_text(
        """#pragma once
typedef unsigned TickType_t;
#define pdMS_TO_TICKS(x) ((TickType_t)(x))
void vTaskDelay(TickType_t ticks);
"""
    )
    (p / "esp_timer.h").write_text(
        "#pragma once\n#include <stdint.h>\nint64_t esp_timer_get_time(void);\n"
    )
    (p / "diagnostics.h").write_text("#include <stdbool.h>\nbool diag_is_quiet(void);\n")
    (p / "esp_log.h").write_text("#pragma once\n")
    (p / "esp_hidd_api.h").write_text(
        """#pragma once
typedef enum {
    ESP_HIDD_SUCCESS = 0,
    ESP_HIDD_ERROR = 1,
} esp_hidd_status_t;
"""
    )
    sdkconfig = (
        "#pragma once\n"
        "#define CONFIG_BRIDGE_LATENCY_TRACE 1\n"
        "#define CONFIG_BRIDGE_LATENCY_RAW_EVENTS 1\n"
    )
    if stick_log:
        sdkconfig += "#define CONFIG_BRIDGE_LATENCY_STICK_LOG 1\n"
    (p / "sdkconfig.h").write_text(sdkconfig)

    source = (PROJECT / "main/diag/latency_trace.c").read_text()
    prefix = source[: source.index("void trace_init(void)")]
    # Prefix keeps the opening #ifdef CONFIG_BRIDGE_LATENCY_TRACE.
    harness = (
        "#include <stdbool.h>\n"
        + prefix
        + """
#endif
#include <setjmp.h>

#define SUCCESS_ENUM ESP_HIDD_SUCCESS
#define ERROR_ENUM ESP_HIDD_ERROR
#define SCENARIO_BUG_A 1
#define SCENARIO_BUG_B 2
#define SCENARIO_BUG_C 3
#define SCENARIO_POPULATIONS 4
#define SCENARIO_TAGS 5
#define SCENARIO_STICK_RECORDS 6
#define SCENARIO_STICK_OVERFLOW 7
#define SCENARIO_STICK_OFF 8

static int64_t fake_now;
static int scenario_id;
bool diag_is_quiet(void) { return scenario_id == 9; }
static int phase;
static jmp_buf exit_jmp;

int64_t esp_timer_get_time(void) { return fake_now; }

static void send_evt(int64_t at) { trace_event(TRACE_SEND, at, 0); }
static void done_evt(int64_t at, uint32_t value) { trace_event(TRACE_DONE, at, value); }
/* data[] is the wire payload after the report ID: report bytes 1..48.
 * Production extracts sticks from data[5..8] and buttons/hat from data[1..4]
 * as a read-only snapshot; this helper creates those same report bytes. */
static void send_snap(int64_t at, uint32_t sticks, uint32_t buttons) {
    uint8_t report[48] = {0};
    report[1] = (uint8_t)buttons;
    report[2] = (uint8_t)(buttons >> 8);
    report[3] = (uint8_t)(buttons >> 16);
    report[4] = (uint8_t)(buttons >> 24);
    report[5] = (uint8_t)sticks;
    report[6] = (uint8_t)(sticks >> 8);
    report[7] = (uint8_t)(sticks >> 16);
    report[8] = (uint8_t)(sticks >> 24);
    trace_send_event(at, 1, report, sizeof(report));
}

static bool run_phase(int p) {
    switch (scenario_id) {
    case SCENARIO_BUG_A: {
        /* 512 sends: the pending array holds at most CAP-1=511 entries, so
         * the 512th send is dropped. Deliver 512 DONE callbacks afterwards. */
        if (p == 0) {
            for (unsigned i = 0; i < 256; i++)
                send_evt(100000 + (int64_t)i * 10);
            return true;
        }
        if (p == 1) {
            for (unsigned i = 256; i < 512; i++)
                send_evt(100000 + (int64_t)i * 10);
            return true;
        }
        if (p == 2) {
            for (unsigned i = 0; i < 256; i++)
                done_evt(200000 + (int64_t)i * 10, 0);
            return true;
        }
        if (p == 3) {
            for (unsigned i = 256; i < 512; i++)
                done_evt(200000 + (int64_t)i * 10, 0);
            return true;
        }
        if (p == 4) {
            /* Window 1 summary is emitted when the worker next checks its
             * deadline. Window 2 below is clean and must sample b->c. */
            fake_now = 5000000;
            send_evt(6000000);
            done_evt(6000300, 0);
            return true;
        }
        if (p == 5) {
            fake_now = 10000000;
            return true;
        }
        return false;
    }
    case SCENARIO_BUG_B:
        if (p == 0) {
            /* Two overlapping sends make window 1 ambiguous. */
            send_evt(1000000);
            send_evt(1000010);
            done_evt(1000020, 0);
            done_evt(1000030, 0);
            return true;
        }
        if (p == 1) {
            fake_now = 5000000;
            /* One clean transaction in window 2. */
            send_evt(6000000);
            done_evt(6000500, 0);
            return true;
        }
        if (p == 2) {
            fake_now = 10000000;
            return true;
        }
        return false;
    case SCENARIO_BUG_C:
        if (p == 0) {
            /* status=ESP_HIDD_SUCCESS, reason=0 */
            send_evt(1000000);
            done_evt(1000200, 0);
            /* status=ESP_HIDD_SUCCESS, reason nonzero: still success */
            send_evt(1001000);
            done_evt(1001300, (SUCCESS_ENUM << 8) | 0x2A);
            /* status=ESP_HIDD_ERROR: one failure */
            send_evt(1002000);
            done_evt(1002400, (ERROR_ENUM << 8) | 0x11);
            return true;
        }
        if (p == 1) {
            fake_now = 5000000;
            return true;
        }
        return false;
    case SCENARIO_POPULATIONS:
        if (p == 0) {
            /* First send: lone. a->b=100, b->c=400. */
            trace_event(TRACE_SOURCE, 999900, 0);
            send_evt(1000000);
            done_evt(1000400, 0);
            trace_event(TRACE_HANDOFF, 1000500, 0);
            /* Gap 200 ms: lone. a->b=100, b->c=300. */
            trace_event(TRACE_SOURCE, 1199900, 0);
            send_evt(1200000);
            done_evt(1200300, 0);
            trace_event(TRACE_HANDOFF, 1200400, 0);
            /* Gap 20 ms: stream. a->b=50, b->c=100. */
            trace_event(TRACE_SOURCE, 1219950, 0);
            send_evt(1220000);
            done_evt(1220100, 0);
            trace_event(TRACE_HANDOFF, 1220200, 0);
            /* Gap 20 ms: stream. a->b=40, b->c=150. */
            trace_event(TRACE_SOURCE, 1239960, 0);
            send_evt(1240000);
            done_evt(1240150, 0);
            trace_event(TRACE_HANDOFF, 1240250, 0);
            return true;
        }
        if (p == 1) {
            fake_now = 5000000;
            return true;
        }
        return false;
    case SCENARIO_TAGS:
        if (p == 0) {
            const uint32_t s0 = 0x80808080u;
            /* First report: no previous report reference -> other. */
            trace_event(TRACE_SOURCE, 999900, 1);
            send_snap(1000000, s0, 0);
            done_evt(1000400, 0);
            /* Stick-only change: sticks changed, buttons unchanged. */
            trace_event(TRACE_SOURCE, 1019900, 2);
            send_snap(1020000, 0x81808080u, 0);
            done_evt(1020500, 0);
            /* D-pad-only change: sticks unchanged, D-pad bit changed. */
            trace_event(TRACE_SOURCE, 1039900, 3);
            send_snap(1040000, 0x81808080u, 0x10u);
            done_evt(1040600, 0);
            /* Heartbeat/no change: identical report -> other. */
            trace_event(TRACE_SOURCE, 1059900, 4);
            send_snap(1060000, 0x81808080u, 0x10u);
            done_evt(1060700, 0);
            /* Simultaneous stick and button change -> stick. */
            trace_event(TRACE_SOURCE, 1079900, 5);
            send_snap(1080000, 0x82808080u, 0x90u);
            done_evt(1080550, 0);
            return true;
        }
        if (p == 1) {
            fake_now = 5000000;
            return true;
        }
        return false;
    case SCENARIO_STICK_RECORDS:
        if (p == 0) {
            trace_stick_sample(2000000, 1999000, 10, 20, 30, 40, 0);
            trace_stick_mark_sent(2000000);
            trace_stick_sample(2010000, 2009000, 128, 128, 128, 128, 0);
            trace_stick_mark_sent(1999999); /* mismatch: leave sent=0 */
            trace_stick_sample(2020000, 2019000, 255, 0, 128, 64, 0);
            trace_stick_mark_sent(2020000);
            return true;
        }
        if (p == 1) {
            fake_now = 5000000;
            return true;
        }
        return false;
    case SCENARIO_STICK_OVERFLOW:
        if (p == 0) {
            for (unsigned i = 0; i < 257; i++)
                trace_stick_sample(3000000 + (int64_t)i,
                                   2990000 + (int64_t)i,
                                   (uint8_t)i, (uint8_t)(i + 1),
                                   (uint8_t)(i + 2), (uint8_t)(i + 3), 0);
            return true;
        }
        if (p == 1) {
            fake_now = 5000000;
            return true;
        }
        return false;
    case 9: /* quiet mode: exercise raw events, records and window summaries */
        if (p == 0) {
            send_evt(1000000); done_evt(1000300, 0);
            trace_event(TRACE_CONGESTION, 1000400, 1);
            trace_stick_sample(1000500, 1000000, 1, 2, 3, 4, 0);
            return true;
        }
        if (p == 1) { fake_now = 5000000; return true; }
        return false;
    case SCENARIO_STICK_OFF:
        if (p == 0) {
            trace_stick_sample(4000000, 3999000, 11, 22, 33, 44, 0);
            trace_stick_mark_sent(4000000);
            return true;
        }
        if (p == 1) {
            fake_now = 5000000;
            return true;
        }
        return false;
    default:
        return false;
    }
}

void vTaskDelay(TickType_t ticks) {
    (void)ticks;
    if (!run_phase(phase++))
        longjmp(exit_jmp, 1);
}

int main(int argc, char **argv) {
    if (argc < 2)
        return 2;
    scenario_id = atoi(argv[1]);
    fake_now = 0;
    phase = 0;
    if (setjmp(exit_jmp) == 0)
        worker(NULL);
    return 0;
}
"""
    )
    c_file = p / "harness.c"
    c_file.write_text(harness)
    exe = p / "harness"
    subprocess.run(
        [
            os.environ.get("CC", "gcc"),
            "-std=c11",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-Wno-unused-function",
            "-Wno-maybe-uninitialized",
            "-O2",
            "-g",
            "-I" + str(p),
            "-I" + str(PROJECT / "main"),
            "-I" + str(PROJECT / "main/bt/core"),
            "-I" + str(PROJECT / "main/bt/xbox"),
            "-I" + str(PROJECT / "main/bt/ps3"),
            "-I" + str(PROJECT / "main/input"),
            "-I" + str(PROJECT / "main/diag"),
            "-I" + str(PROJECT / "main/system"),
            str(c_file),
            "-o",
            str(exe),
        ],
        check=True,
    )
    return temp, exe


def run_scenario(exe, scenario):
    result = subprocess.run(
        [str(exe), str(scenario)], capture_output=True, text=True, check=True
    )
    return result.stdout


STALL_RE = re.compile(
    r"^TRACE stalls_gt100ms=(\d+) inflight=(\d+) congestion=(\d+) ambiguous=(\d+) failures=(\d+)"
    r"(?: dropped_sends=(\d+))?(?: stick_dropped=(\d+) stick_mismatch=(\d+))?$"
)
STICK_RE = re.compile(
    r"^TRACE stick t=(-?\d+) lx=(\d+) ly=(\d+) rx=(\d+) ry=(\d+) "
    r"sent=([01]) recv=(-?\d+)$"
)
STAT_RE = re.compile(
    r"^TRACE (.+?)(?: population=(lone|stream))?(?: tag=(stick|button|other))? "
    r"us n=(\d+) mean=(\d+) p95=(\d+) p99=(\d+) max=(\d+) overflow=(\d+)$"
)


def parse_output(out):
    """Return (windows, raw_lines); each window has stat lines + summary."""
    windows = []
    current_stats = []
    raw = []
    for line in out.splitlines():
        if line.startswith("TRACE raw "):
            raw.append(line)
            continue
        m = STALL_RE.match(line)
        if m:
            windows.append(
                {
                    "stats": current_stats,
                    "stalls": int(m.group(1)),
                    "inflight": int(m.group(2)),
                    "congestion": int(m.group(3)),
                    "ambiguous": int(m.group(4)),
                    "failures": int(m.group(5)),
                    "dropped_sends": int(m.group(6)) if m.group(6) is not None else None,
                    "stick_dropped": int(m.group(7)) if m.group(7) is not None else None,
                    "stick_mismatch": int(m.group(8)) if m.group(8) is not None else None,
                }
            )
            current_stats = []
            continue
        m = STAT_RE.match(line)
        if m:
            current_stats.append(
                {
                    "metric": m.group(1),
                    "population": m.group(2),
                    "tag": m.group(3),
                    "n": int(m.group(4)),
                    "mean": int(m.group(5)),
                    "p95": int(m.group(6)),
                    "p99": int(m.group(7)),
                    "max": int(m.group(8)),
                    "overflow": int(m.group(9)),
                }
            )
    return windows, raw


def stick_lines(out):
    rows = []
    for line in out.splitlines():
        m = STICK_RE.match(line)
        if not m:
            continue
        rows.append(
            {
                "t": int(m.group(1)),
                "lx": int(m.group(2)),
                "ly": int(m.group(3)),
                "rx": int(m.group(4)),
                "ry": int(m.group(5)),
                "sent": int(m.group(6)),
                "recv": int(m.group(7)),
            }
        )
    return rows


def stat(windows, w, metric, population=None):
    rows = windows[w]["stats"]
    for row in rows:
        if row["metric"] == metric and row["population"] == population and row["tag"] is None:
            return row
    raise AssertionError(
        f"missing stat metric={metric!r} population={population!r} "
        f"in window {w}; got {rows}"
    )


def stat_tag(windows, w, metric, population, tag):
    rows = windows[w]["stats"]
    for row in rows:
        if (row["metric"] == metric and row["population"] == population
                and row["tag"] == tag):
            return row
    raise AssertionError(
        f"missing tag stat metric={metric!r} population={population!r} "
        f"tag={tag!r} in window {w}; got {rows}"
    )


def test_bug_a(exe):
    out = run_scenario(exe, 1)
    windows, raw = parse_output(out)
    assert len(windows) >= 2, f"expected two summaries, got {len(windows)}\n{out}"
    assert windows[0]["dropped_sends"] == 1, (
        f"window 1 must report dropped_sends=1; summary={windows[0]}"
    )
    assert windows[0]["inflight"] == 0, (
        f"all stored pending entries must be drained; summary={windows[0]}"
    )
    assert windows[1]["inflight"] == 0, (
        f"unmatched DONE must not drive inflight away from pending entries; "
        f"summary={windows[1]}"
    )
    inflights = [int(m.group(1)) for line in raw
                 for m in [re.search(r"inflight=(\d+)", line)] if m]
    assert inflights and all(0 <= v <= CAP - 1 for v in inflights), (
        f"inflight went outside 0..{CAP - 1}: {sorted(set(inflights))}"
    )
    # Window 1 was invalidated by the dropped send.
    assert stat(windows, 0, "b->c SEND_REPORT", "lone")["n"] == 0
    assert stat(windows, 0, "b->c SEND_REPORT", "stream")["n"] == 0
    # Window 2 is clean and must report the exact pairing and delta.
    lone_bc = stat(windows, 1, "b->c SEND_REPORT", "lone")
    assert lone_bc["n"] == 1 and lone_bc["mean"] == 300, (
        f"window 2 pairing should be 300 us, got {lone_bc}"
    )


def test_bug_b(exe):
    out = run_scenario(exe, 2)
    windows, _ = parse_output(out)
    assert len(windows) >= 2, f"expected two summaries, got {len(windows)}\n{out}"
    # Window 1 overlap invalidates its b->c samples.
    w0_bc = [r for r in windows[0]["stats"] if r["metric"] == "b->c SEND_REPORT"]
    assert w0_bc and all(r["n"] == 0 for r in w0_bc), (
        f"window 1 overlap must invalidate b->c, got {w0_bc}"
    )
    # Window 2 is clean and must not inherit window 1's ambiguity. Accept the
    # pre-population line format here so this test isolates the sticky flag.
    w1_bc = [r for r in windows[1]["stats"] if r["metric"] == "b->c SEND_REPORT"]
    assert any(r["n"] >= 1 and r["mean"] == 500 for r in w1_bc), (
        f"window 2 must report the clean 500 us b->c sample, got {w1_bc}"
    )


def test_bug_c(exe):
    out = run_scenario(exe, 3)
    windows, _ = parse_output(out)
    assert windows, f"missing summary\n{out}"
    assert windows[0]["failures"] == 1, (
        "status=ESP_HIDD_SUCCESS(0) with a nonzero reason must not count as a "
        f"failure; status=ESP_HIDD_ERROR(1) must count once; summary={windows[0]}"
    )


def test_populations(exe):
    out = run_scenario(exe, 4)
    windows, _ = parse_output(out)
    assert windows, f"missing summary\n{out}"
    w = 0
    lone_ab = stat(windows, w, "a->b", "lone")
    stream_ab = stat(windows, w, "a->b", "stream")
    assert lone_ab["n"] == 2 and lone_ab["mean"] == 100, lone_ab
    assert stream_ab["n"] == 2 and stream_ab["mean"] == 45, stream_ab

    lone_bc = stat(windows, w, "b->c SEND_REPORT", "lone")
    stream_bc = stat(windows, w, "b->c SEND_REPORT", "stream")
    assert lone_bc["n"] == 2 and lone_bc["mean"] == 350, lone_bc
    assert stream_bc["n"] == 2 and stream_bc["mean"] == 125, stream_bc

    lone_cad = stat(windows, w, "send cadence", "lone")
    stream_cad = stat(windows, w, "send cadence", "stream")
    assert lone_cad["n"] == 1 and lone_cad["mean"] == 200000, lone_cad
    assert stream_cad["n"] == 2 and stream_cad["mean"] == 20000, stream_cad

    lone_hand = stat(windows, w, "L2CAP handoff cadence", "lone")
    stream_hand = stat(windows, w, "L2CAP handoff cadence", "stream")
    assert lone_hand["n"] == 1 and lone_hand["mean"] == 199900, lone_hand
    assert stream_hand["n"] == 2 and stream_hand["mean"] == 19925, stream_hand



def test_tags(exe):
    out = run_scenario(exe, 5)
    windows, _ = parse_output(out)
    assert windows, f"missing summary\n{out}"
    w = 0
    # Existing aggregate population metric remains unchanged.
    stream_all = stat(windows, w, "b->c SEND_REPORT", "stream")
    assert stream_all["n"] == 4 and stream_all["mean"] == 587, stream_all

    stream_stick = stat_tag(windows, w, "b->c SEND_REPORT", "stream", "stick")
    assert (stream_stick["n"] == 2 and stream_stick["mean"] == 525
            and stream_stick["p95"] == 550 and stream_stick["p99"] == 550
            and stream_stick["max"] == 550), stream_stick
    stream_button = stat_tag(windows, w, "b->c SEND_REPORT", "stream", "button")
    assert (stream_button["n"] == 1 and stream_button["mean"] == 600
            and stream_button["p95"] == 600 and stream_button["p99"] == 600
            and stream_button["max"] == 600), stream_button
    stream_other = stat_tag(windows, w, "b->c SEND_REPORT", "stream", "other")
    assert (stream_other["n"] == 1 and stream_other["mean"] == 700
            and stream_other["p95"] == 700 and stream_other["p99"] == 700
            and stream_other["max"] == 700), stream_other
    lone_other = stat_tag(windows, w, "b->c SEND_REPORT", "lone", "other")
    assert (lone_other["n"] == 1 and lone_other["mean"] == 400
            and lone_other["p95"] == 400 and lone_other["p99"] == 400
            and lone_other["max"] == 400), lone_other

    # No report should leak from one tag into another.
    assert stat_tag(windows, w, "b->c SEND_REPORT", "lone", "stick")["n"] == 0
    assert stat_tag(windows, w, "b->c SEND_REPORT", "lone", "button")["n"] == 0
    assert stat_tag(windows, w, "b->c SEND_REPORT", "stream", "stick")["n"] == 2
    assert stat_tag(windows, w, "b->c SEND_REPORT", "stream", "button")["n"] == 1
    assert stat_tag(windows, w, "b->c SEND_REPORT", "stream", "other")["n"] == 1


def test_log_defer_flag(_exe):
    """Bug D is hardware timing, but the default-off config guard is checked."""
    kconfig = (PROJECT / "main/Kconfig.projbuild").read_text()
    block = re.search(
        r"^config BRIDGE_LATENCY_LOG_DEFER\n(?:[ \t]+.*\n)+", kconfig, re.M
    )
    assert block, "missing CONFIG_BRIDGE_LATENCY_LOG_DEFER in Kconfig.projbuild"
    assert re.search(r"^[ \t]+default n[ \t]*$", block.group(0), re.M), (
        f"BRIDGE_LATENCY_LOG_DEFER must default to n:\n{block.group(0)}"
    )
    source = (PROJECT / "main/diag/latency_trace.c").read_text()
    init = source[source.index("void trace_init(void)"):]
    guard = init.index("#if CONFIG_BRIDGE_LATENCY_LOG_DEFER")
    call = init.index("esp_log_set_vprintf(defer_log)")
    endif = init.index("#endif", guard)
    assert guard < call < endif, (
        "defer_log may only replace the global ESP_LOG sink when the flag is on"
    )

def test_stick_records(exe):
    out = run_scenario(exe, 6)
    lines = stick_lines(out)
    expected = [
        {"t": 2000000, "lx": 10, "ly": 20, "rx": 30, "ry": 40,
         "sent": 1, "recv": 1999000},
        {"t": 2010000, "lx": 128, "ly": 128, "rx": 128, "ry": 128,
         "sent": 0, "recv": 2009000},
        {"t": 2020000, "lx": 255, "ly": 0, "rx": 128, "ry": 64,
         "sent": 1, "recv": 2019000},
    ]
    assert lines == expected, f"stick records mismatch: got {lines}\n{out}"
    windows, _ = parse_output(out)
    assert windows, f"missing summary\n{out}"
    assert windows[0]["stick_dropped"] == 0, windows[0]
    assert windows[0]["stick_mismatch"] == 1, windows[0]


def test_stick_overflow(exe):
    out = run_scenario(exe, 7)
    lines = stick_lines(out)
    windows, _ = parse_output(out)
    assert windows, f"missing summary\n{out}"
    assert len(lines) == 64, (
        f"worker must print at most 64 stick records per window, got {len(lines)}"
    )
    assert [r["t"] for r in lines] == [3000000 + i for i in range(64)], lines[:3]
    # 1 record overflowed the 256-entry ring; 192 accepted records exceeded
    # the 64-per-window print budget. Both are counted as dropped.
    assert windows[0]["stick_dropped"] == 193, windows[0]
    assert windows[0]["stick_mismatch"] == 0, windows[0]


def test_stick_off(exe):
    out = run_scenario(exe, 8)
    assert "TRACE stick " not in out, (
        f"stick logging must be compiled out while the option is off:\n{out}"
    )
    windows, _ = parse_output(out)
    assert windows, f"missing summary\n{out}"
    assert windows[0]["stick_dropped"] is None, windows[0]
    assert windows[0]["stick_mismatch"] is None, windows[0]


def test_quiet(exe):
    out = run_scenario(exe, 9)
    assert out == "", f"quiet mode leaked background trace output: {out}"


def main():
    temp, exe = build_harness(stick_log=True)
    temp_off, exe_off = build_harness(stick_log=False)
    try:
        tests = [
            ("bug A pending overflow accounting", test_bug_a),
            ("bug B per-window ambiguity reset", test_bug_b),
            ("bug C HIDD status failure decoding", test_bug_c),
            ("population statistics", test_populations),
            ("quiet suppresses all trace output", test_quiet),
            ("input-type report tags", test_tags),
            ("log defer default-off guard", test_log_defer_flag),
            ("stick sample record fields and mark-sent", test_stick_records),
            ("stick ring overflow and worker print cap", test_stick_overflow),
            ("stick log off records nothing", lambda _exe: test_stick_off(exe_off)),
        ]
        failures = 0
        for name, fn in tests:
            try:
                fn(exe)
                print(f"PASS latency trace: {name}")
            except Exception as exc:  # report every regression in one run
                failures += 1
                print(f"FAIL latency trace: {name}: {type(exc).__name__}: {exc}")
        if failures:
            raise SystemExit(f"Latency trace host tests: {failures} failure(s)")
        print("Latency trace measurement tests: PASSED")
    finally:
        temp.cleanup()
        temp_off.cleanup()


if __name__ == "__main__":
    main()
