#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(dirname "$SCRIPT_DIR")"
OUT="${TMPDIR:-/tmp}/xbox_ps3_host_tests"
mkdir -p "$OUT"

CC="${CC:-gcc}"
CFLAGS="-std=c11 -Wall -Wextra -Werror -O2 -g"

"$CC" $CFLAGS \
  -I"$PROJECT_DIR/main" \
  "$PROJECT_DIR/main/xbox_hid_parse.c" \
  "$PROJECT_DIR/main/xbox_discovery.c" \
  "$PROJECT_DIR/main/controller_mapping.c" \
  "$PROJECT_DIR/main/ps3_protocol.c" \
  "$PROJECT_DIR/main/bt_state_machine.c" \
  "$SCRIPT_DIR/test_main.c" \
  -o "$OUT/test_main"

"$OUT/test_main"
"$CC" $CFLAGS -I"$PROJECT_DIR/main" "$SCRIPT_DIR/test_rumble.c" -o "$OUT/test_rumble"
"$OUT/test_rumble"
python3 "$SCRIPT_DIR/test_ble_recovery.py"
python3 "$SCRIPT_DIR/test_battery.py"

python3 "$SCRIPT_DIR/test_latency.py"
python3 "$SCRIPT_DIR/test_tx_gate.py"
python3 "$SCRIPT_DIR/test_ps3_qos.py"

python3 "$SCRIPT_DIR/test_latency_trace.py"

python3 "$SCRIPT_DIR/test_diagnostics.py"
