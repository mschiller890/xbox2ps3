# Xbox-PS3-ESP32 tidy plan (Phase 1 inventory — no source edits yet)

Date: 2026-12-24
Project: `Xbox-PS3-ESP32/` (ESP-IDF v5.5.7, target `esp32`)

## Baseline (recorded before any change)

- `idf.py build`: succeeds (build directory already matched sources; 0 warnings, 0 errors).
- All 24 project translation units (`main/*.c` + `components/esp_hid/ble_hidh.c`)
  were re-checked read-only with the compile commands plus `-fsyntax-only`:
  0 warnings, 0 errors.
- `sdkconfig` SHA-256: `c529896bd66d88e1cc3e6e12eaa163d84cc78f81d3d1bc88d7e92e32146b744b`
- `build/xbox_ps3_bridge.bin` SHA-256: `1dafd23d52ca54b8f1fbbada15cf1384f778a101eda0675410f896ba2f27e9f4`
- `build/xbox_ps3_bridge.elf` SHA-256: `1833dd6e736af70fc46635e06fa13a531b2f9153665a2c020c9684ebcce3fa6e`
- `tests/run_host_tests.sh`: 672 checks, 0 failures (all four host test stages pass).
- Git state: `Xbox-PS3-ESP32/` has no `.git` and the parent repository
  (`/home/myslici-podlozka/Downloads/PS3-Dualsense-main`) currently reports the
  whole directory as untracked (`?? Xbox-PS3-ESP32/`). See "Git/commit
  approach" at the end.

Classification legend: `src` = source, `cfg` = config/Kconfig/CMake,
`gen` = generated/build output, `doc` = documentation, `left` = leftover/scratch/stale.

---

## 1. File and directory inventory (non-`build/` files are exhaustive)

### Directories

| Path | Size (bytes) | Class | Notes |
| --- | ---: | --- | --- |
| `./` | 188,048,927 | project | includes 184.6 MB generated `build/` |
| `./artifacts/` | 2,744,458 | gen/left | 2 old firmware images, tar archive, old serial/latency captures referenced by `docs/LATENCY.md` |
| `./artifacts/cpu-before/` | (dir) | gen/left | old firmware binary + source tar |
| `./artifacts/latency-original/` | (dir) | gen/left | old firmware binary + baseline serial capture |
| `./build/` | 184,617,411 | gen | ESP-IDF build output: 1,986 files, 737 directories; top-level entries listed below |
| `./components/` | 39,840 | src/cfg | local component overrides (intentional, kept) |
| `./components/esp_hid/` | 39,454 | src/cfg/doc | local Ble BLE HID host fix + README |
| `./components/esp_wifi/` | 386 | cfg | header-only Wi-Fi component override |
| `./docs/` | 149,541 | doc | 9 Markdown documents |
| `./main/` | 328,359 | src/cfg | source + headers + `CMakeLists.txt` + `Kconfig.projbuild` |
| `./main/buzzer/` | 13,022 | src | buzzer module |
| `./main/display/` | 52,659 | src | display/GFX/screens modules |
| `./main/status/` | 24,384 | src | adapter status module |
| `./tests/` | 61,835 | src/left | host tests + generated `__pycache__` |
| `./tests/__pycache__/` | 3,932 | gen/left | Python bytecode |
| `./tools/` | 5,759 | src | latency capture helper + generated `__pycache__` |
| `./tools/__pycache__/` | 3,699 | gen/left | Python bytecode |

### All files outside `build/`

| Path | Bytes | Class | Notes |
| --- | ---: | --- | --- |
| `artifacts/cpu-before/main.tar` | 348,160 | gen/left | old source snapshot archive |
| `artifacts/cpu-before/xbox_ps3_bridge.bin` | 1,064,704 | gen/left | old firmware image |
| `artifacts/cpu-quiet-live.txt` | 14,103 | gen/left | old serial capture |
| `artifacts/cpu-quiet-manifest.json` | 537 | gen/left | capture manifest |
| `artifacts/latency-live.txt` | 164,099 | gen/left | old serial capture |
| `artifacts/latency-manifest.json` | 1,638 | gen/left | capture manifest |
| `artifacts/latency-original/serial-baseline.txt` | 46,030 | gen/left | old baseline capture |
| `artifacts/latency-original/xbox_ps3_bridge.bin` | 1,058,576 | gen/left | old firmware image |
| `artifacts/latency-pre-final-windows.json` | 7,369 | gen/left | old measurement data |
| `artifacts/latency-sweep.txt` | 39,242 | gen/left | old measurement log (CRLF) |
| `BUILD.md` | 8,254 | doc | build/flash/test commands |
| `CMakeLists.txt` | 728 | cfg | top-level project CMake |
| `components/esp_hid/ble_hidh.c` | 36,782 | src | local override of IDF 5.5.7 BLE HID host (intentional; do not modify) |
| `components/esp_hid/CMakeLists.txt` | 891 | cfg | compiles local file + upstream IDF sources; pins 5.5.7 |
| `components/esp_hid/README.md` | 1,781 | doc | documents local override |
| `components/esp_wifi/CMakeLists.txt` | 339 | cfg | header-only override |
| `components/esp_wifi/Kconfig` | 47 | cfg | sources IDF Wi-Fi Kconfig |
| `docs/HARDWARE_TEST_CHECKLIST.md` | 9,642 | doc | |
| `docs/IDF_SYMBOLS.md` | 23,658 | doc | referenced only by `LATENCY_INVESTIGATION.md` |
| `docs/LATENCY_INVESTIGATION.md` | 12,121 | doc/left | historical investigation plan; not linked elsewhere, partly superseded by `LATENCY.md` |
| `docs/LATENCY.md` | 18,365 | doc | current latency measurements/report; references `artifacts/` paths |
| `docs/MAPPING.md` | 9,103 | doc | |
| `docs/PAIRING.md` | 9,564 | doc | |
| `docs/TROUBLESHOOTING.md` | 15,167 | doc | |
| `docs/VERIFICATION.md` | 39,393 | doc | historical verification log |
| `docs/WIRING.md` | 12,528 | doc | |
| `main/adapter_events.c` | 8,906 | src | |
| `main/adapter_events.h` | 2,554 | src | |
| `main/bt_glue.c` | 9,026 | src | |
| `main/bt_glue.h` | 288 | src | |
| `main/bt_state_machine.c` | 6,011 | src | |
| `main/bt_state_machine.h` | 2,208 | src | |
| `main/buzzer/buzzer.c` | 12,242 | src | |
| `main/buzzer/buzzer.h` | 780 | src | |
| `main/CMakeLists.txt` | 2,142 | cfg | SRCS + linker wraps + private SDK include dirs |
| `main/config.h` | 2,983 | cfg | identity/constants; `CONFIG_BRIDGE_EXP_*` macros |
| `main/controller_mapping.c` | 2,885 | src | |
| `main/controller_mapping.h` | 705 | src | |
| `main/controller_state.c` | 8,898 | src | |
| `main/controller_state.h` | 3,697 | src | |
| `main/controller_types.h` | 2,614 | src | |
| `main/diagnostics.c` | 27,460 | src | |
| `main/diagnostics.h` | 619 | src | |
| `main/display/display.c` | 16,020 | src | OLED driver/task; guarded by `CONFIG_BRIDGE_OLED_ENABLED` |
| `main/display/display_gfx.c` | 9,195 | src | |
| `main/display/display_gfx.h` | 1,806 | src | |
| `main/display/display.h` | 799 | src | |
| `main/display/display_screens.c` | 22,567 | src | |
| `main/display/display_screens.h` | 2,272 | src | |
| `main/hid_l2cap_router.c` | 22,250 | src | |
| `main/input_mailbox.h` | 2,472 | src | measurement/state header; protected |
| `main/Kconfig.projbuild` | 6,688 | cfg | all project Kconfig symbols |
| `main/latency.c` | 5,019 | src | measurement code; protected |
| `main/latency.h` | 1,581 | src | measurement code; protected |
| `main/latency_l2cap_trace.c` | 865 | src | measurement code; protected |
| `main/latency_trace.c` | 8,612 | src | measurement code; protected |
| `main/latency_trace.h` | 728 | src | measurement code; protected |
| `main/main.c` | 4,163 | src | |
| `main/nvs_config.c` | 5,227 | src | |
| `main/nvs_config.h` | 1,152 | src | |
| `main/ps3_bt.c` | 35,393 | src | contains protected trace calls |
| `main/ps3_bt.h` | 1,229 | src | |
| `main/ps3_protocol.c` | 14,328 | src | |
| `main/ps3_protocol.h` | 2,589 | src | |
| `main/ps3_setup_policy.h` | 1,242 | src | header-only policy; tested by host tests |
| `main/report_pacing.h` | 1,148 | src | header-only pacer; tested by host tests |
| `main/status/adapter_status.c` | 19,438 | src | |
| `main/status/adapter_status.h` | 4,946 | src | |
| `main/xbox_ble.c` | 6,105 | src | |
| `main/xbox_ble.h` | 321 | src | |
| `main/xbox_bt.c` | 25,607 | src | contains protected trace call |
| `main/xbox_bt.h` | 1,330 | src | |
| `main/xbox_discovery.c` | 1,694 | src | |
| `main/xbox_discovery.h` | 386 | src | |
| `main/xbox_hid_parse.c` | 5,630 | src | |
| `main/xbox_hid_parse.h` | 1,539 | src | |
| `README.md` | 18,231 | doc | detailed project overview; missing experiment-switch section |
| `sdkconfig` | 72,851 | cfg/gen | generated from defaults; currently kept in tree for exact config |
| `sdkconfig.defaults` | 1,660 | cfg | source of defaults |
| `tests/__pycache__/test_latency.cpython-314.pyc` | 3,932 | gen/left | Python bytecode |
| `tests/run_host_tests.sh` | 706 | src | host test runner |
| `tests/test_ble_recovery.py` | 17,619 | src | host test |
| `tests/test_diagnostics.py` | 3,201 | src | host test |
| `tests/test_latency.py` | 4,904 | src | host test |
| `tests/test_main.c` | 31,473 | src | host unit tests |
| `tools/latency_probe.py` | 2,060 | src | serial capture helper (scratch/diagnostic tool; documented in `docs/LATENCY.md`) |
| `tools/__pycache__/latency_probe.cpython-314.pyc` | 3,699 | gen/left | Python bytecode |

### `build/` top-level entries (generated; 184,617,411 bytes total)

`app-flash_args` (79), `.bin_timestamp` (127), `bootloader/` (dir),
`bootloader-flash_args` (84), `bootloader-prefix/` (dir), `build.ninja`
(7,065,503), `CMakeCache.txt` (26,719), `CMakeFiles/` (dir),
`cmake_install.cmake` (2,383), `compile_commands.json` (6,625,145),
`component_manager_run_counter.292612` (1),
`components_with_manifests_list.temp.overrides` (2), `config/` (dir),
`config.env` (4,687), `esp-idf/` (dir, 129 MB), `flash_app_args` (79),
`flash_args` (155), `flash_args.in` (192), `flash_bootloader_args` (84),
`flasher_args.json` (925), `flash_project_args` (155), `gdbinit/` (dir),
`kconfigs.in` (2,586), `kconfigs_projbuild.in` (504),
`ldgen_fragments` (2,627), `ldgen_libraries` (9,629),
`ldgen_libraries.in` (2,713), `log/` (dir), `.ninja_deps` (1,264,896),
`.ninja_log` (211,526), `partition_table/` (dir), `partition-table-flash_args`
(94), `project_description.json` (159,946), `project_elf_src_esp32.c` (0),
`toolchain/` (dir), `x509_crt_bundle.S` (428,027),
`xbox_ps3_bridge.bin` (1,054,592), `xbox_ps3_bridge.elf` (10,320,840),
`xbox_ps3_bridge.map` (6,528,140).

Not present: `sdkconfig.old`, `managed_components/`, `dependencies.lock`,
`*.bak*`, `*.tmp`, editor files, images.

---

## 2. C/H compilation and reference audit (`main/` and `components/`)

All 24 `.c` files listed in `main/CMakeLists.txt` lines 4–25 and
`components/esp_hid/CMakeLists.txt` line 10 are compiled in the current
`sdkconfig`; no source file is excluded by CMake. Runtime code inside several
files is conditionally compiled by `CONFIG_BRIDGE_*` (see section 3).

### C files

Legend: compiled = linked as a TU in current `sdkconfig`; "active body" notes
preprocessor guards. "Referenced by" = build list and at least one external
call/use (grep evidence).

| File | Compiled? | Active body in current sdkconfig? | Referenced by (evidence) |
| --- | --- | --- | --- |
| `main/main.c` | yes (`main/CMakeLists.txt:4`) | yes; `s_wifi_mac_time_update_cb` included by `#if CONFIG_IDF_TARGET_ESP32 && !CONFIG_ESP_WIFI_ENABLED` (`main.c:24-26`), which is true | entry point `app_main`; includes all module headers |
| `main/xbox_hid_parse.c` | yes (`:5`) | yes | `xbox_hid_parse.h` included by `controller_state.h:9`, `diagnostics.h:6`, `xbox_bt.c:12`; tests `tests/test_main.c` |
| `main/controller_mapping.c` | yes (`:6`) | yes | `controller_mapping.h` used by `controller_state.c:13`, `diagnostics.c:12`, `main.c:9`; tests |
| `main/ps3_protocol.c` | yes (`:7`) | yes | `ps3_protocol.h` used by `ps3_bt.c:15`; tests |
| `main/bt_state_machine.c` | yes (`:8`) | yes | `bt_state_machine.h` used by `ps3_bt.c:7`; tests |
| `main/controller_state.c` | yes (`:9`) | yes | `controller_state.h` included by 9 files; calls in `ps3_bt.c`, `xbox_bt.c`, `diagnostics.c` |
| `main/latency.c` | yes (`:10`) | yes | protected measurement code; `latency.h` included by `controller_state.c:8`, `diagnostics.c:15`, `ps3_bt.c:11`, `hid_l2cap_router.c:40`; tests |
| `main/latency_trace.c` | yes (`:11`) | active `#ifdef CONFIG_BRIDGE_LATENCY_TRACE` (`:13`); `CONFIG_BRIDGE_LATENCY_RAW_EVENTS` branch disabled (`:95`); `CONFIG_BRIDGE_EXP_QOS` branch disabled (`:166`); `__wrap_*` functions present (`:150-178`) | protected measurement code; `trace_init` called `main.c:34`; wrappers linked by `main/CMakeLists.txt` wraps; trace calls in `ps3_bt.c:420`, `xbox_bt.c:306`, `hid_l2cap_router.c` |
| `main/latency_l2cap_trace.c` | yes (`:12`) | active trace body because `CONFIG_BRIDGE_LATENCY_TRACE=y` (`:3`); `#else` stub not compiled | protected; `trace_l2cap_config` called `hid_l2cap_router.c:275,287,628` |
| `main/nvs_config.c` | yes (`:13`) | yes | `nvs_config.h` included by `main.c:13`, `ps3_bt.c:14`, `xbox_bt.c:11`, `diagnostics.c:16` |
| `main/bt_glue.c` | yes (`:14`) | yes | `bt_glue_init` called `main.c:74`; header in `main.c:6` |
| `main/hid_l2cap_router.c` | yes (`:15`) | yes; experiment branches `#if !CONFIG_BRIDGE_EXP_RESTORE_PM` (`:566`, true), `CONFIG_BRIDGE_EXP_DISABLE_SNIFF` (`:610`, disabled) | `hid_l2cap_router_init` called `bt_glue.c`; linker `--wrap` targets in `main/CMakeLists.txt:47-67`; trace calls protected |
| `main/xbox_bt.c` | yes (`:16`) | yes; `#if CONFIG_BRIDGE_LATENCY_TRACE` trace (`:300`, active) | `xbox_bt_start` called `main.c:95`; `xbox_bt_on_*` called `bt_glue.c`; header in 7 files |
| `main/xbox_ble.c` | yes (`:17`) | yes (BLE enabled in sdkconfig) | `xbox_ble_*` called `xbox_bt.c` (`:332,337,359`), `diagnostics.c`; header included `xbox_bt.c:13`, `ps3_bt.c:18`, `diagnostics.c:19` |
| `main/xbox_discovery.c` | yes (`:18`) | yes | `xbox_ble_advertisement_matches` called `xbox_ble.c:45`; header included `xbox_ble.c:4`, tests |
| `main/ps3_bt.c` | yes (`:19`) | yes; `CONFIG_BRIDGE_EXP_UNBOUNDED` (`:79`, disabled), `CONFIG_BRIDGE_PS3_QUIESCE_XBOX_BLE` (`:343`, disabled), `CONFIG_BRIDGE_LATENCY_TRACE` (`:419`, active), `CONFIG_BRIDGE_PS3_HID_STREAM_BEFORE_F4` (`:709`, enabled default) | `ps3_bt_start` called `main.c:89`; `ps3_bt_on_gap_event` called `bt_glue.c`; header in 6 files |
| `main/diagnostics.c` | yes (`:20`) | yes | `diag_*` called `main.c`, `ps3_bt.c`, `hid_l2cap_router.c`, `xbox_bt.c`; header included by 5 files |
| `main/adapter_events.c` | yes (`:21`) | yes | `adapter_events_*` called `main.c`, `display.c`, `buzzer.c`; header included by 8 files |
| `main/status/adapter_status.c` | yes (`:22`) | yes; all `CONFIG_BRIDGE_*` status defaults reflect current config | `adapter_status_*` called across `main.c`, `bt_glue.c`, `display.c`, `buzzer.c`, etc. |
| `main/display/display_gfx.c` | yes (`:23`) | yes | `display_gfx.h` included by `display.c:10`, `display_screens.h:10`; used in display screens |
| `main/display/display_screens.c` | yes (`:24`) | yes; `#ifdef CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ` (`:608`) current value `CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ=240` exists | `display_screens.h` included `display.c:11`; render functions called there |
| `main/display/display.c` | yes (`:25`) | active `#ifdef CONFIG_BRIDGE_OLED_ENABLED` (`:19`, on); `CONFIG_BRIDGE_SCREEN_ROTATE` (`:32,457`, on); `CONFIG_BRIDGE_SCREEN_ROTATE_MS` (`:337`, on); `CONFIG_BRIDGE_OLED_DRIVER_SH1106` (`:68`, disabled → SSD1306) | `display_start` called `main.c:43`; header in `main.c:12`, `diagnostics.c:14` |
| `main/buzzer/buzzer.c` | yes (`:26`) | active `#ifdef CONFIG_BRIDGE_BUZZER_ENABLED` (`:20`, on); `CONFIG_BRIDGE_BUZZER_TYPE_PASSIVE` (`:121`, on); `CONFIG_BRIDGE_BUZZER_SOUNDS_ENABLED` (`:135`, on); `#if BUZZER_PASSIVE` branches active | `buzzer_start` called `main.c:49`; header in `main.c:7`, `diagnostics.c:10` |
| `components/esp_hid/ble_hidh.c` | yes (`components/esp_hid/CMakeLists.txt:10`) | yes; `#if CONFIG_BRIDGE_LATENCY_TRACE` (`:8,515,534,554`, active); `#if CONFIG_GATTC_ENABLE` (`:12`, on) | part of `esp_hid` component; `esp_ble_hidh_init/deinit` called by upstream `esp_hidh.c:140,183`; `esp_hidh_gattc_event_handler` registered by `xbox_ble.c:113` |

### Header files

All headers below are referenced by at least one `.c`, `.h`, or host test.

| Header | Included by (grep evidence) | Notes |
| --- | --- | --- |
| `main/adapter_events.h` | `main.c:4`, `adapter_events.c:1`, `adapter_status.h:6`, `adapter_status.c:6`, `buzzer.c:6`, `diagnostics.c:8`, `display.c:6`, `display_screens.h:6` | |
| `main/bt_glue.h` | `main.c:6`, `bt_glue.c:3` | |
| `main/bt_state_machine.h` | `bt_state_machine.c:1`, `ps3_bt.c:7`, `tests/test_main.c:13` | |
| `main/buzzer/buzzer.h` | `main.c:7`, `buzzer.c:1`, `diagnostics.c:10` | |
| `main/config.h` | `main.c:8`, `bt_glue.c:8`, `buzzer.c:8`, `diagnostics.c:11`, `display.c:8`, `display_screens.c:6`, `nvs_config.c:5`, `ps3_bt.c:8`, `xbox_ble.c:2`, `xbox_bt.c:8` | constants + `CONFIG_BRIDGE_EXP_IDENTITY` (`:3`), `CONFIG_BRIDGE_EXP_BLE_15MS` (`:42`) |
| `main/controller_mapping.h` | `main.c:9`, `controller_mapping.c:1`, `controller_state.c:13`, `diagnostics.c:12`, `tests/test_main.c:11` | |
| `main/controller_state.h` | `main.c:10`, `bt_glue.c:9`, `controller_state.c:1`, `diagnostics.c:13`, `display.c:9`, `display_screens.h:8`, `hid_l2cap_router.c:39`, `ps3_bt.c:9`, `xbox_bt.c:9` | |
| `main/controller_types.h` | `controller_mapping.h:4`, `controller_state.h:6`, `input_mailbox.h:7`, `nvs_config.h:6`, `ps3_protocol.h:6`, `xbox_hid_parse.h:6`, `tests/test_main.c:9` | |
| `main/diagnostics.h` | `main.c:11`, `diagnostics.c:1`, `hid_l2cap_router.c:43`, `ps3_bt.c:10`, `xbox_bt.c:10` | |
| `main/display/display.h` | `main.c:12`, `diagnostics.c:14`, `display.c:1`, `display_screens.h:9` | |
| `main/display/display_gfx.h` | `display.c:10`, `display_gfx.c:1`, `display_screens.h:10` | |
| `main/display/display_screens.h` | `display.c:11`, `display_screens.c:1` | |
| `main/input_mailbox.h` | `controller_state.h:7`, `tests/test_main.c:16` | contains `CONFIG_BRIDGE_EXP_LATEST_ONLY` (`:29`, disabled); protected |
| `main/latency.h` | `controller_state.h:8`, `controller_state.c:8`, `diagnostics.c:15`, `hid_l2cap_router.c:40`, `latency.c:1`, `ps3_bt.c:11` | protected |
| `main/latency_trace.h` | `main.c:1`, `bt_glue.c:2`, `hid_l2cap_router.c:41`, `latency_l2cap_trace.c:2`, `latency_trace.c:3`, `ps3_bt.c:12`, `xbox_bt.c:1` | `#ifdef CONFIG_BRIDGE_LATENCY_TRACE` (`:7`); protected |
| `main/nvs_config.h` | `main.c:13`, `diagnostics.c:16`, `nvs_config.c:1`, `ps3_bt.c:14`, `xbox_bt.c:11` | |
| `main/ps3_bt.h` | `main.c:14`, `bt_glue.c:10`, `controller_state.c:9`, `diagnostics.c:17`, `hid_l2cap_router.c:42`, `ps3_bt.c:1` | |
| `main/ps3_protocol.h` | `ps3_bt.c:15`, `ps3_protocol.c:1`, `tests/test_main.c:12` | |
| `main/ps3_setup_policy.h` | `ps3_bt.c:16`, `tests/test_main.c:14` | header-only policy |
| `main/report_pacing.h` | `ps3_bt.c:13`, `tests/test_main.c:17` | header-only pacer |
| `main/status/adapter_status.h` | `main.c:5`, `bt_glue.c:7`, `buzzer.c:7`, `diagnostics.c:9`, `display.c:7`, `display_screens.h:7`, `adapter_status.c:1`, `ps3_bt.c:6`, `xbox_ble.c:5`, `xbox_bt.c:7` | |
| `main/xbox_ble.h` | `diagnostics.c:19`, `ps3_bt.c:18`, `xbox_ble.c:1`, `xbox_bt.c:13` | |
| `main/xbox_bt.h` | `main.c:15`, `bt_glue.c:11`, `diagnostics.c:18`, `hid_l2cap_router.c:38`, `ps3_bt.c:17`, `xbox_ble.c:3`, `xbox_bt.c:2` | |
| `main/xbox_discovery.h` | `xbox_ble.c:4`, `xbox_discovery.c:1`, `tests/test_main.c:15` | |
| `main/xbox_hid_parse.h` | `controller_state.h:9`, `diagnostics.h:6`, `xbox_bt.c:12`, `xbox_hid_parse.c:1`, `tests/test_main.c:10` | |

No C/H file in `main/` or `components/` is unused/uncompiled in the current
config. `components/esp_hid/ble_hidh.c` and the header-only `components/esp_wifi`
override are intentional and will not be touched.

---

## 3. Kconfig symbol usage (`main/Kconfig.projbuild`)

Current values read from `sdkconfig`. All symbols are referenced somewhere
except where noted; unset symbols are false/disabled branches that are present
deliberately and will **not** be removed or altered.

| Symbol | Current `sdkconfig` | Use sites (file:line) |
| --- | --- | --- |
| `ESP_WIFI_ENABLED` (redefined default n to avoid Wi-Fi) | not set (false) | `CMakeLists.txt:16`; `main/main.c:24` (`!CONFIG_ESP_WIFI_ENABLED` NULL PHY hook); `sdkconfig` external IDF use |
| `BRIDGE_PS3_HID_STREAM_BEFORE_F4` | y | `main/ps3_bt.c:709` (`#if`, enabled branch) |
| `BRIDGE_PS3_QUIESCE_XBOX_BLE` | not set | `main/ps3_bt.c:343` (`#if`, disabled branch) |
| `BRIDGE_OLED_ENABLED` | y | `main/display/display.c:19,48,518,549`; `main/display/display.h:20` comment; `main/status/adapter_status.c:58,94` |
| `BRIDGE_OLED_I2C_ADDR` | `0x3C` | `main/display/display.c:166,475` |
| `BRIDGE_OLED_DRIVER_SSD1306` | y (choice) | choice default; no direct C reference (code tests `SH1106` in `#else`) |
| `BRIDGE_OLED_DRIVER_SH1106` | not set | `main/display/display.c:68` (`#ifdef`, disabled branch) |
| `BRIDGE_OLED_SDA_GPIO` | 21 | `main/display/display.c:146,467` |
| `BRIDGE_OLED_SCL_GPIO` | 22 | `main/display/display.c:147,468` |
| `BRIDGE_SCREEN_ROTATE` | y | `main/display/display.c:32,457`; `main/status/adapter_status.c:82` |
| `BRIDGE_SCREEN_ROTATE_MS` | 5000 | `main/display/display.c:337,338` |
| `BRIDGE_BUZZER_ENABLED` | y | `main/buzzer/buzzer.c:20,403,426`; `main/status/adapter_status.c:65` |
| `BRIDGE_BUZZER_GPIO` | 18 | `main/buzzer/buzzer.c:162,190,328,345,353,359,378` |
| `BRIDGE_BUZZER_TYPE_ACTIVE` | not set | `main/status/adapter_status.c:72` (`#ifdef`, disabled) |
| `BRIDGE_BUZZER_TYPE_PASSIVE` | y (choice) | `main/buzzer/buzzer.c:121` (`#ifdef` → `BUZZER_PASSIVE`; used `:143,157,173,314`) |
| `BRIDGE_BUZZER_DUTY_PERCENT` | 50 | `main/buzzer/buzzer.c:315` |
| `BRIDGE_BUZZER_SOUNDS_ENABLED` | y | `main/buzzer/buzzer.c:135`; `main/status/adapter_status.c:77` |
| `BRIDGE_LATENCY_TRACE` | y | `main/latency_trace.c:13,131,151`; `main/latency_trace.h:7`; `main/latency_l2cap_trace.c:3`; `main/ps3_bt.c:419`; `main/xbox_bt.c:300`; `components/esp_hid/ble_hidh.c:8,515,534,554`; docs `docs/LATENCY_INVESTIGATION.md:17` |
| `BRIDGE_LATENCY_RAW_EVENTS` | not set | `main/latency_trace.c:95` (`#if`, disabled); `docs/LATENCY_INVESTIGATION.md:125` |
| `BRIDGE_EXP_IDENTITY` | not set | `main/config.h:3` (`#if`, else default identity) |
| `BRIDGE_EXP_RESTORE_PM` | not set | `main/hid_l2cap_router.c:566,570` (`#if !`, `#ifdef`) |
| `BRIDGE_EXP_DISABLE_SNIFF` | not set | `main/hid_l2cap_router.c:610` (`#if`, disabled) |
| `BRIDGE_EXP_QOS` | not set | `main/latency_trace.c:166` (`#if`, disabled) |
| `BRIDGE_EXP_QOS_LATENCY` | not set | `main/latency_trace.c:169` (inside disabled `EXP_QOS`; default 10000 in Kconfig) |
| `BRIDGE_EXP_QOS_RATE` | not set | `main/latency_trace.c:170` (inside disabled `EXP_QOS`; default 4900) |
| `BRIDGE_EXP_UNBOUNDED` | not set | `main/ps3_bt.c:79` (`#ifdef`, disabled) |
| `BRIDGE_EXP_LATEST_ONLY` | not set | `main/input_mailbox.h:29` (`#if`, disabled) |
| `BRIDGE_EXP_BLE_15MS` | not set | `main/config.h:42` (`#if`, else 24 units) |

Disabled/non-default config branches observed and intentionally left untouched:
all `BRIDGE_EXP_*` branches, `BRIDGE_PS3_QUIESCE_XBOX_BLE`,
`BRIDGE_LATENCY_RAW_EVENTS`, `BRIDGE_OLED_DRIVER_SH1106`,
`BRIDGE_BUZZER_TYPE_ACTIVE`, the `#else` OLED/buzzer disabled bodies in
`display.c`, `buzzer.c`, `adapter_status.c`, and the `#ifdef
CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ` branch in `display_screens.c:608`.

---

## 4. Generated/build artifacts and `.gitignore`

- No `.gitignore` exists inside `Xbox-PS3-ESP32/`.
- Parent `/PS3-Dualsense-main/.gitignore` has `/build/` (root-only, does
  **not** match `Xbox-PS3-ESP32/build/`), `__pycache__/`, `*.py[cod]`, `*.elf`,
  `*.bin.code`; it does not exclude `Xbox-PS3-ESP32/artifacts/` or
  `Xbox-PS3-ESP32/build/`.
- Generated/build output present:
  - `build/` — 184.6 MB, 1,986 files, must not be committed (kept on disk for
    build comparison; do not run fullclean).
  - `tests/__pycache__/`, `tools/__pycache__/` — Python bytecode.
  - `artifacts/` — 2.7 MB of old generated firmware images, tar snapshot,
    serial captures and measurement manifests. Referenced only by historical
    paths in `docs/LATENCY.md:121,137,144,149,277-278`.
  - `sdkconfig` — generated from `sdkconfig.defaults`, but intentionally kept
    in tree so exact build configuration is reproducible. Not deleted.
  - Absent: `sdkconfig.old`, `managed_components/`, `dependencies.lock`.
- Proposed `.gitignore` (project-local):
  `/build/`, `/sdkconfig.old`, `/managed_components/`, `/dependencies.lock`,
  `/artifacts/`, `__pycache__/`, `*.py[cod]`.

---

## 5. Dead code findings

### `#if 0` / long commented-out code

- No `#if 0` blocks found in `main/` or `components/`.
- No commented-out code block longer than 5 lines found in C/H files
  (only normal explanatory comments and data arrays).
- No backup/editor files, no scratch images.

### Functions with no callers (grep across `main/`, `components/`, `tests/`,
`tools/`, `docs/`)

Unreferenced non-protected functions (candidates for removal, all only have a
declaration in their header plus definition):

1. `link_sm_reset` — `main/bt_state_machine.c:18`, `main/bt_state_machine.h:64`
2. `adapter_event_name` — `main/adapter_events.c:87`, `main/adapter_events.h:82`
3. `bridge_copy_controller_state` — `main/controller_state.c:133`, `main/controller_state.h:83`
4. `bridge_set_ps3_enabled` — `main/controller_state.c:257`, `main/controller_state.h:98`
5. `bridge_note_banner` — `main/controller_state.c:300`, `main/controller_state.h:103`
6. `xbox_bt_inquiry_paused` — `main/xbox_bt.c:769`, `main/xbox_bt.h:34`
7. `ps3_bt_is_enabled` — `main/ps3_bt.c:905`, `main/ps3_bt.h:33`
8. `nvs_config_save_xbox_mac` — `main/nvs_config.c:114`, `main/nvs_config.h:17`
9. `gfx_get_pixel` — `main/display/display_gfx.c:91`, `main/display/display_gfx.h:22`
10. `gfx_text_height` — `main/display/display_gfx.c:160`, `main/display/display_gfx.h:30`
11. `gfx_icon_bluetooth` — `main/display/display_gfx.c:242`, `main/display/display_gfx.h:42`

Also found but **kept** because it is protected measurement code:
- `latency_stages` — `main/latency.c:35`, `main/latency.h:23` (no callers;
  do not modify per instructions).

Entry points / linker wraps / upstream-called APIs are not dead and are kept:
`app_main`, all `__wrap_*`/`__real_*` symbols, `esp_ble_hidh_init`,
`esp_ble_hidh_deinit` (called by upstream `esp_hid/src/esp_hidh.c:140,183`).
After removing the three `controller_state` functions above, the public
`bridge_snapshot_t.banners` field is also never read or written; it is left in
place because it is part of the public snapshot layout (not a function, and
removing it would change struct layout/stack usage).

### Duplicate definitions across files (byte-identical bodies)

- `static uint32_t now_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000ULL); }`
  appears identically in 8 files: `main/adapter_events.c:23`,
  `main/buzzer/buzzer.c:147`, `main/diagnostics.c:52`,
  `main/display/display.c:53`, `main/hid_l2cap_router.c:126`,
  `main/ps3_bt.c:165`, `main/status/adapter_status.c:17`, `main/xbox_bt.c:74`.
- `static void lock(void)` and `static void unlock(void)` appear identically in
  `main/controller_state.c:20,27` and `main/status/adapter_status.c:22,29`
  (both wrap their file-local `s_lock`; bodies are byte-identical).

### Unused includes (verified by symbol grep in each `.c`)

- `main/bt_glue.c:5` — `<string.h>`
- `main/buzzer/buzzer.c:4` — `<string.h>`
- `main/controller_mapping.c:3` — `<string.h>`
- `main/diagnostics.c:3` — `<ctype.h>`
- `main/display/display.c:3` — `<stdio.h>`
- `main/display/display_gfx.c:3` — `<ctype.h>`
- `main/main.c:2` — `<string.h>`
- `main/nvs_config.c:3` — `<string.h>`
- `main/ps3_bt.c:3` — `<stdio.h>`
- `main/xbox_bt.c:4` — `<stdio.h>`

(Compiler with current warnings emits 0 `-Wunused-function`/`-Wunused-variable`
diagnostics, so there are no compiler-flagged unused statics in the current
config.)

---

## 6. Proposed Phase 2 changes (apply only approved items, small steps)

Each step: `idf.py build` (expect 0 warnings), compare baseline hash set in
`build/` (`.bin`/`.elf`/map as applicable), check `sdkconfig` unchanged, run
host tests for source changes, `git diff --stat`, and commit separately.
No flashing. No `idf.py fullclean`. No changes to latency files, `input_mailbox.h`,
`config.h` experiment macros, trace calls, BRIDGE_EXP/BRIDGE_LATENCY symbols,
diagnostics console commands, or local `components/` overrides.

1. **Git hygiene / generated files**
   - Add `Xbox-PS3-ESP32/.gitignore` with `/build/`, `/sdkconfig.old`,
     `/managed_components/`, `/dependencies.lock`, `/artifacts/`,
     `__pycache__/`, `*.py[cod]`.
   - Remove `tests/__pycache__/` and `tools/__pycache__/`.
   - Proposed (please confirm): remove `artifacts/` (2.7 MB old generated
     images/logs/manifests) from the working tree; `docs/LATENCY.md` keeps
     historical references. If you prefer to preserve those evidence files,
     only ignore them and do not delete.
2. **Remove the 11 unreferenced public functions** listed in section 5 and
   their header declarations (no behavior change; `latency_stages` kept).
   Update caller set = none.
3. **Remove the 10 unused standard includes** listed in section 5.
4. **Consolidate byte-identical `now_ms`** into a new header
   `main/time_util.h` (`static inline uint32_t now_ms(void)` including
   `esp_timer.h`), update the 8 source files to include it, remove the 8 local
   definitions. (Optional; `lock`/`unlock` left duplicated because they wrap
   file-local mutex state and consolidation would touch many call sites for a
   2-line helper.)
5. **README experiment switches** — add a concise "Experiment switches and
   diagnostics" section to `README.md` documenting the existing
   `BRIDGE_LATENCY_*` / `BRIDGE_EXP_*` Kconfig switches, defaults, the
   `ps3 flow`/`ps3 interval`/`ps3 changes`/`ps3 qos`/`xbox interval`/`latency`/
   `diag` serial commands, and links to `docs/LATENCY*.md`. Existing layout and
   build-step sections are already present; no existing docs deleted.
   (If you want a deliberately shorter README instead of an added section, say
   so and I will propose the exact replacement separately.)

Items I recommend **not** changing:
- `docs/LATENCY_INVESTIGATION.md` / `docs/IDF_SYMBOLS.md` (stale/unlinked
  historical docs; documentation not compiled, preserve for reference unless
  you want them removed).
- `tools/latency_probe.py` (diagnostic script referenced by `docs/LATENCY.md`).
- `sdkconfig` (keep tracked/config-controlled).
- `lock`/`unlock` duplication (tiny, module-local).
- `banners` field (public struct layout; only functions using it are proposed
  for removal, field itself left).
- All `#if CONFIG_*` branches and disabled experiment branches (reported only).

## 7. Git/commit approach (needs confirmation)

The project directory is untracked in the parent repository and has no `.git`
of its own, so there is no existing project baseline commit to diff against.
Proposed: after approval, add the project under the parent repository with the
new `.gitignore` excluding generated files, create a baseline commit (source,
config, docs, tests, tools, `PLAN.md`; no `build/`, `artifacts/`, or
`__pycache__`), then apply each Phase 2 step as its own commit. Alternative:
initialize a repository inside `Xbox-PS3-ESP32/` if you prefer independent
history. Tell me which you want; I will stop here until approval.

Stopping here as requested — no project files other than this `PLAN.md` have
been edited.
