# BLE HID setup recovery (ESP-IDF 5.5.7)

`ble_hidh.c` is the ESP-IDF 5.5.7 Bluedroid BLE HID host implementation with
local setup/teardown fixes. Its original Espressif license header is retained.
The component CMake file compiles this file and uses the installed SDK's
unchanged sources/headers for the remaining HID implementation. It checks
the SDK version; review the patch when upgrading ESP-IDF.

The Xbox capture showed a controller disconnect during synchronous report
discovery. Upstream marked the device connected before discovery finished,
posted a success event before notification subscription, and freed the device
on CLOSE while the opening task could still use it. It also waited forever
after descriptor/notification APIs failed without scheduling a callback.

The local changes:

- Retain the opening device until setup returns; disconnect wakes the pending
  setup operation and marks it aborted instead of posting/freeing through CLOSE.
- Bound synchronous waits to 15 seconds and stop issuing setup requests after
  abort. Check immediate API errors before waiting for a callback.
- Clear read outputs on failure and use the correct CLOSE event address field.
- Return open failure for interrupted discovery or failed input subscription.
  Post OPEN success only after at least one input subscription is installed.

Run `python3 tests/test_ble_recovery.py` from the project directory (also run
by `tests/run_host_tests.sh`). It extracts the actual changed functions and
compiles them with mocked GATT operations and address/undefined-behavior
sanitizers. It checks failure ownership, bounded waits, subscription errors,
and success publication order. It does not simulate callback concurrency or
validate the Bluetooth protocol; those need on-board testing.
