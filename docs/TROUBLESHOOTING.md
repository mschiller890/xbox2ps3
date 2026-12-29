# Troubleshooting

Always start with the serial console at **115200 8N1**. Run `status` and
enable `diag on` only briefly when capturing reports, then use `diag off`
before checking gameplay latency. The boot log may show a short burst of unreadable bytes at a
different baud rate before `rst:`; that is normal ROM/boot output.

## Build issues

### `ESP-IDF` / `esp_hid` / `esp_driver_uart` not found

Load the ESP-IDF environment first:

```sh
source ~/esp-idf/export.sh
cd xbox2ps3
idf.py build
```

This project was verified with **ESP-IDF v5.5.7** and the ESP32 toolchain
`xtensa-esp32-elf-gcc 14.4.0`.

### Boot fails or logs `SDP_AddAttribute fail ... ID 518` / `HID_DevAddRecord: failed`

Symptom in the serial log shortly after `BTDM_INIT`:

```
E BT_SDP: SDP_AddAttribute fail, length exceed maximum: ID 518: attr_len:0
E BT_HIDD: HID_DevAddRecord: failed to complete SDP record
E bt_glue: Setting hid parameters failed (1), now deint!
```

Cause: the PS3 HID report descriptor is 189 bytes, so the HIDD SDP record does
not fit in Bluedroid's default 300-byte SDP attribute pad. This project sets
`CONFIG_BT_SDP_PAD_LEN=512` and `CONFIG_BT_SDP_ATTR_LEN=512` in
`sdkconfig.defaults`.

Fix:

```sh
grep -E 'CONFIG_BT_SDP_(PAD|ATTR)_LEN' sdkconfig
# both must be 512; if not (or if sdkconfig is from an older build):
rm -f sdkconfig
idf.py build
idf.py -p /dev/ttyUSB0 flash
```

A clean boot should show:

```
bt_glue: DIP SDP record (VID 0x054C PID 0x0268) create: ESP_OK
bt_glue: SDP record created status=0
ps3_bt: HID device stack started status=0
ps3_bt: PS3 HID device started, local MAC ...
xbox_bt: Xbox HID host started
```

### 65-byte feature reports fail (`Data size over ...` / MTU errors)

Make sure `HID_DEV_MTU_SIZE=128` in the top-level `CMakeLists.txt` is intact
and rebuild; it must be added before `project()`.

## Flashing / serial issues

### `/dev/ttyUSB0: Permission denied`

The CP2102 port is normally `root:dialout 0660`. Either add your user to
`dialout` (`sudo usermod -aG dialout "$USER"`, then log out/in), or use the
verified `sudo env ... idf.py ...` command in [BUILD.md](../BUILD.md).

### `sudo idf.py` fails with `/root/.espressif/python_env/... doesn't exist`

`sudo` resets the environment. Preserve `HOME`, `PATH`, `IDF_PATH` and
`IDF_PYTHON_ENV_PATH` as shown in [BUILD.md](../BUILD.md), or fix serial
permissions instead.

### Garbled serial output

- Use **115200 8N1**; the ESP32 boot ROM also prints at 74880 baud, so a short
  garbage prefix before `rst:`/`boot:` normal.
- Do not send two line endings as separate commands: CRLF is handled as one
  line terminator, but wait for the `xbox-ps3>` prompt before typing.
- If the console appears to stop responding during flashing, close other
  programs holding `/dev/ttyUSB0` (serial monitors, ModemManager, etc.).
- `Ctrl-C` discards a partially typed line; backspace (`0x08`/`0x7F`) works.

### I ran `erase-flash` and lost configuration/bonds

Use `idf.py -p /dev/ttyUSB0 flash` normally; it only writes `0x1000`, `0x8000`
and `0x10000` and preserves NVS at `0x9000`. After an intentional full erase,
re-enter mapping settings and re-pair the Xbox controller and PS3. Never use
full-chip erase on the PS3 or on unrelated devices.

## Xbox One S connection issues

### `Scanning for Xbox controllers` repeats but nothing is found

Firmware 3.x/4.x uses Classic, while 5.15+ uses BLE. Older bridge builds
disabled BLE and could not see BLE controllers at all. The current build
alternates `BLE, 8 s` and `Classic, 10 s` scan windows. If BLE windows are
missing, confirm `CONFIG_BTDM_CTRL_MODE_BTDM=y`, `CONFIG_BT_BLE_ENABLED=y`,
and `CONFIG_BT_GATTC_ENABLE=y`, then rebuild/flash.

BLE advertisements match an Xbox name (including scan-response names), or
Microsoft manufacturer data plus the HID service UUID 0x1812. HID open uses
the discovered BLE address type. Real report delivery still needs testing.

1. Confirm the controller is in pairing mode: turn it on, then hold the small
   pairing button on the top edge until the Xbox logo flashes **quickly**
   (slow flashing means it is trying to reconnect to its previous host).
2. Turn off Bluetooth on nearby PCs/consoles or move the controller away from
   them; the controller only enters discoverable mode when not connected.
3. Run `xbox scan` manually and watch the console with `diag on`. The scanner
   matches names containing `xbox` / `x-box` or Microsoft EIR manufacturer
   data (`06 00`). It intentionally ignores plain `Wireless Controller`
   devices unless Microsoft EIR data is present, so it does not grab the PS3
   or another device with the same generic name.
4. If you know the controller's Bluetooth address, bypass discovery with
   `xbox connect AA:BB:CC:DD:EE:FF`.
5. Try `reboot` on the ESP32; Bluedroid is initialised fresh.

### Controller found/saved, but `connected=yes` and `reports=0`, or HID closes

Check the full log (not just the console) for `esp_hidh` messages around the
attempt:

```
E (....) esp_hidh: Not find report handle: ...
E (....) esp_hidh: data not include report id!
```

**Known firmware/descriptor mismatch (Xbox One S model 1708):** some controller
firmware revisions advertise a **16-byte** report-1 descriptor over SDP but
send only a **15-byte payload** over the air (documented in xpadneo issue
#624: <https://github.com/atar-axis/xpadneo/issues/624>). ESP-IDF `esp_hidh`
matches incoming reports with `report->value_len <= len - 1`; when the
descriptor says 16 and the packet contains 16 bytes including report ID
(15-byte payload), the lookup can fail and the input event is dropped before
`xbox_hid_parse.c` runs. This project intentionally parses both 15-byte and
16-byte payload layouts, but does not patch the IDF HID host stack.

Things to try if this occurs:

1. With `diag on`, look for `[XBOX RX]` lines. If none appear at all while
   `hid_open=yes`, the rejection is happening in `esp_hidh` before the parser.
2. Update the controller firmware using the official **Xbox Accessories** app
   on Windows (or another officially supported host) and retry; firmware
   versions differ in the report length they send. Keep a note of the
   firmware version in your test report.
3. If reports do arrive but buttons are wrong, inspect `[XBOX RX] id=1 len=15`
   vs `len=16`. The parser expects:
   - `len=15`: legacy layout, byte 13 bits `A=0x01, B=0x02, X=0x04, Y=0x08,
     LB=0x10, RB=0x20, View=0x40, Menu=0x80`; byte 14 `L3=0x01, R3=0x02`.
   - `len>=16`: newer layout, byte 13 `A=0x01, B=0x02, X=0x08, Y=0x10,
     LB=0x40, RB=0x80`; byte 14 `View=0x04, Menu=0x08, Guide=0x10, L3=0x20,
     R3=0x40`; byte 15 bit 0 View/Back.
   Capture 1–2 `[XBOX RX]` lines with each button pressed when reporting a
   mismatch.

### Xbox opens then repeatedly closes

- Check `status`: `last_xbox_close` shows the HID close status and `reconnects`
  increments.
- Old builds incorrectly disconnected a controller after five seconds with
  no input reports (`No Xbox input for 5000 ms, forcing reconnect`). BLE input
  can be change-driven, so this is not a link failure. The current build keeps
  idle links open and relies on Bluetooth supervision/HID close events.
- If no first input arrives within ten seconds, a one-time warning asks you to
  press a button. It does not force a reconnect; inspect raw report logs.
- Check controller battery (report ID 4 info appears as `battery_valid=yes` in
  `status` when received) and range/interference.
- Use `xbox disconnect` / `xbox forget` and re-pair if the bond is stale.

## PS3 connection issues

### PS3 does not list `ESP32 Controller`

- Confirm the boot log shows `DIP SDP record ... create: ESP_OK`, `SDP record
  created status=0`, and `HID device stack started status=0`. Fix the SDP pad
  size if not (see above).
- Confirm `ps3 info` reports the local Bluetooth MAC and the PS3 scan is in
  **Register New Device** mode. Keep the ESP32 powered; it is discoverable
  and connectable after boot.
- The PS3 may retain the earlier `Wireless Controller` name in its saved entry.
  Remove that old entry for this ESP32 MAC from the PS3
  menu and scan again. If needed, run `ps3 forget` on the ESP32 and `reboot`.
- If the PS3 asks for a passkey, enter **`0000`**. The firmware accepts SSP
  Just Works/confirm requests and replies `0000` to legacy PIN requests.
- If the Xbox side is continuously inquiry-scanning (no Xbox paired), the
  radio is busy with inquiry windows; pair/connect the Xbox first or let the
  scan window finish while retrying the PS3 scan.

### PS3 connects, but stays `connected=yes enabled=no`

Automatic Xbox BLE disconnect is disabled by default: that experimental
workaround could power off the controller. A controlled test completed PS3
registration after closing Xbox BLE, but this is not reliable controller
behavior. Test setup by connecting PS3 while Xbox is off, then turn Xbox on.
`BRIDGE_PS3_QUIESCE_XBOX_BLE` is opt-in diagnostics only.

An open HID link now sends standard input reports at 25 Hz even before F4
(configurable). A rising `sent` count proves submission to the local HID
stack, not PS3 acceptance. Native DS3 initialization/P2 still requires the
existing F4 path; verify generic input on the actual console separately.

`enabled=yes` only happens after the PS3 sends feature report `0xF4`
(enable). Symptoms/troubleshooting:

- Check logs for `PS3 GET_REPORT` / `PS3 SET_REPORT` lines with `diag on`.
  During setup the PS3 normally requests feature reports such as `0x01`
  (capabilities), `0xF2` (controller MAC), `0xEF` (calibration, with A0/B0
  selector), `0xF7`, `0xF8`, and sends `0xF4` to enable input.
- If the link connects but no feature traffic arrives, the PS3 may not have
  finished pairing or may not accept a Bluetooth-only gamepad registration.
  Remove the device entry on the PS3, delete the bridge's saved PS3 address
  (`ps3 forget`), and register it again.
- If F4 is missing after **5000 ms** during first-time registration, the
  firmware logs `keeping registration link open (not gameplay ready)` once.
  It keeps the HID link and resumes Xbox discovery. For an already
  F4-confirmed registration only, it disconnects for recovery instead.
  Earlier versions disconnected every initial HID link after five seconds;
  captured logs show that local timeout caused the reported `DEVICE LOST`.
- Check `status`: `feature_get`/`feature_set` counters show whether feature
  transactions are reaching the firmware. `BT: last_error`, `last_ps3_close`
  and `reconnects` show disconnect reasons/status codes.
- **Important unverified area:** the project emulates the DS3 HID/SDP identity
  and feature reports based on DS3 protocol references. Real PS3 HID links
  have been captured, but F4/gameplay remain **unverified**. If it never
  sends `F4`, capture a full `diag on` log plus the PS3 screen message for the
  hardware test report; a USB-registration workaround is not implemented
  because the original ESP32 has no native USB device controller.

### PS3 reconnects after a power cycle don't happen

- Ensure the PS3 has actually bonded the device and bring the PS3 Bluetooth
  stack up (boot the console fully, not just standby).
- The bridge captures the PS3's Bluetooth address from the incoming Classic
  ACL connection and saves it in NVS (`PS3: ps3_mac=...` in `status`). It pages
  that address automatically when disconnected (5-second initial delay, with
  backoff up to 60 seconds), whether or not F4 registration was confirmed.
  If the PS3's address changed (e.g., different console) use
  `ps3 connect <MAC>` with the new console Bluetooth address, or
  forget/re-register.
- The PS3 side may need the device entry re-selected/reconnected once after a
  console power cycle; do not page the PS3 while it is fully powered off
  beyond the normal retries (they simply time out).
- Run `ps3 disconnect`/`ps3 forget` to clear stale state, then `reboot` the
  ESP32 and re-register.

## Controls feel wrong

### Sticks drift or cannot reach edges

Adjust the deadzone:

```
deadzone 10       # default
deadzone 5        # tighter, more responsive near center
deadzone 15
save
```

Check `status` `Mapped:` values. Center is `128`; full deflection reaches
`0`/`255`. Remember the deadzone is applied per axis and rescales the
remaining travel.

### Triggers click too early/late

The digital L2/R2 buttons use the 8-bit mapped trigger value against
`trigger_threshold` (default 24):

```
threshold 40
save
```

Analog pressure is always sent to PS3 bytes 18/19 (L2/R2), independent of the
digital threshold.

### Stick response feels weak outside the deadzone

Compare `saturation 80` with `saturation 100` (the unchanged linear default).
Lower saturation reaches full output sooner, trading travel resolution for
larger output at partial deflection. It does not alter report timing and does
not establish the cause of a game's deadzone. `save` persists the selected
value; `reset_config` restores saturation 100 along with the other defaults.

### Sticks/triggers swapped

```
swap_sticks on|off
swap_triggers on|off
save
```

Use `reset_config` to return to defaults (deadzone 10%, threshold 24, no
swaps).

### Some buttons are mapped to the wrong PS3 buttons

The mapping is fixed in `controller_mapping.c` / `ps3_protocol.c`. Verify the
Xbox report layout with `diag on` and `[XBOX RX]` (see the layout caveat
above), then record which physical button produced which `btn=0x...` bit.
A firmware report layout change (15 vs 16-byte payload) is the most likely
cause; see `[XBOX RX] len=` in the log.

## Diagnostics reference

`status` counters:

- Xbox: `reports`/`bad` (total/bad reports), `guide`/`battery` counts,
  `last_id`/`last_len`/`last_ms` last report info, `connects`/`disconnects`,
  `battery_valid/cap/charging/online`.
- PS3: `connected` (HID link), `enabled` (F4 received), `connects`,
  `disconnects`, `f4` count, `sent` input reports, `feature_get/set`,
  `output` reports.
- BT: `errors`/`last_error`, `last_xbox_close`, `last_ps3_close`, `reconnects`.

With `diag on` (throttled to 10 Hz for per-report messages):

- `[XBOX RX] id=... len=... res=... data=[...] -> LX=... ... btn=...`
- `[PS3 TX] len=49 data=[...] LX=...`
- `[PS3 GET ]` / `[PS3 SET ]` / `[PS3 RSP ]` feature traffic

Connection state changes, HID open/close, F4 enable, SDP errors, feature
errors and reconnect events are logged regardless of `diag`.


### Repeated rejected sniff requests and remaining input delay

The PS3 can reject HID-device sniff requests with HCI status `0x1f` while
continuing to accept input. The default SDK HID-device busy policy repeats these
requests during streaming, adding stack traffic and UART output even with
`diag off`. This USB-powered adapter disables the Classic automatic low-power
manager through an IDF-5.5-specific initialization wrapper: normal initialization
runs first, then `bta_dm_disable_pm()` deregisters policy callbacks and stops PM
timers on the Bluetooth stack thread. BLE timing and input report frequency are
unchanged for this trial. Expect higher radio power consumption. This prevents
local automatic requests; it does not promise a particular end-to-end latency.


### Comparing Xbox BLE timing live

The automatic policy uses 30 ms throughout. A 7.5 ms post-connect trial caused
PS3 queueing/congestion and lost input, and was reverted. GAP completion logs
show what the controller actually accepted. With both links connected, use
`xbox interval 6`, `xbox interval 12`, or `xbox interval 24` for temporary
7.5/15/30 ms comparisons without flashing or disconnecting. A later connection
transition reapplies the safe 30 ms policy. These requests are standard
BLE scheduling updates, and are not proof of a measured end-to-end response.
