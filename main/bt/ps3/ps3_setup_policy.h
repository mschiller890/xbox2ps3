#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    PS3_SETUP_WAIT,
    PS3_SETUP_WARN,
    PS3_SETUP_RETRY,
} ps3_setup_action_t;

typedef enum {
    PS3_PEER_ACCEPT_TARGET,
    PS3_PEER_ACCEPT_NEW,
    PS3_PEER_REPLACE_TARGET,
    PS3_PEER_REJECT,
} ps3_peer_action_t;

/* Classic ACL peer selection. A known target is always accepted; a new host
 * is accepted only when no PS3 is stored. A different address may replace an
 * unregistered target only while no manual connect or PS3 setup is active.
 * Rejected foreign ACLs must never overwrite the saved PS3 address. */
static inline ps3_peer_action_t ps3_peer_action(bool has_target,
                                                bool target_matches,
                                                bool registered,
                                                bool manual_connect,
                                                bool busy)
{
    if (!has_target) return PS3_PEER_ACCEPT_NEW;
    if (target_matches) return PS3_PEER_ACCEPT_TARGET;
    if (!registered && !manual_connect && !busy) return PS3_PEER_REPLACE_TARGET;
    return PS3_PEER_REJECT;
}

/* Wrap-safe timeout test for millisecond timestamps. */
static inline bool ps3_timeout_expired(uint32_t elapsed_ms, uint32_t timeout_ms)
{
    return timeout_ms != 0 && elapsed_ms >= timeout_ms;
}

/* Preserve a short initial burst, then leave the radio quiet until the input
 * controller is back. Streaming neutral frames can delay BLE reconnect. */
static inline bool ps3_setup_input_due(bool input_connected, uint32_t startup_remaining,
                                      uint32_t elapsed_ms, uint32_t period_ms)
{
    return (input_connected || startup_remaining > 0) && elapsed_ms >= period_ms;
}

/* A host opening HID during first-time discovery is not evidence that it
 * has selected the DS3 driver. Keep that link open for setup rather than
 * forcing the host back into registration every five seconds. Only an
 * already F4-confirmed controller session can use reconnect recovery. */
static inline ps3_setup_action_t ps3_setup_action(bool enabled, bool registered,
                                                 uint32_t elapsed_ms,
                                                 uint32_t timeout_ms)
{
    if (enabled || timeout_ms == 0 || elapsed_ms < timeout_ms) {
        return PS3_SETUP_WAIT;
    }
    return registered ? PS3_SETUP_RETRY : PS3_SETUP_WARN;
}
