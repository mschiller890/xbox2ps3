# Build, flash and test

All commands below are for the **original ESP32** target and were verified with
**ESP-IDF v5.5.7** on Linux.

## 1. Prerequisites

- ESP-IDF installed at `~/esp-idf` with the ESP32 toolchain
  (`~/.espressif`). ESP-IDF v5.5.7 is what this project was built and tested
  with; use an ESP-IDF 5.x release that includes `esp_hid`, `bt` Bluedroid
  Classic host/device and `esp_driver_uart` if you need a different version.
- A USB cable connected to the ESP32's CP2102 port (on the test board:
  `/dev/ttyUSB0`).
- Host C compiler (`gcc`) for the optional host tests.
- Python 3 and GCC sanitizer runtimes for the BLE setup fault-injection tests.
  The local `components/esp_hid` recovery fix is pinned to ESP-IDF 5.5.7.

Load the ESP-IDF environment in every new shell:

```sh
source ~/esp-idf/export.sh
```

Check the target toolchain and version:

```sh
idf.py --version
xtensa-esp32-elf-gcc --version | head -1
```

## 2. Configure and build

The project is preconfigured for ESP32 via `sdkconfig.defaults`
(`CONFIG_IDF_TARGET="esp32"`). From the project directory:

```sh
cd /path/to/PS3-Dualsense-main/Xbox-PS3-ESP32
idf.py build
```

A successful build ends with:

```
Project build complete. To flash, run:
 idf.py flash
...
xbox_ps3_bridge.bin binary size ...
```

The exact tested application binary size was **753,456 bytes (`0xb7f30`)**,
with 51% of the `0x177000`-byte factory app partition free.

Generated binaries:

| Binary | Path | Flash offset |
| --- | --- | --- |
| Bootloader | `build/bootloader/bootloader.bin` | `0x1000` |
| Partition table | `build/partition_table/partition-table.bin` | `0x8000` |
| Application | `build/xbox_ps3_bridge.bin` | `0x10000` |

### Regenerating `sdkconfig` from defaults

If you change `sdkconfig.defaults` (or copy the project without its generated
`sdkconfig`), delete the old `sdkconfig` and rebuild so the defaults are
applied:

```sh
rm -f sdkconfig
idf.py build
```

Verify the required Bluetooth SDP settings are present in `sdkconfig`:

```sh
grep -E 'CONFIG_BT_SDP_(PAD|ATTR)_LEN|CONFIG_BTDM_CTRL_MODE_BTDM|CONFIG_BT_BLE_ENABLED|CONFIG_PARTITION_TABLE_SINGLE_APP_LARGE' sdkconfig
```

Expected important values:

```
CONFIG_PARTITION_TABLE_SINGLE_APP_LARGE=y
CONFIG_BT_SDP_PAD_LEN=512
CONFIG_BT_SDP_ATTR_LEN=512
CONFIG_BTDM_CTRL_MODE_BTDM=y
CONFIG_BT_BLE_ENABLED=y
CONFIG_BT_GATTC_ENABLE=y
```

`CONFIG_BT_SDP_PAD_LEN=512` and `CONFIG_BT_SDP_ATTR_LEN=512` are **required**:
the PS3 HID report descriptor is 189 bytes and the complete HIDD SDP record
does not fit in Bluedroid's default 300-byte SDP pad. Without these settings
boot logs show `SDP_AddAttribute fail, length exceed maximum: ID 518` and
`HID_DevAddRecord: failed to complete SDP record`, and PS3 HID device startup
fails.

`HID_DEV_MTU_SIZE=128` is set from the top-level `CMakeLists.txt` before
`project()` so 65-byte feature-report frames fit. Do not remove it.

## 3. Flash and monitor

### Standard command

```sh
cd /path/to/PS3-Dualsense-main/Xbox-PS3-ESP32
idf.py -p /dev/ttyUSB0 flash monitor
```

Exit the serial monitor with **Ctrl+]**.

If your user is in the `dialout` group, this command works exactly as written.
On the test machine the user was not in `dialout` and `/dev/ttyUSB0` was
`root:dialout 0660`. Either add the user permanently (then log out/in):

```sh
sudo usermod -aG dialout "$USER"
```

or flash with `sudo` while preserving the ESP-IDF environment. This exact
form was verified on the test machine:

```sh
source ~/esp-idf/export.sh
cd /path/to/PS3-Dualsense-main/Xbox-PS3-ESP32
sudo env HOME="$HOME" PATH="$PATH" IDF_PATH="$IDF_PATH" \
  IDF_PYTHON_ENV_PATH="$IDF_PYTHON_ENV_PATH" \
  idf.py -p /dev/ttyUSB0 flash
```

For monitoring as root, use a serial terminal with permission, or temporarily
make the port accessible and then run the normal command (permissions reset on
replug):

```sh
sudo chmod a+rw /dev/ttyUSB0
idf.py -p /dev/ttyUSB0 monitor
```

### What gets written (partition warning)

The project uses `CONFIG_PARTITION_TABLE_SINGLE_APP_LARGE=y` (4 MB flash,
single factory app):

| Region | Offset | Size | Written by `idf.py flash`? |
| --- | --- | --- | --- |
| Bootloader | `0x1000` | — | yes |
| Partition table | `0x8000` | `0x1000` | yes |
| NVS (config + Bluetooth bonds) | `0x9000` | `0x6000` | **no** (preserved) |
| PHY init data | `0xf000` | `0x1000` | no |
| Factory app | `0x10000` | `0x177000` | yes |

Normal `idf.py -p /dev/ttyUSB0 flash` writes only the three standard images
listed in `build/flash_args`. It does **not** erase the flash, does not touch
the NVS/config partition, and cannot affect any PS3 files or the existing
`ds45pad_vsh.sprx` / payloads.

Do **not** run `idf.py erase-flash`, `esptool erase_flash` or a full-chip
write unless you intentionally want to wipe saved bridge configuration and
Bluetooth pairing keys. If you only want to reset bridge config/MACs, use the
serial commands `reset_config`, `xbox forget`, `ps3 forget` instead.

Equivalent direct `esptool` command generated by this build (run from
`build/`):

```sh
python -m esptool --chip esp32 -b 460800 --before default_reset \
  --after hard_reset write_flash @flash_args
```

### First boot check

Open the serial console at **115200 8N1** and reset/power-cycle the ESP32.
After a short ROM burst at a different baud rate, the firmware log should
contain:

```
main: Xbox One S -> PS3 Bluetooth bridge starting
bt_glue: Bluetooth Classic + BLE/Bluedroid initialised
ps3_bt: HID device stack started status=0
ps3_bt: PS3 HID device started, local MAC c0:cd:d6:8d:8f:4e
xbox_bt: Xbox HID host started
Serial diagnostic console ready. Type 'help' for commands.
xbox-ps3>
main: Bridge ready: Xbox HID host + PS3 HID device initialised
```

(The local Bluetooth MAC will differ per board; the test board's Bluetooth
MAC is `c0:cd:d6:8d:8f:4e`, while its Wi-Fi/base MAC is
`c0:cd:d6:8d:8f:4c`.)

The boot log should **not** contain `SDP_AddAttribute fail`,
`HID_DevAddRecord: failed`, or `Setting hid parameters failed`.

## 4. Host tests (no ESP32 needed)

The pure modules (`xbox_hid_parse.c`, `controller_mapping.c`,
`ps3_protocol.c`, `bt_state_machine.c`) do not depend on ESP-IDF and are
compiled with host `gcc`:

```sh
cd /path/to/PS3-Dualsense-main/Xbox-PS3-ESP32
./tests/run_host_tests.sh
```

Expected output with GCC 15.3.0 on this machine:

```
Host tests: 347 checks, 0 failures
RESULT: PASSED
```

The tests cover:

- Xbox report parsing: legacy 15-byte and newer 16-byte payload layouts,
  sticks, triggers, D-pad 8-way hat, face/shoulder/stick buttons, Guide report
  ID 2, battery report ID 4, short/bad payload errors.
- Mapping: default deadzone 10%, monotonic axis conversion, trigger
  10-bit→8-bit scaling, digital trigger threshold, stick/trigger swaps, Guide
  propagation.
- PS3 protocol: descriptor sanity (input/output/feature IDs), 49-byte input
  report bytes, neutral/all-pressed states, feature payloads
  `0x01/0xF2/0xEF/0xF7/0xF8/0xF5`, SET handlers `0xF4/0xEF/0xF5`.
- BT link state machine: scan/connect/disconnect/retry/timeout/F4-enable
  behavior.

Host tests simulate logic only; they are not evidence of real Xbox/PS3
behavior. See [docs/VERIFICATION.md](docs/VERIFICATION.md).

## 5. Manual serial smoke test

With the firmware flashed and the console open:

```
help
status
ps3 info
diag off
config
deadzone 15
threshold 40
save
reset_config
```

A typical `status` output:

```
===== Xbox-PS3 Bridge status =====
Xbox: connected=no hid_open=no mac=-- connects=0 disconnects=0
      reports=0 bad=0 guide=0 battery=0 last_id=0 last_len=0 last_ms=0
      battery_valid=no cap=0 charging=no online=no
PS3:  local_mac=C0:CD:D6:8D:8F:4E connected=no enabled=no ps3_mac=--
      connects=0 disconnects=0 f4=0 sent=0 feature_get=0 feature_set=0 output=0
BT:   errors=0 last_error=0 last_xbox_close=0 last_ps3_close=0 reconnects=0
Config: deadzone=10% trigger_threshold=24 swap_sticks=off swap_triggers=off diag=on
Mapped: LX=128 LY=128 RX=128 RY=128 LT=0 RT=0 buttons=0x00000000
=================================
```

NVS save was verified on the test board (`save: ESP_OK`, config reloaded on
the next boot). See [docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md) if
commands are not answering or output looks garbled.
