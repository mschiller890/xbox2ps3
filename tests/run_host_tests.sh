#!/bin/sh
set -eu

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
PROJECT_DIR="$(dirname "$SCRIPT_DIR")"
OUT="${TMPDIR:-/tmp}/xbox_ps3_host_tests"
mkdir -p "$OUT"

CC="${CC:-gcc}"
CFLAGS="-std=c11 -Wall -Wextra -Werror -O2 -g"

"$CC" $CFLAGS \
  -I"$PROJECT_DIR/main/input" \
  -I"$PROJECT_DIR/main/bt/core" \
  -I"$PROJECT_DIR/main/bt/xbox" \
  -I"$PROJECT_DIR/main/bt/ps3" \
  "$PROJECT_DIR/main/input/xbox_hid_parse.c" \
  "$PROJECT_DIR/main/bt/xbox/xbox_discovery.c" \
  "$PROJECT_DIR/main/input/controller_mapping.c" \
  "$PROJECT_DIR/main/bt/ps3/ps3_protocol.c" \
  "$PROJECT_DIR/main/bt/core/bt_state_machine.c" \
  "$SCRIPT_DIR/test_main.c" \
  -o "$OUT/test_main"

"$OUT/test_main"
"$CC" $CFLAGS -I"$PROJECT_DIR/main/bt/xbox" "$SCRIPT_DIR/test_rumble.c" -o "$OUT/test_rumble"
"$OUT/test_rumble"

# OLED UI, PS3 player-port decoding and adapter-status screen tests.
"$CC" $CFLAGS \
  -I"$SCRIPT_DIR/stubs" \
  -I"$SCRIPT_DIR" \
  -I"$PROJECT_DIR/main" \
  -I"$PROJECT_DIR/main/bt/core" \
  -I"$PROJECT_DIR/main/bt/xbox" \
  -I"$PROJECT_DIR/main/bt/ps3" \
  -I"$PROJECT_DIR/main/input" \
  -I"$PROJECT_DIR/main/diag" \
  -I"$PROJECT_DIR/main/system" \
  -I"$PROJECT_DIR/main/status" \
  -I"$PROJECT_DIR/main/display" \
  "$PROJECT_DIR/main/bt/ps3/ps3_port.c" \
  "$PROJECT_DIR/main/status/adapter_status.c" \
  "$PROJECT_DIR/main/display/display_gfx.c" \
  "$PROJECT_DIR/main/display/display_screens.c" \
  "$SCRIPT_DIR/host_stubs.c" \
  "$SCRIPT_DIR/test_oled_ui.c" \
  -o "$OUT/test_oled_ui"
"$OUT/test_oled_ui"
python3 "$SCRIPT_DIR/test_ble_recovery.py"
python3 "$SCRIPT_DIR/test_battery.py"

python3 "$SCRIPT_DIR/test_latency.py"
python3 "$SCRIPT_DIR/test_tx_gate.py"
python3 "$SCRIPT_DIR/test_ps3_qos.py"
python3 "$SCRIPT_DIR/test_ps3_teardown.py"

python3 "$SCRIPT_DIR/test_latency_trace.py"

python3 "$SCRIPT_DIR/test_diagnostics.py"
