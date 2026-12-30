# Controller mapping and configuration

## Default Xbox One S → PS3 mapping

| Xbox One S control | PS3 (emulated DualShock 3) | Notes |
| --- | --- | --- |
| Left stick X/Y | Left stick X/Y | 8-bit `0..255`, center `128` |
| Right stick X/Y | Right stick X/Y | 8-bit `0..255`, center `128` |
| LT (analog) | L2 pressure | 10-bit Xbox trigger → 8-bit PS3 pressure |
| RT (analog) | R2 pressure | 10-bit Xbox trigger → 8-bit PS3 pressure |
| LT past threshold | L2 digital button | threshold default `24/255` |
| RT past threshold | R2 digital button | threshold default `24/255` |
| LB | L1 | pressure byte is `0xFF` when pressed |
| RB | R1 | pressure byte is `0xFF` when pressed |
| A | Cross (✕) | |
| B | Circle (○) | |
| X | Square (□) | |
| Y | Triangle (△) | |
| D-pad up/down/left/right | D-pad | 8-way hat expanded to PS3 button bits; diagonal presses both |
| D-pad | D-pad pressure bytes | `0xFF` when that direction is pressed |
| View / Back | Select | bit `0x01` of PS3 button byte 2 |
| Menu / Start | Start | bit `0x08` of PS3 button byte 2 |
| Guide (Xbox button) | PS button | report ID `2` on Xbox BT, or Guide bit in newer report ID `1` |
| L3 (left stick click) | L3 | |
| R3 (right stick click) | R3 | |
| Share (Series controllers only) | not separately mapped | newer report byte 15 bit 0 is treated as View/Back for Xbox One S compatibility |

The Xbox One S model 1708 has no Share button. PS3 rumble/output reports
(`0x01` output) are accepted and logged but LEDs/rumble are not yet driven.

## Native and generic HID reports

Before a native DS3 F4 enable request, reports use the PS3 generic-HID button
order: Square, Cross, Circle, Triangle, L1, R1, L2, R2, Select, Start, L3, R3,
PS (bits 0 through 12). D-pad uses an advertised four-bit hat in report byte 5,
with 0–7 clockwise from up and 8 neutral. Axes remain in bytes 6–9, and report
length remains 49 bytes including ID. If F4 enables native DS3, the original
Sony button/pressure layout is used instead. Generic hosts may not support
native DS3 pressure, PS-button functions, rumble or player assignment.

This corrects the observed L3→Cross and R3→Circle mismatch caused by sending
Sony's native bit order to the generic HID path. The numbering is corroborated
by [ps3-usb-hid](https://github.com/jiggak/ps3-usb-hid/blob/master/src/twelve.c).
The descriptor now advertises the D-pad hat; if the console caches the old
one, remove the adapter's Bluetooth registration and register again.
Guide bits embedded in Xbox report 1 are preserved through controller mapping,
as are separate report-2 Guide updates. Verbose report logging remains off.

## Stick conversion

Stick axes pass through directly in their original order (LX, LY, RX, RY).
Xbox axes use 16-bit unsigned values; the PS3 HID report has 8-bit axes.
The only conversion is `output = raw >> 8`, retaining bits 15..8.
For example, `0 -> 0`, `32768 -> 128`, `33024 -> 129`, `65535 -> 255`.
The lower eight bits cannot be represented in the existing PS3 report format.

There is no bridge deadzone, response curve, smoothing, adjustable saturation,
digital snapping, or stick swapping. Legacy stick settings in NVS are ignored.
The former adjustment commands report that stick adjustments have been removed.
The PS3/game can still apply its own deadzone and response curve.

## Trigger conversion

Xbox Bluetooth triggers are 10-bit values (`0..1023`):

- Analog PS3 L2/R2 pressure: `round(raw_10bit * 255 / 1023)` (implemented as
  `(raw * 255 + 511) / 1023`), so `0 → 0`, `512 → 128`, `1023 → 255`.
- Digital L2/R2 button: set when the mapped 8-bit trigger value is
  `>= trigger_threshold`. Default threshold is **24** (about 9% travel),
  configurable `0..255`. A threshold of `0` makes L2/R2 always pressed.

Trigger digital bits are derived after `swap_triggers`, so swapping triggers
swaps both analog pressure and digital buttons.

## Xbox Bluetooth report layouts

`main/input/xbox_hid_parse.c` receives the payload **after** the report ID (ESP-IDF
`esp_hidh` strips the report ID and provides it separately).

### Report ID `1` — input state

Common layout (little-endian):

| Payload byte(s) | Meaning |
| --- | --- |
| `0..1` | Left stick X |
| `2..3` | Left stick Y |
| `4..5` | Right stick X |
| `6..7` | Right stick Y |
| `8..9` | LT, low 10 bits (`& 0x03FF`) |
| `10..11` | RT, low 10 bits (`& 0x03FF`) |
| `12` | D-pad hat: `0` neutral, `1` up, `2` up-right, `3` right, `4` down-right, `5` down, `6` down-left, `7` left, `8` up-left |

Button bytes depend on payload length:

- **Payload length 15** — legacy 16-byte packet including report ID (Xbox One
  S firmware such as 3.1.1221):
  - `13`: bit `0x01` A, `0x02` B, `0x04` X, `0x08` Y, `0x10` LB, `0x20` RB,
    `0x40` View, `0x80` Menu.
  - `14`: bit `0x01` L3, `0x02` R3.
- **Payload length 16 or more** — newer 17+ byte packet including report ID
  (firmware 4.8/5.x):
  - `13`: bit `0x01` A, `0x02` B, `0x08` X, `0x10` Y, `0x40` LB, `0x80` RB.
  - `14`: bit `0x04` View, `0x08` Menu, `0x10` Guide, `0x20` L3, `0x40` R3.
  - `15`: bit `0x01` View/Back (older 17-byte packet); treated as View for
    Xbox One S. Series X uses this bit for Share; it is still folded into
    View/Select in this firmware.

The parser tolerates a 14-byte payload (buttons parse, L3/R3 absent) and
returns `XBOX_PARSE_SHORT` below 14 bytes.

### Report ID `2` — Guide button

Payload byte `0` bit `0` is the Guide state (`0x01` pressed, `0x00`
released). It is tracked separately and merged into the report ID `1` button
state so Guide stays held across normal input reports.

### Report ID `4` — battery/status

Payload byte `0` follows the SDL battery layout:

- bits `1..0`: capacity code `0..3`, displayed as estimated 10/40/70/100%
- bits `3..2`: `0` means charging/on USB (`battery_charging`)

### BLE Battery Service and reporting

BLE Battery Level (`0x180F` / `0x2A19`) is read once during connection setup.
Notifications update it when supported; there is no battery polling in the input
path. Only one-byte values in `0..100` are accepted. Battery notification
subscription failures are optional and do not prevent HID input subscriptions.
Read-only battery services still supply the initial value.

The OLED dashboard shows `BAT 57%` for BLE data, `BAT EST 70%` for coarse HID
data, `BAT UNKNOWN` before any valid report, and appends ` USB` when charging
is known. The input-screen icon shows proportional fill, or a question mark
while unknown. `status` reports the value,
source and whether the USB/charging indication is known. A BLE percentage alone
does not establish charging state. Disconnect clears stale battery data.

Battery metadata updates publish the latest state without incrementing input
counts or fabricating an input-reception timestamp. Raw joystick conversion is
unchanged. Native DS3-format reports carry the mapped battery byte; the generic
HID path carries it in vendor data, so PS3 XMB battery display is not guaranteed
until the console uses native DS3 handling.

Coarse Xbox estimates follow [SDL's Xbox battery interpretation](https://github.com/libsdl-org/SDL/blob/main/src/joystick/hidapi/SDL_hidapi_xboxone.c).
DS3 charge codes follow the [Linux Sony HID driver](https://github.com/torvalds/linux/blob/master/drivers/hid/hid-sony.c).

## PS3 input report format (49 bytes on the wire)

The PS3 input report is built by `ps3_protocol_build_input_report()`:

| Byte | Meaning |
| --- | --- |
| `0` | Report ID `0x01` |
| `1` | `0x00` header |
| `2` | Select `0x01`, L3 `0x02`, R3 `0x04`, Start `0x08`, D-pad Up `0x10`, Right `0x20`, Down `0x40`, Left `0x80` |
| `3` | L2 `0x01`, R2 `0x02`, L1 `0x04`, R1 `0x08`, Triangle `0x10`, Circle `0x20`, Cross `0x40`, Square `0x80` |
| `4` | PS button `0x01` |
| `6..9` | Left X, Left Y, Right X, Right Y (`0..255`, center `128`) |
| `14..17` | D-pad pressure Up, Right, Down, Left (`0xFF`/`0x00`) |
| `18..19` | L2, R2 analog pressure |
| `20..21` | L1, R1 pressure (`0xFF`/`0x00`) |
| `22..25` | Triangle, Circle, Cross, Square pressure (`0xFF`/`0x00`) |
| `26..28` | `0x00` reserved |
| `29` | `0x03` unplugged (Bluetooth) |
| `30` | Xbox battery mapped to DS3 `0..5`, `0xEE` charging or `0xEF` charged; zero before valid data |
| `31` | `0x16` Bluetooth connection |
| `32..35` | `0x00` reserved |
| `36..40` | `0x33 0x04 0x77 0x01 0xDE` fixed bytes from real DS3 captures |
| `41..42` | Accel X (`0x02 0x35`) |
| `43..44` | Accel Y (`0x02 0x08`) |
| `45..46` | Accel Z (`0x01 0x94`) |
| `47..48` | Gyro Z (`0x00 0x02`) |

The firmware sends 3 reports immediately after the PS3 sends feature `0xF4`
(enable), then one report every **40 ms (25 Hz)**.

## PS3 feature reports

Declared in the HID report descriptor and handled by `ps3_bt.c` /
`ps3_protocol.c`:

| Report ID | Direction | Payload | Notes |
| --- | --- | --- | --- |
| `0x01` | GET | 63 bytes | Capabilities block |
| `0x02` | GET | 63 bytes | Pairing/calibration block |
| `0xEE` | GET | 63 bytes | Zero block (`0xEE` first byte) |
| `0xEF` | GET/SET | 63 bytes | Calibration A0/B0; SET byte 6 selects `0xA0` or `0xB0` |
| `0xF2` | GET | 17 bytes | `FF FF 00 <local BT MAC> 00 03 50 81 D8 01 8A 13` |
| `0xF4` | SET | — | Enable input reporting; starts TX |
| `0xF5` | GET/SET | 7 bytes | `01 <host MAC>`; SET accepts `01 <mac>` or `01 00 <mac>` |
| `0xF7` | GET | 11 bytes | Calibration block `00 02 EC 02 D4 01 05 FF 14 33 00` |
| `0xF8` | GET | 4 bytes | Status `01 00 00 00` |
| `0x01` output | OUTPUT | 48 bytes | Small/large rumble forwarded to Xbox; LEDs accepted |

## Configuration commands

Mapping settings are held in RAM immediately and persisted to NVS with
`save` (namespace `ps3bridge`, keys `thr`, `swt`).

```
config                     # show current mapping
threshold <0-255>          # analog trigger → L2/R2 digital threshold (default 24)
swap_triggers [on|off]     # swap LT/RT analog and digital
save                       # persist mapping to NVS
reset_config               # restore threshold 24 and no trigger swap; sticks always raw
```

Notes:

- `threshold` and `swap_triggers` take effect immediately; use `save` to persist.
- Stick settings are no longer loaded or saved; existing pairing keys remain intact.
- Saved Xbox and PS3 Bluetooth addresses are separate NVS keys (`xmac`,
  `pmac`) and are managed with `xbox forget` / `ps3 forget` / pairing.

### Battery hardware verification

After flashing, the connected Xbox reported `battery=71% source=BLE charging=unknown`
with three battery events, 319 input reports and zero malformed reports in the
snapshot. See `artifacts/xbox-battery-live.txt`. Firmware build, flash hashes,
portable protocol tests and sanitizer-backed BAS/state tests pass. PS3 HID was
disconnected, so PS3 XMB battery presentation is not hardware-verified.

## Rumble forwarding

The PS3 bridge payload advertises actuator support for the allowlisted ESP32.
It reads the kernel's existing motor request fields and sends standard DS3
output report 1 on HID interrupt. Generic input decoding and raw axes are kept.
The payload is an independent 4.93 CEX candidate; install/restart is required.

The ESP32 accepts both interrupt output and control SET_REPORT output. It maps
DS3 small-motor on/off to Xbox high-frequency intensity 0/100, and large-motor
0..255 to Xbox low-frequency 0..100. Trigger motors remain zero. DS3 duration
FF is indefinite until stop; other durations are in 10 ms units.

Xbox output report 3 uses acknowledged BLE writes. Only one write is pending;
new requests overwrite the desired state, and stop replaces older effects.
Writes are spaced at least 50 ms apart. Active effects use requested 500 ms
single pulses refreshed every 250 ms, so host failure does not program a
multi-minute vibration. A missing ACK blocks further writes after one second;
three failed writes block rumble until the next Xbox connection. PS3 disconnect
requests stop; Xbox reconnect discards old effects and sends an initial stop.
Rumble processing runs in the Xbox worker, outside input/PS3 callbacks.

Use `rumble test` for a 300 ms local test and `rumble stop` to stop. `status`
shows request, submission, failure, pending and blocked counters. These test
commands do not prove that games or the PS3-side capability path are working.
The protocol layout follows [SDL Xbox Bluetooth output](https://github.com/libsdl-org/SDL/blob/main/src/joystick/hidapi/SDL_hidapi_xboxone.c).


Runtime verification on 2026-12-29: the user confirmed both the local test and
vibration/stop from a PS3 gamepad tester. Live PS3 state showed motor requests
and 50-byte bridge sends; ESP32 status reported zero Xbox write failures.
The original PS3 rumble candidate omitted compiler helpers and caused a boot
hang; use the corrected `.sfpr` packaging from the
[matching PS3 project](https://github.com/mschiller890/DualSense-PS3/blob/main/docs/ESP32_PS_BUTTON.md).
Opening the CP2102 serial port can restart this board and drop its PS3 link.
Keep one connection open and confirm both links before interpreting a rumble
test. Broader gameplay, standby and reconnect coverage remains outstanding.
