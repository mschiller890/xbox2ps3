# xbox2ps3

This is ESP-IDF firmware for an original ESP32. It connects a wireless Xbox One S controller (model 1708, Classic or BLE HID) to a PlayStation 3 and presents itself as an emulated DualShock 3 / SIXAXIS controller.

The bridge works alongside a normal PS3 setup and doesn't change anything on the console itself. The intended setup looks like this:

1. The PS3 boots, and a DualSense connected first takes **P1**.
2. The ESP32 boots and connects to the Xbox One S as a Bluetooth HID host.
3. The ESP32 connects to the PS3 as a Bluetooth HID device named **`ESP32 Controller`** (VID `0x054C`, PID `0x0268`, Bluetooth gamepad Class of Device), and the PS3 assigns it the next free player slot (`P1`–`P7`), usually **P2** when a DualSense already holds **P1**. The OLED and `status` decode the actual assigned port from the console's DS3 LED output report.
4. Xbox input reports are parsed and mapped as they arrive. When the state changes, the PS3 output is sent as soon as the previous controller traffic finishes. When the state is idle and unchanged, it is sent on a 100 ms heartbeat. Startup and the fixed-rate diagnostic modes use the configured interval instead (8 ms by default).

Basic bridge input does not require replacing the VSH plugin. PS-button, battery and rumble integration on the tested 4.93 CEX setup uses the matching native kernel payload from [DualSense-PS3](https://github.com/mschiller890/DualSense-PS3/blob/main/docs/ESP32_PS_BUTTON.md). The existing `ds45pad_vsh.sprx` loader remains unchanged.

The firmware includes an optional OLED status display (SSD1306 or SH1106, 128×64, I2C). It is failure-isolated. See [docs/WIRING.md](docs/WIRING.md) for wiring, screens, and Kconfig options.

## Contents

- [Verification status](#verification-status)
- [Hardware](#hardware)
- [Project layout](#project-layout)
- [Build and flash](#build-and-flash)
- [Pairing](#pairing)
- [Serial console](#serial-console)
- [Xbox report support](#xbox-report-support)
- [Button mapping](#button-mapping)
- [OLED display](#oled-display)
- [Reconnect and recovery](#reconnect-and-recovery)
- [Battery reporting](#xbox-battery-reporting)
- [Gameplay build](#gameplay-build)
- [Known limitations](#known-limitations)
- [Xbox rumble](#xbox-rumble)

## Verification status

| Level | Status |
| --- | --- |
| Builds with ESP-IDF v5.5.7 (`idf.py build`) | **Verified.** No warnings or errors in the default build or the no-OLED and SH1106 variants. |
| Host unit tests (protocol, mapping, state machine, events, status, port decoding, OLED screens) | **Verified.** 329,508 main checks, 0 failures, plus rumble, OLED UI and sanitizer-backed regression suites. |
| Boot on real hardware (ESP32-D0WD-V3, CP2102) | **Verified.** Clean boot. OLED found at `0x3C`, HID host and device, L2CAP router, and serial console all running. |
| OLED on hardware | **Earlier build verified only.** Boot screen and live text (`DISCOVERING`, `RX 0 ERR 0`) were confirmed on an earlier revision; the redesigned screens and dynamic `P# READY` footer are host-rendered/tested but not yet flashed or checked on the panel. |
| Real Xbox One S controller | **Verified on the tested BLE controller.** HID input, battery reporting and physical vibration/stop have been observed. Classic-controller firmware remains separate coverage. |
| Real PS3 | **Verified.** Registration reached "Register completed," and the HID link connects (`connected=yes`) after the L2CAP conflict fix. F4 enable, DS3 input, player-slot assignment (`port=`/`P# READY`), and gameplay still need hardware confirmation. |

For the full evidence, see [docs/VERIFICATION.md](docs/VERIFICATION.md). For the remaining on-hardware test steps, see [docs/HARDWARE_TEST_CHECKLIST.md](docs/HARDWARE_TEST_CHECKLIST.md).

## Hardware

- **ESP32-D0WD-V3 rev 3.1**: dual-core 240 MHz, Bluetooth Classic and BLE, 4 MB flash, CP2102 USB-UART.
- Dual-mode Bluedroid. Classic is used for the PS3. Xbox input can use Classic or BLE.
- Xbox transport depends on controller firmware. Versions 3.x and 4.x use Classic. Version 5.15 and later use BLE. Discovery alternates between BLE and Classic scan windows.
- The USB port is only used for serial console and flashing. The firmware does not use USB device or host APIs.

## Project layout

```
xbox2ps3/
├── CMakeLists.txt              Top-level project (HID_DEV_MTU_SIZE=128)
├── sdkconfig.defaults          ESP32 target, dual-mode Bluedroid, SDP 512, OLED defaults
├── main/
│   ├── main.c                  Startup and task wiring
│   ├── CMakeLists.txt          Firmware source list and include directories
│   ├── Kconfig.projbuild       OLED and screen options
│   ├── bt/                     Bluetooth subsystem
│   │   ├── core/               Bluedroid init, GAP pairing, SDP, L2CAP router,
│   │   │                       pure link state machine
│   │   ├── xbox/               Xbox HID host, BLE timing, discovery, rumble state
│   │   └── ps3/                PS3 HID device, protocol, player port, TX pacing,
│   │                           setup policy
│   ├── input/                  Xbox HID parser, mapping, shared controller
│   │                           state/types, input mailbox
│   ├── diag/                   Serial console and latency recorder/trace
│   ├── system/                 Config, shared millisecond helper, NVS, events
│   ├── status/                 Thread-safe runtime status snapshot
│   └── display/                OLED graphics, screens, SSD1306/SH1106 I2C driver
├── tests/
│   ├── test_main.c             Protocol/mapping host tests
│   ├── test_oled_ui.c          Port decoding, status, OLED screen and layout tests
│   ├── stubs/                  Host SDK/FreeRTOS stand-ins for UI tests
│   └── run_host_tests.sh       gcc host test runner
├── docs/
│   ├── WIRING.md               OLED wiring, screens, and Kconfig
│   ├── PAIRING.md              Xbox and PS3 pairing and reconnect steps
│   ├── MAPPING.md              Button and axis mapping, configuration
│   ├── TROUBLESHOOTING.md      Common problems and serial diagnostics
│   ├── HARDWARE_TEST_CHECKLIST.md  On-hardware test plan
│   ├── LATENCY.md              Timing measurements and optimization notes
│   └── VERIFICATION.md         Verified and unverified evidence
├── BUILD.md                    Build, flash, monitor, and test commands
└── README.md
```

## Build and flash

Tested with **ESP-IDF v5.5.7** on Linux:

```sh
source ~/esp-idf/export.sh
cd xbox2ps3
idf.py build
idf.py -p /dev/ttyUSB0 flash monitor
```

- Exit the monitor with **Ctrl+]**.
- If `/dev/ttyUSB0` isn't accessible, add your user to the `dialout` group (`sudo usermod -aG dialout "$USER"`, then log out and back in), or use the `sudo env ...` form in [BUILD.md](BUILD.md).
- `idf.py flash` writes the standard single-app layout: bootloader at `0x1000`, partition table at `0x8000`, application at `0x10000`. It does **not** erase the NVS partition at `0x9000` and does not touch any PS3 files.
- Avoid `idf.py erase-flash` unless you want to wipe saved settings and Bluetooth bonds.

Build outputs:

- `build/xbox_ps3_bridge.bin`
- `build/bootloader/bootloader.bin`
- `build/partition_table/partition-table.bin`

Host tests run on your computer, with no ESP32 needed:

```sh
./tests/run_host_tests.sh
# Host tests: 329508 checks, 0 failures
# RESULT: PASSED
```

To change OLED settings, run `idf.py menuconfig` and open **Xbox-PS3 Bridge Status Interface**. See [docs/WIRING.md](docs/WIRING.md) for the full list. For complete build, flash, and test details, see [BUILD.md](BUILD.md).

## Pairing

Full instructions, reconnect behavior, and caveats are in [docs/PAIRING.md](docs/PAIRING.md).

### Xbox One S

1. Power the ESP32 and open the serial console at 115200 baud.
2. Press the Xbox button on the controller to wake it. Then hold the small pairing button on the top edge until the Xbox logo flashes quickly.
3. The firmware alternates between BLE scans (8 seconds) and Classic inquiry (about 10 seconds). When it finds the controller, it opens the HID connection over the matching transport and saves the MAC address, transport, and BLE address type for reconnecting later.
4. Manual commands: `xbox scan`, `xbox connect <MAC> [classic|ble [public|random]]`, `xbox disconnect`, `xbox forget`.

### PS3

1. Boot the PS3 and connect a DualSense first so it takes **P1**.
2. On the XMB, go to **Settings → Accessory Settings → Manage Bluetooth Devices → Register New Device**.
3. Select **`ESP32 Controller`**. The ESP32's Bluetooth address is shown by `ps3 info` in the serial console. If a passkey is requested, enter **`0000`**.
4. The serial log should show PS3 feature `GET` and `SET` requests, followed by `PS3 enabled (F4); starting input reports`.
5. Check that the bridge is listed on its assigned player slot (usually **P2** while the DualSense remains **P1**), and that the OLED footer / `status` shows that same port (`P# READY`, or `port=P#`). The port is decoded from the console's DS3 LED output report and may briefly show `PS3 READY` / `port=none` until that report arrives. If the numbers are reversed, disconnect both and reconnect the DualSense first.

The PS3 identity is `ESP32 Controller`, with Class of Device gamepad (service `1`, major `5`, minor `2`), VID `0x054C`, PID `0x0268`, version `0x0101`, and a DS3-compatible HID report descriptor. Supported feature reports are `0x01`, `0x02`, `0xEE`, `0xEF`, `0xF2`, `0xF4`, `0xF5`, `0xF7`, and `0xF8`.

Optionally, a separate PS3-side plugin can be installed. It is not required for the bridge to work.

## Serial console

Connect at **115200 8N1**, or use `idf.py monitor`. Type `help` for the full command list.

| Command | What it does |
| --- | --- |
| `status` | Shows Xbox, PS3 (including assigned `port=P#`), and Bluetooth state, counters, battery, and mapped input |
| `diag on` / `diag off` | Turns throttled per-report logging on or off (`[XBOX RX]`, `[PS3 TX]`, feature reports) |
| `config` | Shows the current mapping settings |
| `threshold <0-255>` | Sets the trigger level that counts as a digital press |
| `swap_triggers [on\|off]` | Swaps LT and RT |
| `save` | Saves mapping settings to NVS |
| `reset_config` | Restores default mapping and saves it |
| `xbox scan` / `xbox connect <MAC> [classic\|ble [public\|random]]` / `xbox disconnect` / `xbox forget` | Xbox controls. `xbox disconnect` pauses automatic reconnection until `xbox connect` or `xbox scan`. |
| `ps3 connect <MAC>` / `ps3 disconnect` / `ps3 forget` / `ps3 info` | PS3 controls. `ps3 info` shows the local Bluetooth MAC. |
| `screen [dashboard\|connections\|inputs\|system\|next]` | Selects an OLED screen |
| `rot [on\|off]` | Shows or toggles automatic screen rotation |
| `reboot` | Restarts the ESP32 |

A few notes on the logs:

- Use 115200 baud for the firmware console. Opening the CP2102 serial port can restart this board and drop its PS3 link; keep one serial connection open during a coordinated trace and confirm both controller links before testing.
- Diagnostic logging is off by default so UART output doesn't affect input timing. Turn it on with `diag on` only while capturing reports, then turn it off again before testing latency.
- Verbose report logs are limited to 10 per second. Every report is still counted in `status`. Connection errors, disconnects, F4 enable, and reconnects are always logged.

## Xbox report support

`main/input/xbox_hid_parse.c` handles both report-1 layouts documented in SDL's `SDL_hidapi_xboxone.c`.

- **Legacy 15-byte payload** (16 bytes including the report ID, for example firmware 3.1.1221): sticks at bytes 0–7, triggers at 8–11, D-pad at 12, face and shoulder buttons at 13, and stick clicks plus View/Menu at 14.
- **Newer 16-byte-plus payload** (17 bytes or more including the report ID, firmware 4.8 and 5.x): buttons at 13 and 14, with View/Back or Share in bit 0 of byte 15.

Report ID `2` carries the Guide button, and report ID `4` carries battery status. The parser has unit tests for both layouts, but behavior with real controller firmware is still on the hardware checklist.

**A known limitation in the Bluetooth stack:** ESP-IDF's `esp_hidh` checks incoming report lengths against the controller's SDP report descriptor. Some Xbox One S model 1708 firmware advertises a 16-byte descriptor but sends only a 15-byte payload (see xpadneo issue #624). When that happens, `esp_hidh` can drop report ID 1 before the parser sees it. The parser accepts both sizes, but this project does not patch the stack. See [docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md).

## OLED display

**Defaults:** SSD1306 128×64 I2C at `0x3C` (fallback `0x3D`, or SH1106 if selected), on **SDA GPIO21 / SCL GPIO22**. Wiring, current limits, and all Kconfig options are in [docs/WIRING.md](docs/WIRING.md).

**Screens.** The display rotates automatically every 8 seconds by default. Each status page has a 10 px inverted header with a `1/4`–`4/4` page indicator; layout guards wrap or scale long notification titles and keep counters/MACs inside the screen. Notifications briefly take over the screen.

- **Startup:** splash screen, then a checklist showing the OLED, Bluetooth, Xbox host, and PS3 device, ending with `ADAPTER READY` or `INIT FAILED`.
- **Dashboard:** live Xbox and PS3 state rows with badges, battery row (`BAT 87% USB`, `BAT EST 70% USB`, `BAT UNKNOWN`), `OUTPUT: DUALSHOCK 3`, and a full-width inverted status footer. The footer shows the actual assigned port, e.g. `P3 READY`, decoded from the PS3's DS3 LED output report (`0x01` byte 9); it shows the safe `PS3 READY` fallback until that report arrives. Either text appears only after F4 is confirmed and real input reports are flowing, not just when the Bluetooth link comes up.
- **Connections:** Xbox state and MAC, compact `RX <reports>  ERR <bad reports>` counters (`K`/`M` suffix for large values), PS3 state including `P# READY`, and local and remote PS3 MACs. `RX 0  ERR 0` is a healthy counter.
- **Xbox inputs:** `A B X Y LB RB` with battery icon, `VIEW MENU GUIDE SHARE` and `L3/R3` pills, sticks, D-pad, and `LT`/`RT` bars with numeric values. Only shown while the Xbox is connected.
- **System:** firmware + chip/revision, CPU + heap, Bluetooth + uptime, OLED status/address + rotation state/interval, and `I/O in/out` ms + `PROC` RX-to-submit latency. Drop counters stay in `latency`/`status`.

The port decoder accepts the seven DS3 player-LED mappings (`0x02`→P1, `0x04`→P2, `0x08`→P3, `0x10`→P4, `0x12`→P5, `0x14`→P6, `0x18`→P7), ignores control/off bits, and preserves the last valid port on unknown/zero masks. It resets on a new HID connection, PS3 disconnect, PS3 failure, or Bluetooth failure. `status` exposes `port=P#`/`port=none` and `Adapter: ... ps3=P# READY`.

Failures in the OLED don't affect Bluetooth. It never restarts or blocks the bridge, and can be disabled in Kconfig.

Internally, Bluetooth callbacks post named, deduplicated events through `adapter_events` without blocking. The display reads from its bounded priority queue and uses the shared `adapter_status` snapshot.

## Reconnect and recovery

- **Xbox BLE during PS3 setup:** automatic Xbox disconnect is off by default. An earlier workaround could cause the controller to power off. For setup, connect the PS3 first while the Xbox is off, then turn the Xbox on. The `BRIDGE_PS3_QUIESCE_XBOX_BLE` option exists only for controlled diagnosis. It closes the Xbox BLE link on purpose and can power off the controller.
- **Standard HID input before F4:** by default, the bridge sends reports at 25 Hz on an open HID link while it waits for Sony's F4 confirmation after Xbox connects. This lets you test generic HID input. It does **not** mean the DS3 setup or player-slot assignment is complete. The `sent` counter includes these reports. Set `BRIDGE_PS3_HID_STREAM_BEFORE_F4` to restore the earlier three-report burst.
- **Xbox:** the paired MAC and transport are saved in NVS, and the bridge retries every 3 seconds. Silence on the input does not count as a disconnect, since an idle controller may send no reports. Real link loss is detected by Bluetooth supervision or an HID close event. If the saved controller doesn't respond after 3 retries, periodic inquiry scans also run, so a controller in pairing mode can be found. `xbox disconnect` closes the link and pauses automatic reconnection until `xbox connect <MAC>`, `xbox scan`, or a reboot.
- **PS3:** the last PS3 address is saved in NVS. After a link loss or reboot, the bridge pages it automatically. Until the first successful PS3 link after boot, retries stay at 2 seconds so a console releasing a stale link after an abrupt reset is picked up promptly; after that, retries back off from 5 to 60 seconds. `ps3 disconnect` closes the link and pauses automatic paging until `ps3 connect <MAC>` or a reboot. F4 confirmation is tracked separately for setup timeouts and status, but it isn't required for automatic reconnect. During first-time registration, if F4 doesn't arrive within 5 seconds, the bridge logs one warning and keeps the link open. It does not mark the adapter ready. For registrations that were already confirmed, a missing F4 closes the link so the bridge can recover.
- **Boot:** the two roles start independently, so a failure in one doesn't stop the other. Bluetooth callbacks only set flags and notify tasks. Opening HID links, scanning, retries, and report sending all happen in dedicated FreeRTOS tasks.
- **Two HID roles on one stack:** Bluedroid keeps one callback table per fixed HID PSM (`0x0011` and `0x0013`). `main/bt/core/hid_l2cap_router.c` uses linker wraps on `hidd_conn_reg`, `hidh_conn_reg`, `L2CA_Register`, and `L2CA_ConnectReq`. Incoming PS3 connections stay on the HID device stack, and outgoing channels are routed by target and role. This fixed the earlier `ERR_SDP` and PS3 `8001000C` failure.

## Xbox battery reporting

The OLED dashboard and `status` show the controller's battery percentage from Xbox HID report 4, or an estimated level when the controller reports only a rough value. If the level is unknown, it stays unknown. Battery data is cleared on disconnect. The input screen shows a battery icon.

Battery values are forwarded in the DS3 report instead of always reporting full. However, the PS3 XMB battery display depends on native DS3 handling, and generic HID may not show it. See [docs/MAPPING.md](docs/MAPPING.md#ble-battery-service-and-reporting) for details.

## Gameplay build

The default build runs at 240 MHz with compiler performance optimization, and the periodic debug trace is off. After each PS3 HID connection, the bridge asks for a 5 ms Classic poll interval once. The `latency` command reports whether the request was accepted and how long the controller queue was busy. Whether the PS3 accepts it and how gameplay actually feels still need to be tested on hardware. Raw stick values are unchanged apart from the required width conversion.

For timing measurements and tuning notes, see [docs/LATENCY.md](docs/LATENCY.md).


## Xbox rumble

Standard PS3 small/large vibration can be forwarded to the Xbox controller.
This needs both the rumble ESP32 firmware and the matching corrected PS3
bridge payload; the older battery-only payload does not advertise actuators.
Use the [DualSense-PS3 bridge notes](https://github.com/mschiller890/DualSense-PS3/blob/main/docs/ESP32_PS_BUTTON.md)
for the corrected payload build and the withdrawn candidate warning.

`rumble test` queues a 300 ms local vibration, `rumble stop` stops it, and
`status` shows received/submitted/failure counters. Output is acknowledged,
coalesced and rate limited. On 2026-12-29, the user confirmed physical
vibration from a PS3 gamepad tester and that the motors stop. The live trace
showed PS3 motor requests, 50-byte bridge sends and zero Xbox write failures.
This covers that tester/setup, not every game or reconnect/standby sequence.
See [rumble details](docs/MAPPING.md#rumble-forwarding).
