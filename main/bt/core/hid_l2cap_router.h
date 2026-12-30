#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "input_mailbox.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Create the router's depth-1 latest-state slot. Call once during BT init. */
void hid_l2cap_router_init(void);

/* Publish the newest mapped controller state. Never blocks; overwrites any
 * older unsent state in the single queue slot. */
void hid_l2cap_router_post_latest_input(const input_sample_t *sample);

/* Read the newest sample without consuming it. Returns false before the first
 * post or if the queue could not be created. */
bool hid_l2cap_router_peek_latest_input(input_sample_t *out);

/* Request a stack-thread teardown of pending HIDD setup and the Classic ACL
 * for bda. This is used for pending/timeout states where the public HIDD
 * disconnect API is blocked. Returns a nonzero request sequence, or 0 if the
 * request ring is full. If restore_plug is true the target is plugged again
 * after HIDD is reset; otherwise HIDD is left unplugged. */
uint32_t hid_l2cap_request_teardown(const uint8_t bda[6], bool restore_plug);

/* True once the requested teardown sequence has run on the stack thread. */
bool hid_l2cap_teardown_done(uint32_t sequence);

#ifdef __cplusplus
}
#endif
