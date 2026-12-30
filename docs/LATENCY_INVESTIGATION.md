# PS3 latency investigation — no hardware result yet

Phase 0 instrumentation implemented; E1–E5 are prepared, not run on hardware.
Phase 1 outcomes: **not yet measured** for every experiment. Phase 2: **no
change justified**. Phase 3 PS3/P2/controls/laptop/game-display comparison:
**not yet measured**. No before/after timing numbers are available.

The initial source already disabled the global Classic power manager,
used an 8 ms rate cap and a 100 ms unchanged-input heartbeat, and retained a
16-entry button-edge journal beside the latest analog state. These are baseline
facts, not evidence that sniff or an outstanding bound causes the PS3 delay.
Name, VID/PID, descriptor, pairing and pre-F4 streaming defaults are retained.
No F4 handling or reporting-rate increase was introduced.

## Phase 0: capture

`CONFIG_BRIDGE_LATENCY_TRACE` defaults on with
`CONFIG_COMPILER_OPTIMIZATION_DEBUG`, off otherwise. Disable explicitly for a
release comparison. It adds static bounded trace/log rings and a CPU1 consumer
(priority 1, 4096-byte stack). No serial output occurs in new callback hooks.
Existing ESP_LOG output is formatted/copied into a separate bounded log ring
in debug trace builds; actual output is performed by CPU1. Formatting still
costs callback CPU time. Keep existing quiet mode on for timing runs.

The BLE component appends a private timestamp to its copied event allocation;
the controller parser still receives identical report bytes and length. Thus
(a) is entry into ESP_GATTC_NOTIFY_EVT, before HID event-loop scheduling.
(b) is immediately before the public HIDD send API, after the report builder.
(c) is the original public ESP_HIDD_SEND_REPORT_EVT, intercepted before esp_hid
ignores it. L2CAP completion remains a separately named measurement. Neither
completion proves over-air delivery, PS3 consumption, or game response.

Five-second output reports mean, nearest-rank p95/p99, max and sample count for
`a->b`, `b->c SEND_REPORT`, intervals between sends and intervals between L2CAP
handoffs. Samples include idle heartbeats; a->b is the age of the state selected
by the existing mailbox, including older button edges. Use continuously moving
input and a separate idle run; do not compare different populations.

At most 1024 values per metric/window are retained. Any `overflow` invalidates
percentiles for the complete window (mean/max still cover all samples). Any
`lost` invalidates correlation until reconnect. Multiple outstanding sends have
no API transaction token: b->c is suppressed and `ambiguous=1` until reconnect,
rather than inventing per-report timing. In-flight count here tracks public
SEND_REPORT callbacks; existing bound tracks L2CAP handoff. They differ.
`stalls_gt100ms` counts observed inter-send gaps over 100 ms, including idle
heartbeat scheduling; it is not a diagnosis. A final outstanding send with no
next send needs the existing one-second stuck-send/reconnect diagnostics too.

Numeric event kinds (see latency_trace.h): RX=0, source=1, send=2, done=3,
open=4, close=5, GET=6, SET=7, congestion=8, mode=9, GAP QoS=10,
register callback=11, L2CAP handoff=12, synchronous failure=13,
register API return=14, requested outgoing QoS latency=15, token rate=16.
Control records carry timestamps, in-flight count and congestion state.
GET value is report ID; SET value is `(length << 8) | report ID` (F4/F5
are observations only). Mode value is `(interval_slots << 8) | mode`; mode 2
is sniff. GAP QoS value is `(poll_slots << 8) | status`; this is not the HID
L2CAP negotiated QoS. The trace never adds a new GAP QoS request.

## Phase 1: one variable at a time

Start each run with a fresh connection, identical workload, saved sdkconfig,
firmware hash, host type, actual BLE interval and trace loss/overflow counts.
Do not advance to the next experiment until the preceding result is clear.
All following options default off; current Bluetooth behavior is the baseline.

| Experiment | Settings | Required observations |
| --- | --- | --- |
| E1 | `BRIDGE_EXP_IDENTITY=n`, then `y` | Current Wireless Controller vs PLAYSTATION(R)3 Controller; same VID/PID/descriptor. Record P2, controls, GET/SET F4/F5, cadence and tail delays. Keep separate pairing records; identity/SDP caches can contaminate A/B. |
| E2 | Baseline; then `BRIDGE_EXP_RESTORE_PM=y`; if sniff observed, hold restore on and toggle `BRIDGE_EXP_DISABLE_SNIFF` | Existing baseline globally disables PM. Restore enables stock behavior. Sniff-mask clears only HCI_ENABLE_SNIFF_MODE in PS3 BTM_SetLinkPolicy writes on the stack thread, preserving other bits. Default policy originates in bta_dm_act.c and btm_acl.c. Capture verifies controller acceptance, initiator and whether master scheduling remains unchanged. This does not force exit from an already-sniffing link: reconnect. |
| E3 | `BRIDGE_EXP_QOS=y`, vary `BRIDGE_EXP_QOS_LATENCY` and `BRIDGE_EXP_QOS_RATE` | Override outgoing QoS only; all other fields and incoming QoS unchanged. Start with latency 10000/20000/40000 us at rate 4900 B/s, then hold latency fixed and vary rate 2450/4900/9800 B/s. Record requested values, immediate register return, asynchronous REGISTER_APP status separately. Deferred L2CAP request/confirmation records show offered values, host proposals and result codes. Packet capture verifies any absent QoS echo and final over-air negotiation. API success is not effect. |
| E4 | `BRIDGE_EXP_UNBOUNDED=y`; optionally a separate run with `BRIDGE_EXP_LATEST_ONLY=y` | First changes only bound, keeping rate cap unchanged. Track in-flight peak, rejection, congestion, queue depth, handoff stalls. b->c is intentionally invalid when multiple outstanding. Latest-only separately drops old button edges, preserving a single state slot; it can lose short button taps. Do not mix the two changes in the first comparison. |
| E5 | `BRIDGE_EXP_BLE_15MS=n/y` crossed with existing `BTDM_CTRL_AUTO_LATENCY=n/y` | 30/15 ms requested via existing verified BLE update API. Record actual negotiated interval, stalls, jitter, p95/p99/max and congestion for all four builds. Default remains 30 ms, AUTO_LATENCY off as in supplied sdkconfig. |

Use menuconfig under Bridge latency investigation; configuration names in
sdkconfig have the `CONFIG_` prefix. E2 uses a verified **internal** 5.5.7 ABI;
it is not a portable public GAP API. `esp_bt_gap_set_sniff_mode` is absent and
is never called. `esp_bt_gap_set_qos` exists in this installed 5.5.7 but is not
called; E3 uses only register_app HID QoS. QoS failure fallback is not installed
because there is no evidence-supported Phase 2 QoS choice to ship.

The congestion callback now updates a nonblocking send guard in both incoming
and outgoing device routing, and link reset clears the guard. Normal bounded
sending still allows one outstanding L2CAP submission. The unbounded test is
explicitly the only exception; rejected reports do not create an input queue.
The baseline edge journal is preserved; latest-only is a separate reversible
experiment because replacing that journal by default would change controls.

## SDK source checks

Installed SDK `git describe`: v5.5.7. See IDF_SYMBOLS.md for the symbol inventory.
Congestion check is present in stack/hid/hidd_conn.c (HID_CONN_FLAGS_CONGESTED,
HID_ERR_CONGESTED). Reconnection retains one pending interrupt buffer, frees
its predecessor, and initiates only in HID_CONN_STATE_UNUSED in that file.
Sniff logic in bta/dm/bta_dm_pm.c avoids repeating an accepted remote sniff
request (BTA_DM_DI_ACP_SNIFF). These establish present mechanisms, not exact
historical commit ancestry. The specific historical >40 polling QoS fix and
full v5.1.2 sniff request-limit equivalence remain **TODO**: a local grep alone
has not established those claims. Do not assume their presence from version.

## Bluetooth-only build

The supplied configuration linked Wi-Fi through ESP32 PHY's MAC-time callback.
The project now restricts component selection, defaults ESP_WIFI_ENABLED off
before SDK component Kconfigs, and provides an esp_wifi **headers-only** local
component. The stock disabled-Wi-Fi branch otherwise compiles netif bindings
that fail against its disabled type definitions. The null PHY callback is
provided locally with its verified 5.5.7 declaration; PHY checks it before use.
No Wi-Fi driver/API initialization or Wi-Fi blobs are linked. Shared Bluetooth
PHY/coexistence support remains necessary. This is hard-constraint build
hygiene, not a Phase 2 latency claim; capture a new baseline on hardware.

## Phase 2 and Phase 3 stop condition

No hypothesis has measured support yet, so no latency fix is selected.
Retain current working identity by default even if E1 later succeeds.
For any supported choice, implement exactly one change with an evidence
comment and appropriate fallback, then compare default and chosen firmware
on PS3 and laptop using identical input. Record mean/p95/p99/max, send and
handoff cadence, >100 ms gaps, stuck sends, congestion and trace loss.
Confirm the PS3 player-slot assignment (dynamic `P#` decoded from the DS3 LED
output report) and all controls after every change. Packet capture
is still needed for master polling, sniff initiator/acceptance, L2CAP QoS
negotiation and F4/F5 presence. Game/display reference measurement is needed
for true end-to-end delay; firmware timestamps cannot supply it.

Optional `CONFIG_BRIDGE_LATENCY_RAW_EVENTS=y` prints every copied RX/source/send/
completion timestamp on CPU1. Leave it off for summary-only timing runs; serial
bandwidth and trace overflow can perturb a raw run. Event 17 records E2 policy
request/return: `(policy_bits << 8) | BTM_status`, which still does not establish
remote acceptance.


## Build and regression verification

- Original dual-core ESP32 / installed ESP-IDF v5.5.7 default debug build: passed.
- Debug trace disabled build: passed, including public API wrapper linking.
- All E1–E5 branches enabled together for a **compile check only**: passed.
  This is not a hardware experiment or evidence for combining changes.
- Raw-event trace compilation: passed; compiler reports worker local stack
  320 bytes and deferred-log local stack 240 bytes, excluding called-library
  stack consumption. The pending-correlation array resides in static storage.
- Host suite: 672 checks, 0 failures; recovery/setup (including congestion
  suppression), rolling latency/backpressure, async failure/reset, and quiet
  callback-cache regression checks passed.
- Default link map: no libesp_wifi.a objects, libnet80211.a objects, libpp.a
  objects, esp_wifi_init or esp_wifi_start. No firmware was flashed.
- Repository status outside the bridge was unchanged. SDK status was clean;
  its history is shallow, so historical fix ancestry remains unverified.

## PS3 verification

Player-slot assignment (`P#`), all controls, F4/F5 traffic, sniff/poll behavior, QoS acceptance,
and before/after mean/p95/p99/max/cadence/stall counts: **not yet measured**.

## Laptop comparison

Same-firmware laptop HID host timing and its delta from PS3: **not yet measured**.

## Game/display reference

True input-to-display latency and any game/display contribution:
**not yet measured**. None of the firmware completion timestamps substitutes
for that measurement.


E3 additionally decodes the real installed `tL2CAP_CFG_INFO` in a separate
translation unit. Events 18/19/20 are L2CAP configuration / QoS latency / token
rate. Configuration value is `(CID << 16) | (direction << 12) |
(qos_present << 11) | result`, with direction 0=request, 1=peer indication,
2=confirmation. Result is meaningful for confirmations only; zero is OK.
QoS latency/rate records share the configuration timestamp. A host proposal
followed by a new outgoing request and successful confirmation documents
renegotiation. Success without a QoS echo cannot prove exact host behavior.
Incoming and outgoing device callbacks are both observed and then forwarded.

The public GAP poll API accepts 6..4096 slots in this installed header; its
QoS action constructs latency as 625 * t_poll, with no 40-slot clamp in that
source. This narrows the historical >40-slot TODO but does not establish a
controller firmware fix or historical commit ancestry.
