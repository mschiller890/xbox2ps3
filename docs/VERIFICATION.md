# Verification status

## Disable automatic Xbox closure — 2026-12-23

- User reports that Xbox powers off when PS3 connects. The experimental
  coexistence workaround deliberately closed Xbox BLE; a controller can
  power off in response. The assumption that it would always reconnect
  automatically was not reliable.
- Disabled `BRIDGE_PS3_QUIESCE_XBOX_BLE` in the active sdkconfig, project
  defaults, and Kconfig default. It remains explicitly labeled experimental
  for opt-in diagnosis; its help warns about controller power-off.
- Verified the generated setting is disabled and the PS3 object has no
  reference to `xbox_bt_prepare_ps3_registration`. The current build therefore
  does not invoke that automatic disconnect path.
- 379 host checks and lifecycle sanitizer tests pass; target build passed
  without compiler warnings/errors. App **1,055,680 bytes (`0x101bc0`)**.
- Flashed successfully at 115200 baud after a 460800-baud attempt failed
  before writing. Esptool verified the application, bootloader and partition
  table hashes, then reset the board. Saved NVS was preserved.
- Current capture `/tmp/esp32-no-xbox-disconnect-live.log` shows PS3 HID linked
  with F4 still zero, and Xbox currently disconnected. It reports 8,428 prior
  valid Xbox inputs and zero bad reports in this boot; the monitor was not
  recording at the last Xbox disconnect, so its cause is unknown. A normal
  Subsequent normal wake reconnected Xbox while PS3 remained linked. Xbox
  received 499 additional valid reports (total 8,927, zero bad), and both
  links stayed connected through the following 20-second observation with
  no additional Xbox disconnect. The PS3 submitted counter reached 21,913
  while F4 remained zero. Console input/P2 acceptance remains unconfirmed.
- This change removes the deliberate Xbox closure. PS3 pairing/coexistence,
  console input acceptance and P2 assignment remain unverified. For a
  controlled setup test, connect PS3 first while Xbox is off, then turn Xbox
  on. This is a test procedure, not proof of final compatibility.

## PS3 coexistence isolation and HID streaming — 2026-12-23

Latest refinement: preserve only the short startup burst while Xbox is
disconnected, then begin the continuous pre-F4 stream after Xbox reconnects.
The first continuous-neutral trial completed automatic PS3 HID setup but
delayed BLE reconnect. The actual pause log shows extended-feature page 1
reply at 35,962 ms after Xbox closed at 35,902 ms, followed by HIDD open at
36,602 ms. The refined scheduling passes **379 host checks** plus lifecycle
sanitizer checks. Latest app: **1,055,712 bytes (`0x101be0`)**. PS3 input
acceptance and sustained dual-link operation still require hardware testing.
Latest build was flashed with all image hashes verified. The ongoing capture
`/tmp/esp32-ps3-input-live.log` then showed both HID links connected, Xbox
report count at least 1,960 with zero bad reports, and PS3 submitted report
count at least 707 with F4 still zero. This confirms dual-link transport and
ongoing submission; PS3 menu/game acceptance and player assignment remain
unverified pending the user's physical input test.

- The captured failed PS3 attempt completed the initial Classic remote-feature
  reply, queued extended-feature page 1, then received no extended-feature
  reply before the link timed out. No HID setup/F4 occurred.
- Controlled isolation test in `/tmp/esp32-ps3-registration-live.log`:
  PS3 ACL connected at 4,936,941 ms; the serial test requested a normal Xbox
  disconnect; Xbox HID closed at 4,936,981 ms; PS3 control/interrupt channels
  opened at 4,938,711/4,938,801 ms; HIDD opened at 4,938,951 ms. The user
  confirmed **"It registered"** on the PS3. Xbox HID re-opened at
  4,947,071 ms and valid inputs resumed. This successful single trial supports
  a coexistence workaround; it does not prove a specific controller defect.
- The user then confirmed **no PS3 input**. F4, feature GET/SET and output
  counters remained zero. Earlier code stopped after three pre-F4 inputs.
- Added default-on `BRIDGE_PS3_QUIESCE_XBOX_BLE`: on an unconfirmed PS3 ACL,
  request a task-side close of active Xbox BLE while reconnect is held, then
  resume after F4, setup warning, or PS3 disconnect. Pairing data is retained.
- Added default-on `BRIDGE_PS3_HID_STREAM_BEFORE_F4`: send standard mapped HID
  reports at 25 Hz while waiting for vendor F4, to test the generic HID path.
  Actual transmissions increment `sent`, but pre-F4 transmissions never set
  DS3 enable, registration confirmation or P2 readiness.
- 375 host checks plus sanitizer lifecycle regression checks pass. New
  actual-function cases exercise pause guards/deduplication and repeated
  pre-F4 sends without false readiness, as well as native post-F4 behavior.
- Reconfigured the SDK build and verified both new options are enabled.
  Build passed without compiler warnings/errors; app **1,055,696 bytes
  (`0x101bd0`)**, 31% partition free. Automatic pause on-board and PS3 input
  acceptance need validation on this new build; native DS3/P2 remains pending.

## PS3 pre-HID pairing failure investigation — 2026-12-23

- User reports a PS3 registration error while the Xbox input remains good.
  `/tmp/esp32-xbox-idle-live.log` shows repeated Classic ACL connections to
  `5C:6D:20:36:A4:F9`, no HID channel configuration, then a link supervision
  timeout about 30 seconds later (`reason=0x108`, underlying HCI 0x08).
  `btm_read_remote_ext_features_failed` appears as the link expires.
- A controlled manual `ps3 connect` also failed to reach HID setup. Its
  retries were stopped through `ps3 disconnect`; no pairing records were
  erased. This did not fix registration.
- Fixed a status lifecycle bug: ACL failure before HIDD open generates no
  HIDD disconnect callback, leaving the old display permanently PAIRING.
  The GAP callback now schedules a task-side setup-failure update for the
  known PS3 peer. Established/pending successful HID opens take precedence.
- Added log-only wrappers for Classic feature requests/replies to identify
  the stalled capability-exchange stage. Negotiation is forwarded unchanged.
- 375 host checks and the sanitizer fault-injection harness pass. Added
  actual-function checks for early PS3 ACL failure, duplicate handling, and
  established/pending HID connections taking precedence over stale failure.
- ESP-IDF build succeeded; app **1,055,440 bytes (`0x101ad0`)**. PS3
  registration itself remains unresolved; no F4, P2, or gameplay claim.
- Flashed successfully; image hashes verified. The ongoing capture
  `/tmp/esp32-ps3-registration-live.log` shows Xbox connected with no
  disconnects and PS3 discoverable. No PS3 connection was attempted during
  the first observed post-flash interval, so capability-exchange diagnostics
  and the new failure display still need a registration attempt on hardware.

## Xbox idle disconnect correction — 2026-12-23

- The live recovery log confirms real BLE HID input: at least **3,033 valid
  report-ID-1, 16-byte payloads, zero bad reports**, including observed stick,
  trigger and button changes. This supersedes earlier "input unverified"
  statements for that tested controller and report format. Full button
  mapping, PS3 forwarding, and gameplay are still unverified.
- Disconnects at 2,261,381 ms and 2,308,031 ms were explicitly requested by
  the firmware's `No Xbox input for 5000 ms, forcing reconnect` watchdog,
  after normal input traffic. The controller became quiet before each local
  disconnect; packet silence alone does not establish a dead HID link.
- Removed report-silence disconnects for both HID transports. Actual link
  loss still uses Bluetooth supervision/HID close callbacks and reconnect.
  An open connection with no first valid input after ten seconds warns once
  without closing the link or declaring a Bluetooth error. The first-input
  flag resets in the ordered HID OPEN callback, before INPUT can arrive.
- Existing 375 host checks pass. The actual-function sanitizer harness now
  also checks that a controller remains connected through ten minutes of
  simulated input silence, plus one-time missing-first-input diagnostics.
- ESP-IDF build passed; app **1,054,480 bytes (`0x101710`)**, 31% partition
  free. Flashed successfully with all image hashes verified and NVS preserved.
- Post-flash `/tmp/esp32-xbox-idle-live.log` shows secure BLE authentication,
  completed input subscriptions, and at least 2,259 valid reports with zero
  parse errors. At least 39 seconds after HID open, the status still reports
  one connection and zero disconnects. Active input was present during this
  sample. Subsequently, four consecutive five-second status samples showed
  the unchanged input count **2,421**, `connected=yes hid_open=yes`, and
  **zero disconnects**: at least 15 seconds of physical input silence survived
  the old five-second watchdog boundary. Longer-term stability remains to test.

## Xbox pairing stall recovery — 2026-12-23

- Live capture `/tmp/esp32-xbox-pairing-current.log` confirmed Xbox BLE
  discovery at `68:6C:E6:54:05:45`, public address, RSSI -41 dBm.
  The first attempt failed encryption with HCI 0x06 (missing key); the stack
  removed its stale bond. A retry then logged authentication success, followed
  by a peer disconnect (0x13) during HID descriptor/subscription setup.
  That original run subsequently stayed in CONNECTING with zero reports.
- Source inspection found that the upstream BLE HID helper can free the
  device on CLOSE while synchronous setup still uses it. It also publishes
  OPEN before subscriptions complete and waits without checking immediate
  descriptor-write/notification-registration API failures.
- Added a project-local ESP-IDF 5.5.7 BLE HID host recovery override. Setup
  owns the device until it returns, aborts/wakes on disconnect, bounds waits
  to 15 seconds, checks API and subscription results, and publishes success
  only after input subscriptions are installed. Other SDK files are reused
  unchanged. See `components/esp_hid/README.md` for scope and upgrade notes.
- Regression checks: 375 existing host checks pass; new actual-function
  fault-injection tests pass under AddressSanitizer/UndefinedBehaviorSanitizer.
  They cover failed API submission, open timeout, disconnect during discovery,
  failed subscriptions, successful publication order and cleanup ownership.
  Callback concurrency and the physical protocol are not simulated.
- Target build succeeded with no compiler warnings/errors in the final build;
  application **1,054,448 bytes (`0x1016f0`)**. Flashed all standard images,
  hashes verified, NVS preserved.
- New capture `/tmp/esp32-xbox-recovery-live.log` demonstrates bounded setup
  timeouts and automatic attempts 2 and 3, instead of an indefinite stall.
  The status correctly remains `connected=no hid_open=no reports=0`.
  Successful stable HID input still requires a new active pairing attempt.
- The monitor now uses the UART without changing DTR/RTS and clears HUPCL;
  opening the diagnostic capture did not issue a hardware reset. A deliberate
  serial `reboot` was used to reproduce the original failure before the fix.

## Xbox dual-transport discovery — 2026-12-23

- Previous firmware configured BR/EDR-only mode and explicitly disabled BLE.
  Classic inquiry logs saw TVs, but no Xbox device. This cannot detect an
  Xbox controller running BLE firmware; the controller's actual transport
  remains to be confirmed by an advertisement or inquiry response.
- Enabled dual-mode ESP32 controller + Bluedroid GATT client. Classic HID
  device support for the PS3 remains enabled. No partition changes.
- Xbox discovery alternates active BLE scanning (8 s) with Classic inquiry
  (about 10 s). BLE parses both advertising and scan-response structures.
  Selection requires an Xbox name or Microsoft manufacturer data plus the
  HID service UUID; malformed/truncated fields are bounded.
- BLE GAP/GATTC callbacks use ESP-IDF's HID host. The task waits for scan
  cancellation completion before connecting, opens the selected transport,
  and saves transport/address type with the MAC after successful HID open.
  Legacy saved MACs default to Classic; newly discovered BLE addresses
  reconnect through BLE. Discovery can find a new address after retries.
- `./tests/run_host_tests.sh`: **375 checks, zero failures**. Ten new checks
  cover advertisement names, split scan responses, manufacturer/HID matching,
  non-Xbox rejection, empty and truncated structures. These are logic tests.
- Build passed with ESP-IDF v5.5.7; app **1,053,232 bytes (`0x101230`)**,
  31% of the factory partition free. Incremental verification build passed.
- Flashed all standard images; hashes verified. Post-flash live log
  `/tmp/esp32-xbox-dual-live.log` confirms dual-mode Bluetooth, GATTC scan
  parameters status 0, both Classic HID roles, OLED and buzzer startup.
  Observed a completed BLE scan followed by Classic inquiry.
- Actual Xbox discovery, pairing, notification subscription, input parsing
  and reconnect on hardware are **pending** a controller pairing attempt.
  PS3 F4/gameplay remains unverified; the previous Classic-only run did
  retain its unenabled PS3 HID link without the old forced disconnect.

Sources:

- [Bluepad32 controller support](https://github.com/ricardoquesada/bluepad32/blob/main/docs/supported_gamepads.md)
  distinguishes Xbox firmware v3.1/v4.8 (BR/EDR) from v5.15+ (BLE).
- [Espressif dual-mode HID host example](https://github.com/espressif/esp-idf/tree/v5.5.7/examples/bluetooth/esp_hid_host)
  supplies the established GAP/GATTC/HID APIs used for BLE discovery/open.

## First-registration disconnect correction — 2026-12-23

- Raw HIDP log `/tmp/opencode/ps3test2.log` records repeated control and
  interrupt channel configuration, initial input transmission, then **local**
  no-F4 timeout/disconnect after five seconds. At 843,778 ms HIDD opens;
  at 848,788 ms the firmware requests disconnect. No received HIDP feature
  transaction is logged in that interval. This identifies the local
  disconnect trigger, not why the PS3 never selected/enabled the DS3 path.
- A fresh 40-second capture `/tmp/esp32-disconnect-current.log` showed startup
  and inquiry only; it did not reproduce a PS3 connection.
- New policy: first-time/unconfirmed registrations warn once after five
  seconds and keep the HID link open, without F4, gameplay-ready state, or
  automatic registration persistence. Xbox inquiry resumes at that warning.
  Previously F4-confirmed registrations retain timeout/reconnect recovery.
- Disabled the redundant generic PS3 state-machine timer: the PS3 task owns
  connection/setup timing, and the generic timer could report a disconnected
  state while the actual HID link remained open.
- Host tests: **365 checks, zero failures**, including eight setup-policy
  checks for initial registration, confirmed reconnect, timeout boundaries,
  received F4, and disabled timeout. These are policy tests, not radio tests.
- `idf.py build` passed; app **809,968 bytes (`0xc5bf0`)**. Flashed to the
  ESP32 successfully; all three image hashes verified; NVS not erased.
- Post-flash registration capture: `/tmp/esp32-registration-fixed.log`.
  The 90-second capture confirms startup and inquiry, but contains no PS3
  ACL/HID connection. Hardware validation of the new timeout policy, F4,
  and gameplay still requires a PS3 attempt.

### Reference review

- [RosettaPad Bluetooth implementation](https://github.com/ihasTaco/RosettaPad/blob/main/adapter/src/console/ps3/bt_hid.c)
  uses a USB registration/F4 handoff before its normal Bluetooth path and
  falls back to USB after repeated missing-F4 failures. Its retry rule is not
  proof that an initial Bluetooth-only registration should be terminated.
- [BlueZ SIXAXIS SDP record and cable pairing](https://github.com/bluez/bluez/blob/master/plugins/sixaxis.c)
  confirms a `Wireless Controller` SDP service string and a USB host-address
  registration mechanism. This review does not justify blindly renaming the
  SDP service or claiming Bluetooth-menu registration works as a controller.
- Keeping an HID link alive does **not** solve the still-unverified DS3
  registration/driver-selection issue. The existing DualSense plugin remains
  unchanged.

## Continuation check — 2026-12-23

This entry supersedes the older counts and hardware availability statements
below. The older sections describe earlier development runs.

- Recovered the previous job from its exported conversation and inspected
  `/tmp/opencode/ps3test.log` on this machine.
- That capture records PS3 ACL connection at 57,737 ms, HIDD connection at
  66,227 ms, and the firmware's own `No F4 enable within 5000 ms;
  disconnecting for retry` at 71,237 ms. HIDD disconnect follows at
  71,397 ms. The status dump shows `f4=0`, `feature_get=0`, and
  `feature_set=0`. This is evidence of a Bluetooth/HID link followed by a
  local setup timeout, **not** successful controller registration or P2.
- Fixed a separate event-ordering race: reset F4 enable state in the ordered
  HIDD connection callback, before subsequent feature events. The worker
  no longer clears an F4 received before it processes link-up; pending
  registration is processed after link-up/disconnect notifications.
  The captured run does not establish that this race caused its timeout.
- Corrected HIDP diagnostic transaction labels: HANDSHAKE is type 0 and
  CONTROL is type 1.
- Re-ran `./tests/run_host_tests.sh`: **357 checks, 0 failures**. These tests
  cover the existing pure protocol/mapping/state-machine modules; they do
  not exercise FreeRTOS callback scheduling or prove the race fix on hardware.
- Rebuilt with the installed ESP-IDF environment using `idf.py build`:
  success, application **809,760 bytes (`0xc5b20`)**, 47% of the factory
  partition free. No compiler warnings or errors in this incremental build.
- **Flashed successfully after the serial port was released:** esptool wrote
  the 809,760-byte application, bootloader, and partition table, verified
  their hashes, then reset the board. The NVS partition was not erased.
- Post-flash serial capture (`/tmp/esp32-postflash.log`) confirms OLED at
  0x3C, passive buzzer, Bluetooth, both HID roles, and the L2CAP proxy
  registrations started. The application reports `Bridge ready`.
  The saved PS3 address remains present but unregistered; Xbox inquiry runs.
  No Xbox or PS3 connection was observed during this 12-second capture.
  F4 reception, PS3 input acceptance, player assignment, and Xbox discovery
  remain unverified. Next: capture a fresh PS3 registration attempt.
- `git status --short` still lists only `?? Xbox-PS3-ESP32/`; existing
  tracked DualSense repository files remain unchanged.

This document separates what was actually verified from what remains
unverified. Host tests and a clean ESP32 boot are not proof of real Xbox
controller or PS3 behavior.

## Environment used

- ESP-IDF **v5.5.7**, target `esp32`, `xtensa-esp32-elf-gcc` 14.4.0
- Host tests: `gcc (Ubuntu 15.3.0-4ubuntu1) 15.3.0`
- Board: ESP32-D0WD-V3 rev **v3.1**, 4 MB flash, CP2102 on `/dev/ttyUSB0`
  - Wi-Fi/base MAC: `c0:cd:d6:8d:8f:4c`
  - Bluetooth MAC: `c0:cd:d6:8d:8f:4e`
- Date of verification run: 2026-12-23

## 1. Compiled

**Status: VERIFIED**

Command:

```sh
source ~/esp-idf/export.sh
cd Xbox-PS3-ESP32
idf.py build
```

Result:

- Build completed successfully with **no compiler warnings or errors**.
- Application binary: `build/xbox_ps3_bridge.bin`, size **753,456 bytes
  (`0xb7f30`)**, 51% free in the `0x177000`-byte factory app partition.
- Bootloader: `build/bootloader/bootloader.bin`, size **26,144 bytes
  (`0x6620`)**, 9% free.
- Partition table: `build/partition_table/partition-table.bin`, size
  **3,072 bytes**.
- Verified configuration in generated `sdkconfig`:
  - `CONFIG_BTDM_CTRL_MODE_BR_EDR_ONLY=y`
  - `# CONFIG_BT_BLE_ENABLED is not set`
  - `CONFIG_BT_SDP_PAD_LEN=512`
  - `CONFIG_BT_SDP_ATTR_LEN=512`
  - `CONFIG_PARTITION_TABLE_SINGLE_APP_LARGE=y`
  - `CONFIG_ESPTOOLPY_FLASHSIZE_4MB=y`
- `HID_DEV_MTU_SIZE=128` was verified in `build/compile_commands.json` for the
  Bluedroid HID device sources (`hidd_conn.c`, `bta_hd_act.c`).

Build/flash layout validated from `build/flash_args`:

```
0x1000  bootloader/bootloader.bin
0x8000  partition_table/partition-table.bin
0x10000 xbox_ps3_bridge.bin
```

NVS at `0x9000` and PHY data at `0xf000` are not written by a normal flash.

## 2. Tested in simulation (host unit tests)

**Status: VERIFIED (logic only)**

Command:

```sh
cd Xbox-PS3-ESP32
./tests/run_host_tests.sh
```

Result:

```
Host tests: 347 checks, 0 failures
RESULT: PASSED
```

Coverage:

- **Xbox HID parsing** (`test_xbox_parse`):
  - legacy 15-byte payload layout (A/B/X/Y/LB/RB/View/Menu in byte 13,
    L3/R3 in byte 14), verified against SDL `SDL_hidapi_xboxone.c`'s
    `HandleButtons16`
  - newer 16-byte payload layout (A/B/X/Y/LB/RB in byte 13,
    View/Menu/Guide/L3/R3 in byte 14, View/Back in byte 15), verified against
    SDL's `HandleButtons`/`HandleButtonsNano`
  - sticks, 10-bit triggers, 8-way D-pad hat and diagonals
  - Guide report ID 2 press/release persistence across report ID 1
  - battery report ID 4 capacity/charging interpretation (aligned with SDL)
  - short/bad report errors
- **Button and axis mapping** (`test_mapping`):
  - deadzone 10% center and clamping, full-scale endpoints, monotonicity,
    zero deadzone linear scaling
  - trigger 10-bit→8-bit conversion and configurable digital threshold
  - stick/trigger swaps, Guide propagation
- **PS3 protocol** (`test_ps3_protocol`):
  - descriptor structure, IDs `0x01`, `0x02`, `0xEE`, `0xEF`, `0xF2`, `0xF4`,
    `0xF5`, `0xF7`, `0xF8`
  - 49-byte input report neutral and all-pressed values, D-pad/face/shoulder
    pressure bytes, status/battery/connection bytes, fixed motion bytes
  - feature GET payloads `0x01`, `0xF2` (local MAC), `0xEF` A0/B0, `0xF7`,
    `0xF8`, `0xF5`; unknown ID returns 0
  - feature SET handling `0xF4` enable, `0xEF` selector `A0/B0`, `0xF5` host MAC
    variants `01 <mac>` and `01 00 <mac>`
- **BT state machine** (`test_state_machine`):
  - disconnect → scan → connect → ready transitions
  - disconnect/retry scheduling, connect timeout, F4 enable, forget/error
    handling

These tests do not exercise Bluedroid, the radio, a real Xbox controller or a
real PS3.

## 3. Tested on ESP32 hardware (boot + serial console)

**Status: VERIFIED for boot, Bluetooth stack startup, serial console and NVS**

Flashing:

- `sudo env HOME="$HOME" PATH="$PATH" IDF_PATH="$IDF_PATH"
  IDF_PYTHON_ENV_PATH="$IDF_PYTHON_ENV_PATH" idf.py -p /dev/ttyUSB0 flash`
  succeeded; esptool wrote 753,456 bytes to `0x10000` (and the standard
  bootloader/partition table) and reported `Hash of data verified`.
- The plain `idf.py -p /dev/ttyUSB0 flash monitor` form requires `dialout`
  permission on this machine (user was not in `dialout`); the exact working
  sudo form is documented in [BUILD.md](../BUILD.md).

Clean boot serial log (captured at 115200 8N1) confirms:

```
I (...) main: Xbox One S -> PS3 Bluetooth bridge starting
I (...) main: Loaded config: deadzone=10% threshold=24 swap_sticks=0 swap_triggers=0
I (...) BTDM_INIT: Bluetooth MAC: c0:cd:d6:8d:8f:4e
I (...) bt_glue: DIP SDP record (VID 0x054C PID 0x0268) create: ESP_OK
I (...) bt_glue: SDP record created status=0
I (...) bt_glue: Bluetooth Classic/Bluedroid initialised
I (...) ps3_bt: HID device stack started status=0
I (...) ps3_bt: PS3 HID device started, local MAC c0:cd:d6:8d:8f:4e
I (...) xbox_bt: Xbox HID host started
I (...) main: Bridge ready: Xbox HID host + PS3 HID device initialised
```

No `SDP_AddAttribute fail`, `HID_DevAddRecord: failed`,
`Setting hid parameters failed`, or other Bluetooth errors at boot.

Serial diagnostic console verified on hardware:

- Prompt `xbox-ps3>` appears once; CRLF is treated as a single line terminator.
- Commands exercised: `help`, `status`, `diag off`, `config`, `deadzone 15`,
  `swap_sticks on`, `threshold 40`, `save` (`save: ESP_OK`), `ps3 info`,
  `reset_config`, `xbox scan`. Responses matched expected status/config output.
- NVS persisted config across reboot (`Loaded config: ...` at boot).
- Xbox inquiry scan started cleanly (`xbox_bt: Scanning for Xbox
  controllers (10 s)...`, `bt_glue: Inquiry started`).

Not verified in this stage: actual Xbox inquiry result/pairing/HID report
flow, PS3 discoverability/registration/F4/PS3 input acceptance, real-time
`[XBOX RX]`/`[PS3 TX]` logs (no controller/console connected; those code paths
only ran in host tests / compile).

## 4. Tested with a real Xbox One S controller

**Status: NOT VERIFIED**

- No physical Xbox controller was available during development.
- The parser matches the Bluetooth report layouts used by SDL's
  `SDL_hidapi_xboxone.c` (legacy 15-byte payload and newer 16+ byte payload),
  and both layouts pass host tests.
- Still to verify on hardware: discovery/pairing, HID open, report delivery
  through ESP-IDF `esp_hidh`, real axis/trigger ranges and center values,
  every button/diagonal, Guide report ID 2, battery report ID 4, watchdog
  reconnect, controller power cycle.
- Known risk: ESP-IDF `esp_hidh` rejects incoming reports shorter than the
  remote descriptor's `value_len` (`value_len <= len - 1`). Some model 1708
  firmware sends a 15-byte payload against a 16-byte declared descriptor
  (xpadneo issue #624). The parser accepts both lengths, but a stack-level
  rejection is unpatched; see
  [TROUBLESHOOTING.md](TROUBLESHOOTING.md#controller-foundsaved-but-connectedyes-and-reports0-or-hid-closes).

## 5. Tested with a real PS3

**Status: NOT VERIFIED**

- No PS3 was available during development.
- Implemented and host-tested: PS3 HID report descriptor, DS3 identity
  (`Wireless Controller`, VID `0x054C`, PID `0x0268`, COD gamepad), SDP DIP
  record, HIDD startup, feature GET/SET handlers, F4 enable, 25 Hz 49-byte
  input reports, PS3 MAC capture/NVS, outbound reconnect paging.
- Feature payloads (`0x01`, `0xF2`, `0xEF`, `0xF4`, `0xF5`, `0xF7`, `0xF8`)
  were cross-checked against RosettaPad's DS3 emulation reference and the
  input report byte layout against DS3 captures described there.
- On ESP32 hardware, only HIDD startup and SDP record creation were verified at
  boot; no connection from a PS3 or feature traffic occurred.
- Still to verify on hardware:
  - PS3 XMB discoverability of `Wireless Controller` and Bluetooth-only
    registration (including `0000` PIN/SSP prompt behavior)
  - PS3 sending feature GET/SET `0x01/0xF2/0xEF/0xF7/0xF8/0xF5/0xF4`
  - `enabled=yes` after F4, continuous `PS3 TX` input reports
  - PS3 accepting the bridge as a controller and assigning **P2** while the
    DualSense stays **P1** via the untouched existing plugin
  - all buttons/axes/triggers in XMB and in games, simultaneous P1+P2 play
  - reconnect after PS3 power cycles, ESP32 reboot, out-of-range recovery and
    standby/wake
- Risk: some PS3 firmware may require a USB controller registration handshake
  that this original-ESP32 firmware cannot provide (no native USB device
  controller). That case remains unsupported/unverified.

## 6. Existing DualSense plugin / repository files

**Status: UNCHANGED (verified by git status)**

- `git status --short` at the repository root shows only:
  `?? Xbox-PS3-ESP32/`
- No existing file (`src/ds45pad_vsh.sprx`, payloads, docs, tools, tests) was
  modified, patched, replaced or deleted.
- The existing DualSense P1 behavior was not re-tested in this work; it is
  assumed to remain as previously verified in this repository. The bridge
  does not load any PS3 plugin and does not interact with DualSense pairing.

## Requirement-to-status summary

| Requirement | Built | Host tests | ESP32 boot | Real Xbox | Real PS3 |
| --- | --- | --- | --- | --- | --- |
| ESP-IDF project layout/modules | Yes | — | Yes | — | — |
| Xbox pairing/reconnect/scanner | Yes | state machine logic | Inquiry start only | **Pending** | — |
| Xbox HID report parsing (both BT layouts) | Yes | Yes (347 checks total) | Compiled/flashed | **Pending** | — |
| D-pad/buttons/sticks/triggers mapping | Yes | Yes | Config commands only | **Pending** | — |
| PS3 HID device + SDP/identity | Yes | Protocol payloads yes | Boot/SDP create yes | — | **Pending** |
| PS3 feature reports + F4 enable | Yes | Payload/SET handlers yes | Compiled/flashed | — | **Pending** |
| PS3 input report formatting + 25 Hz TX | Yes | Format yes | Compiled/flashed | — | **Pending** |
| PS3 reconnect after power cycle | Yes | State machine logic | Compiled/flashed | — | **Pending** |
| Serial diagnostics console | Yes | — | Yes (commands/status) | **Pending live logs** | **Pending live logs** |
| Docs: pairing/mapping/troubleshooting/checklist/verification | Yes | — | — | — | — |
| Existing repo/plugin unchanged | Yes (git status) | — | — | — | — |

## Evidence notes

- Serial boot/console logs were captured on the test machine under
  `/tmp/opencode/serial_boot.log` and `/tmp/opencode/serial_run2.log`
  (temporary files, not part of the repository).
- Build logs were captured under `/tmp/opencode/build5.log` and
  `/tmp/opencode/idf_flash.log` (temporary).
- Update this document with real Xbox/PS3 results, logs, firmware versions and
  PS3 model after completing
  [HARDWARE_TEST_CHECKLIST.md](HARDWARE_TEST_CHECKLIST.md).


### PS3 pairing with Xbox still connected: BLE timing trial

The next live status showed Xbox connected (2,085 valid reports, no disconnects),
but PS3 had no HID OPEN and remained PAIRING. Automatic Xbox BLE closure remains
disabled. The firmware now requests a standard 30 ms BLE connection interval
(24 units), zero peripheral latency and 6 s supervision timeout after successful
Xbox authentication. GAP update results log the actual accepted interval and
status. This is a coexistence experiment, not evidence that PS3 pairing or input
works. It may add Xbox input latency; the controller can reject the request.

Validation: firmware built successfully, 379 host checks passed, and the HID
recovery/idle/PS3 setup sanitizer regressions passed. Hardware results pending.

Timing trial flashed at 115200 baud with all image hashes verified. Fresh
status after reboot reports PS3 DISCOVERABLE and Xbox reconnecting. Capture:
`/tmp/esp32-ble-timing-live.log`. Pairing and timing acceptance remain pending.


### Input confirmed; verbose UART logging adds latency

User confirmed PS3 connects and Xbox input works with the 30 ms timing trial,
but initially reported roughly one second of delay. Issued `diag off` live
without resetting either link; user reported "Much faster now". This establishes
that gameplay input works in the current setup, although F4/player-slot assignment
is still not established by that observation. No numerical latency measurement.

Changed startup report logging default to off so the improvement survives reboot.
Kept the working BLE timing and PS3 report period unchanged. Rejected Classic
sniff-mode requests remain visible in system logs; no power-policy modification
was made because the live logging test already improved responsiveness.
379 host checks and the HID recovery/idle/PS3 setup regressions passed.

Quiet-default firmware flashed successfully at 115200 baud, all image hashes
verified. Post-flash monitor: `/tmp/esp32-quiet-live.log`. The live speed
improvement was user-confirmed before this restart; no measured latency claim.


### Generic PS3 button order and D-pad correction

User observed L3 triggering Cross and R3 triggering Circle, with other wrong
buttons. The active PS3 path had not issued F4 and was receiving native Sony
button bits through its generic HID interpretation. Added a generic report
builder selected only before F4: face buttons, shoulders, triggers, View/Menu,
stick clicks and Guide use generic numbering. Native reports retain Sony order.
Added a four-bit, null-capable D-pad hat in the previously reserved byte 5;
report size and axis offsets are unchanged. Embedded Xbox report-1 Guide bits
are no longer discarded by controller mapping. Verbose diagnostics remain off.

Validation: 625 host checks passed, plus sanitizer-backed HID lifecycle and
PS3 mode-selection checks. New tests feed individual Xbox BLE button payloads
through the real parser, mapper and generic report builder, cover diagonals and
simultaneous L3/R3/A, and decode descriptor items to verify hat/axis offsets and
384 input payload bits. Firmware build passed. Device reappeared at ttyUSB1;
user restored ACL access. Flash and on-console confirmation pending.

Mapping firmware flashed on ttyUSB1 successfully; image hashes verified.
Live capture: `/tmp/esp32-button-mapping-live.log`. On-console button test
pending. Descriptor caching may require re-registering Wireless Controller.


### Active Classic link latency trial

User reports about 200 ms remaining delay. Latest log still shows repeated sniff
requests rejected with status 0x1f on PS3 handle 0x81, despite diag=off and both
links connected. Added a project-local linker wrapper around `bta_dm_init_pm`:
normal initialization followed by the SDK's `bta_dm_disable_pm` on the same
Bluetooth stack thread. This removes automatic low-power scheduling and its
repeated refused commands. Kept the 30 ms Xbox BLE interval, 40 ms PS3 report
period, button mapping and quiet diagnostics unchanged to isolate this trial.
Hardware latency remains to be tested; the reported 200 ms is a user estimate.

Active-link trial built successfully and passed all 625 host checks and
HID lifecycle regressions. Disassembly confirms the actual SDK startup calls
the wrapper, which calls normal init followed by PM disable. Flash completed
with hashes verified; capture `/tmp/esp32-active-link-live.log`. Awaiting
connected PS3 traffic and user latency comparison.


### Faster submission cadence and measured local forwarding

User reports the active-link trial feels unchanged, about 200 ms delay across
both menu and games, while another controller works normally on the same display.
The captured log shows both links connected and no continuing sniff-request
flood. Thus removing the PM traffic did not resolve the reported latency.

Changed the PS3 send period from 40 ms to 10 ms (100 Hz). Each submission reads
the latest controller state, so the application does not replay a FIFO of old
inputs. Kept Xbox BLE timing at 30 ms to preserve working coexistence.
Added low-volume `Local forwarding` statistics to `status`: sample each newly
consumed valid Xbox report once, showing latest/average/maximum receive-to-SDK
submission age and maximum SDK-call duration. Input received before the PS3 link
opened is excluded. These counters do not measure GATT event delivery before
our callback, Bluetooth-controller queueing, PS3 processing or display latency.
No claim that 10 ms submissions give 10 ms end-to-end response.

625 host checks and sanitizer regressions pass, including actual timing function
checks for repeated-input deduplication, timer wrap and send-path integration.
Build/flash and live timing results pending.

Fast-forward firmware built and flashed successfully at 115200 baud; all
image hashes verified. Monitor `/tmp/esp32-fast-forward-live.log` captures
local timing counters. User reconnect/latency test requested; no confirmed
end-to-end improvement yet.


### Report-rate regression rollback and passive queue diagnostics

User reports the 10 ms rate feels worse. Restored the prior 40 ms (25 Hz) report
period. The 10 ms trial measured 500 newly consumed Xbox inputs, average local
age 11 ms, maximum 17 ms and maximum SDK submission-call duration 7 ms.
These measurements exclude transport queueing and cannot explain the full
user-estimated 200 ms delay. No end-to-end improvement was confirmed.

Retained local counters and added passive PS3 interrupt-channel L2CAP depth
and congestion-event counters. Calls L2CA_FlushChannel(cid, 0), the SDK query
operation: zero buffers requested for removal; no data is flushed. Observes
only queues managed by host L2CAP, excluding controller/baseband and remote
processing. Query runs on the stack thread inside the existing DataWrite
wrapper. Existing congestion callbacks continue to the real HID stack.

Firmware built successfully; all 625 host checks and sanitizer regressions
passed. Rollback flash and new live measurements pending.

40 ms rollback flashed successfully with image hashes verified. Monitor:
`/tmp/esp32-rate-rollback-live.log`. Requested a connected movement test to
collect passive queue measurements. Remaining latency is unresolved.


### Rollback movement results and connection-phase BLE interval trial

User completed movement testing at the restored 40 ms rate. Capture shows
584 distinct consumed inputs, mean local forwarding age 25 ms, maximum 49 ms,
maximum SDK-call duration 4 ms; sampled host L2CAP depth stayed zero and no
congestion callbacks fired. No evidence of a host L2CAP queue backlog; this does
not exclude controller/baseband or remote latency.

New trial keeps 30 ms Xbox BLE during PS3 registration, requests 7.5 ms only
after PS3 HIDD OPEN, and restores 30 ms after HIDD disconnect. Xbox authenticating
while PS3 is already connected also requests 7.5 ms. Standard connection updates
retain peripheral latency zero and supervision timeout 6 s. Added live console
`xbox interval 6|12|24` (units 1.25 ms) to compare 7.5, 15 and 30 ms without reflashing;
changes are temporary, rejected/failed requests are logged and propagated.
Accepted actual timing still requires GAP completion evidence. Report rate stays
40 ms and verbose diagnostics remain off.

Build passed; 625 host checks and sanitizer regressions pass, including the actual
interval helper's validation, disconnected/no-target guards, API arguments and
immediate API failure propagation. Flash and new hardware results pending.

Phase timing trial flashed successfully; image hashes verified. Monitor:
`/tmp/esp32-phase-timing-live.log`. Awaiting PS3 reconnect, GAP timing acceptance
and user responsiveness comparison.


### Reject automatic 7.5 ms interval: input regression

User reports controller does nothing after the phase-based 7.5 ms trial. Logs
show Xbox reports still arriving, one Xbox reconnect, PS3 host queue depth up
to 2 and congestion events, unlike the zero-queue 30 ms test. Issued live
`xbox interval 24`; GAP confirmed success at interval 24 (30 ms), latency zero,
timeout 600. Removed automatic 7.5 ms selection at HIDD OPEN and authentication.
All Xbox authentications again request 30 ms; HIDD disconnect retains the same
safe 30 ms request. Application report period stays 40 ms. Queue state is cleared
by normal firmware restart, with all bonds and mappings retained.

The 7.5 ms experiment did not solve latency and regressed usability. Do not
reenable it automatically. Live diagnostic interval command remains explicit
only; 6-unit timing is not a validated working configuration. Remaining original
latency is unresolved. Build/rollback flash and post-restart input pending.

Safe-timing rollback flashed successfully with image hashes verified. Monitor:
`/tmp/esp32-safe-timing-live.log`. All 625 checks and sanitizer regressions
passed. Awaiting live reconnection and user input confirmation.
