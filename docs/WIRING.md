# Wiring and peripheral configuration

This page covers the optional **SSD1306/SH1106 OLED status display** and the
**notification buzzer**. Both peripherals are optional: the bridge works with
either or both disabled, and a failed display or buzzer never stops Bluetooth
or restarts the ESP32.

Defaults are compiled into `sdkconfig.defaults` and can be changed with
`idf.py menuconfig` under **Xbox-PS3 Bridge Status Interface** (see
[Kconfig options](#kconfig-options) below).

## Pin summary (defaults)

| Function | ESP32 GPIO | Peripheral | Notes |
| --- | --- | --- | --- |
| OLED SDA | **GPIO21** | SSD1306/SH1106 SDA | 3.3 V I2C data; 4.7 kΩ pull-up to 3.3 V if the module has none |
| OLED SCL | **GPIO22** | SSD1306/SH1106 SCL | 3.3 V I2C clock; 4.7 kΩ pull-up to 3.3 V if the module has none |
| Buzzer drive | **GPIO18** | Buzzer driver input | Passive: LEDC PWM. Active: GPIO on/off. **Do not drive a coil directly.** |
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
  retries every 3 seconds. Bluetooth, the serial console and the buzzer keep
  working; the status output shows `oled=ERR` and the System screen shows
  `OLED ERR`.

### Screens

The normal screen rotation is controlled by `CONFIG_BRIDGE_SCREEN_ROTATE`
(default on) and `CONFIG_BRIDGE_SCREEN_ROTATE_MS` (default **5000 ms**). Use
`rot on|off` and `screen [name|next]` in the serial console to control it
manually.

1. **Startup splash** — `XBOX2PS3 / INITIALIZING / v<version>` with a moving
   activity marker.
2. **Startup checklist** — real init states for `OLED`, `BLUETOOTH`,
   `XBOX HOST`, `PS3 DEVICE` (`[OK]`, `[!!]`, or animated pending dots) and
   a `PLEASE WAIT` / `COMPLETE` / `INIT FAILED` footer. The launch sequence is
   splash (1200 ms) → checklist → result (2200 ms) → dashboard.
3. **Startup result** — `ADAPTER READY` only when every required init stage
   succeeded; otherwise `INIT FAILED / CHECK SERIAL LOG`. There is no fake
   progress or fake success.
4. **Dashboard** — live Xbox and PS3 state rows, input/output identity and a
   status footer (`P2 READY`, `WAITING FOR PS3`, `WAITING FOR XBOX`,
   `INITIALIZING DS3`, `SEARCHING XBOX`, `LINK ERROR`, `NOT READY`).
   `P2 READY` is shown only after the PS3 link is connected, feature `0xF4`
   was received, and POST-F4 input reports were actually sent.
5. **Connections** — Xbox state/MAC, `RX <reports> ERR <bad reports>` counter
   line, PS3 state, local Bluetooth MAC and remote PS3 MAC.
   `RX 0 ERR 0` means zero Xbox reports received and zero malformed/rejected
   reports — it is a healthy counter pair, not an error code.
6. **Xbox inputs** (only shown/rotated to while an Xbox controller is
   connected; requests for it fall back to dashboard while disconnected) —
   real-time `A B X Y LB RB`, `VIEW MENU GUIDE SHARE`, `L3/R3`, left/right
   sticks, D-pad, LT/RT bars with 0–255 values, and battery level when report
   ID `4` has been received.
7. **System** — firmware version, chip/revision, CPU frequency, free heap,
   Bluetooth state, uptime, OLED state/I2C address, buzzer type or `OFF`,
   global sound state and auto-rotate state/interval.

High-priority notifications temporarily replace the current screen and then
return to rotation: Xbox pairing/authenticating/connected/disconnected/pairing
failed, PS3 pairing/connecting/link established/DS3 enabled/P2 ready/
disconnected, pairing failed and connection/BT errors. Examples:
`PAIRING XBOX`, `AUTHENTICATING`, `XBOX CONNECTED`, `DEVICE LOST`,
`DS3 INIT`, `DS3 ENABLED`, `P2 READY!`, `PAIRING FAILED`, `CONNECTION ERROR`.
Bluetooth connection alone only shows `DS3 INIT`; it does **not** show
`P2 READY!`.

## Buzzer

### Wiring and drive

Default output is **GPIO18**. The firmware supports two electrical types and
selects the drive method in Kconfig:

- **Passive buzzer / piezo transducer** (`CONFIG_BRIDGE_BUZZER_TYPE_PASSIVE=y`,
  default): driven by the ESP32 LEDC peripheral as a square wave (default
  50% duty, 10-bit resolution). The notification task changes frequency per
  tone step. Lower duty cycle (`CONFIG_BRIDGE_BUZZER_DUTY_PERCENT`, 10–90)
  gives a quieter tone.
- **Active buzzer** (`CONFIG_BRIDGE_BUZZER_TYPE_ACTIVE=y`): contains its own
  oscillator and is switched on/off by a GPIO level. The notification task
  still sequences on/off durations, but the tone frequency setting does not
  change the pitch.

**Never identify the buzzer type from the polarity marking** (`+`/`-` or a
long/short leg only tells polarity). Test it with a known 2 kHz square wave
(or the firmware's passive mode + `beep`): a passive part gives a clear tone,
while an active part usually only clicks/whines. If unsure, compare with the
part number/datasheet or test a known active/passive module.

```
ESP32 GPIO18 ----[ R ]---- Base/Gate of transistor/MOSFET ---- Buzzer ----
                         (e.g. NPN 2N2222/S8050 or N-MOSFET 2N7000/AO3400)
GND --------------------------------------------------------- Buzzer ----
3V3 or 5 V supply (per buzzer rating) ----------------------- Buzzer + / driver
```

**Current limits and protection:**

- Do **not** connect a buzzer coil or piezo element directly between an
  ESP32 GPIO and GND. ESP32 pins are low-current logic outputs and cannot
  source/sink the current of an electromagnetic buzzer; a direct coil can
  also produce inductive voltage spikes that damage the pin.
- For a small **piezo** transducer, a series resistor (typically 100 Ω–1 kΩ)
  and/or a transistor driver is recommended; a bare piezo is capacitive and
  can be driven through a suitable series resistor, but a transistor buffer
  is the safe default.
- For an **electromagnetic/active buzzer**, always use a transistor or
  logic-level MOSFET switch with a base/gate resistor and a **flyback diode**
  across the buzzer (cathode to supply, anode to switched side). Check the
  buzzer's rated voltage/current; many 5 V buzzers draw 20–30 mA or more.
  Drive the transistor from the configured GPIO and power the buzzer from
  the appropriate rail (the ESP32 GPIO only drives the transistor input).
- Share **GND** between the ESP32 and the buzzer driver/supply. If using a
  separate 5 V supply for the buzzer, do not feed 5 V into an ESP32 GPIO.
- An active buzzer module with an onboard transistor/driver can often be
  connected to GPIO18, VCC and GND directly; check its input requirements.
  If it already has a transistor, the GPIO only sees the module's input
  current.
- The firmware cannot measure whether a buzzer is physically present.

### Notification sounds

Sounds are produced by a dedicated task (`BUZZER_TASK_PRIO=3`) consuming
centralized events, so Bluetooth callbacks are never delayed. Controller
input reports never trigger sounds.

| Event | Marked | Pattern (passive pitches shown; active buzzer switches the same rhythm) |
| --- | --- | --- |
| Startup (`ADAPTER_STARTED`) | Startup | Two short ascending beeps: 880 Hz 70 ms, pause, 1320 Hz 95 ms |
| Bluetooth ready (`BT_READY`) | BT initialized | One 1568 Hz 110 ms beep |
| Xbox pairing started | Xbox pairing | Two quiet 880 Hz 55 ms beeps |
| Xbox connected | Xbox connected | 1047 Hz 85 ms then 1568 Hz 130 ms |
| Xbox or PS3 disconnected | Disconnected | One 392 Hz 380 ms low beep |
| PS3 HID connected (`PS3_CONNECTED`) | PS3 connected | Three ascending notes: 784/988/1319 Hz |
| `P2 READY` | P2 ready | Three-note success melody: 1047/1319/1568 Hz |
| Pairing failed | Pairing failed | Three short 622 Hz warning beeps |
| BT error / connection error | Critical error | Repeating low/high warning (523/392 Hz, 4 repeats) |
| Manual `beep` | Test | 1000 Hz 150 ms |

Sounds are globally disableable at runtime with `sound off` (and re-enabled
with `sound on`), or at boot with `CONFIG_BRIDGE_BUZZER_SOUNDS_ENABLED`.
`beep` respects the global sound flag and reports if sounds are off. If the
buzzer is disabled in Kconfig, `buzzer=disabled` appears in status and no
GPIO/LEDC channel or buzzer task is created.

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
| `CONFIG_BRIDGE_SCREEN_ROTATE_MS` | `5000` | Rotation interval in ms (1000–60000) |
| `CONFIG_BRIDGE_BUZZER_ENABLED` | `y` | Enable buzzer task/output |
| `CONFIG_BRIDGE_BUZZER_GPIO` | `18` | Buzzer driver output GPIO |
| `CONFIG_BRIDGE_BUZZER_TYPE_ACTIVE` / `_PASSIVE` | PASSIVE | Active GPIO switching vs passive LEDC PWM |
| `CONFIG_BRIDGE_BUZZER_DUTY_PERCENT` | `50` | Passive PWM duty cycle (10–90%) |
| `CONFIG_BRIDGE_BUZZER_SOUNDS_ENABLED` | `y` | Initial global sound enable state |

Example disabled builds:

```sh
idf.py menuconfig   # disable OLED and/or buzzer, save, build
# or create sdkconfig.defaults overrides, e.g.:
# CONFIG_BRIDGE_OLED_ENABLED=n
# CONFIG_BRIDGE_SCREEN_ROTATE=n
# CONFIG_BRIDGE_BUZZER_ENABLED=n
```

When a peripheral is disabled, its module compiles to safe no-op stubs and
the startup checklist treats the disabled peripheral as not failing. OLED
and buzzer failures are isolated from Bluetooth state and never trigger a
reset.

## Serial interface commands

At 115200 8N1 (`xbox-ps3>` prompt):

| Command | Purpose |
| --- | --- |
| `status` | Includes `Adapter:` and `Interface:` lines with OLED/buzzer/sounds/rotation state |
| `screen [dashboard\|connections\|inputs\|system\|next]` | Request a screen |
| `rot [on\|off]` | Read/toggle automatic rotation |
| `sound [on\|off]` | Read/toggle all notification sounds globally |
| `beep` | Test the buzzer (if enabled and sounds are on) |

A typical status tail:

```
Adapter: bt=READY xbox=DISCOVERING ps3=DISCOVERABLE p2_ready=no startup=done/ok
Interface: oled=ok buzzer=ok(passive) sounds=on rotate=on dropped_events=0
```

## Failure isolation

- OLED I2C errors/timeouts are logged and retried every 3 s; the display task
  never blocks Bluetooth tasks, and a missing panel does not fail startup.
- Buzzer errors are logged and reported in `Interface:` status; the buzzer
  task never runs in Bluetooth callbacks.
- Event posting from Bluetooth is non-blocking and bounded; each consumer
  (display, buzzer) has its own queue. Dropped events are counted in
  `status` (`dropped_events=`), not fatal.
- With both OLED and buzzer disabled, the firmware builds and boots as a
  serial-console-only bridge.
