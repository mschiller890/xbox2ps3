# Latency investigation (2026-12-24)

## What the source establishes

The original application already used a mutex-protected latest mapped state;
there was no application FIFO of analog reports to remove. Parsing and mapping
run in the Xbox HID event callback. The PS3 task previously copied the entire
status snapshot, built a 49-byte report, and called `esp_hidd_dev_input_set`.
The configured output period was 40 ms, with a 10 ms polling sleep and an
additional send-call duration before the next interval started. This introduces
avoidable pacing delay, but does not establish a 400 ms transport bottleneck.

The installed ESP-IDF 5.5.7 source confirms:

- `esp_hidd_dev_input_set` validates under an internal mutex, then submits an
  asynchronous Bluedroid send. API success is not PS3 receipt.
- `ESP_HIDD_REPORT_TYPE_INTRDATA` selects the HID interrupt channel (PSM 0x13).
  The existing payload is 48 bytes plus report ID and HIDP header: 50 bytes at
  L2CAP. The identity, descriptor, report builders and MTU were not changed.
- Bluedroid has BTC/BTA queues, an L2CAP channel queue, HCI/controller buffering
  and radio scheduling. Firmware pacing must not feed these without bounds.
- The available L2CAP TX-complete callback in basic mode runs when the SDU is
  dequeued towards HCI. It is **not a radio acknowledgment or a PS3 timestamp**.
  The old router discarded this callback. It also measured queue depth only
  for incoming channels, missing outbound PS3 connections.
- Bluetooth stack tasks retain their existing priority above the PS3 task
  (priority 6). No priorities or system tick configuration were increased.
- The OLED runs in a separate lower-priority task and consumes its own
  bounded event queue. Its rendering waits do not hold the controller
  state mutex. Normal input never posts display events.
- Automatic Xbox discovery already stops during a working connection. The
  manual `xbox scan` command previously closed the pad and restarted scanning;
  it now ignores that request while connected/connecting. Disconnected-peer
  discovery and saved-address reconnection remain enabled.
- Automatic Classic low-power management was already disabled in the original
  code. This investigation did not newly introduce that workaround.

## Instrumentation

`latency` (also included in `status`) reports microsecond averages, maxima and
sample counts using five one-second buckets. Buckets expire on read even if
input stops. Counters are cumulative since boot or `latency reset`:

- Xbox callback entry, parsed state, mapped state, report construction,
  Bluedroid submission and L2CAP handoff timestamps;
- Xbox report interval, RX-to-parse, parse-to-state, report build, API call,
  RX-to-submit, submit-to-L2CAP-handoff, submission interval and handoff interval;
- received, submission attempts, L2CAP handoffs, analog coalesces, drops,
  failures, current/maximum outstanding submissions and edge overflows.

RX-to-submit samples each consumed source state once. Idle retransmissions do
not repeatedly inflate its age. It includes pacing/edge-journal waiting; it is
not a pure CPU benchmark. Input reception means HID callback entry, excluding
controller-to-ESP radio latency and any earlier esp_hidh event-loop queueing.
The separate stage metrics expose processing work.

`submitted` counts API attempts; `handoff` counts the observed L2CAP boundary.
Immediate API/L2CAP failures and a one-second pending-send timeout are counted.
A timeout reconnects rather than resubmitting duplicate outstanding reports.
The high-level IDF HID wrapper discards SEND_REPORT events. A narrow linker
wrap on `HID_DevSendReport` observes the same lower-layer return status used
to produce that event, counting asynchronous congestion/allocation errors
without logging or changing return values. Rejections in earlier BTC stages
remain covered by the pending-send watchdog.

With more than one outstanding report in diagnostic baseline mode, stack-time
correlation is omitted instead of assigning an incorrect timestamp. Resetting
measurement counters retains real outstanding work and its timestamp. A
subsequent handoff may therefore belong to a submission before the reset.

## Changes and independent controls

1. Rolling recorder: bounded storage, no logging per input report. Periodic
   router DATA dumps now honor `diag off` on transmit and interrupt receive.
2. Latest analog state plus a bounded 16-entry digital edge journal, including
   Guide, D-pad and trigger threshold transitions. An edge uses newest stick
   positions and its saved trigger values. It remains pending until L2CAP
   handoff in bounded mode; failed sends do not consume it. Disconnect clears
   stale history and restores neutral input. Overflow explicitly counts a
   lost oldest edge and retains the newest eventual state; arbitrary bursts
   cannot be preserved losslessly in finite storage. Sustained edge backlog
   means output capacity is insufficient and must not be called low latency.
3. By default, at most one input submission may wait for L2CAP handoff. This
   bounds application feeding of BTC/BTA/L2CAP queues; it does not bound data
   already accepted by the controller/radio. No L2CAP queue is flushed.
   The handoff callback wakes the TX task after acknowledging the source edge.
4. A one-shot `esp_timer` wakes the PS3 task at the next output deadline.
   An 8 ms interval does not depend on the 10 ms FreeRTOS tick. Startup reports
   are paced instead of submitting three at once; no catch-up burst occurs.
5. Runtime `ps3 interval 40|10|8` selects 25/100/125 Hz targets.
   `ps3 flow off|on` permits queue-policy comparisons. `off` is diagnostic
   baseline feeding behavior, not an exact reproduction of the original
   firmware's scheduling or edge handling. The boot default remains 40 ms
   until actual gameplay establishes a safe faster setting.
6. The OLED system screen shows average input/output intervals (`I/O in/out`,
   ms) and RX-to-submit processing latency (`PROC`); drop counters remain in
   `latency`/`status`. The system page refreshes at most about 4 Hz in its own
   task.

No existing PS3 plugin, DS3 identity/descriptor, mapping, feature-report logic,
Bluetooth keys or NVS layout was changed. Existing Xbox battery handling is
retained. Rumble forwarding was not implemented in the original firmware:
PS3 output reports were already accepted and ignored.

## Reproduction

Keep the PS3 powered and exercise buttons/sticks throughout each window:

```text
diag off
ps3 interval 40
ps3 flow off
latency reset
# Exercise inputs for at least 8 seconds, then:
latency
status
# Repeat with flow on at 40, 10, and 8 ms.
```

The capture helper keeps a single serial connection for a sweep:

```sh
python3 tools/latency_probe.py --ps3 <saved-PS3-MAC> --output artifacts/latency-sweep.txt
```

Opening/closing this USB UART can reset the board. Do not restart or re-pair
mid-window. Compare counters as well as averages: growing pending/edge backlog,
failed sends, dropped edges or disconnects disqualify a rate. Confirm the
assigned player slot on the PS3 (shown as `P#` once the console's DS3 LED
output report has been decoded) and all controls; the F4/ready flag alone
cannot confirm generic HID player assignment. End-to-end latency still
requires observing the PS3 response, ideally by a high-frame-rate recording.

## Verification evidence

- ESP-IDF 5.5.7 complete build succeeds. The existing BLE recovery suite and
  654 portable checks pass, including rapid press/release, latest-stick state,
  Guide/D-pad/trigger edges and bounded overflow. Additional sanitizer tests
  cover actual rolling-recorder expiration, backpressure, failure and reset.
- Original binary preserved in `artifacts/latency-original/` before building.
  Original serial capture confirms Xbox BLE reconnection, real report input
  in one session, and a PS3 HID connection in another. The latter submitted
  308 reports over roughly 15 seconds, with no F4 and no gameplay input during
  that measurement. This is not a measured 400 ms baseline.
- Flash at 460800 baud failed (chip stopped responding); retry at 115200 baud
  succeeded with verified hashes. NVS/bonds are preserved.
- The first instrumented sweep (`artifacts/latency-sweep.txt`) had a PS3 setup
  timeout and no transmitted gameplay reports. A later POWERON_RESET was
  confirmed by the user restarting the ESP. Those windows are invalid for
  latency or rate comparisons; zero samples must not be read as zero latency.

Further live results are recorded in `artifacts/latency-live.txt`. A before/
after reduction of the user-reported ~400 ms, native-controller equivalence,
and the highest stable gameplay rate must not be claimed without those tests.


### Live investigation update

The user confirmed that the device appeared and connected in the PS3 search
after the recovery flash. Subsequent serial capture confirmed both links and
actual Xbox input. One rolling 40 ms/bounded window measured RX-to-parse
24 us average, mapping 12 us, RX-to-submit 29.886 ms, and submit-to-L2CAP-handoff
42.796 ms average / 179.167 ms maximum. This locates material delay after
submission, rather than in parsing/OLED work. These are separate stage samples,
not a single correlated end-to-end average.

The 40 ms diagnostic baseline queue policy produced repeated congestion and
submissions without matching handoffs. Its old pending counter included
asynchronous HID rejections (the wrapper initially discarded that status),
so the apparent 109 outstanding submissions must **not** be reported as 109
queued Bluetooth packets. The actual observed L2CAP depth peaked at 3. This
led to adding the HID return-status hook above.

A bug in the first measurement implementation reset the externally visible
submission timestamp while a report remained outstanding, making the watchdog
request an unnecessary reconnect. The timestamp is now preserved; a regression
test covers that exact case. Earlier rate windows containing that reset or a
reconnect are not stable-rate evidence. The final firmware is rebuilt and
reflashed before further measurements.


### Corrected rate sweep with live input

The next build preserved pending-send timestamps across `latency reset` and
observed asynchronous `HID_DevSendReport` failures. Rolling windows on the
same PS3 HID / Xbox BLE connection (BLE interval 30 ms) measured:

| Application target | Xbox interval avg | RX-to-submit avg | Submit-to-handoff avg / max | Handoff interval avg | Drops / failures |
| --- | ---: | ---: | ---: | ---: | ---: |
| 40 ms | 38.563 ms | 23.409 ms | 43.749 / 139.770 ms | 52.216 ms | 0 / 0 |
| 10 ms | 38.679 ms | 23.246 ms | 55.026 / 180.274 ms | 55.229 ms | 0 / 0 |
| 8 ms | no recent input samples | no recent input samples | 50.970 / 157.782 ms | 51.138 ms | 0 / 0 |

Each window peaked at one pending submission. These results do not establish
100/125 Hz delivery: the shared radio/Classic connection delivered roughly
18–20 handoffs/second regardless of the faster application target. The 8 ms
window measured output only after the user stopped moving the controller.

Changing Xbox BLE interval to 15 ms produced a pending-send stall/reconnect;
30 ms was restored. A brief 7.5 ms request during recovery is not a valid
performance test and was also reverted. Neither faster BLE interval is selected
as a default. The user first reported unchanged perceived delay, then reported
"I think its better now" after returning to bounded 40 ms / BLE 30 ms. There
is still no timed PS3 screen-response measurement or proof of native equivalence.

The next isolated diagnostic control is `ps3 qos 8|16|64`, requesting Classic
poll intervals of 5/10/40 ms through IDF's public `esp_bt_gap_set_qos` API.
The asynchronous QoS result and read-only Classic power-mode/local-role
observation are logged. Application pacing alone cannot change radio polling.
No automatic QoS override is selected without a successful hardware comparison.


The corrected recorder's reset was also verified live: an outstanding
submission timestamp remains nonzero after resetting counters, and ordinary
40/10/8 ms windows no longer cause reset-triggered disconnects. The separate
15 ms BLE experiment caused an actual >1 s handoff stall and was reverted.
PS3 setup can still time out while Xbox BLE is active; a successful incoming
PS3 connection was confirmed by the user. No Xbox disconnect workaround is
enabled automatically.


### Final flashed revision / pending physical step

The revision containing the QoS command and read-only PM/role observation
also built without warnings and was flashed at 115200 baud with all hashes
verified. Xbox BLE reconnected after boot. An outbound PS3 setup attempt timed
out; further retries were stopped to allow manual connection. The user was
asked to connect the PS3 once more. Until that occurs, the QoS experiment is
**not hardware-verified** and no automatic QoS override is enabled. Defaults
remain bounded 40 ms output / the original 30 ms Xbox BLE interval.

This work has not independently measured an original 400 ms PS3 response or a
new end-to-end response. The user's latest feedback was that it seemed better;
complete physical input coverage, final player-slot confirmation after the latest flash,
and PS3 response timing remain pending. No claim of eliminating 400 ms or
matching native Bluetooth-controller latency is made.


## Firmware 1.1: source and task isolation follow-up

The user still reported excessive perceived delay and specifically requested
logging/threading/source optimization. The firmware already used multiple
FreeRTOS tasks; creating more workers would not make one radio transmit faster.
The following targeted changes were implemented:

- `diag_init()` disables runtime ESP/Bluedroid logs before Bluetooth starts.
  No automatic status dumps run from Xbox/PS3 tasks or on console startup.
  `quiet on` restores this state; `quiet off` restores informational logging.
  ROM/bootloader text still precedes application startup.
- `diag on` now samples cached input/output/feature state from the lower-priority
  console task at 2 Hz. Xbox reception and PS3 forwarding do no report formatting
  or console printing, even when sampled report diagnostics are enabled.
- Bluedroid/controller keep their SDK priorities and core 0 affinity. The PS3
  task is pinned to core 1 at priority 6, and the Xbox task is pinned to core 1
  at priority 4; OLED/console use the same core at lower priorities.
  No Bluetooth task priority is overridden. A single-core build falls back to
  core 0.
- Parsing/mapping publishes state under the existing short mutex, releases it,
  batches its timing updates under one recorder lock, then notifies the TX task.
  Configuration changes and Xbox disconnects also wake TX. No new controller
  FIFO or allocation was introduced.
- The TX task queries just pending-send state rather than aggregating every
  rolling statistic on each wake. Waiting for Xbox or a stalled link is paced
  rather than polling every millisecond.
- Changed reports use an 8 ms rate cap. Three startup reports are preserved;
  thereafter identical full wire reports are suppressed until a 100 ms idle
  heartbeat. Digital edges always bypass suppression; retries bypass the cache.
  `ps3 changes off` restores periodic reports for controlled comparison.
  `ps3 interval 40|10|8` remains available. These are runtime controls, not NVS
  schema changes.
- Digital edge tokens remain monotonic across Xbox reconnect. A delayed
  completion of a previous connection cannot consume a new connection's press.
- `suppressed` is exposed separately from drops. `RX-to-L2CAP-handoff` samples
  matched fresh input once, including local waiting and stack queueing. It still
  excludes radio/PS3 processing and must not be presented as end-to-end latency.

672 portable checks plus sanitizer-backed recovery/latency suites pass. Tests
cover identical-state suppression, heartbeat deadlines, startup, fresh analog
changes, retry behavior, quick press/release, and stale completion after reconnect.
The complete ESP-IDF 5.5.7 firmware builds. The preceding binary/source is kept
in `artifacts/cpu-before/` for rollback. Live follow-up evidence is captured in
`artifacts/cpu-quiet-live.txt`; a measured performance gain is not assumed from
core pinning, quiet logging, or a faster nominal rate alone.

For a gameplay test, use `quiet on`, leave `diag off`, and avoid continuous
`status`/`latency` polling. One snapshot before and after a test is sufficient.
Host-side reading of a silent UART does not generate input work on the ESP;
opening/closing a UART can toggle reset lines. The follow-up control script
keeps the lines stable and clears HUPCL before closing.


Firmware 1.1 was flashed successfully at 115200 baud with all image hashes
verified. The live status confirmed quiet mode, configured application core 1,
TX priority 6, change-driven output, and an 8 ms rate cap. There were no runtime
ESP logger lines after application startup while quiet mode was active. Both
controller links were disconnected in the available snapshots, so there is no
valid post-optimization latency figure. The user then reported no hardware
access while playing; further hardware probes were stopped and the serial
session was closed with HUPCL disabled, without issuing a reboot or firmware
command. Gameplay confirmation remains pending. The additional nonprinting-cache
sanitizer tests and actual-send suppression/retry/heartbeat tests also pass.


### Laptop comparison reported by the user

The user connected the ESP to this laptop and reported normal latency, while
the PS3 remained delayed. This substantially narrows the suspect path to
ESP-to-PS3 link negotiation/radio scheduling or PS3 input handling. It is not
a timed end-to-end comparison and does not by itself establish a PS3 hardware
fault or exclude connection-dependent behavior in the ESP controller/stack.

Review of the saved PS3 capture also found an active Classic link (mode 0),
with the ESP as slave (role 1), hence the PS3 as master. The same captures
received no Sony F4 enable, so firmware streamed its existing generic HID
reports. These are compatibility/polling clues, not proof that generic HID
causes the delay. The targeted outstanding check is the already implemented
Classic QoS/poll-interval request, followed by examining why native DS3 enable
is not negotiated. This review changed no running firmware, pairing, identity,
report descriptor or plugin, and opened no serial monitor.

## Fresh-input scheduling

In the default bounded, changes-only mode, a new input sequence bypasses the
8 ms reporting interval as soon as the previous report reaches L2CAP handoff.
This removes up to one reporting interval of intentional local waiting. The
same rule applies to standard HID streaming before Sony F4. Startup/idle
reports and unbounded or periodic diagnostic modes retain interval pacing.
Congestion clearance wakes TX immediately; only one report remains outstanding.
This change does not remove radio scheduling or PS3 processing time; measure
RX-to-handoff and gameplay latency on hardware before claiming an improvement.

## Controller completion bound

L2CAP `tx_complete` in Basic Mode fires when an SDU leaves its channel queue,
before it reaches the radio controller. It cannot bound the controller's ACL
buffers. The fresh-input scheduling change therefore needed a second bound.

The bounded transmit path now closes a gate before `L2CA_DataWrite`, snapshots
the PS3 link's controller outstanding count and channel/link queue depths using
the pinned ESP-IDF 5.5.7 types, and rechecks after the SDK processes each HCI
Number Of Completed Packets event. Application tasks only read an atomic count.
A completion for another link cannot reopen a busy PS3 gate. Disconnect clears
the tracked CID. The latest unsent controller state overwrites the single slot
while waiting, rather than adding reports behind older controller traffic.
`latency` now reports `PS3 ACL backlog` separately from software handoff timing.

Controller completion is flow-control evidence, not proof of game consumption.
A short motion entirely between transmissions may still be coalesced; the
bridge does not replay an old-motion FIFO to preserve every intermediate frame.
Stick shaping was also removed at the user's request; axes now use `raw >> 8`.
No end-to-end gameplay improvement is claimed without a PS3 test.

## Gameplay performance build and PS3 poll request

The gameplay build now selects compiler performance optimization, 240 MHz CPU,
and `BRIDGE_LATENCY_TRACE=n`. Quiet mode also guards all trace worker output
when tracing is explicitly enabled, including raw events and periodic summaries.
The controller configuration retains SDK/Kconfig connection counts (two Classic
ACL connections, zero synchronous audio connections) rather than overriding them.
Raw stick conversion and the one-outstanding-controller-report bound remain.

After each HID connection settles for 200 ms, the bridge requests Classic QoS
with `t_poll=8` slots (5 ms) using `esp_bt_gap_set_qos`. It requests once per link,
keeps the HID link open on failure, and exposes the queued API result separately
from asynchronous status and returned poll slots. `ps3 qos 8|16|64` uses the same
accounting for manual comparison. A successful request alone does not establish
the PS3 master's actual radio schedule or end-to-end response latency.

`PS3 controller/queue busy` measures the time from gate closure until that link's
controller credits and software queues drain. Together with RX-to-handoff, this
distinguishes controller flow-control waiting from the earlier software dequeue
measurement. Disconnect does not record a successful controller completion.

The live pre-change capture in `artifacts/ps3-latency-live-current.txt` saw Xbox
input at roughly 36 ms intervals but no connected PS3 HID link after the monitor
reset the board. The subsequent QoS probe could not run against a connected PS3.
Those captures cannot substantiate a latency improvement. Reconnect PS3 before
collecting a loaded before/after comparison. Opening serial via pyserial can
toggle reset pins; use a reader that leaves DTR/RTS untouched for follow-up.

The performance firmware was built and flashed with all image hashes verified.
`artifacts/ps3-performance-live.txt` confirms `CPU=240 MHz`, raw sticks, a ready
Bluetooth stack and an Xbox HID connection. After serial startup settled, a
six-second observation produced zero spontaneous UART bytes. PS3 HID remained
disconnected, so there is no accepted QoS result or loaded timing result yet.
`artifacts/ps3-performance-manifest.json` records the flashed binary SHA-256.
All host regression suites, the quiet trace-output test, controller busy-time
accounting, and QoS scheduling/failure/reconnect tests pass.
