# Pairing and reconnect guide

This project has two independent Bluetooth roles running on one ESP32:

- **HID host** — finds, pairs with and reads the Xbox One S controller.
- **HID device** — emulates a PS3-compatible `ESP32 Controller` (DualShock
  3 identity) for the PS3.

Pairing state is stored in NVS on the ESP32. The existing DualSense plugin on
the PS3 is not modified and does not know about the ESP32; the PS3 simply sees
an additional Bluetooth gamepad.

> **Verification note:** pairing flows below are implemented and their code
> paths were compiled/booted on the ESP32. Real PS3 HID connections were
> captured, but F4 enable and gameplay remain unverified. Follow
> [HARDWARE_TEST_CHECKLIST.md](HARDWARE_TEST_CHECKLIST.md) and record logs when
> testing on real hardware.

## Open the serial console first

Connect the ESP32 to your computer at **115200 8N1** (or use
`idf.py -p /dev/ttyUSB0 monitor`). Type `status` and press Enter to confirm the
console responds with `xbox-ps3>`.

Useful commands:

```
ps3 info        # local Bluetooth MAC to look for on the PS3
status          # connection state and counters
diag on         # verbose report/feature logging (default off; can add input delay)
diag off        # quieter log
xbox scan       # start a 10 s inquiry scan
xbox connect AA:BB:CC:DD:EE:FF [classic|ble [public|random]]
xbox disconnect # close the link and pause automatic reconnect
xbox forget     # forget saved Xbox MAC
ps3 connect AA:BB:CC:DD:EE:FF
ps3 disconnect  # close the link and pause automatic paging
ps3 forget      # forget saved PS3 MAC
reboot
```

## Part 1 — Xbox One S (model 1708) pairing

The Xbox One S uses Classic HID on firmware 3.x/4.x or BLE HID on firmware
5.15+. The bridge scans both transports. It can only be
discovered while it is in pairing mode and not already connected to a console
or PC.

1. Turn the controller off (hold the Xbox button until it turns off), or move
   it out of range of any previously paired console/PC, or turn that host's
   Bluetooth off.
2. Turn the controller on with the Xbox button.
3. Press and hold the small **pairing button** on the controller's top edge
   (beside the USB-C port) for about 3 seconds until the Xbox logo flashes
   quickly.
4. The firmware alternates active BLE scans (8 seconds) and Classic inquiry
   (about 10 seconds). BLE logs show `Found Xbox BLE advertisement ...` and
   `Connecting to Xbox controller ... via BLE`. Classic logs look like:

   ```
   xbox_bt: Scanning for Xbox controllers (10 s)...
   bt_glue: Inquiry started
   xbox_bt: Found Xbox controller AA:BB:CC:DD:EE:FF name='Xbox Wireless Controller'
   xbox_bt: Paired Xbox controller AA:BB:CC:DD:EE:FF saved to NVS
   xbox_bt: Connecting to Xbox controller AA:BB:CC:DD:EE:FF (attempt 1)
   xbox_bt: Xbox HID open (HID reports flowing; first report may take a moment)
   ```

   The controller is recognised by a name containing `xbox` / `x-box`, or by
   Microsoft manufacturer-specific EIR data (`06 00`). The MAC, transport, and
   BLE address type are saved after HID open for subsequent reconnection.
5. Verify with `status`:

   ```
   Xbox: connected=yes hid_open=yes mac=AA:BB:CC:DD:EE:FF connects=1 ...
         reports=N bad=0 ...
   ```

   `reports` should increase continuously as the controller sends input
   reports. With `diag on`, `[XBOX RX]` lines show report ID, length and
   bytes at up to 10 Hz.

### If the controller is not discovered

- Run `xbox scan` manually, or `xbox connect <MAC> [classic|ble [public|random]]`
  if you know its Bluetooth address. Use `ble` for firmware 5.15+ controllers
  (public address unless you know it is random); the saved transport is kept
  when the transport word is omitted.
- Confirm the Xbox logo is flashing quickly (pairing mode), not slowly
  (looking for its last host).
- Turn off Bluetooth on any nearby PC/console that may be grabbing the
  controller.
- See [TROUBLESHOOTING.md](TROUBLESHOOTING.md), especially the Xbox
  15-vs-16-byte report descriptor caveat.

### Xbox reconnection

- **Controller power-off/on:** wake the controller with the Xbox button. The
  ESP32 retries the stored MAC every 3 seconds and should log
  `Xbox HID open` again.
- **ESP32 reboot:** the MAC is loaded from NVS (`Stored Xbox controller ...`)
  and reconnected automatically.
- **Controller unreachable for several retries:** after 3 retries the ESP32
  also runs periodic inquiry scans, so putting a different controller in
  pairing mode can pair it; the newly found MAC replaces the saved one.
- **Force a new pairing:** `xbox forget`, then put the controller in pairing
  mode and run `xbox scan` (or wait for the automatic scan).
- **Manual pause:** `xbox disconnect` closes the link and pauses automatic
  reconnection; `xbox connect <MAC>`, `xbox scan`, or a reboot resumes it.
- **Idle input:** a controller may send reports only when inputs change. The
  adapter retains a quiet HID link; Bluetooth supervision/close events handle
  actual loss. Missing first input after 10 seconds produces one diagnostic
  warning, without disconnecting.

## Part 2 — PS3 registration and pairing

The intended final setup keeps the existing DualSense plugin as **P1** and
adds the ESP32 bridge in the next free player slot (normally **P2**). The
bridge no longer assumes a fixed port: it decodes the assigned slot
(`P1`–`P7`) from the PS3's DS3 LED output report and displays it as `P#`.
The bridge has no USB connection to the PS3;
registration uses the PS3 XMB Bluetooth device menu.

### Before you start

1. Boot the PS3 normally with the existing DualSense plugin installed and
   unchanged.
2. Connect the DualSense wirelessly as usual and confirm it works as
   controller **P1** (player 1 LED).
3. Power the ESP32 and check the boot log for:

   ```
   bt_glue: DIP SDP record (VID 0x054C PID 0x0268) create: ESP_OK
   bt_glue: SDP record created status=0
   ps3_bt: HID device stack started status=0
   ps3_bt: PS3 HID device started, local MAC xx:xx:xx:xx:xx:xx
   ```

   If you see `SDP_AddAttribute fail` or `HID_DevAddRecord: failed`, the
   `CONFIG_BT_SDP_PAD_LEN=512` / `CONFIG_BT_SDP_ATTR_LEN=512` settings are
   missing in `sdkconfig`; see [BUILD.md](../BUILD.md) and
   [TROUBLESHOOTING.md](TROUBLESHOOTING.md).
4. Note the ESP32 Bluetooth MAC with `ps3 info`. The emulated device name on
   the PS3 should be **`ESP32 Controller`**.

### Registering the bridge on the PS3

1. On the PS3 XMB, go to:

   **Settings → Accessory Settings → Manage Bluetooth Devices →
   Register New Device**

2. Start scanning. Look for **`ESP32 Controller`** with the ESP32 Bluetooth
   address from `ps3 info` (do not confuse it with the DualSense entry if one
   is shown).
3. Select it. If the PS3 asks for a passkey/PIN, enter **`0000`**.
   - Legacy PIN requests are answered with `0000`.
   - SSP "Just Works"/confirm requests are accepted automatically.
4. Watch the serial console. A successful registration/HID setup should show:

   ```
   ps3_bt: PS3 HID connected; sending initial input, waiting for F4 (timeout 5000 ms)
   ps3_bt: PS3 GET_REPORT id=0x01 ...
   ps3_bt: PS3 GET_REPORT id=0xF2 ...
   ps3_bt: PS3 GET_REPORT id=0xEF ...
   ps3_bt: PS3 SET_REPORT feature id=0xEF ... -> ACK
   ps3_bt: PS3 SET_REPORT feature id=0xF4 ... -> ACK
   ps3_bt: PS3 enabled (F4); starting input reports
   ```

   The PS3 typically requests capability/MAC/calibration feature reports
   (`0x01`, `0xF2`, `0xEF`, `0xF7`, `0xF8`) and then sends feature `0xF4` to
   enable input reporting. The firmware starts sending 49-byte input reports
   at 25 Hz (3 immediate reports followed by 40 ms intervals).
5. Check `status`:

   ```
   PS3:  local_mac=... connected=yes enabled=yes port=P2 ps3_mac=<PS3 MAC>
         connects=1 disconnects=0 f4=1 sent=N feature_get=... feature_set=...
   ```

   `connected=yes` means the HID link is up; `enabled=yes` means the PS3 sent
   `0xF4`; `sent` should increase by roughly 25 per second. `port=` prints
   `P1`–`P7` after the console's LED output report has been decoded and
   `none` before assignment/reset. `Adapter: ... ps3=P2 READY` and the OLED
   dashboard footer show the same dynamic port.

6. Verify the PS3 assigns the bridge the expected player slot (normally
   **P2** while the DualSense remains **P1**; controller indicator LEDs /
   in-game player selection) and that the OLED/`status` port matches it. If
   player numbers are reversed, disconnect/reconnect so the DualSense connects first,
   then the bridge (or use the PS3's controller assignment menu).

### PS3 reconnection after power cycles

- The last PS3 Bluetooth address is saved in NVS, and the bridge automatically
  pages it after link loss or ESP32 reboot, just like the saved Xbox
  controller. Until the first successful link after boot, retries stay at
  2 seconds; after that they back off from 5 to 60 seconds.
- The PS3's Bluetooth address is captured from the incoming Classic ACL
  connection when the PS3 connects to the bridge. The console MAC can also be
  set manually with `ps3 connect <MAC>` if needed.
- After a PS3 power cycle, boot the PS3 and wait for it to bring up Bluetooth;
  the bridge's periodic page should reconnect. If the PS3 does not connect
  automatically, confirm the saved MAC matches the console (`status`), remove
  and re-register the device in **Manage Bluetooth Devices**, or run
  `ps3 connect <PS3 MAC>`.
- An F4-confirmed registration is tracked separately for setup timeout policy
  and status; it is not required for automatic reconnect. If a previously
  F4-confirmed PS3 connects but sends no F4 within 5 seconds, the firmware
  disconnects for retry. A PS3 that has never sent F4 stays connected in
  `CONNECTED`, with one warning. This avoids interrupting initial setup; it does
  not demonstrate controller support or gameplay acceptance.
- To remove the saved PS3 address from the ESP32: `ps3 forget`. Also delete
  the device entry on the PS3 if you want a clean re-pair.

### PS3 pairing caveats

- **No USB registration path on ESP32:** original ESP32 boards such as this
  one have no native USB device controller. PS3 registration relies on the
  XMB Bluetooth scan. If your PS3 firmware refuses to register a gamepad
  without a USB handshake, that case is currently unsupported; capture serial
  logs (`diag on`) and document the PS3's on-screen message in the test
  checklist.
- Do not run two different pairing operations at once. Pair the Xbox side
  first (or pair the PS3 while the Xbox is idle); inquiry scanning for Xbox
  runs only while no Xbox is connected and stops after a candidate is found.
- Keep the existing DualSense plugin and its files untouched. The bridge does
  not need any additional PS3 plugin.
