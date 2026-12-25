# Xbox One S → PS3 Bluetooth bridge (ESP32)

ESP-IDF firmware for an **original ESP32** that bridges a wireless **Xbox One S
controller (model 1708, Classic or BLE HID)** to a **PlayStation 3** as an
independent emulated **DualShock 3 / SIXAXIS** controller.

The existing DualSense-on-PS3 project (`ds45pad_vsh.sprx` and its payloads) is
left completely unchanged. The intended setup is:

1. PS3 boots, the existing DualSense plugin connects the DualSense as **P1**.
2. The ESP32 boots and connects to the Xbox One S as a Bluetooth HID host.
3. The ESP32 connects to the PS3 as a Bluetooth HID device named
   **`Wireless Controller`** (VID `0x054C`, PID `0x0268`, Bluetooth gamepad
   Class of Device), so the PS3 can assign it as **P2**.
4. Xbox input reports are parsed and mapped immediately. Changed state wakes
   PS3 output immediately when the previous controller ACL traffic completes; identical
   idle state uses a 100 ms heartbeat. Startup and fixed-rate diagnostic modes
   retain the configured interval (8 ms by default).

The firmware also provides an optional **OLED status interface** (SSD1306 or
SH1106 128×64 I2C), a **buzzer notification system**, and a **centralized
event/status architecture** that keeps Bluetooth callbacks non-blocking.
Both peripherals are optional and failure-isolated; see
[docs/WIRING.md](docs/WIRING.md) for wiring, current limits, sounds, screens,
and Kconfig options.

No extra PS3 plugin is required for the Xbox bridge, and no files from the
existing repository need to be modified, patched or replaced.

## Latency diagnostics

See [docs/LATENCY.md](docs/LATENCY.md) for rolling microsecond measurements,
`ps3 interval 40|10|8`, bounded latest-state output, hardware evidence and
remaining end-to-end verification. Firmware 1.1 defaults to quiet logging,
change-driven output and application tasks on core 1. See the latest source
optimization section in that report for controls and measured status.

## Current verification status (short version)

| Level | Status |
| --- | --- |
| Compiles with ESP-IDF v5.5.7 (`idf.py build`) | **Verified**, no warnings/errors (default and no-OLED/no-buzzer/active+SH1106 variants) |
| Host unit tests (protocol/mapping/state machine/events/status/screens) | **Verified**: 357 checks, 0 failures |
| Flashed and booted on real ESP32 (ESP32-D0WD-V3, CP2102) | **Verified**: clean boot; OLED detected at `0x3C`, buzzer initialized on GPIO18, HID host/device, L2CAP router and serial console operational |
| OLED display on hardware | **Partially verified**: boot/ready and live text seen (`DISCOVERING`, `RX 0 ERR 0`); not every screen or notification photographed |
| Buzzer on hardware | **Not yet audibly verified**: task initializes (`buzzer=ok(passive)`), physical tone output not confirmed |
| Tested with a real Xbox One S controller | **Partial / pending**: controller placed in pairing mode, but Classic inquiry saw only nearby TV devices and no Xbox controller; HID open/input not yet verified |
| Tested with a real PS3 | **Partial / pending**: PS3 registration reached "Register completed"; fixed HID L2CAP conflict lets the PS3 HID link connect (`connected=yes`), but F4 enable/DS3 input/P2/gameplay still need hardware confirmation |

See [docs/VERIFICATION.md](docs/VERIFICATION.md) for exact evidence and the
full verified/unverified breakdown, and
[docs/HARDWARE_TEST_CHECKLIST.md](docs/HARDWARE_TEST_CHECKLIST.md) for the
remaining on-hardware test procedure.

## Target hardware

- **ESP32-D0WD-V3 rev 3.1** (240 MHz dual-core, Bluetooth Classic + BLE,
  4 MB flash, CP2102 USB-UART).
- Dual-mode Bluedroid: Classic for PS3, Classic or BLE for Xbox input.
- No USB device/host APIs are used; the ESP32's CP2102 is only the serial
  console/flashing port.
- Xbox transport depends on controller firmware: 3.x/4.x uses Classic;
  5.15+ uses BLE. Discovery alternates BLE and Classic scan windows.

## Project layout

```
xbox2ps3/
├── CMakeLists.txt            Top-level project, HID_DEV_MTU_SIZE=128
├── sdkconfig.defaults        ESP32 target, dual-mode Bluedroid, SDP 512, OLED/buzzer defaults
├── main/
│   ├── Kconfig.projbuild     OLED/buzzer/screen Kconfig menu
│   ├── main.c                Startup and task wiring
│   ├── config.h              Pin-independent constants, identity, timings
│   ├── xbox_hid_parse.c/.h   Pure Xbox BT HID report parser (incl. Share byte 16)
│   ├── controller_mapping.c/.h  Deadzone, trigger scaling, swaps
│   ├── controller_state.c/.h Mutex-protected shared state/statistics
│   ├── ps3_protocol.c/.h     Pure PS3 report descriptor/input/feature reports
│   ├── ps3_bt.c/.h           PS3 HID device role, F4/enable, 25 Hz sender
│   ├── xbox_bt.c/.h          Xbox inquiry/pairing/HID host role
│   ├── hid_l2cap_router.c    Dual-role HID L2CAP PSM/outgoing callback router
│   ├── bt_state_machine.c/.h Pure link-state machine
│   ├── bt_glue.c/.h          Bluedroid init, GAP pairing, SDP DIP record
│   ├── nvs_config.c/.h       NVS config and saved controller addresses
│   ├── adapter_events.c/.h   Central named events, bounded priority queues, dedup
│   ├── status/adapter_status.c/.h  Shared thread-safe runtime status snapshot
│   ├── display/display_gfx.c/.h    Monochrome graphics/font/canvas
│   ├── display/display_screens.c/.h  Screen renderers and notification specs
│   ├── display/display.c/.h  SSD1306/SH1106 I2C driver + display task
│   ├── buzzer/buzzer.c/.h    Active GPIO / passive LEDC buzzer task and sounds
│   └── diagnostics.c/.h      UART serial diagnostic console/logging
├── tests/
│   ├── test_main.c           Host tests
│   └── run_host_tests.sh     gcc host test runner
├── docs/
│   ├── WIRING.md             OLED/buzzer wiring, current limits, screens, sounds, Kconfig
│   ├── PAIRING.md            Xbox and PS3 pairing/reconnect instructions
│   ├── MAPPING.md            Button/axis mapping and configuration
│   ├── TROUBLESHOOTING.md    Common failures and serial diagnostics
│   ├── HARDWARE_TEST_CHECKLIST.md  On-hardware test plan
│   └── VERIFICATION.md       Verified vs unverified evidence
├── BUILD.md                  Build, flash, monitor and test commands
└── README.md
```

## Build and flash (summary)

Tested with **ESP-IDF v5.5.7** on Linux:

```sh
source ~/esp-idf/export.sh
cd xbox2ps3
idf.py build
idf.py -p /dev/ttyUSB0 flash monitor
```

- Exit the monitor with **Ctrl+]**.
- If `/dev/ttyUSB0` is not accessible for your user, add yourself to the
  `dialout` group (`sudo usermod -aG dialout "$USER"`, then log out/in) or use
  the `sudo env ...` form documented in [BUILD.md](BUILD.md).
- `idf.py flash` writes only the standard single-app layout images:
  bootloader at `0x1000`, partition table at `0x8000`, application at
  `0x10000`. It does **not** erase the NVS/config partition (`0x9000`) and
  does not touch any PS3 files. Do not run `idf.py erase-flash` unless you
  intentionally want to wipe saved configuration and Bluetooth bonds.

Generated binaries:

- `build/xbox_ps3_bridge.bin`
- `build/bootloader/bootloader.bin`
- `build/partition_table/partition-table.bin`

Host tests (no ESP32 required):

```sh
./tests/run_host_tests.sh
# Host tests: 357 checks, 0 failures
# RESULT: PASSED
```

Peripheral configuration is under `idf.py menuconfig` →
**Xbox-PS3 Bridge Status Interface**. See [docs/WIRING.md](docs/WIRING.md)
for the complete wiring and Kconfig guide.

Full build/flash/test details: [BUILD.md](BUILD.md).

## Pairing (summary)

Full instructions, reconnect behavior and caveats are in
[docs/PAIRING.md](docs/PAIRING.md).

### Xbox One S

1. Power the ESP32 and open the serial console at 115200 baud.
2. On the controller, press the Xbox button to wake it, then hold the small
   **pairing button** on the controller's top edge until the Xbox logo flashes
   quickly.
3. The firmware alternates active BLE scans (8 seconds) and Classic inquiry
   (about 10 seconds). BLE checks advertisements and scan responses. It opens
   HID through the matching transport, then saves the MAC, transport, and BLE
   address type after HID opens for reconnection.
4. Manual controls: `xbox scan`, `xbox connect <MAC>`,
   `xbox disconnect`, `xbox forget`.

### PS3

1. Boot the PS3 with the DualSense plugin working normally and connect the
   DualSense first so it takes **P1**.
2. On the PS3 XMB go to **Settings → Accessory Settings → Manage Bluetooth
   Devices → Register New Device**.
3. Select **`Wireless Controller`** (the ESP32's Bluetooth address is shown by
   `ps3 info` in the serial console). If asked for a passkey/PIN, enter
   **`0000`**.
4. The serial log should show PS3 feature `GET`/`SET` requests, then
   `PS3 enabled (F4); starting input reports`.
5. Check that the PS3 assigns the bridge as **P2** while the DualSense remains
   **P1**. If player numbers are reversed, disconnect/reconnect so the
   DualSense is connected first.

The PS3 bridge identity is `Wireless Controller` with COD gamepad
(service `1`, major `5`, minor `2`), VID `0x054C`, PID `0x0268`, version
`0x0101`, HID report descriptor matching the DS3 layout, and feature reports
`0x01`, `0x02`, `0xEE`, `0xEF`, `0xF2`, `0xF4`, `0xF5`, `0xF7`, `0xF8`.

## Serial diagnostic console

Connect at **115200 8N1** (also available through `idf.py monitor`). Type
`help` for the full list. Useful commands:

| Command | Purpose |
| --- | --- |
| `status` | Xbox/PS3/BT connection state, counters, battery, mapped state |
| `diag on` / `diag off` | Enable/disable throttled per-report logging (`[XBOX RX]`, `[PS3 TX]`, feature reports) |
| `config` | Show mapping configuration |
| `threshold <0-255>` | Set analog→digital trigger threshold |
| `swap_triggers [on\|off]` | Swap LT/RT |
| `save` | Persist mapping to NVS |
| `reset_config` | Restore default mapping and save |
| `xbox scan` / `xbox connect <MAC>` / `xbox disconnect` / `xbox forget` | Xbox controls |
| `ps3 connect <MAC>` / `ps3 disconnect` / `ps3 forget` / `ps3 info` | PS3 controls; `ps3 info` shows local BT MAC |
| `screen [dashboard\|connections\|inputs\|system\|next]` | Select an OLED screen |
| `rot [on\|off]` | Read/toggle automatic screen rotation |
| `sound [on\|off]` | Read/toggle all buzzer notification sounds |
| `beep` | Test tone on the buzzer (if enabled and sound is on) |
| `reboot` | Restart ESP32 |

Notes:

- The boot log may contain a short burst of unreadable bytes before `rst:` at
  74880 baud; that is normal ROM/boot output. Firmware logs start at
  `main: Xbox One S -> PS3 Bluetooth bridge starting`.
- `diag` defaults to `off` to keep UART printing out of the input path.
  Use `diag on` briefly for report capture, then `diag off` before testing
  input latency. Verbose per-report prints are throttled to 10 Hz,
  while every report is still counted in `status`; connection errors,
  disconnects, F4 enable, and reconnect events are always logged.

## Xbox report layout support

`main/xbox_hid_parse.c` handles the two Bluetooth Classic report-1 layouts
documented by SDL's `SDL_hidapi_xboxone.c`:

- **Legacy 15-byte payload** (16-byte packet including report ID, e.g.
  firmware 3.1.1221): axes at `[0..7]`, triggers at `[8..11]`, hat at `[12]`,
  buttons at `[13]` (`A B X Y LB RB View Menu`) and `[14]` (`L3 R3`).
- **Newer 16+ byte payload** (17+ byte packet including report ID, firmware
  4.8/5.x): buttons at `[13]` (`A B - X Y - LB RB`), `[14]`
  (`- View Menu Guide L3 R3`) and `[15]` bit 0 (`View/Back`, or Share on
  Series X controllers).

Report ID `2` carries the Guide button and report ID `4` carries battery
status. The parser is unit-tested for both layouts, but live controller
firmware behavior is still on the hardware test checklist.

**Known stack-level caveat:** ESP-IDF's `esp_hidh` validates incoming report
lengths against the remote SDP report descriptor (`value_len <= len - 1`).
Some Xbox One S model 1708 firmware revisions advertise a 16-byte report
descriptor while sending only a 15-byte payload (documented in xpadneo issue
#624). If that happens, `esp_hidh` can drop report ID 1 before the parser sees
it. The parser itself accepts both payload sizes, but a stack-level rejection
is not patched by this project; see
[docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md).

## Mapping (summary)

| Xbox One S | PS3 |
| --- | --- |
| Left stick X/Y | Left stick |
| Right stick X/Y | Right stick |
| LT analog | L2 analog + L2 digital at threshold |
| RT analog | R2 analog + R2 digital at threshold |
| LB / RB | L1 / R1 |
| A / B / X / Y | Cross / Circle / Square / Triangle |
| D-pad | PS3 D-pad bits + pressure `0xFF` when pressed |
| View / Back | Select |
| Menu / Start | Start |
| Guide | PS button |
| L3 / R3 click | L3 / R3 |

Sticks pass through raw, with only 16-bit to 8-bit wire conversion. No bridge
deadzone, curve, smoothing, saturation adjustment, snapping, or stick swapping is applied.
Legacy saved stick settings are ignored. Trigger digital threshold defaults to **24/255**; trigger swapping defaults off.
The full table, conversion formulas and PS3 report byte layout are in
[docs/MAPPING.md](docs/MAPPING.md).

## OLED status interface and buzzer notifications

Hardware defaults: **SSD1306 128×64 I2C** at `0x3C` (fallback `0x3D`,
selectable SH1106) on **SDA GPIO21 / SCL GPIO22**; buzzer on **GPIO18**
(active GPIO or passive LEDC PWM). Wiring, current limits/transistor driver
notes and all Kconfig options are in [docs/WIRING.md](docs/WIRING.md).

Screens (automatic rotation default 5 s; notifications temporarily override
rotation):

- Startup splash → real init checklist (OLED / Bluetooth / Xbox host / PS3
  device) → `ADAPTER READY` or `INIT FAILED`.
- **Dashboard** — live Xbox/PS3 states and footer (`P2 READY` only after F4 +
  actual input reports; never at Bluetooth link-up alone).
- **Connections** — Xbox MAC, `RX <reports> ERR <bad reports>`, PS3 local and
  remote MACs. `RX 0 ERR 0` is a healthy counter, not an error code.
- **Xbox inputs** — live A/B/X/Y, LB/RB, View/Menu/Guide/Share, L3/R3, sticks,
  D-pad, LT/RT bars/values and battery; only shown while Xbox is connected.
- **System** — firmware/chip/CPU/heap/BT/uptime, OLED status/address, buzzer
  type or OFF, sound and rotation state.

Buzzer events: startup, Bluetooth ready, Xbox pairing started, Xbox
connected, Xbox/PS3 disconnected, PS3 connected, P2 ready, pairing failed and
critical/BT errors. A dedicated buzzer task consumes events; controller input
never triggers sounds, and all sounds can be disabled globally at runtime with
`sound off` (or at boot via Kconfig). OLED/buzzer failures are isolated from
Bluetooth and never restart or block the bridge; either or both can be
disabled in Kconfig.

Centralized `adapter_events` + `adapter_status` modules post named,
deduplicated events from Bluetooth callbacks non-blockingly; display and
buzzer consume independent bounded priority queues and read the shared status
snapshot.

## Reconnect and recovery behavior

- **PS3 setup with Xbox BLE:** automatic Xbox disconnect is disabled by
  default. The earlier experimental workaround could make the controller
  power off. For setup testing, connect PS3 first while Xbox is off, then
  turn Xbox on. The opt-in `BRIDGE_PS3_QUIESCE_XBOX_BLE` option remains only
  for controlled diagnosis; it deliberately closes Xbox BLE and can power
  off the controller.
- **Standard HID input before F4:** by default, reports continue at 25 Hz on
  an open HID link while awaiting Sony F4 once Xbox is connected. A short
  startup burst is followed by silence during Xbox reconnect. This permits testing generic HID
  input; it does not mark native DS3 initialization/P2 complete. The `sent`
  counter includes these actual transmissions. Configure
  `BRIDGE_PS3_HID_STREAM_BEFORE_F4` to restore the earlier three-report burst.

- **Xbox:** saves the paired MAC/transport in NVS and retries every 3 seconds.
  Input silence does not disconnect a controller: idle HID may send no
  reports. Bluetooth supervision/HID close events handle actual link loss. If
  the stored controller cannot be reached after 3 retries, periodic inquiry
  scans also run so a controller in pairing mode can be discovered.
- **PS3:** saves the last PS3 address in NVS and automatically pages it after
  link loss or reboot, just like the saved Xbox controller, with retry
  backoff. An F4-confirmed registration is tracked separately for setup timeout
  policy and status; it is not required for automatic reconnect. During initial
  registration, missing F4 after 5 seconds produces one warning and keeps the
  HID link open; it does not mark the adapter ready. For previously confirmed
  registrations, missing F4 still closes the link for recovery.
- **Boot:** both roles start independently; a failure in one role is logged
  without blocking the other. Bluetooth callbacks only set flags/notify tasks;
  HID open/close, scanning, retries and report transmission happen in
  dedicated FreeRTOS tasks.
- **Dual-role HID L2CAP coexistence:** Bluedroid stores one callback table per
  fixed HID PSM (`0x0011`/`0x0013`). `main/hid_l2cap_router.c` uses linker
  wraps on `hidd_conn_reg`, `hidh_conn_reg`, `L2CA_Register` and
  `L2CA_ConnectReq` to keep incoming PS3 HID connections on the HID device
  stack and route outgoing channels per target/role, avoiding the previous
  `ERR_SDP` / PS3 `8001000C` failure.

## Xbox battery reporting

The OLED dashboard and `status` show the controller's BLE battery percentage or
an explicitly estimated level from Xbox HID report 4. Unknown stays unknown;
battery data is cleared on disconnect. The input screen includes a battery icon.
Battery values are also forwarded in the DS3 report rather than hardcoded full.
PS3 XMB battery display depends on native DS3 handling; generic HID does not
necessarily expose it. See [battery details](docs/MAPPING.md#ble-battery-service-and-reporting).

## Gameplay build

The default build uses 240 MHz and compiler performance optimization, with the
periodic debug trace disabled. The bridge requests a 5 ms Classic poll interval
once after each PS3 HID connection; `latency` reports the asynchronous result and
controller queue busy time. Peer acceptance and actual gameplay timing still
need hardware verification. Raw joystick axes remain unchanged apart from the
required wire-width conversion.

## Important limitations

- Real Xbox controller discovery/pairing/input is still **pending**: a
  controller was placed in pairing mode, but Classic inquiry on the test
  bench saw only nearby TV devices. Follow
  [docs/HARDWARE_TEST_CHECKLIST.md](docs/HARDWARE_TEST_CHECKLIST.md) and
  capture inquiry logs while the controller flashes quickly.
- Real PS3 behavior is only partially verified: the fixed firmware reaches a
  PS3 HIDD connection (`connected=yes`, `ps3=DS3 INIT`), but F4 enable,
  continuous input reports, P2 assignment and gameplay still need hardware
  confirmation. See [docs/VERIFICATION.md](docs/VERIFICATION.md).
- The PS3 is picky about controller identity and pairing. This firmware has no
  USB gadget mode on the ESP32, so PS3 registration is designed to happen
  through the PS3 XMB Bluetooth device menu.
- The existing DualSense plugin and all existing repository files are
  unmodified; this firmware does not replace, patch or require any change to
  `ds45pad_vsh.sprx`.
