# Hardware test checklist

Use this checklist to finish validation on real hardware. During development
only **build + host tests + ESP32 boot/serial console** were verified; the
Xbox controller and PS3 test stages below are still **pending**.

Record the date, firmware commit/build, board MAC, controller firmware
version, PS3 model/firmware, and serial log file for every test run.

## Equipment and preconditions

- [ ] Original ESP32 board (ESP32-D0WD-V3 rev 3.1, 4 MB flash, CP2102),
      flashed with this project via `idf.py -p /dev/ttyUSB0 flash`.
- [ ] Xbox One S controller (model 1708, PID `0x02FD`), charged batteries.
- [ ] PS3 with existing DualSense plugin working as **P1**; plugin files and
      payloads unchanged/backed up. Do not modify any PS3 plugin files for
      this test.
- [ ] DualSense controller for P1.
- [ ] USB cable + computer with serial monitor at 115200 8N1.
- [ ] Log capture command ready, e.g.:

      cd xbox2ps3
      source ~/esp-idf/export.sh
      idf.py -p /dev/ttyUSB0 monitor | tee /tmp/opencode/xbox_ps3_hw_test.log

      (Exit monitor with Ctrl+]. If permissions require sudo, use the
      `sudo env ...` form from BUILD.md or a serial terminal such as minicom.)

## Stage 1 — Build, flash, boot (already verified; re-check on your board)

- [ ] `idf.py build` succeeds with no warnings/errors.
- [ ] `./tests/run_host_tests.sh` prints `RESULT: PASSED`.
- [ ] `idf.py -p /dev/ttyUSB0 flash` writes only 0x1000, 0x8000, 0x10000 and
      reports `Hash of data verified` for each image.
- [ ] Serial boot shows no `SDP_AddAttribute fail` / `HID_DevAddRecord:
      failed` / `Setting hid parameters failed`.
- [ ] Boot shows:
  - [ ] `bt_glue: DIP SDP record (VID 0x054C PID 0x0268) create: ESP_OK`
  - [ ] `bt_glue: SDP record created status=0`
  - [ ] `ps3_bt: HID device stack started status=0`
  - [ ] `ps3_bt: PS3 HID device started, local MAC ...`
  - [ ] `xbox_bt: Xbox HID host started`
  - [ ] `main: Bridge ready: Xbox HID host + PS3 HID device initialised`
- [ ] `help`, `status`, `ps3 info`, `diag on/off`, `config` respond at
      `xbox-ps3>` without prompt flooding.
- [ ] `ps3 info` prints the local BT MAC (record it): ______________

## Stage 2 — Xbox One S controller pairing and HID input

- [ ] Turn controller off (hold Xbox button). Turn it on, then hold the top
      pairing button until the Xbox logo flashes quickly.
- [ ] ESP32 serial shows `Found Xbox controller ...` and
      `Paired Xbox controller ... saved to NVS`.
- [ ] HID connection opens: `xbox_bt: Xbox HID open`.
- [ ] `status` shows `Xbox: connected=yes hid_open=yes mac=<controller MAC>`
      and `reports` increasing.
- [ ] `diag on` shows `[XBOX RX] id=1 len=__` lines. Record `len`:
      - [ ] 15 (legacy layout) or
      - [ ] 16+ (newer layout) or
      - [ ] no `[XBOX RX]` lines despite `hid_open=yes` (record `esp_hidh`
        errors — see TROUBLESHOOTING Xbox 15-vs-16-byte caveat).
- [ ] No `bad` report count growth in `status` during normal input.
- [ ] Record controller firmware version if obtainable (Xbox Accessories app):
      ______________

### Input mapping checks

For each control, press/deflect and confirm the mapped PS3-side values in
`status` (`Mapped:` line) and `[XBOX RX]` / `[PS3 TX]` with `diag on`. Write
observed `Mapped` values or PASS/FAIL in the notes.

- [ ] Left stick X: left/right reaches ~0/255 and centers ~128.
- [ ] Left stick Y: up/down reaches ~0/255 and centers ~128.
- [ ] Right stick X/Y: full range and center ~128.
- [ ] D-pad up, down, left, right and all four diagonals.
- [ ] A → Cross; B → Circle; X → Square; Y → Triangle (verify PS3 later too).
- [ ] LB → L1; RB → R1; L3 click → L3; R3 click → R3.
- [ ] View/Back → Select; Menu/Start → Start; Guide → PS button.
- [ ] LT analog reaches L2 pressure ~255; RT reaches R2 pressure ~255.
- [ ] L2/R2 digital bits appear around the configured threshold (default 24).
- [ ] Trigger threshold: `threshold 80` then `save`; digital trigger requires
      deeper pull. `reset_config` returns defaults (threshold 24, no swap).
- [ ] `swap_triggers on` swaps LT/RT; `save` persists across `reboot`.
- [ ] `status` battery fields update when report ID 4 is received
      (`battery_valid=yes`, capacity/charging sane).

### Xbox reconnect checks

- [ ] Turn controller off and on: within a few seconds serial shows
      `Xbox HID open` again and `reports` increases.
- [ ] Reboot ESP32 (`reboot` command): it logs `Stored Xbox controller ...`
      and reconnects automatically.
- [ ] Move controller out of range/block signal for >5 s: watchdog logs
      `No Xbox input for 5000 ms, forcing reconnect`; returns when back in
      range. Record behavior: ______________
- [ ] `xbox forget`, put controller in pairing mode, `xbox scan`: re-pairs and
      saves the MAC.
- [ ] `xbox disconnect` closes the link; reconnect/rescan behavior as
      documented.

## Stage 3 — PS3 registration and player-slot assignment

- [ ] Boot PS3 with the existing DualSense plugin unchanged.
- [ ] Connect DualSense wirelessly and confirm it works as **P1** (its normal
      P1 behavior unchanged).
- [ ] Power ESP32; confirm clean boot lines from Stage 1 and `ps3 info` MAC.
- [ ] On PS3: **Settings → Accessory Settings → Manage Bluetooth Devices →
      Register New Device**.
- [ ] `ESP32 Controller` (with the ESP32 MAC from `ps3 info`) appears in
      the scan.
- [ ] Select it; if prompted for passkey/PIN enter `0000`.
- [ ] Record PS3 screen behavior/messages: ______________
- [ ] Serial with `diag on` shows PS3 HID connected and feature requests.
      Tick each observed report ID:
  - [ ] GET `0x01` (capabilities)
  - [ ] GET `0xF2` (controller MAC response includes ESP32 BT MAC)
  - [ ] GET `0xEF` (calibration A0/B0); SET `0xEF` selector observed
  - [ ] GET `0xF7`
  - [ ] GET `0xF8`
  - [ ] SET `0xF5` (PS3 host MAC) or GET `0xF5`
  - [ ] SET `0xF4` (enable)
  - [ ] `PS3 enabled (F4); starting input reports`
- [ ] `status` shows `PS3: connected=yes enabled=yes`, `f4` >= 1, and `sent`
      increasing ~25/second. Before the console's LED report arrives, `port=`
      is `none`; after it arrives, `port=P#` matches the assigned slot.
- [ ] OLED dashboard footer shows `P# READY` matching that same slot (or
      `PS3 READY` before assignment); `Adapter:` shows `ps3=P# READY`.
- [ ] No `No F4 enable within 2000 ms; disconnecting for retry` loop.
- [ ] No unexpected `feature_set failed`, `input_set failed`, or Bluetooth
      error messages.
- [ ] PS3 assigns the bridge controller a player number (normally **P2**
      while DualSense is **P1**). Confirm the OLED footer, `PS3: ... port=`,
      and `Adapter: ... ps3=` all show that actual `P#`. Record actual player
      assignment/LEDs: ______________
- [ ] If player numbers are reversed, disconnect/reconnect in order
      (DualSense first, then bridge) and confirm the assigned slots and dynamic
      port labels; record result.

### PS3 gameplay/control checks

- [ ] XMB navigation with bridge on its assigned slot: D-pad/left stick moves, A/Cross
      selects, B/Circle cancels, PS/Guide opens XMB where applicable.
- [ ] In a two-player-capable game or system menu, both DualSense (P1) and
      Xbox bridge (its assigned `P#`) respond simultaneously and independently.
- [ ] Verify buttons on PS3 match MAPPING.md: Cross/Circle/Square/Triangle,
      L1/R1/L2/R2 (analog + digital), L3/R3, Select, Start, PS button, sticks,
      D-pad and diagonals.
- [ ] Verify trigger analog pressure in a game/menu that uses it (e.g.,
      racing/throttle) or via PS3 input test if available.
- [ ] Check stick response/center values and trigger threshold feel; adjust
      with `threshold` if needed and record chosen values: ______________

### PS3 reconnect / power-cycle checks

- [ ] Power off PS3 completely, then boot it with DualSense (P1) and ESP32
      running. Record whether PS3 auto-connects the bridge; expected serial:
      PS3 HID connected, feature GET/SET, F4 enable. Result: ______________
- [ ] If PS3 does not auto-connect: try `ps3 connect <PS3 MAC>` or
      re-register in Manage Bluetooth Devices; record whether it works:
      ______________
- [ ] PS3 standby/restore: link remains or reconnects and reports resume.
- [ ] ESP32 reboot while PS3 is on: saved PS3 MAC is used for outbound page
      (`Connecting to PS3 ...`) and link recovers. Result: ______________
- [ ] Disconnect/out of range for >2 s before F4 or during play: firmware
      retries; PS3 reconnects. Result: ______________
- [ ] `ps3 forget` clears saved PS3 MAC; `ps3 info` shows `Saved PS3 MAC: --`.

## Stage 4 — Evidence to capture

Save and attach (or summarize in docs/VERIFICATION.md):

- [ ] Full serial log from clean boot through Xbox connect, PS3 register,
      F4 enable, input reports, and one reconnect cycle.
- [ ] `status` output while both Xbox and PS3 are connected/enabled.
- [ ] `[XBOX RX]` samples for each button/axis (especially `len` on report 1).
- [ ] `[PS3 TX]` samples and PS3 feature GET/SET list.
- [ ] PS3 screen evidence of device name/registration and assigned player slot
      (photo/screenshot/notes), including dynamic `P#` in `status` / OLED.
- [ ] Any failure logs plus exact reproduction steps.

## Known caveats to watch

- **Xbox report length mismatch:** if `hid_open=yes` but `reports=0` and no
  `[XBOX RX]` lines, ESP-IDF's HID host may be rejecting a 15-byte payload
  against a 16-byte declared descriptor (xpadneo issue #624). Record firmware
  version and full log.
- **PS3 Bluetooth-only registration:** no USB registration path exists on the
  original ESP32. If the PS3 refuses to register the gamepad via XMB, record
  the PS3 message and logs; this is currently unverified/unsupported.
- **PS3 F4 requirement:** the bridge needs feature SET `0xF4` to start input
  reports; otherwise it disconnects after 2 s and retries.
- **P1/P2 order:** connect DualSense first so it stays P1; the bridge should
  take the next controller slot (P2).


## Rumble result — 2026-12-29

- [x] Local ESP32 test physically vibrates the tested Xbox controller.
- [x] PS3 gamepad-tester vibration reaches the Xbox through the corrected bridge payload.
- [x] Motors stop when vibration is stopped in the tester.
- [x] Live ESP32 status shows zero Xbox write failures during that capture.
- [ ] Repeat across games, standby and cold-boot/reconnect combinations.

This records the tested setup only. Use the corrected PS3 payload documented
in the matching DualSense-PS3 fork; the first rumble archive was withdrawn.
