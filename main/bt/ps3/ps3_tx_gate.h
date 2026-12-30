#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Stack-thread hooks. The gate includes controller ACL credits, not just the
 * L2CAP channel queue. No Bluetooth structures are read by application tasks. */
void ps3_tx_gate_begin(uint16_t cid);
void ps3_tx_gate_update(void);
void ps3_tx_gate_disconnect(uint16_t cid);
uint32_t ps3_tx_gate_pending(void);

