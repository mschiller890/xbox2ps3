# Wiring and display configuration

This page covers the optional **SSD1306/SH1106 OLED status display**. The
display is optional: the bridge works with it disabled, and a failed display
never stops Bluetooth or restarts the ESP32.

Defaults are compiled into `sdkconfig.defaults` and can be changed with
`idf.py menuconfig` under **Xbox-PS3 Bridge Status Interface** (see
[Kconfig options](#kconfig-options) below).

## Pin summary (defaults)

| Function | ESP32 GPIO | Peripheral | Notes |
| --- | --- | --- | --- |
| OLED SDA | **GPIO21** | SSD1306/SH1106 SDA | 3.3 V I2C data; 4.7 kΩ pull-up to 3.3 V if the module has none |
| OLED SCL | **GPIO22** | SSD1306/SH1106 SCL | 3.3 V I2C clock; 4.7 kΩ pull-up to 3.3 V if the module has none |
| Serial console | GPIO1 (TX) / GPIO3 (RX) | CP2102 USB-UART | 115200 8N1; also used for flashing |

The OLED I2C bus is assumed to be **3.3 V**. Most 128×64 SSD1306/SH1106
breakout boards accept 3.3 V logic and 3.3 V supply; check the module's
regulator/level-shifter markings if your board is sold as 5 V-only.

## OLED display (SSD1306 / SH1106, 128×64, I2C)

### Wiring

```
ESP32                 OLED module (typical 4-pin header)
-----                 ---------------------------------
3V3   --------------- VCC  (3.3 V)
GND   --------------- GND
GPIO21 ------------- SDA  (I2C data)
GPIO22 ------------- SCL  (I2C clock)
```

- The controller defaults to **SSD1306** at 7-bit address **`0x3C`**.
- At boot the display task probes the configured address first, then the
  other common address (`0x3C` ↔ `0x3D`). The log reports the address that
  answered, e.g.:
  `display: OLED ready at I2C address 0x3C (SDA=21 SCL=22, SSD1306)`.
- If your panel uses an **SH1106** controller (often 1.3" 128×64 modules),
  select `CONFIG_BRIDGE_OLED_DRIVER_SH1106=y`. The SH1106 driver uses the
  required 2-column offset; selecting the wrong driver usually shows a
  shifted/clipped or blank image.
- Keep the I2C wires short (a few centimetres to ~20 cm). If the panel is
  blank or the log reports an I2C error, check `VCC`/`GND`, address (`0x3C`
  vs `0x3D`), pull-ups and wire length before changing firmware.
- The display driver uses an internal **1 KB** page-mode framebuffer, runs
  in its own low-priority task (`DISPLAY_TASK_PRIO=2`), and refreshes the
  panel at a modest rate so Bluetooth timing is unaffected.
- If the OLED is missing or disconnects, the display task logs an error and
  retries every 3 seconds. Bluetooth and the serial console keep working; the
  status output shows `oled=ERR` and the System screen shows `OLED ERR`.

### Screens

The normal screen rotation is controlled by `CONFIG_BRIDGE_SCREEN_ROTATE`
(default on) and `CONFIG_BRIDGE_SCREEN_ROTATE_MS` (default **8000 ms**). Use
`rot on|off` and `screen [name|next]` in the serial console to control it
manually.

Each status page uses a 10 px inverted header with the page number (`1/4` …
`4/4`), 5×7 text, compact state badges, and layout guards so long labels do
not spill past the screen edges.

1. **Startup splash** — framed `XBOX2PS3 / INITIALIZING / v<version>` screen
   with a smooth ping-pong activity bar.
2. **Startup checklist** — inverted `INITIALIZATION` header with the firmware
   version, real init states for `OLED`, `BLUETOOTH`, `XBOX HOST`, and
   `PS3 DEVICE` (checked, crossed-out, or animated pending badges), and a
   `PLEASE WAIT` / `COMPLETE` / `INIT FAILED` footer. The launch sequence is
   splash (1200 ms) → checklist → result (2200 ms) → dashboard.
3. **Startup result** — large `ADAPTER READY` only when every required init
   stage succeeded; otherwise `INIT FAILED / CHECK SERIAL LOG`. There is no
   fake progress or fake success.
4. **Dashboard** — inverted `XBOX2PS3` header with page indicator, Xbox and
   PS3 state rows with badges, separator, battery row (`BAT 87% USB`,
   `BAT EST 70% USB`, or `BAT UNKNOWN`), `OUTPUT: DUALSHOCK 3`, and a
   full-width inverted status footer. The footer shows the **actual assigned
   PS3 player port**, e.g. `P3 READY` for player 3 (`P1`–`P7`), or
   `PS3 READY` before the console's LED assignment report has arrived. Other
   footer states are `WAITING FOR PS3`, `WAITING FOR XBOX`,
   `INITIALIZING DS3`, `SEARCHING XBOX`, `LINK ERROR`, and `NOT READY`.
   `P# READY` / `PS3 READY` is shown only after the PS3 link is connected,
   feature `0xF4` was received, and post-F4 input reports were actually sent.

   **Player-port decoding:** the PS3 assigns DS3 player LEDs through output
   report `0x01`; payload byte 9 is the 4-LED bitmap (`0x02` LED1 → P1,
   `0x04` → P2, `0x08` → P3, `0x10` → P4, `0x12` → P5, `0x14` → P6,
   `0x18` → P7). The firmware decodes this bitmap from both interrupt output
   reports and `SET_REPORT` output reports. Off/unknown masks (including
   `0x00`) are ignored so the last valid port is kept until a new HID
   connection, PS3 disconnect, or link failure resets it to unknown.
5. **Connections** (page 2/4) — Xbox state and MAC, compact
   `RX <reports>  ERR <bad reports>` counter line (large counters are
   abbreviated with `K`/`M`), separator, PS3 state including `P# READY`,
   local Bluetooth MAC, and remote PS3 MAC. `RX 0  ERR 0` means zero Xbox
   reports received and zero malformed/rejected reports — it is a healthy
   counter pair, not an error code.
6. **Xbox inputs** (page 3/4; only shown/rotated to while an Xbox controller
   is connected, requests fall back to dashboard while disconnected) —
   real-time `A B X Y LB RB` with battery icon, `VIEW MENU GUIDE SHARE` and
   `L3/R3` highlight pills, left/right stick position boxes, D-pad, and
   `LT`/`RT` bars with 0–255 values. Battery fill is proportional when report
   ID `4` (or BLE Battery Service) has been received; a question mark means
   unknown.
7. **System** (page 4/4) — five two-column rows refreshed at most about 4 Hz:
   firmware + chip/revision, CPU frequency + free heap, Bluetooth state +
   uptime, OLED state/I2C address + rotation state/interval, and
   `I/O <in>/<out>` average intervals (ms) + `PROC` RX-to-submit processing
   latency. Port assignment is shown on the dashboard, Connections screen,
   notifications, and `status`; drop counters remain in `latency`/`status`.

High-priority notifications temporarily replace the current screen and then
return to rotation. Titles that are too wide wrap onto two large lines or fall
back to scale 1 instead of clipping. Notifications cover Xbox
pairing/authenticating/connected/disconnected/pairing failed, PS3
pairing/connecting/link established/DS3 enabled/ready/disconnected, pairing
failed, and connection/BT errors. Examples:
`PAIRING XBOX`, `XBOX AUTH / AUTHENTICATING`, `XBOX CONNECTED`,
`DEVICE LOST`, `DS3 INIT / PS3 LINK ESTABLISHED`,
`DS3 ENABLED / STARTING INPUT`, `P3 READY! / CONTROLLER ACTIVE` (or
`PS3 READY!` before the LED report), `PAIRING FAILED`, and
`CONNECTION ERROR`. Bluetooth connection alone only shows `DS3 INIT`; it does
**not** show `P# READY!`.

## Kconfig options

Run `idf.py menuconfig` → **Xbox-PS3 Bridge Status Interface** (values are
also settable in `sdkconfig.defaults`):

| Option | Default | Meaning |
| --- | --- | --- |
| `CONFIG_BRIDGE_OLED_ENABLED` | `y` | Enable OLED task/framebuffer/I2C |
| `CONFIG_BRIDGE_OLED_I2C_ADDR` | `0x3C` | Primary 7-bit address (`0x3C`/`0x3D`; firmware probes the other as fallback) |
| `CONFIG_BRIDGE_OLED_DRIVER_SSD1306` / `_SH1106` | SSD1306 | Panel controller; SH1106 adds 2-column offset |
| `CONFIG_BRIDGE_OLED_SDA_GPIO` | `21` | I2C SDA GPIO |
| `CONFIG_BRIDGE_OLED_SCL_GPIO` | `22` | I2C SCL GPIO |
| `CONFIG_BRIDGE_SCREEN_ROTATE` | `y` | Automatic screen rotation |
| `CONFIG_BRIDGE_SCREEN_ROTATE_MS` | `8000` | Rotation interval in ms (1000–60000) |

Example disabled build:

```sh
idf.py menuconfig   # disable OLED, save, build
# or create sdkconfig.defaults overrides, e.g.:
# CONFIG_BRIDGE_OLED_ENABLED=n
# CONFIG_BRIDGE_SCREEN_ROTATE=n
```

When the display is disabled, its module compiles to safe no-op stubs and
the startup checklist treats the disabled display as not failing. OLED
failures are isolated from Bluetooth state and never trigger a reset.

## Serial interface commands

At 115200 8N1 (`xbox-ps3>` prompt):

| Command | Purpose |
| --- | --- |
| `status` | Includes `Adapter:` and `Interface:` lines with OLED/rotation state |
| `screen [dashboard\|connections\|inputs\|system\|next]` | Request a screen |
| `rot [on\|off]` | Read/toggle automatic rotation |

A typical status tail (the internal `p2_ready` field/event name is retained
for compatibility; the displayed state is dynamic):

```
PS3:  local_mac=... connected=yes enabled=yes port=P3 ps3_mac=<PS3 MAC>
      connects=1 disconnects=0 f4=1 sent=N feature_get=... feature_set=... output=...
Adapter: bt=READY xbox=CONNECTED ps3=P3 READY p2_ready=yes startup=done/ok
Interface: oled=ok rotate=on dropped_events=0
```

`PS3: ... port=` prints `P1`–`P7` after a valid LED assignment and `none`
before assignment/reset. `Adapter: ... ps3=` uses the same dynamic
`P# READY` / `READY` text as the OLED.

## Failure isolation

- OLED I2C errors/timeouts are logged and retried every 3 s; the display task
  never blocks Bluetooth tasks, and a missing panel does not fail startup.
- Event posting from Bluetooth is non-blocking and bounded; the display
  consumer has a bounded queue. Dropped events are counted in `status`
  (`dropped_events=`), not fatal.
- With the OLED disabled, the firmware builds and boots as a
  serial-console-only bridge.
